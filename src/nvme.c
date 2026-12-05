/*
 * NVMe SSD driver - written from scratch. READ-ONLY on purpose: this file never builds a write command,
 * so it cannot change anything on an SSD (safety first - the first real SSD it meets holds Windows).
 *  - finds the NVMe controller on PCI (class 01:08:02), stops it, sets up the admin queues, starts it
 *  - Identify: the SSD's model, serial number and firmware; namespace 1: its size and block size
 *  - creates one I/O queue pair and reads blocks with the Read command (polled, no interrupts yet)
 *  - reads the partition table (GPT or MBR), so `nvme` shows what is on the SSD (e.g. Windows' partitions)
 */
#define NVQ 16
static volatile uint8_t *nvb; static uint32_t nv_dstrd;
static int nv_ok; static uint8_t *nv_asq, *nv_acq, *nv_isq, *nv_icq, *nv_buf;
static int nv_asq_t, nv_acq_h, nv_acq_p, nv_isq_t, nv_icq_h, nv_icq_p; static uint16_t nv_cid;
static uint64_t nv_blocks; static uint32_t nv_bsize, nv_reads;
static char nv_model[41], nv_serial[21], nv_fw[9];
typedef struct { uint64_t start, count; char name[37]; const char *type; } NvPart;
static NvPart nv_parts[16]; static int nv_nparts, nv_gpt;

static uint32_t nv_r32(int off) { return *(volatile uint32_t *)(nvb + off); }
static void nv_w32(int off, uint32_t v) { *(volatile uint32_t *)(nvb + off) = v; }
static void nv_w64(int off, uint64_t v) { nv_w32(off, (uint32_t)v); nv_w32(off + 4, (uint32_t)(v >> 32)); }
static void nv_db(int idx, uint32_t v) { nv_w32(0x1000 + idx * (4 << nv_dstrd), v); }   /* doorbells: SQ tail / CQ head */
static void nv_str(char *d, const uint8_t *s, int n) {                                /* space-padded ASCII -> C string */
    int k = 0; for (int i = 0; i < n; i++) d[k++] = (s[i] >= 32 && s[i] < 127) ? (char)s[i] : '?';
    while (k > 0 && d[k - 1] == ' ') k--; d[k] = 0;
}
/* put one 64-byte command on the admin queue (io = 0) or the I/O queue (io = 1) and wait for its completion.
   Returns the status code: 0 = success, -1 = the SSD did not answer in 3 s. */
