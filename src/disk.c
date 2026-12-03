/*
 * Tenketsu OS storage - written from scratch.
 * ATA (IDE) PIO driver for the primary master disk + "TKFS": the in-memory file system is saved to the disk
 * automatically (a few seconds after any change) and loaded at boot, so files survive a restart.
 * Layout: sector 0 = header ("TKFS1", file count, total bytes, checksum); sectors 1.. = packed files
 * (name[28], len u32, data[len]).
 */
#define ATA_IO 0x1F0
#define ATA_CTL 0x3F6
static int disk_ok;
static uint32_t disk_sectors;
static char disk_status[64] = "no disk";
static uint32_t fs_sum_saved; static uint32_t fs_check_t; static uint32_t disk_saves;

static int ata_wait(int drq) {
    for (int i = 0; i < 1000000; i++) {
        uint8_t s = inb(ATA_IO + 7);
        if (s & 1) return 0;                       /* ERR */
        if (!(s & 0x80) && (!drq || (s & 8))) return 1;
    }
    return 0;
}
static int ata_identify(void) {
    outb(ATA_IO + 6, 0xA0); for (int i = 0; i < 4; i++) (void)inb(ATA_CTL);
    outb(ATA_IO + 2, 0); outb(ATA_IO + 3, 0); outb(ATA_IO + 4, 0); outb(ATA_IO + 5, 0);
    outb(ATA_IO + 7, 0xEC);
    if (inb(ATA_IO + 7) == 0) return 0;            /* no drive */
    for (int i = 0; i < 100000 && (inb(ATA_IO + 7) & 0x80); i++) ;
    if (inb(ATA_IO + 4) || inb(ATA_IO + 5)) return 0;   /* ATAPI (the CD-ROM) or not ATA */
    if (!ata_wait(1)) return 0;
    uint16_t id[256]; for (int i = 0; i < 256; i++) id[i] = inw(ATA_IO);
    disk_sectors = (uint32_t)id[60] | ((uint32_t)id[61] << 16);
    return disk_sectors > 0;
}
static int ata_rw(uint32_t lba, uint8_t *buf, int write) {
    if (!ata_wait(0)) return 0;
    outb(ATA_IO + 6, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    outb(ATA_IO + 2, 1); outb(ATA_IO + 3, (uint8_t)lba); outb(ATA_IO + 4, (uint8_t)(lba >> 8)); outb(ATA_IO + 5, (uint8_t)(lba >> 16));
    outb(ATA_IO + 7, write ? 0x30 : 0x20);
    if (!ata_wait(1)) return 0;
    uint16_t *w = (uint16_t *)buf;
    if (write) { for (int i = 0; i < 256; i++) outw(ATA_IO, w[i]); outb(ATA_IO + 7, 0xE7); ata_wait(0); }
    else for (int i = 0; i < 256; i++) w[i] = inw(ATA_IO);
    return 1;
}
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
static int disk_save(void) {
    if (!disk_ok) return 0;
    if (!dk_buf) dk_buf = kmalloc(NFILE * (FMAX + 40) + 1024);
    uint32_t n = 0, files = 0;
    for (int i = 0; i < NFILE; i++) if (FS[i].used) {
        kmemcpy(dk_buf + n, FS[i].name, 28); n += 28;
        uint32_t L = (uint32_t)FS[i].len; dk_buf[n] = (uint8_t)L; dk_buf[n + 1] = (uint8_t)(L >> 8); dk_buf[n + 2] = (uint8_t)(L >> 16); dk_buf[n + 3] = 0; n += 4;
        kmemcpy(dk_buf + n, FS[i].data, L); n += L; files++;
    }
    uint32_t sum = fs_checksum();
    uint8_t hdr[512]; for (int i = 0; i < 512; i++) hdr[i] = 0;
    kmemcpy(hdr, "TKFS1", 5); st32(hdr + 8, files); st32(hdr + 12, n); st32(hdr + 16, sum);
    uint32_t secs = (n + 511) / 512;
    if (1 + secs > disk_sectors) { scpy(disk_status, "disk too small", 64); return 0; }
    for (uint32_t s = 0; s < secs; s++) {
        uint8_t blk[512]; uint32_t off = s * 512, k = n - off < 512 ? n - off : 512;
        for (uint32_t i = 0; i < 512; i++) blk[i] = i < k ? dk_buf[off + i] : 0;
        if (!ata_rw(1 + s, blk, 1)) { scpy(disk_status, "disk write error", 64); return 0; }
    }
    if (!ata_rw(0, hdr, 1)) { scpy(disk_status, "disk write error", 64); return 0; }
    fs_sum_saved = sum; disk_saves++;
    return 1;
}
static int disk_load(void) {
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
static void disk_init(void) {
    disk_ok = ata_identify();
    if (!disk_ok) { scpy(disk_status, "no disk - files stay in memory", 64); dbg("disk: none\n"); return; }
    char b[16]; num_str(disk_sectors / 2048, b);
    if (disk_load()) { scpy(disk_status, "saved on disk (", 64); scat(disk_status, b); scat(disk_status, " MB)"); dbg("disk: loaded files\n"); }
    else { scpy(disk_status, "new disk (", 64); scat(disk_status, b); scat(disk_status, " MB) - formatted"); disk_save(); dbg("disk: formatted\n"); }
}
static void disk_tick(void) {                       /* auto-save 3 s after a change */
    if (!disk_ok || ticks - fs_check_t < 300) return;
    fs_check_t = ticks;
    if (fs_checksum() != fs_sum_saved) disk_save();
}
