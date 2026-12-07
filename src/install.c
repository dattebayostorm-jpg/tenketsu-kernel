/*
 * Install Tenketsu onto a disk. Two ways, both deliberate:
 *   install-tenketsu blank
 *     The disk must be empty (disk_blank: no partition table and no data). We write a GPT with one
 *     EFI System partition (FAT32, holding BOOTX64.EFI and the kernel) and one TKFS2 data partition.
 *   install-tenketsu efi NAME SIZE
 *     Copy the boot files into an EFI partition the user names. SIZE is that disk's size in MB, typed
 *     back as confirmation. A disk that has Windows on it needs a second word: WINDOWS.
 * The boot files are read from the FAT volume at /usb (a USB stick, or the second IDE disk).
 * Nothing is written until the checks above have passed.
 */
static char inst_msg[160] = "Choose an empty disk, or name an EFI partition.";
static int inst_field, inst_nn, inst_sn, inst_wn;
static char inst_name[40], inst_size[12], inst_win[12];

static void irefuse(const char *s) {
    dbg("install: refused - "); dbg(s); dbg("\n");
    puts("  refused - "); puts(s); putc(10);
    scpy(inst_msg, s, 160);
}
static void ifail(const char *s) {
    dbg("install: failed - "); dbg(s); dbg("\n");
    puts("  failed - "); puts(s); putc(10);
    scpy(inst_msg, s, 160);
}
static void ilog(const char *s) { dbg("install: "); dbg(s); dbg("\n"); puts("  "); puts(s); putc(10); }
static void ilogn(const char *s, uint32_t n) {
    char b[16]; num_str(n, b);
    dbg("install: "); dbg(s); dbg(b); dbg("\n");
    puts("  "); puts(s); puts(b); putc(10);
}
static int name_eq(const char *a, const char *b) {
    while (*a && *b) {
        char x = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char y = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (x != y) return 0;
        a++; b++;
    }
    return !*a && !*b;
}
static int starts_eq(const char *s, const char *w) {
    while (*w) {
        char x = (*s >= 'A' && *s <= 'Z') ? (char)(*s + 32) : *s;
        char y = (*w >= 'A' && *w <= 'Z') ? (char)(*w + 32) : *w;
        if (!*s || x != y) return 0;
        s++; w++;
    }
    return 1;
}
static int has_word(const char *s, const char *w) {
    for (int i = 0; s[i]; i++) if (starts_eq(s + i, w)) return 1;
    return 0;
}

static uint32_t icrc(const void *data, uint32_t n) {          /* CRC-32 used by GPT */
    uint32_t c = 0xFFFFFFFFu; const uint8_t *p = data;
    for (uint32_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int b = 0; b < 8; b++) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : (c >> 1);
    }
    return ~c;
}
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }
static int guid_eq(const uint8_t *a, const uint8_t *b) { for (int i = 0; i < 16; i++) if (a[i] != b[i]) return 0; return 1; }
static void put_guid_tag(uint8_t *p, uint8_t tag) {
    static const uint8_t g[16] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0x54, 0x45, 0x4E, 0x4B, 0x00, 0x01 };
    for (int i = 0; i < 16; i++) p[i] = g[i];
    p[15] = tag;
}
/* EFI System, Microsoft reserved, Windows basic data, Windows recovery */
static const uint8_t GUID_EFI[16] = { 0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11, 0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B };
static const uint8_t GUID_MSR[16] = { 0x16, 0xE3, 0xC9, 0xE3, 0x5C, 0x0B, 0xB8, 0x4D, 0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE };
static const uint8_t GUID_WIN[16] = { 0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44, 0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7 };
static const uint8_t GUID_REC[16] = { 0xA4, 0xBB, 0x94, 0xDE, 0xD1, 0x06, 0x4D, 0x4D, 0xA1, 0x6A, 0xBF, 0xD5, 0x01, 0x79, 0xD6, 0xAC };

typedef struct { uint16_t io, ctl; int drv; uint32_t sectors; } AtaSave;
static void ata_save(AtaSave *s) { s->io = ata_io; s->ctl = ata_ctl; s->drv = ata_drv; s->sectors = stor_sectors; }
static void ata_restore(AtaSave *s) { ata_io = s->io; ata_ctl = s->ctl; ata_drv = s->drv; stor_sectors = s->sectors; }
static void ata_select(int chan, int drv) { ata_io = chan ? 0x170 : 0x1F0; ata_ctl = chan ? 0x376 : 0x3F6; ata_drv = drv; }
static int id_rw(uint32_t lba, uint8_t *buf, int n, int wr) {
    if (n <= 0) return 0;
    while (n > 0) {
        int c = n > 32 ? 32 : n;
        if (!ata_rw_n(lba, buf, c, wr)) return 0;
        lba += (uint32_t)c; buf += c * 512; n -= c;
    }
    return 1;
}

/* ---------------------------------------------------------------- what is plugged in */
#define INST_ND 4
#define INST_NP 6
typedef struct {
    int chan, drv, present, blank, windows, live;
    uint32_t sectors;
    int npart;
    char pname[INST_NP][40];
    int pefi[INST_NP];
    uint32_t pstart[INST_NP], pcount[INST_NP];
} IDisk;
static IDisk ID[INST_ND];
static int boot_on_ata_slave;                       /* boot files come from primary slave, not a USB stick */

