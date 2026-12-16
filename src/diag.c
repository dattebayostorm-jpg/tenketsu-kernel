/*
 * Tenketsu OS - boot diagnostics for real hardware.
 * Everything the kernel writes to the serial port (COM1) is also kept in klog (net.c). Laptops have no
 * serial port, so this file saves that log, plus a list of every PCI device with the driver Tenketsu
 * has (or doesn't have) for it, to the boot USB stick as tenketsu/bootlog.txt:
 *   - once at boot, once at the first sign-in, on the terminal command `savelog`, and on a crash.
 * Safety: it only ever writes to a FAT32 volume that already holds tenketsu/kernel.elf (our own boot
 * stick), and only that one file. Terminal: `hwinfo` lists the hardware, `savelog` saves the log.
 */
static const char *diag_class(uint32_t cc) {               /* cc = class << 8 | subclass */
    switch (cc) {
    case 0x0100: return "SCSI storage"; case 0x0101: return "IDE storage"; case 0x0106: return "SATA controller";
    case 0x0108: return "NVMe SSD"; case 0x0180: return "storage";
    case 0x0200: return "Ethernet"; case 0x0280: return "network (Wi-Fi)";
    case 0x0300: return "display (VGA)"; case 0x0302: return "3D display (GPU)"; case 0x0380: return "display";
    case 0x0401: return "audio"; case 0x0403: return "HD Audio"; case 0x0480: return "multimedia";
    case 0x0500: return "RAM controller"; case 0x0580: return "memory controller";
    case 0x0600: return "host bridge"; case 0x0601: return "ISA/LPC bridge"; case 0x0604: return "PCI bridge"; case 0x0680: return "bridge";
    case 0x0700: return "serial port"; case 0x0780: return "communication (e.g. Intel ME)";
    case 0x0880: return "system peripheral";
    case 0x0C03: return "USB controller"; case 0x0C05: return "SMBus"; case 0x0C80: return "serial bus (I2C/SPI)";
    case 0x0D11: return "Bluetooth"; case 0x0D80: return "wireless";
    case 0x1180: return "signal processing (e.g. Intel LPSS/thermal)";
    }
    switch (cc >> 8) { case 0x01: return "storage"; case 0x02: return "network"; case 0x03: return "display"; case 0x04: return "multimedia";
    case 0x06: return "bridge"; case 0x0C: return "serial bus"; case 0x0D: return "wireless"; }
    return "other";
}
/* what Tenketsu does with it today */
static const char *diag_driver(uint32_t id, uint32_t cls) {
    uint32_t cc = cls >> 8, pi = cls & 0xFF, ven = id & 0xFFFF, dev = id >> 16;
    if (cc == 0x0C03) return pi == 0x30 ? "driver: Tenketsu xHCI (USB 3)" : "NO DRIVER (old USB 1/2 controller)";
    if (cc == 0x0108) return "driver: Tenketsu NVMe (read-only)";
    if (cc == 0x0106) return "driver: Tenketsu AHCI (read-only)";
    if (cc == 0x0403) return "driver: Tenketsu HD Audio";
    if (cc == 0x0200) {
        if (ven == 0x8086) return "driver: Tenketsu e1000/e1000e (if this model is supported)";
        if (ven == 0x10EC && dev == 0x8139) return "driver: Tenketsu RTL8139";
        if (ven == 0x10EC || ven == 0x1969) return "NO DRIVER YET (Realtek/Killer Ethernet)";
        return "NO DRIVER YET (Ethernet)";
    }
    if (cc == 0x0280 || cc == 0x0D80) return "NO DRIVER YET (Wi-Fi)";
    if (cc == 0x0300 || cc == 0x0302 || cc == 0x0380) return "screen via the firmware framebuffer (no GPU driver)";
    if (cc == 0x0C80 || cc == 0x1180) return "NO DRIVER YET (touchpad/sensor bus on laptops)";
    if (cc == 0x0D11) return "NO DRIVER YET (Bluetooth)";
    return "";
}
static void diag_hex(char *o, uint32_t v, int n) { static const char H[] = "0123456789abcdef"; for (int i = n - 1; i >= 0; i--) { o[i] = H[v & 15]; v >>= 4; } o[n] = 0; }
static int diag_npci, diag_nodrv;
static void diag_pci(int to_term) {                        /* every function on every bus */
    diag_npci = diag_nodrv = 0;
    for (int bus = 0; bus < 256; bus++) for (int dev = 0; dev < 32; dev++) for (int fn = 0; fn < 8; fn++) {
        uint32_t id = pci_read(bus, dev, fn, 0);
        if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }
        uint32_t cls = pci_read(bus, dev, fn, 8) >> 8;
        char line[200], h[12]; line[0] = 0;
        scat(line, "pci "); diag_hex(h, (uint32_t)bus, 2); scat(line, h); scat(line, ":"); diag_hex(h, (uint32_t)dev, 2); scat(line, h);
        scat(line, "."); diag_hex(h, (uint32_t)fn, 1); scat(line, h); scat(line, "  ");
        diag_hex(h, id & 0xFFFF, 4); scat(line, h); scat(line, ":"); diag_hex(h, id >> 16, 4); scat(line, h);
        scat(line, "  class "); diag_hex(h, cls, 6); scat(line, h); scat(line, "  "); scat(line, diag_class(cls >> 8));
        const char *d = diag_driver(id, cls);
        if (*d) { scat(line, "  -> "); scat(line, d); }
        if (d[0] == 'N') diag_nodrv++;
        diag_npci++;
        if (to_term) { puts("  "); puts(line + 4); putc(10); } else { dbg(line); dbg("\n"); }
        if (fn == 0 && !(pci_read(bus, dev, 0, 0x0C) & 0x00800000)) break;   /* not a multi-function device */
    }
}
static int diag_saving, diag_saved;
static int diag_save(void) {                               /* 0 = saved, <0 = not saved */
    if (diag_saving) return -16;
    diag_saving = 1;
    int r = -2;
    uint32_t c, sz; int dir;
    if (fat_ready() && fat_lookup("/usb/tenketsu/kernel.elf", &c, &sz, &dir) && !dir) {   /* only our own boot stick */
        uint32_t lc = 0, ls = 0, loc = 0; int d2 = 0;
        r = 0;
        if (fat_lookup2("/usb/tenketsu/bootlog.txt", &lc, &ls, &d2, &loc)) { if (d2) r = -21; else if (fat_truncate(&lc, &ls, loc) < 0) r = -5; }
        else if (fat_create("/usb/tenketsu/bootlog.txt", 0, &lc, &loc) < 0) r = -5;
        if (!r) { int w = fat_write(&lc, &ls, loc, 0, (const uint8_t *)klog, klog_n); r = (w == (int)klog_n) ? 0 : -5; }
    }
    diag_saving = 0;
    if (!r) diag_saved = 1;
    return r;
}
static void diag_boot(void) {
    char b[16];
    dbg("\n==== Tenketsu boot report ====\n");
    dbg("date "); num_str((uint32_t)cy_, b); dbg(b); dbg("-"); num_str((uint32_t)cmo_, b); dbg(b); dbg("-"); num_str((uint32_t)cd_, b); dbg(b);
    dbg(" "); num_str((uint32_t)ch_, b); dbg(b); dbg(":"); num_str((uint32_t)cm_, b); dbg(b); dbg("\n");
    dbg("cpu "); dbg(cpu_name[0] ? cpu_name : "(unknown)"); dbg("\n");
    dbgn("cpu cores online ", (uint32_t)smp_online); dbgn("acpi cpu cores ", (uint32_t)acpi_ncpu);
    dbgn("screen width ", (uint32_t)FW); dbgn("screen height ", (uint32_t)FH);
    dbgn("free RAM MB ", mm_usable_kb / 1024);
    dbgn("usb devices ", (uint32_t)usb_ndev); for (int i = 0; i < usb_ndev && i < 8; i++) { dbg("usb "); dbg(usb_log[i]); dbg("\n"); }
    diag_pci(0);
    dbgn("pci devices ", (uint32_t)diag_npci); dbgn("pci devices without a Tenketsu driver ", (uint32_t)diag_nodrv);
    dbg("==== end of boot report ====\n");
    int r = diag_save();
    dbg(r == 0 ? "bootlog: saved to the USB stick (tenketsu/bootlog.txt)\n" : "bootlog: not saved (no Tenketsu boot stick found)\n");
}
static int diag_cmd(const char *line) {
    if (kstreq(line, "hwinfo")) {
        puts("  Hardware (PCI) and what Tenketsu does with it:"); putc(10); diag_pci(1);
        puts("  "); putu((uint32_t)diag_npci); puts(" devices, "); putu((uint32_t)diag_nodrv); puts(" without a driver yet."); putc(10);
        return 1;
    }
    if (kstreq(line, "savelog")) {
        int r = diag_save();
        if (!r) { puts("  saved the boot log to the USB stick: tenketsu/bootlog.txt ("); putu(klog_n); puts(" bytes)"); }
        else puts("  not saved: no Tenketsu boot stick (a FAT32 USB stick with tenketsu/kernel.elf) was found");
        putc(10); return 1;
    }
    return 0;
}
/* on a crash: try to save the log (the screen is already drawn, so a hang here costs nothing) */
static int diag_panic_save(void) { if (diag_saving) return -16; return diag_save(); }
