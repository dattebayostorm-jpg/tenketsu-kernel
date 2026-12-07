/*
 * Run program files - written from scratch.
 * Any program file on Tenketsu's disk or on a FAT32 USB stick can be started from the terminal:
 *     /usb/hello one two        ./tool        exec /home/app.exe        /usb/game.exe &
 * The file is read into memory and checked: an ELF file goes to the Linux loader (linux.c), an MZ/PE file to the
 * Windows loader (win32.c). Arguments after the name are passed to the program. Names that are not files fall
 * through to the built-in commands (./hello etc.).
 */
static uint32_t run_files_started;
static int run_file_load(const char *path, uint8_t **out, uint32_t *size, int *isdir) {
    *out = 0; *size = 0; *isdir = 0;
    if (path[0] == '/' && path[1] == 'u' && path[2] == 's' && path[3] == 'b' && (path[4] == '/' || !path[4])) {
        uint32_t c, sz; int d;
        if (!fat_lookup(path, &c, &sz, &d)) return 0;
        if (d) { *isdir = 1; return 1; }
        if (sz > 48u * 1024 * 1024) return -1;
        uint8_t *b = kmalloc(sz + 1); if (!b) return -1;
        if (fat_read(c, sz, 0, b, sz) != (int)sz) { kfree(b); return -1; }
        *out = b; *size = sz; return 1;
    }
    if (!vfs_ok) return 0;
    uint32_t ino = vfs_lookup(path); if (!ino) return 0;
    if (vfs_isdir(ino)) { *isdir = 1; return 1; }
    uint32_t sz = vfs_size(ino);
    if (sz > 48u * 1024 * 1024) return -1;
    uint8_t *b = kmalloc(sz + 1); if (!b) return -1;
    if (vfs_read(ino, 0, b, sz) != (int)sz) { kfree(b); return -1; }
    *out = b; *size = sz; return 1;
}
static int run_file_cmd(char *line0) {
    const char *p; int explicit_ = 0;
    if (kstarts(line0, "exec ")) { p = line0 + 5; explicit_ = 1; }
    else if (line0[0] == '.' && line0[1] == '/') p = line0 + 2;
    else if (line0[0] == '/') p = line0;
    else return 0;
    char line[256]; scpy(line, p, 256);
    int bg = bg_strip(line);
    char path[256]; int k = 0; const char *q = line;
    while (*q == ' ') q++;
    while (*q && *q != ' ' && k < 255) path[k++] = *q++;
    path[k] = 0; while (*q == ' ') q++;
    const char *args = q;
    if (!path[0]) { if (explicit_) puts("  usage: exec <program file> [arguments]\n"); return explicit_; }
    uint8_t *img; uint32_t size; int dir;
    int r = run_file_load(path, &img, &size, &dir);
    if (r == 0) { if (explicit_) { puts("  no such file: "); puts(path); putc(10); } return explicit_; }   /* not a file: maybe a built-in ./name */
    if (dir) { puts("  "); puts(path); puts(" is a folder\n"); return 1; }
    if (r < 0) { puts("  could not read "); puts(path); puts(" (too big or a disk error)\n"); return 1; }
    const char *nm = path; for (const char *s = path; *s; s++) if (*s == '/') nm = s + 1;
    int pid = -1;
    if (size >= 4 && img[0] == 0x7F && img[1] == 'E' && img[2] == 'L' && img[3] == 'F') {
        pid = linux_exec_args(img, size, path, args);
        if (pid < 0) { puts("  "); puts(lin_err); putc(10); }
    } else if (size >= 2 && img[0] == 'M' && img[1] == 'Z') {
        pid = win_exec(img, size, nm, args);
        if (pid < 0) { puts("  "); puts(win_err); putc(10); }
    } else if (size >= 2 && img[0] == '#' && img[1] == '!') {
        /* #!/usb/busybox sh  — run the script with that interpreter */
        char interp[160], iarg[64], extra[512];
        uint32_t i = 2, k = 0;
        while (i < size && (img[i] == ' ' || img[i] == '\t')) i++;
        while (i < size && img[i] != ' ' && img[i] != '\t' && img[i] != '\n' && img[i] != '\r' && k < 159) interp[k++] = (char)img[i++];
        interp[k] = 0;
        while (i < size && (img[i] == ' ' || img[i] == '\t')) i++;
        int ia = 0;
        while (i < size && img[i] != '\n' && img[i] != '\r' && ia < 63) iarg[ia++] = (char)img[i++];
        iarg[ia] = 0;
        kfree(img); img = 0;
        uint8_t *iimg = 0; uint32_t isize = 0; int idir = 0;
        int ir = interp[0] ? run_file_load(interp, &iimg, &isize, &idir) : 0;
        if (ir != 1 || idir || !iimg) { puts("  cannot run "); puts(interp[0] ? interp : "that script"); putc(10); if (iimg) kfree(iimg); return 1; }
        extra[0] = 0;
        if (iarg[0]) { scpy(extra, iarg, 512); scat(extra, " "); }
        { int n = (int)kstrlen(extra); if (n < 500) scpy(extra + n, path, 512 - n); }
        if (args && args[0]) { int n = (int)kstrlen(extra); if (n < 500) { extra[n++] = ' '; extra[n] = 0; scpy(extra + n, args, 512 - n); } }
        pid = linux_exec_args(iimg, isize, interp, extra);
        kfree(iimg);
        if (pid < 0) { puts("  "); puts(lin_err); putc(10); return 1; }
    } else puts("  not a program: Tenketsu runs Linux (ELF) and Windows (.exe) program files\n");
    if (img) kfree(img);
    if (pid >= 0) {
        run_files_started++;
        dbg("run: started "); dbg(path); dbg("\n");
        task_launched(pid, bg);
    }
    return 1;
}