static void part_name_utf(const uint8_t *e, char *out) {
    int k = 0;
    for (int j = 0; j < 36 && k < 39; j++) {
        uint16_t ch = (uint16_t)(e[56 + j * 2] | (e[57 + j * 2] << 8));
        if (!ch) break;
        out[k++] = ch < 128 ? (char)ch : '?';
    }
    out[k] = 0;
}
static void idisk_add(IDisk *d, const char *name, int efi, uint32_t start, uint32_t count, int win) {
    if (win) d->windows = 1;
    if (d->npart >= INST_NP) return;
    scpy(d->pname[d->npart], name, 40);
    d->pefi[d->npart] = efi; d->pstart[d->npart] = start; d->pcount[d->npart] = count; d->npart++;
}
static void idisk_parts(IDisk *d) {
    uint8_t s[512];
    if (!id_rw(0, s, 1, 0) || s[510] != 0x55 || s[511] != 0xAA) return;
    int gpt = 0;
    for (int i = 0; i < 4; i++) if (s[446 + i * 16 + 4] == 0xEE) gpt = 1;
    if (!gpt) {
        for (int i = 0; i < 4; i++) {
            uint8_t t = s[446 + i * 16 + 4]; if (!t) continue;
            uint32_t st = rd32(s + 446 + i * 16 + 8), ct = rd32(s + 446 + i * 16 + 12);
            int win = t == 0x07 || t == 0x17 || t == 0x27;
            if (t == 0xEF) idisk_add(d, "EFI system", 1, st, ct, 0);
            else idisk_add(d, win ? "Windows" : "partition", 0, st, ct, win);
        }
        return;
    }
    if (!id_rw(1, s, 1, 0)) return;
    if (!(s[0] == 'E' && s[1] == 'F' && s[2] == 'I' && s[4] == 'P')) return;
    uint32_t elba = rd32(s + 72), n = rd32(s + 80), esz = rd32(s + 84);
    if (!elba || esz < 128 || esz > 512 || !n || n > 128) return;
    uint32_t per = 512 / esz; uint8_t ent[512];
    for (uint32_t i = 0; i < n && d->npart < INST_NP; i++) {
        if (i % per == 0 && !id_rw(elba + i / per, ent, 1, 0)) return;
        const uint8_t *e = ent + (i % per) * esz;
        int any = 0; for (int k = 0; k < 16; k++) if (e[k]) any = 1;
        if (!any) continue;
        char nm[40]; part_name_utf(e, nm); if (!nm[0]) scpy(nm, "partition", 40);
        int efi = guid_eq(e, GUID_EFI);
        int win = guid_eq(e, GUID_MSR) || guid_eq(e, GUID_WIN) || guid_eq(e, GUID_REC) || has_word(nm, "windows") || has_word(nm, "microsoft");
        uint32_t st = rd32(e + 32), end = rd32(e + 40);
        idisk_add(d, nm, efi, st, end >= st ? end - st + 1 : 0, win && !efi);
    }
}
static int disk_look(int chan, int drv, uint32_t *secs, int *blank) {
    AtaSave s; ata_save(&s); ata_select(chan, drv);
    outb(ata_io + 6, (uint8_t)(0xA0 | (drv << 4))); for (int i = 0; i < 4; i++) (void)inb(ata_ctl);
    uint8_t st = inb(ata_io + 7);
    int present = 0; *secs = 0; *blank = 0;
    if (st != 0 && st != 0xFF && ata_identify()) { present = 1; *secs = stor_sectors; *blank = disk_blank(); }
    ata_restore(&s);
    return present;
}
static void inst_scan(void) {
    for (int i = 0; i < INST_ND; i++) { for (int k = 0; k < (int)sizeof(ID[i]); k++) ((uint8_t *)&ID[i])[k] = 0; }
    static const int ch[4] = { 0, 0, 1, 1 }, dv[4] = { 0, 1, 0, 1 };
    for (int i = 0; i < 4; i++) {
        IDisk *d = &ID[i]; d->chan = ch[i]; d->drv = dv[i];
        uint32_t secs = 0; int blank = 0;
        d->present = disk_look(ch[i], dv[i], &secs, &blank);
        d->sectors = secs; d->blank = blank;
        d->live = d->present && ch[i] == 0 && dv[i] == 0 && stor_ok;
        if (!d->present) continue;
        AtaSave s; ata_save(&s); ata_select(ch[i], dv[i]); idisk_parts(d); ata_restore(&s);
    }
}
static void inst_show(void) {
    inst_scan();
    ilog("disks:");
    for (int i = 0; i < 4; i++) {
        IDisk *d = &ID[i]; if (!d->present) continue;
        puts("  cable "); putu((uint32_t)d->chan); puts(" drive "); putu((uint32_t)d->drv); puts(": ");
        putu(d->sectors / 2048); puts(" MB");
        if (d->live) puts("  (Tenketsu is using this disk)");
        else if (d->blank) puts("  EMPTY - safe");
        else if (d->windows) puts("  has Windows");
        putc(10);
        for (int p = 0; p < d->npart; p++) {
            puts("      "); puts(d->pefi[p] ? "EFI  " : "     "); puts(d->pname[p]);
            puts("  "); putu(d->pcount[p] / 2048); puts(" MB"); putc(10);
        }
    }
    puts("  install-tenketsu blank\n");
    puts("      write GPT + EFI + Tenketsu onto an EMPTY disk\n");
    puts("  install-tenketsu efi NAME SIZE\n");
    puts("      copy the boot files into EFI partition NAME, after you type that disk's size in MB\n");
    puts("  install-tenketsu efi NAME SIZE windows\n");
    puts("      the extra word is required when that disk has Windows on it\n");
}

/* ---------------------------------------------------------------- boot files on /usb */
static uint32_t src_boot_c, src_boot_n, src_kern_c, src_kern_n;
static int boot_files(void) {
    AtaSave s; ata_save(&s); ata_select(0, 0);
    int ok = 0; boot_on_ata_slave = 0;
    if (fat_ok || fat_mount()) {
        int dir = 0;
        boot_on_ata_slave = !usb_msd;
        if (fat_lookup("/usb/EFI/BOOT/BOOTX64.EFI", &src_boot_c, &src_boot_n, &dir) && !dir && src_boot_n > 64 && src_boot_n < 96u * 1024 * 1024 &&
            fat_lookup("/usb/tenketsu/kernel.elf", &src_kern_c, &src_kern_n, &dir) && !dir && src_kern_n > 64 && src_kern_n < 96u * 1024 * 1024)
            ok = 1;
    }
    ata_restore(&s);
    return ok;
}
static int boot_read(uint32_t clus, uint32_t size, uint32_t off, uint8_t *buf, uint32_t n) {
    AtaSave s; ata_save(&s); ata_select(0, 0);
    int r = fat_read(clus, size, off, buf, n);
    ata_restore(&s);
    return r;
}

/* ---------------------------------------------------------------- format TKFS2 at a partition, without losing the live disk */
static int vfs_format_at(int chan, int drv, uint32_t lba, uint32_t sectors) {
    AtaSave s; ata_save(&s);
    Super saved = sb; int ok = vfs_ok; uint32_t l = vfs_lba, cwd = cwd_ino;
    char path[256]; scpy(path, cwd_path, 256);
    ata_select(chan, drv); vfs_lba = lba; vfs_cache_clear();
    int r = vfs_format(sectors);
    ata_flush();
    ata_restore(&s);
    sb = saved; vfs_ok = ok; vfs_lba = l; cwd_ino = cwd; scpy(cwd_path, path, 256);
    vfs_cache_clear();
    return r;
}

