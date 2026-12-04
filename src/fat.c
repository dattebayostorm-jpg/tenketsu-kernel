/*
 * FAT32 reader - written from scratch. Reads disks formatted by Windows, phones, cameras and Linux (USB sticks,
 * SD cards). Understands an MBR partition table or a whole-disk ("superfloppy") volume, the FAT32 boot sector,
 * cluster chains, folders and Windows long file names. Read-only for now (safest first step).
 * The volume appears at /usb in the terminal: ls /usb, cat /usb/file, cp /usb/file /home
 */
static int fat_ok; static uint32_t fat_part, fat_spc, fat_res, fat_nfats, fat_fatsz, fat_root, fat_data, fat_sectors;
static char fat_label[12];
static uint8_t fsec[512];
static int fat_rd(uint32_t lba, uint8_t *buf) {        /* a USB pen drive if there is one, else the second disk */
    if (usb_msd) return usb_disk_read(lba, buf, 1);
    int d = ata_drv; ata_drv = 1; int r = ata_rw_n(lba, buf, 1, 0); ata_drv = d; return r;
}
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int fat_mount(void) {
    int has;
    if (usb_msd) { has = 1; fat_sectors = usb_msd_blocks; }
    else { int d = ata_drv; uint32_t keep = stor_sectors; ata_drv = 1; has = ata_identify(); fat_sectors = stor_sectors; stor_sectors = keep; ata_drv = d; }
    if (!has) return 0;
    if (!fat_rd(0, fsec)) return 0;
    fat_part = 0;
    if (fsec[510] == 0x55 && fsec[511] == 0xAA && !(fsec[82] == 'F' && fsec[83] == 'A' && fsec[84] == 'T')) {
        for (int i = 0; i < 4; i++) {                    /* MBR: first FAT32 partition */
            uint8_t t = fsec[446 + i * 16 + 4];
            if (t == 0x0B || t == 0x0C) { fat_part = rd32(fsec + 446 + i * 16 + 8); break; }
        }
        if (!fat_part || !fat_rd(fat_part, fsec)) return 0;
    }
    if (le16(fsec + 11) != 512 || !(fsec[82] == 'F' && fsec[83] == 'A' && fsec[84] == 'T' && fsec[85] == '3' && fsec[86] == '2')) return 0;
    fat_spc = fsec[13]; fat_res = le16(fsec + 14); fat_nfats = fsec[16]; fat_fatsz = rd32(fsec + 36); fat_root = rd32(fsec + 44);
    if (!fat_spc || !fat_fatsz) return 0;
    fat_data = fat_part + fat_res + fat_nfats * fat_fatsz;
    for (int i = 0; i < 11; i++) fat_label[i] = (char)fsec[71 + i];
    fat_label[11] = 0; for (int i = 10; i >= 0 && fat_label[i] == ' '; i--) fat_label[i] = 0;
    fat_ok = 1; return 1;
}
static uint32_t fat_next(uint32_t c) {                  /* next cluster in the chain (>= 0x0FFFFFF8 = end) */
    static uint32_t cached = 0xFFFFFFFF; static uint8_t fs[512];
    uint32_t off = c * 4, lba = fat_part + fat_res + off / 512;
    if (lba != cached) { if (!fat_rd(lba, fs)) return 0x0FFFFFFF; cached = lba; }
    return rd32(fs + off % 512) & 0x0FFFFFFF;
}
static uint32_t fat_lba(uint32_t c) { return fat_data + (c - 2) * fat_spc; }
/* walk a folder: calls fn(name, first cluster, size, is_dir, ctx) for each entry; stops if fn returns 1 */
typedef int (*FatFn)(const char *name, uint32_t clus, uint32_t size, int dir, void *ctx);
static void fat_walk(uint32_t clus, FatFn fn, void *ctx) {
    char lfn[256]; int has_lfn = 0; lfn[0] = 0;
    for (int guard = 0; clus >= 2 && clus < 0x0FFFFFF8 && guard < 4096; guard++, clus = fat_next(clus)) {
        for (uint32_t s = 0; s < fat_spc; s++) {
            if (!fat_rd(fat_lba(clus) + s, fsec)) return;
            for (int e = 0; e < 16; e++) {
                uint8_t *de = fsec + e * 32;
                if (de[0] == 0) return;                          /* end of folder */
                if (de[0] == 0xE5) { has_lfn = 0; continue; }    /* deleted */
                if (de[11] == 0x0F) {                            /* long-name piece (stored backwards) */
                    int seq = (de[0] & 0x1F) - 1; if (seq < 0 || seq > 19) continue;
                    if (de[0] & 0x40) { for (int i = 0; i < 256; i++) lfn[i] = 0; has_lfn = 1; }
                    static const int pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
                    for (int k = 0; k < 13; k++) { uint16_t ch = le16(de + pos[k]); if (ch == 0 || ch == 0xFFFF) continue; lfn[seq * 13 + k] = ch < 128 ? (char)ch : '?'; }
                    continue;
                }
                if (de[11] & 0x08) { has_lfn = 0; continue; }    /* volume label */
                char name[256];
                if (has_lfn) { scpy(name, lfn, 256); }
                else {                                           /* 8.3 short name */
                    int k = 0; for (int i = 0; i < 8 && de[i] != ' '; i++) name[k++] = (char)((de[12] & 8) && de[i] >= 'A' && de[i] <= 'Z' ? de[i] + 32 : de[i]);
                    if (de[8] != ' ') { name[k++] = '.'; for (int i = 8; i < 11 && de[i] != ' '; i++) name[k++] = (char)((de[12] & 16) && de[i] >= 'A' && de[i] <= 'Z' ? de[i] + 32 : de[i]); }
                    name[k] = 0;
                }
                has_lfn = 0;
                if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) continue;
                uint32_t c = ((uint32_t)le16(de + 20) << 16) | le16(de + 26);
                if (fn(name, c, rd32(de + 28), (de[11] & 0x10) != 0, ctx)) return;
            }
        }
    }
}
typedef struct { const char *want; uint32_t clus, size; int dir, found; } FatFind;
static int fat_ieq(const char *a, const char *b) { while (*a && *b) { char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b; if (x != y) return 0; a++; b++; } return !*a && !*b; }
static int fat_find_cb(const char *name, uint32_t clus, uint32_t size, int dir, void *ctx) {
    FatFind *f = ctx; if (!fat_ieq(name, f->want)) return 0;
    f->clus = clus; f->size = size; f->dir = dir; f->found = 1; return 1;
}
/* "/usb/a/b" -> cluster, size, is_dir */
static int fat_lookup(const char *path, uint32_t *clus, uint32_t *size, int *dir) {
    if (!fat_ok && !fat_mount()) return 0;
    const char *p = path + 4; uint32_t c = fat_root; int isdir = 1; uint32_t sz = 0;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char part[256]; int k = 0; while (*p && *p != '/' && k < 255) part[k++] = *p++;
        part[k] = 0;
        if (!isdir) return 0;
        FatFind f = { part, 0, 0, 0, 0 }; fat_walk(c, fat_find_cb, &f);
        if (!f.found) return 0;
        c = f.clus; sz = f.size; isdir = f.dir;
    }
    *clus = c; *size = sz; *dir = isdir; return 1;
}
static int fat_read(uint32_t clus, uint32_t size, uint32_t off, uint8_t *out, uint32_t n) {
    if (off >= size) return 0;
    if (off + n > size) n = size - off;
    uint32_t csz = fat_spc * 512, skip = off / csz, done = 0;
    for (uint32_t i = 0; i < skip && clus >= 2 && clus < 0x0FFFFFF8; i++) clus = fat_next(clus);
    uint32_t inoff = off % csz;
    while (done < n && clus >= 2 && clus < 0x0FFFFFF8) {
        for (uint32_t s = inoff / 512; s < fat_spc && done < n; s++) {
            if (!fat_rd(fat_lba(clus) + s, fsec)) return (int)done;
            uint32_t b = (s == inoff / 512) ? inoff % 512 : 0, k = 512 - b; if (k > n - done) k = n - done;
            kmemcpy(out + done, fsec + b, k); done += k;
        }
        inoff = 0; clus = fat_next(clus);
    }
    return (int)done;
}
static int fat_ls_cb(const char *name, uint32_t clus, uint32_t size, int dir, void *ctx) {
    (void)clus; int *n = ctx; (*n)++;
    puts("  "); puts(name); if (dir) puts("/"); else { puts("   "); put_size(size); }
    putc(10); return 0;
}
/* terminal: anything under /usb */
static int fat_cmd(char *line) {
    const char *path = 0; int op = 0;
    if (kstarts(line, "ls /usb")) { path = line + 3; op = 1; }
    else if (kstarts(line, "cat /usb/")) { path = line + 4; op = 2; }
    else if (kstarts(line, "cp /usb/")) { path = line + 3; op = 3; }
    else if (kstreq(line, "usb")) op = 4;
    else return 0;
    if (!fat_ok && !fat_mount()) { puts("  no FAT32 disk or USB stick found"); putc(10); return 1; }
    if (op == 4) {
        puts("  FAT32 volume \""); puts(fat_label); puts("\": "); putu(fat_sectors / 2048); puts(" MB");
        puts(", "); putu(fat_spc * 512); puts("-byte clusters, read-only. Try: ls /usb"); putc(10); return 1;
    }
    char src[256]; int k = 0; while (path[k] && k < 255 && !(op == 3 && path[k] == ' ')) { src[k] = path[k]; k++; }
    src[k] = 0;
    uint32_t c, sz; int dir;
    if (!fat_lookup(src, &c, &sz, &dir)) { puts("  not found on the USB disk"); putc(10); return 1; }
    if (op == 1) { if (!dir) { puts("  "); puts(src); puts("   "); put_size(sz); putc(10); return 1; } int n = 0; fat_walk(c, fat_ls_cb, &n); if (!n) { puts("  (empty)"); putc(10); } return 1; }
    if (dir) { puts("  that is a folder"); putc(10); return 1; }
    static uint8_t buf[4096];
    if (op == 2) {
        for (uint32_t off = 0; off < sz && off < 64 * 1024;) { int n = fat_read(c, sz, off, buf, 4095); if (n <= 0) break; buf[n] = 0; puts((char *)buf); off += (uint32_t)n; }
        putc(10); return 1;
    }
    const char *dst = path + k; while (*dst == ' ') dst++;
    if (!*dst) dst = ".";
    char nm[256]; int s = (int)kstrlen(src); while (s > 0 && src[s - 1] != '/') s--;
    scpy(nm, src + s, 256);
    char tgt[300]; uint32_t di = vfs_lookup(dst);
    if (di && vfs_isdir(di)) { scpy(tgt, dst, 300); scat(tgt, "/"); scat(tgt, nm); } else scpy(tgt, dst, 300);
    stor_save();
    uint32_t ino = vfs_create(tgt, IT_FILE); if (!ino) { puts("  could not create the copy"); putc(10); return 1; }
    vfs_truncate(ino);
    uint32_t off = 0; while (off < sz) { int n = fat_read(c, sz, off, buf, 4096); if (n <= 0) break; vfs_write(ino, off, buf, (uint32_t)n); off += (uint32_t)n; }
    ata_flush(); vfs_sync_to_table();
    puts("  copied "); put_size(off); puts(" from the USB disk to "); puts(tgt); putc(10);
    dbgn("fat: copied bytes ", off);
    return 1;
}