static int nv_submit(int io, uint8_t op, uint32_t nsid, uint64_t prp1, uint32_t c10, uint32_t c11, uint32_t c12) {
    uint8_t *sq = io ? nv_isq : nv_asq, *cq = io ? nv_icq : nv_acq;
    int *t = io ? &nv_isq_t : &nv_asq_t, *h = io ? &nv_icq_h : &nv_acq_h, *p = io ? &nv_icq_p : &nv_acq_p;
    uint32_t *c = (uint32_t *)(sq + *t * 64);
    for (int i = 0; i < 16; i++) c[i] = 0;
    uint16_t cid = ++nv_cid;
    c[0] = op | ((uint32_t)cid << 16); c[1] = nsid;
    c[6] = (uint32_t)prp1; c[7] = (uint32_t)(prp1 >> 32);                            /* data buffer (one 4 KB page) */
    c[10] = c10; c[11] = c11; c[12] = c12;
    *t = (*t + 1) % NVQ;
    __asm__ volatile("" ::: "memory");
    nv_db(io ? 2 : 0, (uint32_t)*t);
    volatile uint32_t *e = (volatile uint32_t *)(cq + *h * 16);
    for (uint32_t t0 = ticks; ((e[3] >> 16) & 1) != (uint32_t)*p;) {                   /* phase bit flips = new entry */
        if (ticks - t0 > 300) return -1;
        __asm__ volatile("pause");
    }
    int st = (int)((e[3] >> 17) & 0x7FFF);
    *h = (*h + 1) % NVQ; if (!*h) *p ^= 1;
    nv_db(io ? 3 : 1, (uint32_t)*h);
    return st;
}
/* read n blocks (n * block size <= 4 KB) at lba into the bounce buffer */
static int nv_read_blocks(uint64_t lba, uint32_t n) {
    if (!nv_ok || !n || n * nv_bsize > 4096 || lba + n > nv_blocks) return 0;
    if (nv_submit(1, 0x02, 1, (uint64_t)(uintptr_t)nv_buf, (uint32_t)lba, (uint32_t)(lba >> 32), n - 1)) return 0;
    nv_reads++; return 1;
}
/* 512-byte sector view, whatever the SSD's block size is (512 or 4096) */
static int nvme_read512(uint64_t sec, uint8_t *out) {
    uint32_t per = nv_bsize / 512; if (!per) return 0;
    if (!nv_read_blocks(sec / per, 1)) return 0;
    kmemcpy(out, nv_buf + (sec % per) * 512, 512); return 1;
}
static const char *nv_gpt_type(uint32_t g) {
    switch (g) {
    case 0xC12A7328: return "EFI system";
    case 0xE3C9E316: return "Microsoft reserved";
    case 0xEBD0A0A2: return "Windows data";
    case 0xDE94BBA4: return "Windows recovery";
    case 0x0FC63DAF: return "Linux";
    case 0x0657FD6D: return "Linux swap";
    case 0x21686148: return "BIOS boot";
    case 0: return 0;
    default: return "other";
    }
}
static const char *nv_mbr_type(uint8_t t) {
    switch (t) {
    case 0x07: return "Windows NTFS / exFAT";
    case 0x0B: case 0x0C: return "FAT32";
    case 0x83: return "Linux";
    case 0x82: return "Linux swap";
    case 0xEF: return "EFI system";
    case 0x27: return "Windows recovery";
    case 0: return 0;
    default: return "other";
    }
}
static void nvme_parts(void) {
    static uint8_t s[512];
    nv_nparts = 0; nv_gpt = 0;
    if (!nvme_read512(0, s) || s[510] != 0x55 || s[511] != 0xAA) return;
    for (int i = 0; i < 4; i++) if (s[446 + i * 16 + 4] == 0xEE) nv_gpt = 1;
    if (!nv_gpt) {                                                                   /* old-style MBR */
        for (int i = 0; i < 4 && nv_nparts < 16; i++) {
            const uint8_t *e = s + 446 + i * 16; const char *ty = nv_mbr_type(e[4]); if (!ty) continue;
            NvPart *p = &nv_parts[nv_nparts++];
            p->start = rd32(e + 8); p->count = rd32(e + 12); p->type = ty; p->name[0] = 0;
            if (nv_bsize > 512) { p->start = p->start * 512 / nv_bsize; p->count = p->count * 512 / nv_bsize; }
        }
        return;
    }
    if (!nv_read_blocks(1, 1)) return;                                               /* GPT header is at block 1 */
    if (!(nv_buf[0] == 'E' && nv_buf[1] == 'F' && nv_buf[2] == 'I' && nv_buf[4] == 'P' && nv_buf[7] == 'T')) return;
    uint64_t elba = *(uint64_t *)(nv_buf + 72); uint32_t n = rd32(nv_buf + 80), esz = rd32(nv_buf + 84);
    if (esz < 128 || esz > 512 || n > 256) return;
    uint32_t per = nv_bsize / esz;
    for (uint32_t i = 0; i < n && nv_nparts < 16; i++) {
        if (i % per == 0 && !nv_read_blocks(elba + i / per, 1)) return;
        const uint8_t *e = nv_buf + (i % per) * esz;
        const char *ty = nv_gpt_type(rd32(e)); if (!ty) continue;                     /* empty slot */
        NvPart *p = &nv_parts[nv_nparts++];
        p->start = *(const uint64_t *)(e + 32); p->count = *(const uint64_t *)(e + 40) - p->start + 1; p->type = ty;
        int k = 0; for (int j = 0; j < 36; j++) { uint16_t ch = (uint16_t)(e[56 + j * 2] | (e[57 + j * 2] << 8)); if (!ch) break; p->name[k++] = ch < 128 ? (char)ch : '?'; }
        p->name[k] = 0;
    }
}
static uint32_t nv_mb(uint64_t blocks) { return (uint32_t)(blocks * nv_bsize / 1048576); }