/* ---------------------------------------------------------------- a brand-new FAT32 EFI partition */
static void n83(char *d, const char *name, const char *ext) {
    for (int i = 0; i < 11; i++) d[i] = ' ';
    for (int i = 0; name[i] && i < 8; i++) d[i] = name[i];
    for (int i = 0; ext[i] && i < 3; i++) d[8 + i] = ext[i];
}
static uint8_t lfn_sum(const char *n11) {
    uint8_t s = 0;
    for (int i = 0; i < 11; i++) s = (uint8_t)(((s & 1) << 7) + (s >> 1) + (uint8_t)n11[i]);
    return s;
}
static void put_lfn(uint8_t *e, const char *name, const char *n11) {
    static const int pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    for (int i = 0; i < 32; i++) e[i] = 0;
    e[0] = 0x41; e[11] = 0x0F; e[13] = lfn_sum(n11);
    int n = 0; while (name[n]) n++;
    for (int k = 0; k < 13; k++) {
        uint16_t ch = 0xFFFF;
        if (k < n) ch = (uint8_t)name[k];
        else if (k == n) ch = 0;
        e[pos[k]] = (uint8_t)ch; e[pos[k] + 1] = (uint8_t)(ch >> 8);
    }
}
static void put_ent(uint8_t *e, const char *n11, int attr, uint32_t clus, uint32_t size) {
    for (int i = 0; i < 32; i++) e[i] = 0;
    for (int i = 0; i < 11; i++) e[i] = (uint8_t)n11[i];
    e[11] = (uint8_t)attr;
    wr16(e + 20, (clus >> 16) & 0xFFFF); wr16(e + 26, clus & 0xFFFF); wr32(e + 28, size);
}
static int fat_geom(uint32_t sectors, uint32_t *spc, uint32_t *rsv, uint32_t *fatsz, uint32_t *nclus) {
    /* OVMF refuses a FAT32 volume with fewer than 65525 clusters (it calls the volume
       corrupt and then reports that BOOTX64.EFI was not found). A 36 MB partition with
       4 KB clusters only has about 9000, so the cluster size has to stay small enough. */
    *rsv = 32;
    static const uint32_t tryc[7] = { 64, 32, 16, 8, 4, 2, 1 };
    for (int s = 0; s < 7; s++) {
        uint32_t sp = tryc[s], fz = 1;
        for (int i = 0; i < 16; i++) {
            if (*rsv + 2 * fz >= sectors) break;
            uint32_t data = sectors - *rsv - 2 * fz;
            uint32_t nc = data / sp;
            uint32_t need = ((nc + 2) * 4 + 511) / 512; if (need < 1) need = 1;
            if (need <= fz) {
                if (nc >= 65525) { *spc = sp; *fatsz = fz; *nclus = nc; return 1; }
                break;
            }
            fz = need;
        }
    }
    return 0;
}
static void fat_chain(uint32_t *fat, uint32_t start, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) fat[start + i] = (i + 1 < n) ? start + i + 1 : 0x0FFFFFFFu;
}
static int stream_clusters(uint32_t lba0, uint32_t spc, uint32_t first, uint32_t src, uint32_t size) {
    /* The file's clusters sit one after another, so copy 32 sectors at a time.
       A legal small FAT32 volume uses 512-byte clusters; one trip per cluster would be very slow. */
    uint8_t *buf = kmalloc(32 * 512); if (!buf) return 0;
    uint32_t off = 0, sec = 0, mark = 0, base = lba0 + (first - 2) * spc;
    while (off < size) {
        uint32_t n = size - off; if (n > 32u * 512) n = 32u * 512;
        uint32_t ns = (n + 511) / 512;
        for (uint32_t i = 0; i < ns * 512; i++) buf[i] = 0;
        if (boot_read(src, size, off, buf, n) != (int)n) { kfree(buf); return 0; }
        if (!id_rw(base + sec, buf, (int)ns, 1)) { kfree(buf); return 0; }
        off += n; sec += ns;
        if ((off >> 23) != mark) { mark = off >> 23; ilogn("copied MB ", off / 1048576); }
    }
    kfree(buf); return 1;
}
static int write_fresh_fat(uint32_t esp, uint32_t sectors) {
    uint32_t spc, rsv, fatsz, nclus;
    if (!fat_geom(sectors, &spc, &rsv, &fatsz, &nclus)) { ifail("could not lay out FAT32"); return 0; }
    uint32_t csz = spc * 512;
    uint32_t boot_c = (src_boot_n + csz - 1) / csz, kern_c = (src_kern_n + csz - 1) / csz;
    uint32_t used = 4 + boot_c + kern_c;
    if (used > nclus) { ifail("the EFI partition is too small for the boot files"); return 0; }
    uint32_t *fat = kmalloc(fatsz * 512); if (!fat) { ifail("out of memory"); return 0; }
    fat[0] = 0x0FFFFFF8u; fat[1] = 0x0FFFFFFFu;
    fat_chain(fat, 2, 1); fat_chain(fat, 3, 1); fat_chain(fat, 4, 1); fat_chain(fat, 5, 1);
    uint32_t boot_cl = 6, kern_cl = 6 + boot_c;
    fat_chain(fat, boot_cl, boot_c); fat_chain(fat, kern_cl, kern_c);
    uint8_t sec[512];
    for (int i = 0; i < 512; i++) sec[i] = 0;
    sec[0] = 0xEB; sec[1] = 0x58; sec[2] = 0x90;
    for (int i = 0; i < 8; i++) sec[3 + i] = (uint8_t)"MSDOS5.0"[i];
    wr16(sec + 11, 512); sec[13] = (uint8_t)spc; wr16(sec + 14, rsv); sec[16] = 2; sec[21] = 0xF8;
    wr16(sec + 24, 63); wr16(sec + 26, 255); wr32(sec + 28, esp); wr32(sec + 32, sectors);
    wr32(sec + 36, fatsz); wr32(sec + 44, 2); wr16(sec + 48, 1); wr16(sec + 50, 6);
    sec[64] = 0x80; sec[66] = 0x29; wr32(sec + 67, 0x544B4653u);
    for (int i = 0; i < 11; i++) sec[71 + i] = (uint8_t)"TKBOOT     "[i];
    for (int i = 0; i < 8; i++) sec[82 + i] = (uint8_t)"FAT32   "[i];
    sec[510] = 0x55; sec[511] = 0xAA;
    if (!id_rw(esp, sec, 1, 1) || !id_rw(esp + 6, sec, 1, 1)) { kfree(fat); ifail("could not write the FAT boot sector"); return 0; }
    for (int i = 0; i < 512; i++) sec[i] = 0;
    wr32(sec + 0, 0x41615252u); wr32(sec + 484, 0x61417272u);
    wr32(sec + 488, nclus - used); wr32(sec + 492, 2 + used); sec[510] = 0x55; sec[511] = 0xAA;
    if (!id_rw(esp + 1, sec, 1, 1)) { kfree(fat); ifail("could not write FAT info"); return 0; }
    if (!id_rw(esp + rsv, (uint8_t *)fat, (int)fatsz, 1) || !id_rw(esp + rsv + fatsz, (uint8_t *)fat, (int)fatsz, 1)) {
        kfree(fat); ifail("could not write the FAT"); return 0;
    }
    kfree(fat);
    uint32_t data = rsv + 2 * fatsz;
    uint8_t *dir = kmalloc(csz); if (!dir) { ifail("out of memory"); return 0; }
    char a[11], b[11], c[11];
    n83(a, ".", ""); n83(b, "..", "");
    /* long names, then the 8.3 names the firmware looks up: EFI\BOOT\BOOTX64.EFI and \tenketsu\kernel.elf */
    n83(c, "EFI", ""); put_lfn(dir, "EFI", c); put_ent(dir + 32, c, 0x10, 3, 0);
    n83(c, "TENKETSU", ""); put_lfn(dir + 64, "tenketsu", c); put_ent(dir + 96, c, 0x10, 5, 0);
    if (!id_rw(esp + data + 0 * spc, dir, (int)spc, 1)) { kfree(dir); ifail("could not write the root folder"); return 0; }
    for (uint32_t i = 0; i < csz; i++) dir[i] = 0;
    n83(a, ".", ""); n83(b, "..", ""); n83(c, "BOOT", "");
    put_ent(dir, a, 0x10, 3, 0); put_ent(dir + 32, b, 0x10, 2, 0);
    put_lfn(dir + 64, "BOOT", c); put_ent(dir + 96, c, 0x10, 4, 0);
    if (!id_rw(esp + data + 1 * spc, dir, (int)spc, 1)) { kfree(dir); ifail("could not write the EFI folder"); return 0; }
    for (uint32_t i = 0; i < csz; i++) dir[i] = 0;
    n83(a, ".", ""); n83(b, "..", ""); n83(c, "BOOTX64", "EFI");
    put_ent(dir, a, 0x10, 4, 0); put_ent(dir + 32, b, 0x10, 3, 0);
    put_lfn(dir + 64, "BOOTX64.EFI", c); put_ent(dir + 96, c, 0x20, boot_cl, src_boot_n);
    if (!id_rw(esp + data + 2 * spc, dir, (int)spc, 1)) { kfree(dir); ifail("could not write the BOOT folder"); return 0; }
    for (uint32_t i = 0; i < csz; i++) dir[i] = 0;
    n83(a, ".", ""); n83(b, "..", ""); n83(c, "KERNEL", "ELF");
    put_ent(dir, a, 0x10, 5, 0); put_ent(dir + 32, b, 0x10, 2, 0);
    put_lfn(dir + 64, "kernel.elf", c); put_ent(dir + 96, c, 0x20, kern_cl, src_kern_n);
    if (!id_rw(esp + data + 3 * spc, dir, (int)spc, 1)) { kfree(dir); ifail("could not write the tenketsu folder"); return 0; }
    kfree(dir);
    ilog("copying Tenketsu Boot");
    if (!stream_clusters(esp + data, spc, boot_cl, src_boot_c, src_boot_n)) { ifail("could not copy BOOTX64.EFI"); return 0; }
    ilog("copying the kernel");
    if (!stream_clusters(esp + data, spc, kern_cl, src_kern_c, src_kern_n)) { ifail("could not copy the kernel"); return 0; }
    uint8_t mag[512];
    if (!id_rw(esp + data + (boot_cl - 2) * spc, mag, 1, 0) || mag[0] != 'M' || mag[1] != 'Z') { ifail("BOOTX64.EFI did not read back"); return 0; }
    if (!id_rw(esp + data + (kern_cl - 2) * spc, mag, 1, 0) || mag[0] != 0x7F || mag[1] != 'E' || mag[2] != 'L' || mag[3] != 'F') { ifail("the kernel did not read back"); return 0; }
    return 1;
}

