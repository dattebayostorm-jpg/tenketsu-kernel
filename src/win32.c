/*
 * Windows compatibility ("Tenketsu Win32"), kernel side - written from scratch, no Wine or Microsoft code.
 * Loads real 32-bit Windows programs (.exe, PE format) and runs them in user mode (ring 3, 32-bit compatibility
 * mode under the 64-bit kernel):
 *   - PE loader: sections, base relocations (moves the program if its address is taken), imports, TLS
 *   - a Windows-style thread block (TEB/PEB) reachable through the FS segment, like on Windows
 *   - the functions programs call (kernel32 / user32 / advapi32 / C runtime) live in win32u.c, a separate 32-bit
 *     blob copied to WU_ADDR before each run; this file answers its system calls (output, time, sleep, exit...)
 * Console programs work. Programs that open windows (CreateWindow...) or need other DLLs stop with a clear message.
 */
uint32_t user_fs = 0x23;                         /* FS selector used by user_run (0x3B = the TEB segment for .exe files) */
extern const uint8_t _binary_hello_exe_start[], _binary_hello_exe_end[], _binary_bench_exe_start[], _binary_bench_exe_end[],
    _binary_notes_exe_start[], _binary_notes_exe_end[], _binary_msgbox_exe_start[], _binary_msgbox_exe_end[],
    _binary_win32u_bin_start[], _binary_win32u_bin_end[];