static void nvme_init(void) {
    uint64_t bar = 0;
    for (int bus = 0; bus < 4 && !bar; bus++) for (int dev = 0; dev < 32 && !bar; dev++) for (int fn = 0; fn < 8; fn++) {
        uint32_t id = pci_read(bus, dev, fn, 0); if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }
        if ((pci_read(bus, dev, fn, 8) >> 8) != 0x010802) continue;                  /* mass storage / NVM / NVMe */
        uint32_t b0 = pci_read(bus, dev, fn, 0x10);
        bar = b0 & ~0xFull; if ((b0 & 6) == 4) bar |= (uint64_t)pci_read(bus, dev, fn, 0x14) << 32;
        pci_write(bus, dev, fn, 4, pci_read(bus, dev, fn, 4) | 6);                    /* memory + bus master */
        break;
    }
    if (!bar) { dbg("nvme: no NVMe SSD\n"); return; }
    if (bar >= 0x100000000ull) { dbg("nvme: controller memory above 4 GB (not supported yet)\n"); return; }
    nvb = (volatile uint8_t *)(uintptr_t)bar;
    uint64_t cap = (uint64_t)nv_r32(0) | ((uint64_t)nv_r32(4) << 32);
    nv_dstrd = (uint32_t)((cap >> 32) & 15);
    uint32_t tmo = (uint32_t)((cap >> 24) & 0xFF) * 50 + 100;                       /* CAP.TO: 500 ms units -> 10 ms ticks */
    if ((cap & 0xFFFF) + 1 < NVQ) { dbg("nvme: queues too small\n"); return; }
    if ((cap >> 48) & 15) { dbg("nvme: needs pages bigger than 4 KB (not supported)\n"); return; }
    nv_w32(0x14, nv_r32(0x14) & ~1u);                                                 /* stop */
    for (uint32_t t0 = ticks; (nv_r32(0x1C) & 1) && ticks - t0 < tmo;) __asm__ volatile("pause");
    if (nv_r32(0x1C) & 1) { dbg("nvme: controller did not stop\n"); return; }
    nv_asq = kmalloc_a(4096, 4096); nv_acq = kmalloc_a(4096, 4096);
    nv_isq = kmalloc_a(4096, 4096); nv_icq = kmalloc_a(4096, 4096); nv_buf = kmalloc_a(4096, 4096);
    for (int i = 0; i < 4096; i++) { nv_asq[i] = 0; nv_acq[i] = 0; nv_isq[i] = 0; nv_icq[i] = 0; }
    nv_asq_t = nv_acq_h = nv_isq_t = nv_icq_h = 0; nv_acq_p = nv_icq_p = 1;
    nv_w32(0x24, ((uint32_t)(NVQ - 1) << 16) | (NVQ - 1));                           /* admin queue sizes */
    nv_w64(0x28, (uint64_t)(uintptr_t)nv_asq); nv_w64(0x30, (uint64_t)(uintptr_t)nv_acq);
    nv_w32(0x14, (6u << 16) | (4u << 20) | 1);                                        /* 64 B commands, 16 B completions, 4 KB pages, start */
    for (uint32_t t0 = ticks; !(nv_r32(0x1C) & 3) && ticks - t0 < tmo;) __asm__ volatile("pause");
    if ((nv_r32(0x1C) & 3) != 1) { dbg("nvme: controller did not start\n"); return; }
    uint64_t b = (uint64_t)(uintptr_t)nv_buf;
    if (nv_submit(0, 0x06, 0, b, 1, 0, 0)) { dbg("nvme: identify controller failed\n"); return; }
    nv_str(nv_serial, nv_buf + 4, 20); nv_str(nv_model, nv_buf + 24, 40); nv_str(nv_fw, nv_buf + 64, 8);
    if (nv_submit(0, 0x06, 1, b, 0, 0, 0)) { dbg("nvme: identify namespace failed\n"); return; }
    nv_blocks = *(uint64_t *)nv_buf;
    uint8_t lbads = nv_buf[128 + (nv_buf[26] & 15) * 4 + 2];
    if (lbads < 9 || lbads > 12 || !nv_blocks) { dbg("nvme: unsupported block size\n"); return; }
    nv_bsize = 1u << lbads;
    if (nv_submit(0, 0x05, 0, (uint64_t)(uintptr_t)nv_icq, ((uint32_t)(NVQ - 1) << 16) | 1, 1, 0) ||          /* I/O completion queue 1 */
        nv_submit(0, 0x01, 0, (uint64_t)(uintptr_t)nv_isq, ((uint32_t)(NVQ - 1) << 16) | 1, (1u << 16) | 1, 0)) { /* I/O submission queue 1 */
        dbg("nvme: could not create the I/O queues\n"); return;
    }
    nv_ok = 1;
    dbg("nvme: ready - "); dbg(nv_model); dbg(" serial "); dbg(nv_serial); dbg("\n");
    dbgn("nvme: size MB ", nv_mb(nv_blocks)); dbgn("nvme: block size ", nv_bsize);
    nvme_parts();
    dbgn(nv_gpt ? "nvme: GPT partitions " : "nvme: MBR partitions ", (uint32_t)nv_nparts);
    for (int i = 0; i < nv_nparts; i++) { dbg("nvme: partition "); dbg(nv_parts[i].type); dbg(" \""); dbg(nv_parts[i].name); dbgn("\" MB ", nv_mb(nv_parts[i].count)); }
}
/* terminal: nvme (what is on the SSD), nvme read <sector> (first bytes of one 512-byte sector) */
static int nvme_cmd(char *line) {
    if (!kstreq(line, "nvme") && !kstreq(line, "disks") && !kstarts(line, "nvme read ")) return 0;
    if (!nv_ok) { puts("  no NVMe SSD found"); putc(10); return 1; }
    if (kstarts(line, "nvme read ")) {
        const char *q = line + 10; uint64_t sec = 0; while (*q >= '0' && *q <= '9') sec = sec * 10 + (uint64_t)(*q++ - '0');
        static uint8_t s[512];
        if (!nvme_read512(sec, s)) { puts("  could not read that sector"); putc(10); return 1; }
        puts("  sector "); putu((uint32_t)sec); puts(": ");
        char txt[65]; int k = 0; for (int i = 0; i < 64; i++) txt[k++] = (s[i] >= 32 && s[i] < 127) ? (char)s[i] : '.';
        txt[k] = 0; puts(txt); putc(10);
        dbg("nvme: read sector text "); dbg(txt); dbg("\n");
        return 1;
    }
    puts("  NVMe SSD: "); puts(nv_model); puts("   serial "); puts(nv_serial); puts("   firmware "); puts(nv_fw); putc(10);
    puts("  size: "); putu(nv_mb(nv_blocks)); puts(" MB  ("); putu((uint32_t)nv_blocks); puts(" blocks of "); putu(nv_bsize); puts(" bytes) - read-only"); putc(10);
    puts(nv_gpt ? "  partitions (GPT):" : "  partitions (MBR):"); if (!nv_nparts) puts(" none"); putc(10);
    for (int i = 0; i < nv_nparts; i++) {
        puts("    "); putu((uint32_t)(i + 1)); puts(". "); puts(nv_parts[i].type); puts("   "); putu(nv_mb(nv_parts[i].count)); puts(" MB");
        if (nv_parts[i].name[0]) { puts("   \""); puts(nv_parts[i].name); puts("\""); }
        putc(10);
    }
    dbgn("nvme: command shown, reads so far ", nv_reads);
    return 1;
}