/* ---------------------------------------------------------------- GPT for an empty disk */
static void gpt_header(uint8_t *h, uint32_t my, uint32_t alt, uint32_t ent_lba, uint32_t disksz, uint32_t entcrc) {
    for (int i = 0; i < 512; i++) h[i] = 0;
    h[0] = 'E'; h[1] = 'F'; h[2] = 'I'; h[3] = ' '; h[4] = 'P'; h[5] = 'A'; h[6] = 'R'; h[7] = 'T';
    wr32(h + 8, 0x00010000); wr32(h + 12, 92);
    wr64(h + 24, my); wr64(h + 32, alt); wr64(h + 40, 34); wr64(h + 48, (uint64_t)disksz - 34);
    put_guid_tag(h + 56, 0x10);
    wr64(h + 72, ent_lba); wr32(h + 80, 128); wr32(h + 84, 128); wr32(h + 88, entcrc);
    wr32(h + 16, icrc(h, 92));
}
static int write_gpt(uint32_t disksz, uint32_t esp, uint32_t esp_n, uint32_t data, uint32_t data_n) {
    uint8_t *ents = kmalloc(16384); if (!ents) return 0;
    for (int i = 0; i < 128; i++) ents[i] = 0;
    for (int i = 0; i < 16; i++) ents[i] = GUID_EFI[i];
    put_guid_tag(ents + 16, 1);
    wr64(ents + 32, esp); wr64(ents + 40, esp + esp_n - 1);
    for (int i = 0; i < 11; i++) { ents[56 + i * 2] = (uint8_t)"EFI System"[i]; }
    for (int i = 0; i < 128; i++) ents[128 + i] = 0;
    for (int i = 0; i < 16; i++) ents[128 + i] = TKFS_GUID[i];
    put_guid_tag(ents + 128 + 16, 2);
    wr64(ents + 128 + 32, data); wr64(ents + 128 + 40, data + data_n - 1);
    for (int i = 0; i < 8; i++) ents[128 + 56 + i * 2] = (uint8_t)"Tenketsu"[i];
    uint32_t crc = icrc(ents, 16384);
    uint8_t hdr[512];
    gpt_header(hdr, 1, disksz - 1, 2, disksz, crc);
    uint8_t mbr[512]; for (int i = 0; i < 512; i++) mbr[i] = 0;
    mbr[446 + 2] = 2; mbr[446 + 4] = 0xEE; mbr[446 + 5] = 0xFF; mbr[446 + 6] = 0xFF; mbr[446 + 7] = 0xFF;
    wr32(mbr + 446 + 8, 1); wr32(mbr + 446 + 12, disksz > 1 ? disksz - 1 : 1);
    mbr[510] = 0x55; mbr[511] = 0xAA;
    int ok = id_rw(1, hdr, 1, 1) && id_rw(2, ents, 32, 1);
    gpt_header(hdr, disksz - 1, 1, disksz - 33, disksz, crc);
    ok = ok && id_rw(disksz - 33, ents, 32, 1) && id_rw(disksz - 1, hdr, 1, 1) && id_rw(0, mbr, 1, 1);
    kfree(ents);
    return ok;
}

