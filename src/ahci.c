/*
 * SATA (AHCI) driver - written from scratch. READ-ONLY on purpose, like the NVMe driver: this file never sends
 * a write command, so it cannot change a laptop's SATA SSD or hard disk.
 *  - finds the AHCI controller on PCI (class 01:06:01), switches it to AHCI mode, finds ports with a disk
 *  - per port: stops it, gives it a command list + received-FIS area, starts it again
 *  - IDENTIFY DEVICE: model, serial, size; READ DMA EXT: reads sectors (polled, no interrupts yet)
 *  - reads the partition table (GPT or MBR), so `sata` shows what is on the disk
 */
static volatile uint8_t *ahb; static int sa_ok, sa_port = -1, sa_ndisks;
static uint8_t *sa_clb, *sa_fis, *sa_ct, *sa_buf;
static uint64_t sa_sectors; static uint32_t sa_reads;
static char sa_model[41], sa_serial[21];
static NvPart sa_parts[16]; static int sa_nparts, sa_gpt;
static uint32_t ah_r(int o) { return *(volatile uint32_t *)(ahb + o); }
static void ah_w(int o, uint32_t v) { *(volatile uint32_t *)(ahb + o) = v; }
static int ap(int p, int o) { return 0x100 + p * 0x80 + o; }   /* port register offset */
static void sa_str(char *d, const uint16_t *w, int words) {      /* ATA strings: two characters per word, swapped */
    int k = 0;
    for (int i = 0; i < words; i++) { char a = (char)(w[i] >> 8), b = (char)(w[i] & 255); d[k++] = (a >= 32 && a < 127) ? a : '?'; d[k++] = (b >= 32 && b < 127) ? b : '?'; }
    while (k > 0 && d[k - 1] == ' ') k--; d[k] = 0;
}
static int sa_port_stop(int p) {
    ah_w(ap(p, 0x18), ah_r(ap(p, 0x18)) & ~1u);                    /* ST off */
    for (uint32_t t0 = ticks; (ah_r(ap(p, 0x18)) & (1u << 15)) && ticks - t0 < 50;) __asm__ volatile("pause");
    ah_w(ap(p, 0x18), ah_r(ap(p, 0x18)) & ~(1u << 4));             /* FRE off */
    for (uint32_t t0 = ticks; (ah_r(ap(p, 0x18)) & (1u << 14)) && ticks - t0 < 50;) __asm__ volatile("pause");
    return !(ah_r(ap(p, 0x18)) & ((1u << 15) | (1u << 14)));
}
/* one ATA command on command slot 0; data (n bytes, <= 4 KB) goes to sa_buf. 0 = ok. */
static int sa_cmd(uint8_t command, uint64_t lba, uint16_t count, uint32_t n) {
    int p = sa_port;
    for (uint32_t t0 = ticks; (ah_r(ap(p, 0x20)) & 0x88) && ticks - t0 < 100;) __asm__ volatile("pause");   /* not busy */
    uint32_t *h = (uint32_t *)sa_clb;                                  /* command header 0 */
    h[0] = 5u | (1u << 16); h[1] = 0;                                  /* 5-dword FIS, read, 1 PRD entry */
    h[2] = (uint32_t)(uintptr_t)sa_ct; h[3] = 0;
    for (int i = 0; i < 64; i++) sa_ct[i] = 0;
    uint8_t *f = sa_ct;                                                /* H2D register FIS */
    f[0] = 0x27; f[1] = 0x80; f[2] = command; f[7] = 0x40;
    f[4] = (uint8_t)lba; f[5] = (uint8_t)(lba >> 8); f[6] = (uint8_t)(lba >> 16);
    f[8] = (uint8_t)(lba >> 24); f[9] = (uint8_t)(lba >> 32); f[10] = (uint8_t)(lba >> 40);
    f[12] = (uint8_t)count; f[13] = (uint8_t)(count >> 8);
    uint32_t *prd = (uint32_t *)(sa_ct + 0x80);
    prd[0] = (uint32_t)(uintptr_t)sa_buf; prd[1] = 0; prd[2] = 0; prd[3] = n - 1;
    __asm__ volatile("" ::: "memory");
    ah_w(ap(p, 0x10), 0xFFFFFFFF);                                     /* clear interrupt status */
    ah_w(ap(p, 0x38), 1);                                              /* issue slot 0 */
    for (uint32_t t0 = ticks; ah_r(ap(p, 0x38)) & 1;) {
        if (ah_r(ap(p, 0x10)) & (1u << 30)) return 2;                  /* task file error */
        if (ticks - t0 > 300) return -1;
        __asm__ volatile("pause");
    }
    return (ah_r(ap(p, 0x20)) & 1) ? 3 : 0;
}
static int sata_read512(uint64_t sec, uint8_t *out) {
    if (!sa_ok || sec >= sa_sectors) return 0;
    if (sa_cmd(0x25, sec, 1, 512)) return 0;                           /* READ DMA EXT */
    sa_reads++; kmemcpy(out, sa_buf, 512); return 1;
}
static void sata_parts(void) {
    static uint8_t s[512];
    sa_nparts = 0; sa_gpt = 0;
    if (!sata_read512(0, s) || s[510] != 0x55 || s[511] != 0xAA) return;
    for (int i = 0; i < 4; i++) if (s[446 + i * 16 + 4] == 0xEE) sa_gpt = 1;
    if (!sa_gpt) {
        for (int i = 0; i < 4 && sa_nparts < 16; i++) {
            const uint8_t *e = s + 446 + i * 16; const char *ty = nv_mbr_type(e[4]); if (!ty) continue;
            NvPart *p = &sa_parts[sa_nparts++]; p->start = rd32(e + 8); p->count = rd32(e + 12); p->type = ty; p->name[0] = 0;
        }
        return;
    }
    if (!sata_read512(1, s) || !(s[0] == 'E' && s[1] == 'F' && s[2] == 'I' && s[4] == 'P' && s[7] == 'T')) return;
    uint64_t elba = *(uint64_t *)(s + 72); uint32_t n = rd32(s + 80), esz = rd32(s + 84);
    if (esz < 128 || esz > 512 || n > 256) return;
    uint32_t per = 512 / esz;
    for (uint32_t i = 0; i < n && sa_nparts < 16; i++) {
        if (i % per == 0 && !sata_read512(elba + i / per, s)) return;
        const uint8_t *e = s + (i % per) * esz;
        const char *ty = nv_gpt_type(rd32(e)); if (!ty) continue;
        NvPart *p = &sa_parts[sa_nparts++];
        p->start = *(const uint64_t *)(e + 32); p->count = *(const uint64_t *)(e + 40) - p->start + 1; p->type = ty;
        int k = 0; for (int j = 0; j < 36; j++) { uint16_t ch = (uint16_t)(e[56 + j * 2] | (e[57 + j * 2] << 8)); if (!ch) break; p->name[k++] = ch < 128 ? (char)ch : '?'; }
        p->name[k] = 0;
    }
}
static uint32_t sa_mb(uint64_t sectors) { return (uint32_t)(sectors / 2048); }

