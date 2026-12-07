/*
 * FAT32 read/write driver - written from scratch. Reads and writes disks formatted by Windows, phones, cameras
 * and Linux (USB sticks, SD cards). Understands an MBR partition table or a whole-disk ("superfloppy") volume,
 * the FAT32 boot sector, cluster chains, folders and Windows long file names.
 * The volume appears at /usb in the terminal: ls /usb, cat /usb/file, cp /usb/file /home.
 * Linux programs can create, write, rename and delete files and folders under /usb.
 */
static int fat_ok; static uint32_t fat_part, fat_spc, fat_res, fat_nfats, fat_fatsz, fat_root, fat_data, fat_sectors;
static uint32_t fat_tot, fat_fsinfo, fat_hint = 2, fat_cached = 0xFFFFFFFF;
static int fat_info_done;
static char fat_label[12];
static uint8_t fsec[512], fat_cache[512];
static int fat_rd(uint32_t lba, uint8_t *buf) {        /* a USB pen drive if there is one, else the second disk */
    if (usb_msd) return usb_disk_read(lba, buf, 1);
    int d = ata_drv; ata_drv = 1; int r = ata_rw_n(lba, buf, 1, 0); ata_drv = d; return r;
}
static int fat_wr_raw(uint32_t lba, uint8_t *buf) {   /* never past the FAT volume */
    if (!fat_ok || !fat_tot || lba < fat_part || lba >= fat_part + fat_tot) return 0;
    if (usb_msd) return usb_disk_write(lba, buf, 1);
    int d = ata_drv; ata_drv = 1; int r = ata_rw_n(lba, buf, 1, 1); ata_drv = d; return r;
}
static void w16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
/* first write: free-count and next-free become "unknown" so Windows counts them again */
static void fat_fsinfo_unknown(void) {
    if (fat_info_done || !fat_ok) return;
    if (!fat_fsinfo || fat_fsinfo == 0xFFFF || fat_fsinfo >= fat_tot) { fat_info_done = 1; return; }
    uint8_t sec[512]; uint32_t lba = fat_part + fat_fsinfo;
    if (!fat_rd(lba, sec)) return;
    fat_info_done = 1;
    if (rd32(sec) != 0x41615252u || rd32(sec + 484) != 0x61417272u) return;
    w32(sec + 488, 0xFFFFFFFFu); w32(sec + 492, 0xFFFFFFFFu);
    fat_wr_raw(lba, sec);
}
static int fat_wr(uint32_t lba, uint8_t *buf) { fat_fsinfo_unknown(); return fat_wr_raw(lba, buf); }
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
    fat_tot = rd32(fsec + 32); if (!fat_tot) fat_tot = le16(fsec + 19);   /* BPB total sectors */
    fat_fsinfo = le16(fsec + 48);
    if (fat_part < fat_sectors) { uint32_t room = fat_sectors - fat_part; if (!fat_tot || fat_tot > room) fat_tot = room; }
    fat_cached = 0xFFFFFFFF; fat_hint = 2; fat_info_done = 0;
    for (int i = 0; i < 11; i++) fat_label[i] = (char)fsec[71 + i];
    fat_label[11] = 0; for (int i = 10; i >= 0 && fat_label[i] == ' '; i--) fat_label[i] = 0;
    fat_ok = 1; return 1;
}
static uint32_t fat_next(uint32_t c) {                  /* next cluster in the chain (>= 0x0FFFFFF8 = end) */
    uint32_t off = c * 4, lba = fat_part + fat_res + off / 512;
    if (lba != fat_cached) { if (!fat_rd(lba, fat_cache)) return 0x0FFFFFFF; fat_cached = lba; }
    return rd32(fat_cache + off % 512) & 0x0FFFFFFF;
}
static int fat_eoc(uint32_t c) { return c < 2 || c >= 0x0FFFFFF8; }
/* write one FAT entry into every copy, and keep the sector cache in step */
static int fat_set(uint32_t c, uint32_t v) {
    if (c < 2 || !fat_nfats) return 0;
    v &= 0x0FFFFFFF;
    uint32_t off = c * 4, so = off % 512, sn = off / 512;
    for (uint32_t fi = 0; fi < fat_nfats; fi++) {
        uint32_t lba = fat_part + fat_res + fi * fat_fatsz + sn;
        uint8_t sec[512];
        if (fi == 0 && lba == fat_cached) kmemcpy(sec, fat_cache, 512);
        else if (!fat_rd(lba, sec)) return 0;
        uint32_t nv = (rd32(sec + so) & 0xF0000000u) | v;
        w32(sec + so, nv);
        if (!fat_wr(lba, sec)) return 0;
        if (fi == 0) { kmemcpy(fat_cache, sec, 512); fat_cached = lba; }
    }
    return 1;
}
static uint32_t fat_lim(void) {                         /* first cluster number that does not exist */
    uint32_t meta = fat_res + fat_nfats * fat_fatsz;
    if (!fat_spc || fat_tot <= meta) return 2;
    uint32_t n = (fat_tot - meta) / fat_spc, ents = fat_fatsz * 128u;
    if (n + 2 > ents) n = ents > 2 ? ents - 2 : 0;
    return n + 2;
}
static uint32_t fat_lba(uint32_t c) { return fat_data + (c - 2) * fat_spc; }
static uint32_t fat_alloc(void) {                       /* free cluster -> end-of-chain, zeroed */
    uint32_t lim = fat_lim(); if (lim <= 2) return 0;
    uint32_t span = lim - 2, start = fat_hint;
    if (start < 2 || start >= lim) start = 2;
    for (uint32_t i = 0; i < span; i++) {
        uint32_t c = 2 + (start - 2 + i) % span;
        if (fat_next(c) != 0) continue;
        if (!fat_set(c, 0x0FFFFFFFu)) return 0;
        uint8_t z[512]; for (int k = 0; k < 512; k++) z[k] = 0;
        for (uint32_t s = 0; s < fat_spc; s++) if (!fat_wr(fat_lba(c) + s, z)) { fat_set(c, 0); return 0; }
        fat_hint = c + 1; return c;
    }
    return 0;
}
static int fat_free_chain(uint32_t c) {
    for (int g = 0; c >= 2 && c < 0x0FFFFFF8 && g < 200000; g++) {
        uint32_t n = fat_next(c);
        if (c < fat_hint) fat_hint = c;
        if (!fat_set(c, 0)) return 0;
        c = n;
    }
    return 1;
}
/* walk a folder: calls fn(name, first cluster, size, is_dir, ctx) for each entry; stops if fn returns 1 */
typedef int (*FatFn)(const char *name, uint32_t clus, uint32_t size, int dir, void *ctx);
static void fat_walk(uint32_t clus, FatFn fn, void *ctx) {
    char lfn[260]; int has_lfn = 0; lfn[0] = 0;
    for (int guard = 0; clus >= 2 && clus < 0x0FFFFFF8 && guard < 4096; guard++, clus = fat_next(clus)) {
        for (uint32_t s = 0; s < fat_spc; s++) {
            if (!fat_rd(fat_lba(clus) + s, fsec)) return;
            for (int e = 0; e < 16; e++) {
                uint8_t *de = fsec + e * 32;
                if (de[0] == 0) return;                          /* end of folder */
                if (de[0] == 0xE5) { has_lfn = 0; continue; }    /* deleted */
                if (de[11] == 0x0F) {                            /* long-name piece (stored backwards) */
                    int seq = (de[0] & 0x1F) - 1; if (seq < 0 || seq > 19) continue;
                    if (de[0] & 0x40) { for (int i = 0; i < 260; i++) lfn[i] = 0; has_lfn = 1; }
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
static int fat_ieq(const char *a, const char *b) { while (*a && *b) { char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b; if (x != y) return 0; a++; b++; } return !*a && !*b; }
static uint32_t fat_get_clus(const uint8_t *de) { return ((uint32_t)le16(de + 20) << 16) | le16(de + 26); }
static void fat_put_clus(uint8_t *de, uint32_t c) { w16(de + 20, (uint16_t)(c >> 16)); w16(de + 26, (uint16_t)c); }
/* one directory entry. loc is lba * 16 + index inside that sector (0..15). */
static int fat_search(uint32_t clus, const char *want, uint32_t *oclus, uint32_t *osize, int *odir, uint32_t *oloc) {
    char lfn[260]; int has = 0; lfn[0] = 0;
    static const int pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    for (int guard = 0; clus >= 2 && clus < 0x0FFFFFF8 && guard < 4096; guard++, clus = fat_next(clus)) {
        for (uint32_t s = 0; s < fat_spc; s++) {
            uint8_t sec[512]; uint32_t lba = fat_lba(clus) + s;
            if (!fat_rd(lba, sec)) return 0;
            for (int e = 0; e < 16; e++) {
                uint8_t *de = sec + e * 32;
                if (de[0] == 0) return 0;
                if (de[0] == 0xE5) { has = 0; continue; }
                if (de[11] == 0x0F) {
                    int seq = (de[0] & 0x1F) - 1; if (seq < 0 || seq > 19) continue;
                    if (de[0] & 0x40) { for (int i = 0; i < 260; i++) lfn[i] = 0; has = 1; }
                    for (int k = 0; k < 13; k++) { uint16_t ch = le16(de + pos[k]); if (ch == 0 || ch == 0xFFFF) continue; lfn[seq * 13 + k] = ch < 128 ? (char)ch : '?'; }
                    continue;
                }
                if (de[11] & 0x08) { has = 0; continue; }
                char name[256]; int k = 0;
                if (has) scpy(name, lfn, 256);
                else {
                    for (int i = 0; i < 8 && de[i] != ' '; i++) name[k++] = (char)((de[12] & 8) && de[i] >= 'A' && de[i] <= 'Z' ? de[i] + 32 : de[i]);
                    if (de[8] != ' ') { name[k++] = '.'; for (int i = 8; i < 11 && de[i] != ' '; i++) name[k++] = (char)((de[12] & 16) && de[i] >= 'A' && de[i] <= 'Z' ? de[i] + 32 : de[i]); }
                    name[k] = 0;
                }
                has = 0;
                if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) continue;
                if (!fat_ieq(name, want)) continue;
                if (oclus) *oclus = fat_get_clus(de);
                if (osize) *osize = rd32(de + 28);
                if (odir) *odir = (de[11] & 0x10) != 0;
                if (oloc) *oloc = lba * 16u + (uint32_t)e;
                return 1;
            }
        }
    }
    return 0;
}
/* "/usb/a/b" -> cluster, size, is_dir, and the short entry's location (0 for /usb itself) */
static int fat_lookup2(const char *path, uint32_t *clus, uint32_t *size, int *dir, uint32_t *loc) {
    if (!fat_ok && !fat_mount()) return 0;
    if (!(path[0] == '/' && path[1] == 'u' && path[2] == 's' && path[3] == 'b' && (path[4] == 0 || path[4] == '/'))) return 0;
    const char *p = path + 4; uint32_t c = fat_root; int isdir = 1; uint32_t sz = 0, lc = 0;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char part[256]; int k = 0; while (*p && *p != '/' && k < 255) part[k++] = *p++;
        part[k] = 0;
        if (!isdir) return 0;
        if (!fat_search(c, part, &c, &sz, &isdir, &lc)) return 0;
    }
    if (clus) *clus = c; if (size) *size = sz; if (dir) *dir = isdir; if (loc) *loc = lc;
    return 1;
}
static int fat_lookup(const char *path, uint32_t *clus, uint32_t *size, int *dir) {
    return fat_lookup2(path, clus, size, dir, 0);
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

/* ---- writing ---------------------------------------------------------- */
static int fat_ready(void) { if (!fat_ok && !fat_mount()) return 0; return fat_ok && fat_tot; }
static int fat_loc_ok(uint32_t loc, uint32_t *lba, int *idx) {
    *lba = loc >> 4; *idx = (int)(loc & 15);
    return *lba >= fat_part && *lba < fat_part + fat_tot;
}
static int fat_get(uint32_t loc, uint8_t *de) {
    uint32_t lba; int idx; uint8_t sec[512];
    if (!fat_loc_ok(loc, &lba, &idx) || !fat_rd(lba, sec)) return 0;
    kmemcpy(de, sec + idx * 32, 32); return 1;
}
static int fat_put(uint32_t loc, const uint8_t *de) {
    uint32_t lba; int idx; uint8_t sec[512];
    if (!fat_loc_ok(loc, &lba, &idx) || !fat_rd(lba, sec)) return 0;
    kmemcpy(sec + idx * 32, de, 32); return fat_wr(lba, sec);
}
static void fat_clock(uint16_t *tm, uint16_t *dt, uint8_t *tenth) {
    int h, m, s, d, mo, y; rtc_read(&h, &m, &s, &d, &mo, &y);
    if (h < 0) h = 0; if (h > 23) h = 23; if (m < 0) m = 0; if (m > 59) m = 59;
    if (s < 0) s = 0; if (s > 59) s = 59; if (d < 1) d = 1; if (d > 31) d = 31;
    if (mo < 1) mo = 1; if (mo > 12) mo = 12; if (y < 1980) y = 1980; if (y > 2107) y = 2107;
    *tm = (uint16_t)((h << 11) | (m << 5) | (s / 2));
    *dt = (uint16_t)(((y - 1980) << 9) | (mo << 5) | d);
    if (tenth) *tenth = (uint8_t)((s & 1) * 100);
}
static void fat_stamp_new(uint8_t *de) {
    uint16_t tm, dt; uint8_t th; fat_clock(&tm, &dt, &th);
    de[13] = th; w16(de + 14, tm); w16(de + 16, dt); w16(de + 18, dt); w16(de + 22, tm); w16(de + 24, dt);
}
static void fat_stamp_mod(uint8_t *de) {
    uint16_t tm, dt; fat_clock(&tm, &dt, 0); w16(de + 18, dt); w16(de + 22, tm); w16(de + 24, dt);
}
static int fat_touch(uint32_t loc, uint32_t clus, uint32_t size) {
    uint8_t de[32]; if (!loc || !fat_get(loc, de)) return -5;
    fat_put_clus(de, clus); w32(de + 28, (de[11] & 0x10) ? 0 : size);
    if (!(de[11] & 0x10)) de[11] |= 0x20;
    fat_stamp_mod(de); return fat_put(loc, de) ? 0 : -5;
}
typedef int (*FatRaw)(uint32_t lba, int idx, const uint8_t *de, void *ctx);
static int fat_raw(uint32_t clus, FatRaw fn, void *ctx) {
    for (int guard = 0; clus >= 2 && clus < 0x0FFFFFF8 && guard < 4096; guard++, clus = fat_next(clus)) {
        for (uint32_t s = 0; s < fat_spc; s++) {
            uint32_t lba = fat_lba(clus) + s; uint8_t sec[512];
            if (lba < fat_part || lba >= fat_part + fat_tot || !fat_rd(lba, sec)) return -5;
            for (int e = 0; e < 16; e++) { int r = fn(lba, e, sec + e * 32, ctx); if (r) return r; }
        }
    }
    return 0;
}
static int fat_sfn_cb(uint32_t lba, int idx, const uint8_t *de, void *ctx) {
    (void)lba; (void)idx;
    if (de[0] == 0) return 1;
    if (de[0] == 0xE5 || de[11] == 0x0F || (de[11] & 0x08)) return 0;
    const uint8_t *w = ctx; for (int i = 0; i < 11; i++) if (de[i] != w[i]) return 0;
    return 2;
}
static int fat_sfn_taken(uint32_t clus, const uint8_t sfn[11]) {
    int r = fat_raw(clus, fat_sfn_cb, (void *)sfn); if (r < 0) return -1; return r == 2;
}
static int fat_empty_cb(uint32_t lba, int idx, const uint8_t *de, void *ctx) {
    (void)lba; (void)idx;
    if (de[0] == 0) return 1;
    if (de[0] == 0xE5 || de[11] == 0x0F || (de[11] & 0x08)) return 0;
    if (de[0] == '.' && (de[1] == ' ' || (de[1] == '.' && de[2] == ' '))) return 0;
    *(int *)ctx = 1; return 1;
}
static int fat_isempty(uint32_t clus) { int extra = 0, r = fat_raw(clus, fat_empty_cb, &extra); if (r < 0) return -1; return extra ? 0 : 1; }
static int fat_mark(uint32_t loc) { uint8_t de[32]; if (!fat_get(loc, de)) return 0; de[0] = 0xE5; return fat_put(loc, de); }
typedef struct { uint32_t loc, run[21]; int n, ok; } FatEr;
static int fat_erase_cb(uint32_t lba, int idx, const uint8_t *de, void *ctx) {
    FatEr *x = ctx; uint8_t a0 = de[0], attr = de[11]; uint32_t loc = lba * 16u + (uint32_t)idx;
    if (a0 == 0) return 1;
    if (a0 == 0xE5) { x->n = 0; return 0; }
    if (attr == 0x0F) { if (x->n < 21) x->run[x->n++] = loc; return 0; }
    if (loc != x->loc) { x->n = 0; return 0; }
    for (int i = 0; i < x->n; i++) if (!fat_mark(x->run[i])) return -1;
    if (!fat_mark(loc)) return -1;
    x->ok = 1; return 1;
}
static int fat_erase(uint32_t dir, uint32_t loc) {
    FatEr x; x.loc = loc; x.n = 0; x.ok = 0;
    int r = fat_raw(dir, fat_erase_cb, &x); if (r < 0) return 0; return x.ok;
}
static int fat_c83(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return 1;
    if (c >= '0' && c <= '9') return 1;
    switch (c) {
    case '$': case '%': case '\'': case '-': case '_': case '@': case '~': case '`':
    case '!': case '(': case ')': case '{': case '}': case '^': case '#': case '&': return 1;
    }
    return 0;
}
/* exact uppercase 8.3: use those 11 bytes and no long-name entries */
static int fat_ok_83(const char *name, uint8_t sfn[11]) {
    int L = (int)kstrlen(name), dot = -1, dots = 0;
    for (int i = 0; i < L; i++) if (name[i] == '.') { dot = i; dots++; }
    if (dots > 1) return 0;
    int bl = dot < 0 ? L : dot, el = dot < 0 ? 0 : L - dot - 1;
    if (bl < 1 || bl > 8 || el > 3 || (dot >= 0 && el == 0)) return 0;
    for (int i = 0; i < 11; i++) sfn[i] = ' ';
    for (int i = 0; i < bl; i++) { unsigned char c = (unsigned char)name[i]; if (!fat_c83(c)) return 0; sfn[i] = c; }
    for (int i = 0; i < el; i++) { unsigned char c = (unsigned char)name[dot + 1 + i]; if (!fat_c83(c)) return 0; sfn[8 + i] = c; }
    return 1;
}
static void fat_upch(char *c) { if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32); }
/* basis name: uppercase, bad characters become '_', first 6 + ~N + 3-character extension */
static int fat_basis(uint32_t dir, const char *name, uint8_t sfn[11]) {
    int L = (int)kstrlen(name), dot = -1;
    for (int i = 0; i < L; i++) if (name[i] == '.') dot = i;
    if (dot <= 0) dot = -1;
    char base[256], ext[4]; int bl = 0, el = 0, bend = dot < 0 ? L : dot;
    for (int i = 0; i < bend && bl < 255; i++) { char c = name[i]; fat_upch(&c); if (!fat_c83((unsigned char)c)) c = '_'; base[bl++] = c; }
    if (dot >= 0) for (int i = dot + 1; i < L && el < 3; i++) { char c = name[i]; fat_upch(&c); if (!fat_c83((unsigned char)c)) c = '_'; ext[el++] = c; }
    if (!bl) { base[0] = '_'; bl = 1; }
    for (int n = 1; n <= 9999; n++) {
        char num[8]; int x = n, nd = 0; char rev[8];
        while (x) { rev[nd++] = (char)('0' + x % 10); x /= 10; }
        for (int i = 0; i < nd; i++) num[i] = rev[nd - 1 - i];
        int use = 8 - 1 - nd; if (use > 6) use = 6; if (use > bl) use = bl; if (use < 0) return 0;
        for (int i = 0; i < 11; i++) sfn[i] = ' ';
        for (int i = 0; i < use; i++) sfn[i] = (uint8_t)base[i];
        sfn[use] = '~';
        for (int i = 0; i < nd; i++) sfn[use + 1 + i] = (uint8_t)num[i];
        for (int i = 0; i < el; i++) sfn[8 + i] = (uint8_t)ext[i];
        int t = fat_sfn_taken(dir, sfn); if (t < 0) return 0; if (!t) return 1;
    }
    return 0;
}
static uint8_t fat_sum(const uint8_t *n) {
    uint8_t s = 0; for (int i = 0; i < 11; i++) s = (uint8_t)(((s & 1) << 7) + (s >> 1) + n[i]); return s;
}
static void fat_lfn(uint8_t *de, const char *name, int seq, int nent, uint8_t sum) {
    static const int pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    for (int i = 0; i < 32; i++) de[i] = 0;
    de[0] = (uint8_t)seq; if (seq == nent) de[0] |= 0x40;
    de[11] = 0x0F; de[13] = sum;
    int L = (int)kstrlen(name), start = (seq - 1) * 13;
    for (int k = 0; k < 13; k++) {
        int ci = start + k; uint16_t ch = 0xFFFF;
        if (ci < L) ch = (uint8_t)name[ci]; else if (ci == L) ch = 0;
        de[pos[k]] = (uint8_t)ch; de[pos[k] + 1] = (uint8_t)(ch >> 8);
    }
}
/* N free slots in a row (0xE5 or 0x00). A full folder grows by one zeroed cluster. */
static int fat_slots(uint32_t dir, int n, uint32_t *locs) {
    if (n <= 0 || n > 21) return 0;
    uint32_t tmp[21]; int run = 0, tail = 0; uint32_t clus = dir, last = 0;
    for (int guard = 0; clus >= 2 && clus < 0x0FFFFFF8 && guard < 4096; guard++) {
        last = clus;
        for (uint32_t s = 0; s < fat_spc; s++) {
            uint32_t lba = fat_lba(clus) + s; uint8_t sec[512];
            if (lba > 0x0FFFFFFFu || lba < fat_part || lba >= fat_part + fat_tot || !fat_rd(lba, sec)) return -1;
            for (int e = 0; e < 16; e++) {
                uint8_t *de = sec + e * 32;
                int free = tail || de[0] == 0xE5 || de[0] == 0;
                if (de[0] == 0) tail = 1;
                if (!free) { run = 0; continue; }
                if (run >= 21) return -1;
                tmp[run++] = lba * 16u + (uint32_t)e;
                if (run == n) { for (int i = 0; i < n; i++) locs[i] = tmp[i]; return 1; }
            }
        }
        uint32_t nx = fat_next(clus);
        if (nx < 2 || nx >= 0x0FFFFFF8) break;
        clus = nx;
    }
    if (!last) return 0;
    while (run < n) {
        uint32_t nc = fat_alloc(); if (!nc) return 0;
        if (!fat_set(last, nc)) { fat_free_chain(nc); return 0; }
        last = nc;
        for (uint32_t s = 0; s < fat_spc && run < n; s++) {
            uint32_t lba = fat_lba(nc) + s;
            if (lba > 0x0FFFFFFFu) return -1;
            for (int e = 0; e < 16 && run < n; e++) { if (run >= 21) return -1; tmp[run++] = lba * 16u + (uint32_t)e; }
        }
    }
    for (int i = 0; i < n; i++) locs[i] = tmp[i];
    return 1;
}
static int fat_split(const char *path, char *dir, char *name) {
    int L = (int)kstrlen(path), sl = -1;
    for (int i = 0; i < L; i++) if (path[i] == '/') sl = i;
    if (sl < 4 || sl >= L - 1 || L - sl - 1 > 255) return 0;
    scpy(name, path + sl + 1, 256); if (!name[0]) return 0;
    if (sl == 4) scpy(dir, "/usb", 256);
    else { if (sl >= 255) return 0; scpy(dir, path, 256); dir[sl] = 0; }
    return 1;
}
static int fat_place(uint32_t dir, const char *name, const uint8_t *src, uint32_t clus, uint32_t size, int is_dir, uint32_t *oloc) {
    int L = (int)kstrlen(name);
    if (L < 1 || L > 255) return L > 255 ? -36 : -22;
    uint8_t sfn[11]; int exact = fat_ok_83(name, sfn);
    if (exact) { int t = fat_sfn_taken(dir, sfn); if (t < 0) return -5; if (t) exact = 0; }
    if (!exact && !fat_basis(dir, name, sfn)) return -28;
    int nent = exact ? 0 : (L + 12) / 13;
    if (nent > 20) return -36;
    uint32_t locs[21]; int sl = fat_slots(dir, nent + 1, locs);
    if (sl < 0) return -5; if (!sl) return -28;
    uint8_t sum = fat_sum(sfn);
    for (int i = 0; i < nent; i++) { uint8_t ent[32]; fat_lfn(ent, name, nent - i, nent, sum); if (!fat_put(locs[i], ent)) return -5; }
    uint8_t de[32];
    if (src) kmemcpy(de, src, 32);
    else { for (int i = 0; i < 32; i++) de[i] = 0; fat_stamp_new(de); de[11] = is_dir ? 0x10 : 0x20; }
    kmemcpy(de, sfn, 11);
    if (is_dir) de[11] |= 0x10;
    fat_put_clus(de, clus); w32(de + 28, is_dir ? 0 : size);
    if (!fat_put(locs[nent], de)) return -5;
    *oloc = locs[nent]; return 0;
}
static void fat_fill_dot(uint8_t *de, int dots, uint32_t clus) {
    for (int i = 0; i < 32; i++) de[i] = 0;
    de[0] = '.'; if (dots == 2) de[1] = '.';
    for (int i = dots; i < 11; i++) de[i] = ' ';
    de[11] = 0x10; fat_stamp_new(de); fat_put_clus(de, clus);
}
static int fat_init_dir(uint32_t clus, uint32_t parent) {
    uint8_t sec[512]; for (int i = 0; i < 512; i++) sec[i] = 0;
    fat_fill_dot(sec, 1, clus);
    fat_fill_dot(sec + 32, 2, parent == fat_root ? 0 : parent);
    return fat_wr(fat_lba(clus), sec) ? 0 : -5;
}
static int fat_create(const char *path, int is_dir, uint32_t *oclus, uint32_t *oloc) {
    if (!fat_ready()) return -5;
    char dir[256], name[256]; if (!fat_split(path, dir, name)) return -22;
    uint32_t pc = 0; int pd = 0;
    if (!fat_lookup2(dir, &pc, 0, &pd, 0)) return -2;
    if (!pd) return -20;
    if (fat_search(pc, name, 0, 0, 0, 0)) return -17;
    uint32_t nc = 0;
    if (is_dir) {
        nc = fat_alloc(); if (!nc) return -28;
        if (fat_init_dir(nc, pc) < 0) { fat_free_chain(nc); return -5; }
    }
    int pr = fat_place(pc, name, 0, nc, 0, is_dir, oloc);
    if (pr < 0) { if (nc) fat_free_chain(nc); return pr; }
    *oclus = nc; return 0;
}
static int fat_grow(uint32_t *clus, uint32_t bytes) {
    if (!bytes) return 0;
    uint32_t csz = fat_spc * 512u; if (!csz) return -5;
    uint32_t need = (bytes + csz - 1) / csz, have = 0, prev = 0;
    if (!fat_eoc(*clus)) {
        uint32_t c = *clus;
        for (;;) {
            have++; prev = c; if (have >= need) return 0;
            uint32_t nx = fat_next(c); if (fat_eoc(nx)) break;
            c = nx; if (have > 1000000u) return -5;
        }
    }
    while (have < need) {
        uint32_t nc = fat_alloc(); if (!nc) return -28;
        if (!have) *clus = nc;
        else if (!fat_set(prev, nc)) { fat_free_chain(nc); return -5; }
        prev = nc; have++;
    }
    return 0;
}
static int fat_store(uint32_t clus, uint32_t off, const uint8_t *data, uint32_t n) {
    uint32_t csz = fat_spc * 512u, skip = csz ? off / csz : 0;
    for (uint32_t i = 0; i < skip; i++) { clus = fat_next(clus); if (fat_eoc(clus)) return -5; }
    uint32_t inoff = csz ? off % csz : 0, done = 0; uint8_t sec[512];
    while (done < n) {
        if (fat_eoc(clus)) return done ? (int)done : -5;
        for (uint32_t s = inoff / 512u; s < fat_spc && done < n; s++) {
            uint32_t b = (s == inoff / 512u) ? inoff % 512u : 0, k = 512u - b;
            if (k > n - done) k = n - done;
            uint32_t lba = fat_lba(clus) + s;
            if (b || k != 512u) { if (!fat_rd(lba, sec)) return done ? (int)done : -5; }
            kmemcpy(sec + b, data + done, k);
            if (!fat_wr(lba, sec)) return done ? (int)done : -5;
            done += k;
        }
        inoff = 0;
        if (done < n) clus = fat_next(clus);
    }
    return (int)done;
}
static int fat_write(uint32_t *clus, uint32_t *size, uint32_t loc, uint32_t off, const uint8_t *data, uint32_t n) {
    if (!fat_ready()) return -5;
    if (!loc) return -5;
    if (!n) return 0;
    if (n > 0x7FFFFFFFu || off > 0xFFFFFFFFu - n) return -22;
    uint32_t end = off + n, oldc = *clus, olds = *size, need = end > olds ? end : olds;
    int g = fat_grow(clus, need);
    if (g < 0) { if (*clus != oldc) fat_touch(loc, *clus, olds); return g; }
    if (off > olds) {
        uint8_t z[512]; for (int i = 0; i < 512; i++) z[i] = 0;
        for (uint32_t at = olds; at < off; ) {
            uint32_t k = off - at; if (k > 512) k = 512;
            int w = fat_store(*clus, at, z, k); if (w < 0 || (uint32_t)w != k) return w < 0 ? w : -5;
            at += k;
        }
    }
    int w = fat_store(*clus, off, data, n); if (w < 0) return w;
    if (off + (uint32_t)w > *size) *size = off + (uint32_t)w;
    int t = fat_touch(loc, *clus, *size);
    return t < 0 ? t : w;
}
static int fat_truncate(uint32_t *clus, uint32_t *size, uint32_t loc) {
    if (!fat_ready() || !loc) return -5;
    uint32_t c = *clus, old = *size;
    *clus = 0; *size = 0;
    int t = fat_touch(loc, 0, 0);
    if (t < 0) { *clus = c; *size = old; return t; }
    if (!fat_eoc(c) && !fat_free_chain(c)) return -5;
    return 0;
}
static int fat_unlink(const char *path, int want_dir) {
    if (!fat_ready()) return -5;
    uint32_t clus = 0, size = 0, loc = 0; int dir = 0;
    if (!fat_lookup2(path, &clus, &size, &dir, &loc)) return -2;
    if (!loc) return -22;
    (void)size;
    if (want_dir && !dir) return -20;
    if (!want_dir && dir) return -21;
    if (dir) { int em = fat_isempty(clus); if (em < 0) return -5; if (!em) return -39; }
    char pdir[256], name[256]; if (!fat_split(path, pdir, name)) return -22;
    (void)name;
    uint32_t pc = 0; int pd = 0;
    if (!fat_lookup2(pdir, &pc, 0, &pd, 0) || !pd) return -5;
    if (!fat_erase(pc, loc)) return -5;
    if (!fat_eoc(clus) && !fat_free_chain(clus)) return -5;
    return 0;
}
static uint32_t fat_dotdot(uint32_t clus) {
    uint8_t sec[512];
    if (fat_eoc(clus) || !fat_rd(fat_lba(clus), sec)) return fat_root;
    uint32_t p = fat_get_clus(sec + 32);
    return p >= 2 ? p : fat_root;
}
static int fat_fix_dotdot(uint32_t dir, uint32_t parent) {
    uint8_t sec[512]; uint32_t lba = fat_lba(dir);
    if (!fat_rd(lba, sec)) return -5;
    uint8_t *de = sec + 32;
    if (de[0] != '.' || de[1] != '.') return -5;
    fat_put_clus(de, parent);
    return fat_wr(lba, sec) ? 0 : -5;
}
static int fat_rename(const char *from, const char *to) {
    if (!fat_ready()) return -5;
    uint32_t fc = 0, fsz = 0, floc = 0; int fdir = 0;
    if (!fat_lookup2(from, &fc, &fsz, &fdir, &floc)) return -2;
    if (!floc) return -22;
    char to_dir[256], to_name[256], from_dir[256], from_name[256];
    if (!fat_split(to, to_dir, to_name) || !fat_split(from, from_dir, from_name)) return -22;
    (void)from_name;
    uint32_t pc = 0, oc = 0; int pd = 0, od = 0;
    if (!fat_lookup2(to_dir, &pc, 0, &pd, 0)) return -2;
    if (!pd) return -20;
    if (!fat_lookup2(from_dir, &oc, 0, &od, 0) || !od) return -5;
    if (fdir) {
        uint32_t w = pc;
        for (int i = 0; i < 64; i++) {
            if (w == fc) return -22;
            if (w == fat_root || w < 2) break;
            uint32_t up = fat_dotdot(w); if (up == w) break;
            w = up;
        }
    }
    uint32_t tc = 0, tloc = 0; int tdir = 0;
    if (fat_search(pc, to_name, &tc, 0, &tdir, &tloc)) {
        if (tloc == floc) return 0;
        if (fdir && !tdir) return -20;
        if (!fdir && tdir) return -21;
        if (tdir) { int em = fat_isempty(tc); if (em < 0) return -5; if (!em) return -39; }
        int ur = fat_unlink(to, tdir); if (ur < 0) return ur;
    }
    uint8_t old[32]; if (!fat_get(floc, old)) return -5;
    uint32_t nloc = 0;
    int pr = fat_place(pc, to_name, old, fc, fsz, fdir, &nloc);
    if (pr < 0) return pr;
    (void)nloc;
    if (fdir && oc != pc) { int fx = fat_fix_dotdot(fc, pc == fat_root ? 0 : pc); if (fx < 0) return fx; }
    if (!fat_erase(oc, floc)) return -5;
    return 0;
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
        puts(", "); putu(fat_spc * 512); puts("-byte clusters, read/write. Try: ls /usb"); putc(10); return 1;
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