static int target_ok(IDisk *d) {
    if (!d || !d->present) { irefuse("that disk is not there"); return 0; }
    if (d->live) { irefuse("that is the disk Tenketsu is running from"); return 0; }
    if (boot_on_ata_slave && d->chan == 0 && d->drv == 1) { irefuse("that disk holds the boot files being copied"); return 0; }
    return 1;
}
static IDisk *pick_blank(void) {
    static const int order[4] = { 2, 3, 1, 0 };         /* extra disks before the one we booted beside */
    for (int i = 0; i < 4; i++) if (ID[order[i]].present && ID[order[i]].blank && !ID[order[i]].live) return &ID[order[i]];
    return 0;
}
static int install_blank2(void) {
    inst_scan();
    if (!boot_files()) { irefuse("boot files not found. They live on the USB stick as EFI/BOOT/BOOTX64.EFI and tenketsu/kernel.elf"); return 0; }
    IDisk *d = pick_blank();
    if (!d) { irefuse("no empty disk. An empty disk has no partition table and no data"); return 0; }
    if (!target_ok(d)) return 0;
    if (d->windows) { irefuse("this disk has Windows on it"); return 0; }
    uint32_t sectors = 0; int blank = 0;
    if (!disk_look(d->chan, d->drv, &sectors, &blank) || !blank) { irefuse("disk is not empty"); return 0; }
    d->sectors = sectors;
    uint64_t need = (uint64_t)src_boot_n + src_kern_n + 8u * 1024 * 1024;
    uint32_t esp_n = (uint32_t)((need + 511) / 512);
    if (esp_n < 33u * 2048) esp_n = 33u * 2048;   /* 33 MB is the smallest FAT32 OVMF will mount */
    esp_n = (esp_n + 2047u) & ~2047u;
    uint32_t esp = 2048;
    uint32_t data = (esp + esp_n + 2047u) & ~2047u;
    if (sectors < 34 || data >= sectors - 34 || (sectors - 34) - data + 1 < 16u * 2048) { irefuse("that disk is too small"); return 0; }
    uint32_t data_n = (sectors - 34) - data + 1;          /* inclusive, and it stops before the backup GPT */
    /* SAFETY: one more empty check, then the first byte we write is the new partition table */
    if (!disk_look(d->chan, d->drv, &sectors, &blank) || !blank || sectors != d->sectors) { irefuse("disk is not empty"); return 0; }
    ata_select(d->chan, d->drv);
    ilogn("empty disk, MB ", sectors / 2048);
    ilog("writing the partition table");
    if (!write_gpt(sectors, esp, esp_n, data, data_n)) { ifail("could not write the partition table"); return 0; }
    ilogn("EFI partition MB ", esp_n / 2048);
    if (!write_fresh_fat(esp, esp_n)) return 0;
    ilog("formatting the Tenketsu partition");
    if (!vfs_format_at(d->chan, d->drv, data, data_n)) { ifail("could not format the Tenketsu partition"); return 0; }
    ata_select(d->chan, d->drv);
    uint8_t mag[512];
    if (!id_rw(1, mag, 1, 0) || mag[0] != 'E' || mag[1] != 'F') { ifail("partition table did not read back"); return 0; }
    if (!id_rw(data, mag, 1, 0) || mag[0] != 'T' || mag[1] != 'K' || mag[2] != 'S' || mag[3] != '2') { ifail("Tenketsu partition did not read back"); return 0; }
    ata_flush();
    ilogn("BOOTX64.EFI bytes ", src_boot_n);
    ilogn("kernel.elf bytes ", src_kern_n);
    dbg("install: done\n");
    puts("  done\n");
    scpy(inst_msg, "Installed. The disk has an EFI partition and a Tenketsu partition.", 160);
    notify("Installer", "Tenketsu was written to the empty disk.");
    return 1;
}
static int install_blank(void) {
    AtaSave s; ata_save(&s);
    int r = install_blank2();
    ata_restore(&s);
    return r;
}