typedef struct { char name[32]; const uint8_t *img; uint32_t size; char desc[64]; } WProg;
static WProg WPROG[24]; static int nwprog;
enum { W_WRITE = 1, W_EXIT, W_TICKS, W_SLEEP, W_TIME, W_MSGBOX, W_MISSING, W_BEEP, W_UNIX, W_FFIND, W_FCREATE, W_FIO, W_FLEN };
#define WTHUNK_VA 0x3FE00000u                    /* one page in each program for stubs of missing functions */
typedef struct { int op, idx, pos; uint32_t buf; int n; } WFio;
#define WU_ADDR 0x0E000000u                      /* where the 32-bit user runtime is copied (linked there) */
typedef struct { uint32_t magic, syms, nsyms, ctl, start, teb; } WUHdr;
typedef struct { uint32_t magic, entry, base, isize, heap_lo, heap_hi, pid, stack_top, fs_addr, nfile, tls_dir; char cmd[256], exe[40], user[32]; } WCtl;
static int nthunk;
static char wmiss[200][48]; static int nmiss;
static uint32_t w_runs;
static int wlow(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int wieq(const char *a, const char *b) { while (*a && wlow(*a) == wlow(*b)) { a++; b++; } return wlow(*a) == wlow(*b); }
static int kw_known_dll(const char *n) {
    static const char *dlls[] = { "kernel32.dll", "msvcrt.dll", "ucrtbase.dll", "user32.dll", "advapi32.dll", "ntdll.dll", "kernelbase.dll", "shell32.dll" };
    char t[64]; int i = 0; for (; n[i] && i < 59; i++) t[i] = (char)wlow(n[i]);
    t[i] = 0;
    if (i < 4 || !wieq(t + i - 4, ".dll")) { t[i] = '.'; t[i + 1] = 'd'; t[i + 2] = 'l'; t[i + 3] = 'l'; t[i + 4] = 0; }
    if (kstarts(t, "api-ms-win-")) return 100;
    for (int k = 0; k < 8; k++) if (kstreq(t, dlls[k])) return k + 1;
    return 0;
}
#define UP(x) ((void *)(uintptr_t)(x))

/* ---------------------------------------------------------------- kernel side: system calls from Windows programs */
static void win_syscall(struct regs *r) {
    uint32_t n = r->rax & 0xFFFF, a = r->rbx, b = r->rcx, ret = 0;
    switch (n) {
    case W_WRITE: if (!uptr(a, b)) break; { const char *p = (const char *)a; for (uint32_t i = 0; i < b; i++) if (p[i] != '\r') putc(p[i]); ret = b; break; }
    case W_EXIT: user_deadline = 0; user_return((int)a); break;
    case W_TICKS: ret = ticks; break;
    case W_UNIX: ret = (uint32_t)unix_time(); break;
    case W_FFIND: if (!uptr(a, 1)) { ret = (uint32_t)-1; break; } ret = (uint32_t)fs_find((const char *)UP(a)); break;
    case W_FCREATE: if (!uptr(a, 1)) { ret = (uint32_t)-1; break; } ret = (uint32_t)fs_create((const char *)UP(a)); break;
    case W_FLEN: ret = (int)a >= 0 && (int)a < NFILE && FS[a].used ? (uint32_t)FS[a].len : 0; break;
    case W_FIO: {                                      /* read / write / truncate a Tenketsu file for a program */
        if (!uptr(a, sizeof(WFio))) break;
        const WFio *q = (const WFio *)UP(a); int k = 0;
        if (!uptr(q->buf, (uint32_t)q->n)) break;
        if (q->idx < 0 || q->idx >= NFILE || !FS[q->idx].used || q->pos < 0 || q->n < 0) { ret = 0; break; }
        File *F = &FS[q->idx]; char *buf = (char *)UP(q->buf);
        if (q->op == 0) for (; k < q->n && q->pos + k < F->len; k++) buf[k] = F->data[q->pos + k];
        else if (q->op == 1) { for (; k < q->n && q->pos + k < FMAX - 1; k++) F->data[q->pos + k] = buf[k]; if (q->pos + k > F->len) { F->len = q->pos + k; F->data[F->len] = 0; } }
        else { F->len = 0; F->data[0] = 0; }
        ret = (uint32_t)k; break; }
    case W_SLEEP: {
        uint32_t t = (a + 9) / 10, t0 = ticks;
        __asm__ volatile("sti");
        while (ticks - t0 < t && (!user_deadline || (int32_t)(ticks - user_deadline) < 0)) __asm__ volatile("hlt");
        __asm__ volatile("cli"); break; }
    case W_BEEP: {
        uint32_t t0 = ticks, t = (b + 9) / 10; if (t > 300) t = 300;
        beep_on(a); __asm__ volatile("sti"); while (ticks - t0 < t) __asm__ volatile("hlt");
        __asm__ volatile("cli"); beep_off(); break; }
    case W_MSGBOX: if (!uptr(a, 1) || !uptr(b, 1)) break; {
        const char *t = (const char *)a, *c = (const char *)b;
        int L = (int)kstrlen(t); if (L < (int)kstrlen(c)) L = (int)kstrlen(c);
        if (L > 60) L = 60;
        puts("  +"); for (int i = 0; i < L + 2; i++) putc('-');
        puts("+\n  | "); puts(c); puts("\n  | "); puts(t); puts("\n  |   [ OK ]\n  +");
        for (int i = 0; i < L + 2; i++) putc('-');
        puts("+\n");
        notify(c, t); ret = 1; break; }
    case W_MISSING:
        puts("\n  [Tenketsu: this program called "); puts(a < (uint32_t)nmiss ? wmiss[a] : "?");
        puts(", a Windows function Tenketsu does not have yet - stopped it safely]\n");
        dbg("win32: missing "); dbg(a < (uint32_t)nmiss ? wmiss[a] : "?"); dbg("\n");
        user_deadline = 0; user_return(-2); break;
    }
    r->rax = ret;
}
static void user_crash(struct regs *r) {
    uint32_t eip = (uint32_t)r->rip; char h[9];
    for (int i = 0; i < 8; i++) h[i] = "0123456789ABCDEF"[(eip >> (28 - 4 * i)) & 15];
    h[8] = 0;
    puts("\n  [the program crashed: "); puts(r->int_no < 20 ? EXC[r->int_no] : "exception"); puts(" at 0x"); puts(h);
    puts(" - Tenketsu stopped it; the system is fine]\n");
    dbg("user program crashed: "); dbg(r->int_no < 20 ? EXC[r->int_no] : "?"); dbg(" eip="); dbg(h); dbg("\n");
    user_deadline = 0; user_return(-1);
}
static void user_timeout(void) { puts("\n  [stopped: the program ran for more than 30 seconds]\n"); dbg("user program timed out\n"); user_deadline = 0; user_return(-3); }

/* ---------------------------------------------------------------- PE loader */
static char win_err[96];
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int win_exec(const uint8_t *img, uint32_t size, const char *name, const char *args) {
    win_err[0] = 0; nmiss = 0; nthunk = 0;
    if (size < 0x40 || img[0] != 'M' || img[1] != 'Z') { scpy(win_err, "not a Windows program (no MZ header)", 96); return -1; }
    uint32_t pe = rd32(img + 0x3C);
    if (pe + 0xF8 > size || img[pe] != 'P' || img[pe + 1] != 'E' || img[pe + 2] || img[pe + 3]) { scpy(win_err, "not a PE file", 96); return -1; }
    const uint8_t *fh = img + pe + 4, *oh = fh + 20;
    if (rd16(fh) != 0x14C) { scpy(win_err, rd16(fh) == 0x8664 ? "this is a 64-bit .exe - Tenketsu runs 32-bit (x86) .exe programs for now" : "not an x86 program", 96); return -1; }
    if (rd16(oh) != 0x10B) { scpy(win_err, "unsupported PE format", 96); return -1; }
    if (rd16(fh + 18) & 0x2000) { scpy(win_err, "this is a DLL, not a program", 96); return -1; }
    int nsec = rd16(fh + 2), subsys = rd16(oh + 68);
    uint32_t pbase = rd32(oh + 28), isize = rd32(oh + 56), hsize = rd32(oh + 60), nrva = rd32(oh + 92);
    const uint8_t *dd = oh + 96, *sec = oh + rd16(fh + 16);
    uint32_t memtop = mem_total_kb * 1024, lo_ok = (heap + 0x200000 + 0xFFFF) & ~0xFFFFu;
    uint32_t need = isize + 0x2000000, base = pbase;          /* image + 32 MB heap, inside the program window, below the runtime */
    (void)lo_ok;
    if (base < VM_WIN_LO || base + need > WU_ADDR) {
        uint32_t rcnt = nrva > 5 ? rd32(dd + 44) : 0;
        if (!rcnt || (rd16(fh + 18) & 1)) { scpy(win_err, "this .exe can't be moved, and its fixed address is used by Tenketsu", 96); return -1; }
        base = 0x0A000000;
        if (base + need > WU_ADDR) { scpy(win_err, "this program is too big for Tenketsu's memory for now", 96); return -1; }
    }
    (void)memtop;
    if (!vm_new()) { scpy(win_err, "out of memory", 96); return -1; }
    vm_enter();                                               /* from here on: the program's own protected address space */
    uint32_t rsz = (uint32_t)(_binary_win32u_bin_end - _binary_win32u_bin_start);
    if (!vm_map_range(base, base + isize) || !vm_map_range(WU_ADDR, WU_ADDR + rsz) || !vm_map_range(WTHUNK_VA, WTHUNK_VA + 4096) || !vm_map_range(0x3FF00000u - 0x10000, 0x3FF00000u)) { vm_leave(); scpy(win_err, "out of memory", 96); return -1; }
    /* map headers + sections */
    kmemcpy(UP(base), img, hsize < size ? hsize : size);
    for (int s = 0; s < nsec; s++) {
        const uint8_t *sh = sec + s * 40; uint32_t vs = rd32(sh + 8), va = rd32(sh + 12), rs = rd32(sh + 16), rp = rd32(sh + 20);
        uint32_t n = rs; if (vs && vs < n) n = vs;
        if (rp + n > size) n = rp < size ? size - rp : 0;
        if (va + n <= isize) kmemcpy(UP(base + va), img + rp, n);
    }
    /* base relocations */
    uint32_t delta = base - pbase;
    if (delta && nrva > 5) {
        uint32_t ra = rd32(dd + 40), rs = rd32(dd + 44), off = 0;
        while (off + 8 <= rs) {
            const uint8_t *blk = (const uint8_t *)UP(base + ra + off); uint32_t page = rd32(blk), bs = rd32(blk + 4);
            if (bs < 8) break;
            for (uint32_t k = 8; k + 2 <= bs; k += 2) { uint16_t e = rd16(blk + k); if ((e >> 12) == 3) *(uint32_t *)UP(base + page + (e & 0xFFF)) += delta; }
            off += bs;
        }
    }
    /* the 32-bit user runtime: fresh copy for every run */
    kmemcpy(UP(WU_ADDR), _binary_win32u_bin_start, rsz);
    const WUHdr *hdr = (const WUHdr *)UP(WU_ADDR);
    if (hdr->magic != 0x57554854) { vm_leave(); scpy(win_err, "Windows runtime is damaged", 96); return -1; }
    const uint32_t *syms = (const uint32_t *)UP(hdr->syms);
    /* imports: point every imported function at our implementation (or at a stub that stops the program cleanly) */
    char baddll[64]; baddll[0] = 0;
    if (nrva > 1 && rd32(dd + 8)) {
        for (const uint8_t *id = (const uint8_t *)UP(base + rd32(dd + 8)); rd32(id + 12) || rd32(id + 16); id += 20) {
            const char *dll = (const char *)UP(base + rd32(id + 12));
            if (!kw_known_dll(dll)) { if (!baddll[0]) scpy(baddll, dll, 64); continue; }
            uint32_t *ilt = (uint32_t *)UP(base + (rd32(id) ? rd32(id) : rd32(id + 16))), *iat = (uint32_t *)UP(base + rd32(id + 16));
            for (int k = 0; ilt[k]; k++) {
                const char *fn = (ilt[k] & 0x80000000u) ? "(by number)" : (const char *)UP(base + (ilt[k] & 0x7FFFFFFF) + 2);
                uint32_t f = 0; for (uint32_t s = 0; s < hdr->nsyms; s++) if (kstreq((const char *)UP(syms[s * 2]), fn)) { f = syms[s * 2 + 1]; break; }
                if (!f) {
                    if (nmiss >= 200 || nthunk >= 255) { scpy(win_err, "this program needs too many Windows functions Tenketsu does not have yet", 96); vm_leave(); return -1; }
                    scpy(wmiss[nmiss], dll, 20); scat(wmiss[nmiss], "!"); scat(wmiss[nmiss], fn);
                    dbg("win32: not yet: "); dbg(wmiss[nmiss]); dbg("\n");
                    uint8_t *t = (uint8_t *)UP(WTHUNK_VA + nthunk * 16); uint32_t id2 = 0x57000000u | W_MISSING, mi = (uint32_t)nmiss;
                    t[0] = 0xB8; kmemcpy(t + 1, &id2, 4); t[5] = 0xBB; kmemcpy(t + 6, &mi, 4); t[10] = 0xCD; t[11] = 0x80; t[12] = 0xC3;
                    f = (uint32_t)(uintptr_t)t; nthunk++; nmiss++;
                }
                iat[k] = f;
            }
        }
    }
    if (baddll[0]) { scpy(win_err, "needs ", 96); scat(win_err, baddll); scat(win_err, ", which is not installed on Tenketsu"); vm_leave(); return -1; }
    /* hand the process details to the runtime; it sets up the thread block, arguments, streams and TLS itself */
    uint32_t top = 0x3FF00000u;
    WCtl *c = (WCtl *)UP(hdr->ctl);
    for (uint32_t i = 0; i < sizeof(WCtl); i++) ((uint8_t *)c)[i] = 0;
    c->magic = 1; c->entry = base + rd32(oh + 16); c->base = base; c->isize = isize;
    c->heap_lo = (base + isize + 0xFFFF) & ~0xFFFFu; c->heap_hi = c->heap_lo + 0x2000000;
    c->pid = ++w_runs; c->stack_top = top; c->fs_addr = 0; c->nfile = 0;
    c->tls_dir = (nrva > 9 && rd32(dd + 72)) ? base + rd32(dd + 72) : 0;
    scpy(c->exe, name, 40); scpy(c->cmd, name, 256); if (args && *args) { scat(c->cmd, " "); scat(c->cmd, args); }
    scpy(c->user, acct_name[0] ? acct_name : "user", 32);
    gdt_set(7, hdr->teb, 0xFFF, 0xF2, 0x40);                  /* FS:0 = the runtime's thread block, like Windows */
    uint32_t sp = (top - 64) & ~15u; sp -= 4; *(uint32_t *)UP(sp) = 0;   /* wu_start never returns */
    dbg("win32: running "); dbg(name); dbg(subsys == 2 ? " (windows app)\n" : " (console)\n");
    user_fs = 0x3B; user_deadline = ticks + 3000;
    vm_lazy(c->heap_lo, c->heap_hi); vm_lazy(top - 0x800000, top);   /* heap + stack: pages on first touch */
    int code = user_run(hdr->start, sp);
    user_fs = 0x23; user_deadline = 0;
    dbgn("win32: exit code ", (uint32_t)code); dbgn("win32: pages used ", (uint32_t)vs.nframes); dbgn("win32: page faults served ", vm_faults);
    vm_leave();
    return code;
}

/* ---------------------------------------------------------------- programs list, install, terminal commands */
static void wprog_add(const char *n, const uint8_t *img, uint32_t sz, const char *d) {
    for (int i = 0; i < nwprog; i++) if (wieq(WPROG[i].name, n)) { WPROG[i].img = img; WPROG[i].size = sz; scpy(WPROG[i].desc, d, 64); return; }
    if (nwprog >= 24) return;
    scpy(WPROG[nwprog].name, n, 32); WPROG[nwprog].img = img; WPROG[nwprog].size = sz; scpy(WPROG[nwprog].desc, d, 64); nwprog++;
}
static void win_init(void) {
    if (nwprog) return;
    wprog_add("hello.exe", _binary_hello_exe_start, (uint32_t)(_binary_hello_exe_end - _binary_hello_exe_start), "hello world, Windows info, time, memory");
    wprog_add("bench.exe", _binary_bench_exe_start, (uint32_t)(_binary_bench_exe_end - _binary_bench_exe_start), "primes, sorting, decimals");
    wprog_add("notes.exe", _binary_notes_exe_start, (uint32_t)(_binary_notes_exe_end - _binary_notes_exe_start), "saves and reads a file (fopen)");
    wprog_add("msgbox.exe", _binary_msgbox_exe_start, (uint32_t)(_binary_msgbox_exe_end - _binary_msgbox_exe_start), "Windows app with a MessageBox");
}
static int w_endexe(const char *s, int L) { return L > 4 && wieq(s + L - 4, ".exe"); }
static int win_cmd(char *line) {
    win_init();
    if (kstreq(line, "exe") || kstreq(line, "windows") || kstreq(line, "winapps")) {
        puts("  Windows programs (.exe, 32-bit) installed on Tenketsu:\n");
        for (int i = 0; i < nwprog; i++) { puts("    "); puts(WPROG[i].name); puts("   "); putu(WPROG[i].size / 1024); puts(" KB - "); puts(WPROG[i].desc); putc(10); }
        puts("  Run one by typing its name. Get more:  install https://.../program.exe\n");
        return 1;
    }
    if (kstreq(line, "stack")) { puts("  deepest kernel stack use: "); putu(stack_used() / 1024); puts(" KB of 1024 KB\n"); dbgn("kernel stack used (bytes): ", stack_used()); return 1; }
    if (kstarts(line, "install ")) {
        const char *url = line + 8; while (*url == ' ') url++;
        int L = (int)kstrlen(url); const char *nm = url + L; while (nm > url && nm[-1] != '/') nm--;
        if (!w_endexe(nm, (int)kstrlen(nm))) { puts("  give a link that ends in .exe\n"); return 1; }
        static char *dl; if (!dl) dl = kmalloc(HCAP);
        puts("  downloading "); puts(nm); puts(" ...\n");
        int n = web_get(url, dl, HCAP);
        if (n < 64 || dl[0] != 'M' || dl[1] != 'Z') { puts("  download failed, or it is not a Windows program\n"); return 1; }
        uint8_t *keep = kmalloc((uint32_t)n); kmemcpy(keep, dl, (uint32_t)n);
        wprog_add(nm, keep, (uint32_t)n, "installed from the internet");
        puts("  installed "); puts(nm); puts(" ("); putu((uint32_t)n / 1024); puts(" KB). Run it by typing:  "); puts(nm);
        puts("\n  (kept in memory until restart)\n");
        dbg("win32: installed "); dbg(nm); dbg("\n");
        notify("Program installed", nm);
        return 1;
    }
    char nm[48]; const char *p = line;
    if (p[0] == '.' && p[1] == '/') p += 2;
    if (kstarts(p, "start ")) p += 6;
    int k = 0; while (p[k] && p[k] != ' ' && k < 47) { nm[k] = p[k]; k++; }
    nm[k] = 0;
    if (!w_endexe(nm, k)) return 0;
    const char *args = p + k; while (*args == ' ') args++;
    for (int i = 0; i < nwprog; i++) if (wieq(WPROG[i].name, nm)) {
        uint32_t t0 = ticks;
        int code = win_exec(WPROG[i].img, WPROG[i].size, WPROG[i].name, args);
        if (code == -1 && win_err[0]) { puts("  "); puts(win_err); putc(10); return 1; }
        puts("  [exited with code "); if (code < 0) { putc('-'); putu((uint32_t)-code); } else putu((uint32_t)code);
        puts(" after "); putu((ticks - t0) * 10); puts(" ms]\n");
        return 1;
    }
    puts("  "); puts(nm); puts(" is not installed (type exe to see programs)\n");
    return 1;
}
