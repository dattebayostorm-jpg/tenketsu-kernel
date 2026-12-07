/*
 * Tenketsu OS storage - written from scratch. ATA driver here; the file system itself is TKFS2 (vfs.c).
 * ATA (IDE) PIO driver for the primary master disk + "TKFS": the in-memory file system is saved to the disk
 * automatically (a few seconds after any change) and loaded at boot, so files survive a restart.
 * Layout: sector 0 = header ("TKFS1", file count, total bytes, checksum); sectors 1.. = packed files
 * (name[28], len u32, data[len]).
 */
/* ports can move to the second IDE cable (0x170) while the installer writes another disk */
static uint16_t ata_io = 0x1F0;
static uint16_t ata_ctl = 0x3F6;
static int stor_ok;
static int ata_drv;                                   /* 0 = first disk (Tenketsu), 1 = second disk (e.g. FAT32) */
static uint32_t stor_sectors;
static char stor_status[64] = "no disk";
static uint32_t fs_sum_saved; static uint32_t fs_check_t; static uint32_t stor_saves;

static int ata_wait(int drq) {
    for (int i = 0; i < 1000000; i++) {
        uint8_t s = inb(ata_io + 7);
        if (s & 1) return 0;                       /* ERR */
        if (!(s & 0x80) && (!drq || (s & 8))) return 1;
    }
    return 0;
}
static int ata_identify(void) {
    outb(ata_io + 6, (uint8_t)(0xA0 | (ata_drv << 4))); for (int i = 0; i < 4; i++) (void)inb(ata_ctl);
    outb(ata_io + 2, 0); outb(ata_io + 3, 0); outb(ata_io + 4, 0); outb(ata_io + 5, 0);
    outb(ata_io + 7, 0xEC);
    if (inb(ata_io + 7) == 0) return 0;            /* no drive */
    for (int i = 0; i < 100000 && (inb(ata_io + 7) & 0x80); i++) ;
    if (inb(ata_io + 4) || inb(ata_io + 5)) return 0;   /* ATAPI (the CD-ROM) or not ATA */
    if (!ata_wait(1)) return 0;
    uint16_t id[256]; for (int i = 0; i < 256; i++) id[i] = inw(ata_io);
    stor_sectors = (uint32_t)id[60] | ((uint32_t)id[61] << 16);
    return stor_sectors > 0;
}
static int ata_rw(uint32_t lba, uint8_t *buf, int write) {
    if (!ata_wait(0)) return 0;
    outb(ata_io + 6, (uint8_t)(0xE0 | (ata_drv << 4) | ((lba >> 24) & 0x0F)));
    outb(ata_io + 2, 1); outb(ata_io + 3, (uint8_t)lba); outb(ata_io + 4, (uint8_t)(lba >> 8)); outb(ata_io + 5, (uint8_t)(lba >> 16));
    outb(ata_io + 7, write ? 0x30 : 0x20);
    if (!ata_wait(1)) return 0;
    uint16_t *w = (uint16_t *)buf;
    if (write) { for (int i = 0; i < 256; i++) outw(ata_io, w[i]); outb(ata_io + 7, 0xE7); ata_wait(0); }
    else for (int i = 0; i < 256; i++) w[i] = inw(ata_io);
    return 1;
}
/* several sectors in one command (no cache flush per sector: that made every write very slow) */
static int ata_rw_n(uint32_t lba, uint8_t *buf, int count, int write) {
    if (!ata_wait(0)) return 0;
    outb(ata_io + 6, (uint8_t)(0xE0 | (ata_drv << 4) | ((lba >> 24) & 0x0F)));
    outb(ata_io + 2, (uint8_t)count); outb(ata_io + 3, (uint8_t)lba); outb(ata_io + 4, (uint8_t)(lba >> 8)); outb(ata_io + 5, (uint8_t)(lba >> 16));
    outb(ata_io + 7, write ? 0x30 : 0x20);
    uint16_t *w = (uint16_t *)buf;
    for (int sct = 0; sct < count; sct++) {
        if (!ata_wait(1)) return 0;
        if (write) for (int i = 0; i < 256; i++) outw(ata_io, w[sct * 256 + i]);
        else for (int i = 0; i < 256; i++) w[sct * 256 + i] = inw(ata_io);
    }
    if (write) ata_wait(0);
    return 1;
}
static void ata_flush(void) { if (!ata_wait(0)) return; outb(ata_io + 6, (uint8_t)(0xE0 | (ata_drv << 4))); outb(ata_io + 7, 0xE7); ata_wait(0); }
static uint32_t fs_checksum(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < NFILE; i++) if (FS[i].used) {
        for (int k = 0; FS[i].name[k]; k++) h = (h ^ (uint8_t)FS[i].name[k]) * 16777619u;
        for (int k = 0; k < FS[i].len; k++) h = (h ^ (uint8_t)FS[i].data[k]) * 16777619u;
        h = (h ^ (uint32_t)FS[i].len) * 16777619u;
    }
    return h;
}
static uint8_t *dk_buf;
static int tkfs1_load(void) {                      /* old format (before TKFS2): read it once to migrate */
    uint8_t hdr[512];
    if (!ata_rw(0, hdr, 0) || !memeq(hdr, (const uint8_t *)"TKFS1", 5)) return 0;
    uint32_t files = le32(hdr + 8), n = le32(hdr + 12);
    if (files > NFILE || n > NFILE * (FMAX + 40)) return 0;
    if (!dk_buf) dk_buf = kmalloc(NFILE * (FMAX + 40) + 1024);
    uint32_t secs = (n + 511) / 512;
    for (uint32_t s = 0; s < secs; s++) if (!ata_rw(1 + s, dk_buf + s * 512, 0)) return 0;
    for (int i = 0; i < NFILE; i++) FS[i].used = 0;
    uint32_t p = 0;
    for (uint32_t f = 0; f < files && p + 32 <= n; f++) {
        File *F = &FS[f]; kmemcpy(F->name, dk_buf + p, 28); F->name[27] = 0; p += 28;
        uint32_t L = (uint32_t)dk_buf[p] | ((uint32_t)dk_buf[p + 1] << 8) | ((uint32_t)dk_buf[p + 2] << 16); p += 4;
        if (L >= FMAX || p + L > n) break;
        kmemcpy(F->data, dk_buf + p, L); F->data[L] = 0; F->len = (int)L; F->used = 1; p += L;
    }
    fs_sum_saved = fs_checksum();
    return 1;
}
static int stor_save(void);
static void stor_init(void);
static void stor_tick(void);