/* ---------------------------------------------------------------- copy boot files into an EFI partition that is already there */
typedef struct { uint32_t part, spc, rsv, fatsz, nfats, root, data, nclus; uint32_t *fat; } FatV;
static void fv_close(FatV *v) { kfree(v->fat); v->fat = 0; }
static int fv_open(FatV *v, uint32_t part) {
    for (int i = 0; i < (int)sizeof(*v); i++) ((uint8_t *)v)[i] = 0;
    uint8_t s[512];
    if (!id_rw(part, s, 1, 0) || s[510] != 0x55 || s[511] != 0xAA) return 0;
    if (!(s[82] == 'F' && s[83] == 'A' && s[84] == 'T' && s[85] == '3' && s[86] == '2')) return 0;
    if ((s[11] | (s[12] << 8)) != 512) return 0;
    v->spc = s[13]; if (!v->spc || (v->spc & (v->spc - 1)) || v->spc > 64) return 0;
    v->rsv = (uint32_t)s[14] | ((uint32_t)s[15] << 8);
    v->nfats = s[16]; if (v->nfats < 1 || v->nfats > 2) return 0;
    v->fatsz = rd32(s + 36); v->root = rd32(s + 44);
    if (!v->fatsz || !v->root || v->fatsz > 4096) return 0;
    uint32_t tot = rd32(s + 32); if (!tot) tot = (uint32_t)s[19] | ((uint32_t)s[20] << 8);
    if (v->rsv + v->nfats * v->fatsz >= tot) return 0;
    v->part = part; v->data = part + v->rsv + v->nfats * v->fatsz;
    v->nclus = (tot - v->rsv - v->nfats * v->fatsz) / v->spc;
    v->fat = kmalloc(v->fatsz * 512); if (!v->fat) return 0;
    if (!id_rw(part + v->rsv, (uint8_t *)v->fat, (int)v->fatsz, 0)) { fv_close(v); return 0; }
    return 1;
}
static int fv_flush(FatV *v) {
    for (uint32_t i = 0; i < v->nfats; i++) if (!id_rw(v->part + v->rsv + i * v->fatsz, (uint8_t *)v->fat, (int)v->fatsz, 1)) return 0;
    return 1;
}
static uint32_t fv_alloc(FatV *v) {
    uint32_t lim = v->fatsz * 128; if (lim > v->nclus + 2) lim = v->nclus + 2;
    for (uint32_t c = 2; c < lim; c++) if ((v->fat[c] & 0x0FFFFFFFu) == 0) { v->fat[c] = 0x0FFFFFFFu; return c; }
    return 0;
}
static void fv_free_chain(FatV *v, uint32_t c) {
    for (int g = 0; c >= 2 && c < 0x0FFFFFF8u && c < v->nclus + 2 && g < 200000; g++) {
        uint32_t n = v->fat[c] & 0x0FFFFFFFu; v->fat[c] = 0; c = n;
    }
}
static uint32_t fv_alloc_n(FatV *v, uint32_t count) {
    uint32_t first = 0, prev = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t c = fv_alloc(v); if (!c) return 0;
        if (!first) first = c;
        if (prev) v->fat[prev] = c;
        prev = c;
    }
    if (prev) v->fat[prev] = 0x0FFFFFFFu;
    return first;
}
static void short_to_name(const uint8_t *de, char *name) {
    int k = 0;
    for (int i = 0; i < 8 && de[i] != ' '; i++) name[k++] = (char)de[i];
    if (de[8] != ' ') { name[k++] = '.'; for (int i = 8; i < 11 && de[i] != ' '; i++) name[k++] = (char)de[i]; }
    name[k] = 0;
}
static void lfn_piece(const uint8_t *de, char *lfn) {
    static const int pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    int seq = (de[0] & 0x1F) - 1; if (seq < 0 || seq > 8) return;
    if (de[0] & 0x40) { for (int i = 0; i < 120; i++) lfn[i] = 0; }
    for (int k = 0; k < 13; k++) {
        uint16_t ch = (uint16_t)(de[pos[k]] | (de[pos[k] + 1] << 8));
        if (!ch || ch == 0xFFFF) continue;
        int i = seq * 13 + k; if (i < 119) lfn[i] = ch < 128 ? (char)ch : '?';
    }
}
static int fv_find(FatV *v, uint32_t dir, const char *want, uint32_t *outc, int *isdir, uint32_t *slotc, uint32_t *slotoff) {
    char lfn[120]; int has = 0; lfn[0] = 0;
    uint32_t c = dir;
    for (int guard = 0; c >= 2 && c < 0x0FFFFFF8u && guard < 64; guard++) {
        uint32_t bytes = v->spc * 512; uint8_t *buf = kmalloc(bytes); if (!buf) return 0;
        if (!id_rw(v->data + (c - 2) * v->spc, buf, (int)v->spc, 0)) { kfree(buf); return 0; }
        int ents = (int)(bytes / 32);
        for (int e = 0; e < ents; e++) {
            uint8_t *de = buf + e * 32;
            if (de[0] == 0) { kfree(buf); return 0; }
            if (de[0] == 0xE5) { has = 0; continue; }
            if (de[11] == 0x0F) { lfn_piece(de, lfn); has = 1; continue; }
            if (de[11] & 0x08) { has = 0; continue; }
            char name[120];
            if (has && lfn[0]) scpy(name, lfn, 120); else short_to_name(de, name);
            has = 0;
            if (!name_eq(name, want)) continue;
            if (outc) *outc = ((uint32_t)de[21] << 24) | ((uint32_t)de[20] << 16) | ((uint32_t)de[27] << 8) | de[26];
            if (isdir) *isdir = (de[11] & 0x10) != 0;
            if (slotc) *slotc = c;
            if (slotoff) *slotoff = (uint32_t)(e * 32);
            kfree(buf); return 1;
        }
        uint32_t n = v->fat[c] & 0x0FFFFFFFu; kfree(buf); c = n;
    }
    return 0;
}
static int fv_add_ent(FatV *v, uint32_t dir, const char *n11, int attr, uint32_t clus, uint32_t size) {
    uint32_t c = dir, prev = dir;
    for (int guard = 0; guard < 64 && c >= 2 && c < 0x0FFFFFF8u; guard++) {
        uint32_t bytes = v->spc * 512; uint8_t *buf = kmalloc(bytes); if (!buf) return 0;
        if (!id_rw(v->data + (c - 2) * v->spc, buf, (int)v->spc, 0)) { kfree(buf); return 0; }
        int ents = (int)(bytes / 32);
        for (int e = 0; e < ents; e++) {
            uint8_t *de = buf + e * 32;
            if (de[0] == 0 || de[0] == 0xE5) {
                put_ent(de, n11, attr, clus, size);
                int w = id_rw(v->data + (c - 2) * v->spc, buf, (int)v->spc, 1);
                kfree(buf); return w;
            }
        }
        prev = c; c = v->fat[c] & 0x0FFFFFFFu; kfree(buf);
        if (c < 2 || c >= 0x0FFFFFF8u) break;
    }
    uint32_t nc = fv_alloc(v); if (!nc) return 0;
    v->fat[prev] = nc;
    uint32_t bytes = v->spc * 512; uint8_t *buf = kmalloc(bytes); if (!buf) return 0;
    put_ent(buf, n11, attr, clus, size);
    int w = id_rw(v->data + (nc - 2) * v->spc, buf, (int)v->spc, 1);
    kfree(buf); return w;
}
static int fv_update_ent(FatV *v, uint32_t slotc, uint32_t off, uint32_t clus, uint32_t size) {
    uint32_t bytes = v->spc * 512; uint8_t *buf = kmalloc(bytes); if (!buf) return 0;
    if (!id_rw(v->data + (slotc - 2) * v->spc, buf, (int)v->spc, 0)) { kfree(buf); return 0; }
    uint8_t *de = buf + off;
    wr16(de + 20, (clus >> 16) & 0xFFFF); wr16(de + 26, clus & 0xFFFF); wr32(de + 28, size);
    int w = id_rw(v->data + (slotc - 2) * v->spc, buf, (int)v->spc, 1);
    kfree(buf); return w;
}
static int fv_mkdir(FatV *v, uint32_t parent, const char *pretty, const char *n11, uint32_t *out) {
    uint32_t c = 0; int isdir = 0;
    if (fv_find(v, parent, pretty, &c, &isdir, 0, 0)) { if (!isdir) return 0; *out = c; return 1; }
    uint32_t nc = fv_alloc(v); if (!nc) return 0;
    uint32_t bytes = v->spc * 512; uint8_t *buf = kmalloc(bytes); if (!buf) return 0;
    char dot[11], dots[11]; n83(dot, ".", ""); n83(dots, "..", "");
    put_ent(buf, dot, 0x10, nc, 0); put_ent(buf + 32, dots, 0x10, parent, 0);
    int w = id_rw(v->data + (nc - 2) * v->spc, buf, (int)v->spc, 1);
    kfree(buf); if (!w) return 0;
    if (!fv_add_ent(v, parent, n11, 0x10, nc, 0)) return 0;
    *out = nc; return 1;
}
static int fv_write_file(FatV *v, uint32_t dir, const char *pretty, const char *n11, uint32_t src, uint32_t size) {
    uint32_t oldc = 0, slotc = 0, slotoff = 0; int isdir = 0, exists = fv_find(v, dir, pretty, &oldc, &isdir, &slotc, &slotoff);
    if (exists && isdir) return 0;
    if (exists && oldc >= 2) fv_free_chain(v, oldc);
    uint32_t csz = v->spc * 512, ncl = size ? (size + csz - 1) / csz : 1;
    uint32_t first = fv_alloc_n(v, ncl); if (!first) return 0;
    if (exists) { if (!fv_update_ent(v, slotc, slotoff, first, size)) return 0; }
    else if (!fv_add_ent(v, dir, n11, 0x20, first, size)) return 0;
    if (!fv_flush(v)) return 0;
    uint8_t *buf = kmalloc(csz); if (!buf) return 0;
    uint32_t off = 0, cl = first, mark = 0;
    while (off < size && cl >= 2 && cl < 0x0FFFFFF8u) {
        uint32_t n = size - off; if (n > csz) n = csz;
        for (uint32_t i = 0; i < csz; i++) buf[i] = 0;
        if (boot_read(src, size, off, buf, n) != (int)n) { kfree(buf); return 0; }
        if (!id_rw(v->data + (cl - 2) * v->spc, buf, (int)v->spc, 1)) { kfree(buf); return 0; }
        off += n; cl = v->fat[cl] & 0x0FFFFFFFu;
        if ((off >> 23) != mark) { mark = off >> 23; ilogn("copied MB ", off / 1048576); }
    }
    kfree(buf);
    return off == size;
}
static int install_efi2(const char *name, uint32_t mb, int winok) {
    inst_scan();
    int found = 0, di = 0, pi = 0;
    for (int i = 0; i < 4; i++) if (ID[i].present) for (int p = 0; p < ID[i].npart; p++) if (ID[i].pefi[p] && name_eq(ID[i].pname[p], name)) { found++; di = i; pi = p; }
    if (found != 1) { irefuse(found ? "more than one EFI partition has that name" : "no EFI partition with that name"); return 0; }
    IDisk *d = &ID[di];
    if (!target_ok(d)) return 0;
    if (d->sectors / 2048 != mb) {
        irefuse("that is not this disk's size. Type the size shown next to the disk, in MB");
        ilogn("this disk is MB ", d->sectors / 2048);
        return 0;
    }
    if (d->windows && !winok) { irefuse("this disk has Windows on it. Type the size and then WINDOWS to confirm a second time"); return 0; }
    if (!boot_files()) { irefuse("boot files not found. They live on the USB stick as EFI/BOOT/BOOTX64.EFI and tenketsu/kernel.elf"); return 0; }
    /* size and the Windows word were checked before this write */
    ata_select(d->chan, d->drv);
    ilog(d->windows ? "Windows disk, second confirmation accepted" : "copying boot files into the named EFI partition");
    FatV v;
    if (!fv_open(&v, d->pstart[pi])) { ifail("that EFI partition is not FAT32"); return 0; }
    uint32_t efi = 0, boot = 0, ten = 0;
    char nEFI[11], nBOOT[11], nTEN[11], nB[11], nK[11];
    n83(nEFI, "EFI", ""); n83(nBOOT, "BOOT", ""); n83(nTEN, "TENKETSU", ""); n83(nB, "BOOTX64", "EFI"); n83(nK, "KERNEL", "ELF");
    int ok = fv_mkdir(&v, v.root, "efi", nEFI, &efi) && fv_mkdir(&v, efi, "boot", nBOOT, &boot) && fv_mkdir(&v, v.root, "tenketsu", nTEN, &ten);
    if (!ok) { fv_close(&v); ifail("could not create the boot folders"); return 0; }
    ilog("copying Tenketsu Boot");
    if (!fv_write_file(&v, boot, "bootx64.efi", nB, src_boot_c, src_boot_n)) { fv_close(&v); ifail("could not copy BOOTX64.EFI"); return 0; }
    ilog("copying the kernel");
    if (!fv_write_file(&v, ten, "kernel.elf", nK, src_kern_c, src_kern_n)) { fv_close(&v); ifail("could not copy the kernel"); return 0; }
    fv_close(&v);
    ata_flush();
    ilogn("BOOTX64.EFI bytes ", src_boot_n);
    ilogn("kernel.elf bytes ", src_kern_n);
    dbg("install: done\n");
    puts("  done\n");
    scpy(inst_msg, "Boot files copied into the EFI partition you named.", 160);
    notify("Installer", "Boot files copied.");
    return 1;
}
static int install_efi(const char *name, uint32_t mb, int winok) {
    AtaSave s; ata_save(&s);
    int r = install_efi2(name, mb, winok);
    ata_restore(&s);
    return r;
}