static void ahci_init(void) {
    uint64_t bar = 0;
    for (int bus = 0; bus < 4 && !bar; bus++) for (int dev = 0; dev < 32 && !bar; dev++) for (int fn = 0; fn < 8; fn++) {
        uint32_t id = pci_read(bus, dev, fn, 0); if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }
        if ((pci_read(bus, dev, fn, 8) >> 8) != 0x010601) continue;                  /* mass storage / SATA / AHCI */
        bar = pci_read(bus, dev, fn, 0x24) & ~0xFull;                                /* ABAR is BAR5 */
        pci_write(bus, dev, fn, 4, pci_read(bus, dev, fn, 4) | 6);                    /* memory + bus master */
        break;
    }
    if (!bar) { dbg("sata: no AHCI controller\n"); return; }
    ahb = (volatile uint8_t *)(uintptr_t)bar;
    ah_w(0x04, ah_r(0x04) | (1u << 31));                                              /* GHC.AE: AHCI mode */
    uint32_t pi = ah_r(0x0C);
    for (int p = 0; p < 32; p++) {
        if (!((pi >> p) & 1)) continue;
        uint32_t ssts = ah_r(ap(p, 0x28)), sig = ah_r(ap(p, 0x24));
        if ((ssts & 15) != 3 || ((ssts >> 8) & 15) != 1) continue;                   /* no device / not active */
        if (sig != 0x00000101) { if (sig == 0xEB140101) dbgn("sata: CD/DVD drive on port ", (uint32_t)p); continue; }
        sa_ndisks++;
        if (sa_port < 0) sa_port = p;
    }
    if (sa_port < 0) { dbg("sata: AHCI controller, but no disk attached\n"); return; }
    int p = sa_port;
    if (!sa_port_stop(p)) { dbg("sata: port did not stop\n"); return; }
    sa_clb = kmalloc_a(1024, 1024); sa_fis = kmalloc_a(256, 256); sa_ct = kmalloc_a(256, 128); sa_buf = kmalloc_a(4096, 4096);
    for (int i = 0; i < 1024; i++) sa_clb[i] = 0;
    for (int i = 0; i < 256; i++) { sa_fis[i] = 0; sa_ct[i] = 0; }
    ah_w(ap(p, 0x00), (uint32_t)(uintptr_t)sa_clb); ah_w(ap(p, 0x04), 0);
    ah_w(ap(p, 0x08), (uint32_t)(uintptr_t)sa_fis); ah_w(ap(p, 0x0C), 0);
    ah_w(ap(p, 0x30), 0xFFFFFFFF); ah_w(ap(p, 0x10), 0xFFFFFFFF);                    /* clear errors and status */
    ah_w(ap(p, 0x14), 0);                                                             /* no interrupts: we poll */
    ah_w(ap(p, 0x18), ah_r(ap(p, 0x18)) | (1u << 4));                                 /* FRE */
    ah_w(ap(p, 0x18), ah_r(ap(p, 0x18)) | 1u);                                        /* ST */
    if (sa_cmd(0xEC, 0, 0, 512)) { dbg("sata: identify failed\n"); return; }          /* IDENTIFY DEVICE */
    const uint16_t *w = (const uint16_t *)sa_buf;
    sa_str(sa_serial, w + 10, 10); sa_str(sa_model, w + 27, 20);
    sa_sectors = (w[83] & (1u << 10)) ? (*(const uint64_t *)(w + 100)) : (uint64_t)(w[60] | ((uint32_t)w[61] << 16));
    if (!sa_sectors) { dbg("sata: disk reports no size\n"); return; }
    sa_ok = 1;
    dbg("sata: ready - "); dbg(sa_model); dbg(" serial "); dbg(sa_serial); dbg("\n");
    dbgn("sata: size MB ", sa_mb(sa_sectors)); dbgn("sata: disks found ", (uint32_t)sa_ndisks);
    sata_parts();
    dbgn(sa_gpt ? "sata: GPT partitions " : "sata: MBR partitions ", (uint32_t)sa_nparts);
    for (int i = 0; i < sa_nparts; i++) { dbg("sata: partition "); dbg(sa_parts[i].type); dbg(" \""); dbg(sa_parts[i].name); dbgn("\" MB ", sa_mb(sa_parts[i].count)); }
}
/* terminal: sata (what is on the disk), sata read <sector> (first bytes of one sector) */
static int sata_cmd(char *line) {
    if (!kstreq(line, "sata") && !kstarts(line, "sata read ")) return 0;
    if (!sa_ok) { puts("  no SATA (AHCI) disk found"); putc(10); return 1; }
    if (kstarts(line, "sata read ")) {
        const char *q = line + 10; uint64_t sec = 0; while (*q >= '0' && *q <= '9') sec = sec * 10 + (uint64_t)(*q++ - '0');
        static uint8_t s[512];
        if (!sata_read512(sec, s)) { puts("  could not read that sector"); putc(10); return 1; }
        puts("  sector "); putu((uint32_t)sec); puts(": ");
        char txt[65]; int k = 0; for (int i = 0; i < 64; i++) txt[k++] = (s[i] >= 32 && s[i] < 127) ? (char)s[i] : '.';
        txt[k] = 0; puts(txt); putc(10);
        dbg("sata: read sector text "); dbg(txt); dbg("\n");
        return 1;
    }
    puts("  SATA disk: "); puts(sa_model); puts("   serial "); puts(sa_serial); putc(10);
    puts("  size: "); putu(sa_mb(sa_sectors)); puts(" MB - read-only"); putc(10);
    puts(sa_gpt ? "  partitions (GPT):" : "  partitions (MBR):"); if (!sa_nparts) puts(" none"); putc(10);
    for (int i = 0; i < sa_nparts; i++) {
        puts("    "); putu((uint32_t)(i + 1)); puts(". "); puts(sa_parts[i].type); puts("   "); putu(sa_mb(sa_parts[i].count)); puts(" MB");
        if (sa_parts[i].name[0]) { puts("   \""); puts(sa_parts[i].name); puts("\""); }
        putc(10);
    }
    dbgn("sata: command shown, reads so far ", sa_reads);
    return 1;
}