static int parse_efi(const char *in, char *name, int nmax, uint32_t *mb, int *win) {
    char buf[128]; scpy(buf, in, 128);
    int L = (int)kstrlen(buf);
    while (L && buf[L - 1] == ' ') buf[--L] = 0;
    *win = 0;
    if (L >= 7) {
        char *w = buf + L - 7;
        if ((w == buf || w[-1] == ' ') && name_eq(w, "windows")) {
            *win = 1; L -= 7; if (L && buf[L - 1] == ' ') L--; buf[L] = 0;
        }
    }
    int i = L;
    while (i > 0 && buf[i - 1] >= '0' && buf[i - 1] <= '9') i--;
    if (i == L || i == 0 || buf[i - 1] != ' ') return 0;
    uint32_t v = 0;
    for (int k = i; k < L; k++) v = v * 10u + (uint32_t)(buf[k] - '0');
    if (!v) return 0;
    int nlen = i - 1;
    while (nlen > 0 && buf[nlen - 1] == ' ') nlen--;
    if (nlen <= 0 || nlen >= nmax) return 0;
    for (int k = 0; k < nlen; k++) name[k] = buf[k];
    name[nlen] = 0; *mb = v; return 1;
}
static int install_cmd(char *line) {
    if (!kstreq(line, "install-tenketsu") && !kstarts(line, "install-tenketsu ")) return 0;
    if (kstreq(line, "install-tenketsu")) { inst_show(); return 1; }
    const char *a = line + 16; while (*a == ' ') a++;
    if (kstreq(a, "blank")) { install_blank(); return 1; }
    if (kstarts(a, "efi")) {
        const char *p = a[3] == ' ' ? a + 4 : a + 3;
        char name[48]; uint32_t mb = 0; int win = 0;
        if (!parse_efi(p, name, 48, &mb, &win)) { irefuse("say the partition name, the disk size in MB, and windows if the disk has Windows"); return 1; }
        install_efi(name, mb, win); return 1;
    }
    irefuse("try: install-tenketsu blank    or    install-tenketsu efi NAME SIZE");
    return 1;
}

/* ---------------------------------------------------------------- Installer app */
static void inst_type(char *b, int *n, int max, char c) {
    if (c == '\b') { if (*n) (*n)--; b[*n] = 0; return; }
    if (c >= ' ' && c < 127 && *n < max - 1) { b[(*n)++] = c; b[*n] = 0; }
}
static void inst_run_efi(void) {
    uint32_t mb = 0; const char *p = inst_size;
    while (*p >= '0' && *p <= '9') mb = mb * 10u + (uint32_t)(*p++ - '0');
    if (!inst_name[0] || !mb || *p) { irefuse("type the EFI partition's name and the disk size in MB"); return; }
    int win = name_eq(inst_win, "windows");
    install_efi(inst_name, mb, win);
}
static void inst_open(void) { inst_scan(); inst_field = 0; }
static void inst_field_box(int x, int y, int w, const char *label, const char *text, int on) {
    ftext(x, y, label, C_DIM, &F_SM);
    rrect(x, y + 16, w, 30, 8, on ? 0x0B1220 : 0x1E293B, 240);
    rstroke(x, y + 16, w, 30, 8, on ? ACC : 0xFFFFFF, on ? 255 : 40);
    ftext(x + 10, y + 22, text[0] ? text : " ", C_TXT, &F_UI);
    if (on && (ticks / 50) % 2 == 0) fill(x + 10 + ftw(text, &F_UI), y + 22, 2, F_UI.h - 2, ACC);
}
static void inst_draw(int x, int y, int w, int h) {
    (void)h;
    ftext(x + 16, y + 8, "Install Tenketsu", C_TXT, &F_TITLE);
    ftext(x + 16, y + 36, "Empty disks can take a full install. Any other disk needs its EFI name and its size.", C_DIM, &F_SM);
    int row = 0;
    for (int i = 0; i < 4 && row < 4; i++) if (ID[i].present) {
        char line[96], num[16];
        scpy(line, "Cable ", 96); num_str((uint32_t)ID[i].chan, num); scat(line, num);
        scat(line, " drive "); num_str((uint32_t)ID[i].drv, num); scat(line, num);
        scat(line, ": "); num_str(ID[i].sectors / 2048, num); scat(line, num); scat(line, " MB");
        if (ID[i].live) scat(line, "  in use");
        else if (ID[i].blank) scat(line, "  EMPTY");
        else if (ID[i].windows) scat(line, "  Windows");
        ftext(x + 16, y + 58 + row * 18, line, ID[i].blank ? 0x86EFAC : C_TXT, &F_SM);
        row++;
    }
    if (!row) ftext(x + 16, y + 58, "No disk found.", C_DIM, &F_UI);
    button(x + 16, y + 140, 250, 30, "Install onto the empty disk", 1);
    ftext(x + 16, y + 184, "Or copy the boot files into an EFI partition you name", C_TXT, &F_UI);
    inst_name[inst_nn] = 0; inst_size[inst_sn] = 0; inst_win[inst_wn] = 0;
    inst_field_box(x + 16, y + 210, w - 32, "EFI partition name", inst_name, inst_field == 1);
    inst_field_box(x + 16, y + 262, 160, "Type the disk size in MB", inst_size, inst_field == 2);
    inst_field_box(x + 200, y + 262, w - 216, "Type windows if that disk has Windows", inst_win, inst_field == 3);
    button(x + 16, y + 324, 250, 30, "Copy boot files there", 0);
    ftext(x + 16, y + 366, inst_msg, C_DIM, &F_SM);
}
static void inst_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    inst_field = 0;
    if (inr(lx, ly, 16, 226, 400, 30)) { inst_field = 1; return; }
    if (inr(lx, ly, 16, 278, 160, 30)) { inst_field = 2; return; }
    if (inr(lx, ly, 200, 278, 300, 30)) { inst_field = 3; return; }
    if (inr(lx, ly, 16, 140, 250, 30)) { install_blank(); return; }
    if (inr(lx, ly, 16, 324, 250, 30)) { inst_run_efi(); return; }
}
static void inst_key(char c) {
    if (c == '\n') { if (inst_field) inst_run_efi(); return; }
    if (c == 27) { inst_field = 0; return; }
    if (inst_field == 1) inst_type(inst_name, &inst_nn, 36, c);
    else if (inst_field == 2) { if ((c >= '0' && c <= '9') || c == '\b') inst_type(inst_size, &inst_sn, 10, c); }
    else if (inst_field == 3) inst_type(inst_win, &inst_wn, 10, c);
}
static void inst_tick(void) { }
static const ExtApp EXT_INSTALL[1] = {
    { "Installer", "installer", "Copy Tenketsu onto an empty disk or an EFI partition", 560, 460, 0, 0x38BDF8, 0x1E3A8A, "In",
      inst_open, inst_draw, inst_mouse, inst_key, inst_tick }
};
static void install_register(void) { ext_register(EXT_INSTALL, 1); }
