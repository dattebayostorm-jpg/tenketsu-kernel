/*
 * USB 3 (xHCI) driver - written from scratch.
 *  - finds the xHCI controller on PCI, resets it, builds the command ring, event ring and device context table
 *  - resets every port with a device, gives each device a slot and an address, reads its descriptors
 *  - USB keyboards and mice (HID boot protocol): keys and movement go into the same queues as the PS/2 ones
 *  - USB pen drives (mass storage, bulk-only transport + SCSI commands): sectors for the FAT32 reader (/usb)
 * Polled (no interrupts yet): the desktop calls usb_poll() every frame.
 */
typedef struct { uint64_t p; uint32_t s, c; } Trb;
typedef struct { Trb *base; int enq, cycle; } Ring;
static volatile uint8_t *xb; static volatile uint32_t *xop, *xrt, *xdb;
static int x_ok, x_ports, x_slots, x_csz;
static uint64_t *dcbaa; static Ring cmdr; static Trb *evr; static int ev_deq, ev_cycle;
static uint32_t x_cc, x_slot_done; static int x_cmd_done;
static int usb_ndev; static char usb_log[8][64];
static uint32_t usb_kbd_reports, usb_mouse_reports;
static uint32_t x_r(volatile uint32_t *b, int off) { return b[off / 4]; }
static void x_w(volatile uint32_t *b, int off, uint32_t v) { b[off / 4] = v; }
static void x_w64(volatile uint32_t *b, int off, uint64_t v) { b[off / 4] = (uint32_t)v; b[off / 4 + 1] = (uint32_t)(v >> 32); }
static void *kmalloc_a(uint32_t n, uint32_t al) { uint64_t p = (uint64_t)(uintptr_t)kmalloc(n + al); return (void *)(uintptr_t)((p + al - 1) & ~(uint64_t)(al - 1)); }
static void ring_init(Ring *r, int n) {
    r->base = kmalloc_a((uint32_t)(n * 16), 64); r->enq = 0; r->cycle = 1;
    Trb *l = &r->base[n - 1]; l->p = (uint64_t)(uintptr_t)r->base; l->s = 0; l->c = (6u << 10) | 2;   /* link TRB, toggle cycle */
}
#define RING_N 64
static Trb *ring_put(Ring *r, uint64_t p, uint32_t s, uint32_t c) {
    Trb *t = &r->base[r->enq]; t->p = p; t->s = s; t->c = (c & ~1u) | (uint32_t)r->cycle;
    if (++r->enq == RING_N - 1) { Trb *l = &r->base[RING_N - 1]; l->c = (l->c & ~1u) | (uint32_t)r->cycle; r->enq = 0; r->cycle ^= 1; }
    return t;
}
static void doorbell(int slot, int target) { xdb[slot] = (uint32_t)target; }

/* ---------------------------------------------------------------- devices */
typedef struct {
    int used, slot, port, speed, kind;                 /* kind: 1 keyboard, 2 mouse, 3 storage */
    uint8_t *ictx, *octx; Ring ep0;
    Ring in; int in_dci, in_mps; uint8_t *ibuf; uint8_t prev[8];
    Ring bout; int bout_dci, bin_dci, bmps; uint32_t tag;
    int xfer_done; uint32_t xfer_cc, xfer_left;
    char name[40];
} UDev;
static UDev udev[8];
static UDev *usb_msd;
static uint32_t usb_msd_blocks, usb_msd_bsize;
static uint8_t *ctx(uint8_t *base, int i) { return base + i * x_csz; }

/* ---------------------------------------------------------------- keyboard + mouse glue (shared with PS/2) */
static void kb_feed(uint8_t sc);
static void mouse_feed(int dx, int dy, int nb, int wheel);
/* HID usage -> PC scancode (set 1); 0x100 = needs the E0 prefix */
static const uint16_t hid2sc[0x66] = {
    0, 0, 0, 0, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14,
    0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x1C, 0x01, 0x0E, 0x0F, 0x39, 0x0C,
    0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27, 0x28, 0x29, 0x33, 0x34, 0x35, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44,
    0x57, 0x58, 0x137, 0x46, 0, 0x152, 0x147, 0x149, 0x153, 0x14F, 0x151, 0x14D, 0x14B, 0x150, 0x148, 0x45, 0x135, 0x37, 0x4A, 0x4E,
    0x11C, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x52, 0x53, 0x56, 0x15D };
static void sc_send(uint16_t sc, int up) { if (!sc) return; if (sc & 0x100) kb_feed(0xE0); kb_feed((uint8_t)((sc & 0xFF) | (up ? 0x80 : 0))); }
static void hid_kbd(UDev *d, const uint8_t *r) {
    static const uint16_t modsc[8] = { 0x1D, 0x2A, 0x38, 0x15B, 0x11D, 0x36, 0x138, 0x15C };
    uint8_t ch = r[0] ^ d->prev[0];
    for (int b = 0; b < 8; b++) if (ch & (1 << b)) sc_send(modsc[b], !(r[0] & (1 << b)));
    for (int i = 2; i < 8; i++) {                     /* released keys */
        uint8_t k = d->prev[i]; if (!k) continue;
        int still = 0; for (int j = 2; j < 8; j++) if (r[j] == k) still = 1;
        if (!still && k < 0x66) sc_send(hid2sc[k], 1);
    }
    for (int i = 2; i < 8; i++) {                     /* newly pressed keys */
        uint8_t k = r[i]; if (k < 4) continue;
        int was = 0; for (int j = 2; j < 8; j++) if (d->prev[j] == k) was = 1;
        if (!was && k < 0x66) sc_send(hid2sc[k], 0);
    }
    for (int i = 0; i < 8; i++) d->prev[i] = r[i];
}

/* ---------------------------------------------------------------- events */
static void xhci_event(Trb *e) {
    uint32_t type = (e->c >> 10) & 0x3F, cc = e->s >> 24, slot = e->c >> 24;
    if (type == 33) { x_cc = cc; x_slot_done = slot; x_cmd_done = 1; return; }      /* command completion */
    if (type != 32) return;                                                         /* only transfers below */
    int dci = (int)((e->c >> 16) & 0x1F);
    for (int i = 0; i < 8; i++) {
        UDev *d = &udev[i]; if (!d->used || d->slot != (int)slot) continue;
        if ((d->kind == 1 || d->kind == 2) && dci == d->in_dci) {
            if (cc == 1 || cc == 13) {
                if (d->kind == 1) { if (!usb_kbd_reports++) dbg("usb: first keyboard report\n"); hid_kbd(d, d->ibuf); }
                else { if (!usb_mouse_reports++) dbg("usb: first mouse report\n"); int8_t *m = (int8_t *)d->ibuf; mouse_feed(m[1], m[2], d->ibuf[0] & 7, d->in_mps > 3 ? -m[3] : 0); }
            }
            ring_put(&d->in, (uint64_t)(uintptr_t)d->ibuf, (uint32_t)d->in_mps, (1u << 10) | (1u << 5) | (1u << 2));   /* ask for the next report */
            doorbell(d->slot, d->in_dci);
            return;
        }
        d->xfer_done = 1; d->xfer_cc = cc; d->xfer_left = e->s & 0xFFFFFF; return;
    }
}
static int xhci_events(void) {
    int n = 0;
    while (x_ok) {
        Trb *e = &evr[ev_deq];
        if ((e->c & 1) != (uint32_t)ev_cycle) break;
        xhci_event(e); n++;
        if (++ev_deq == 256) { ev_deq = 0; ev_cycle ^= 1; }
        x_w64(xrt, 0x38, (uint64_t)(uintptr_t)&evr[ev_deq] | 8);                       /* ERDP, clear busy */
    }
    return n;
}
static int wait_flag(volatile int *f) {
    uint32_t t0 = ticks;
    while (!*f) { xhci_events(); if (ticks - t0 > 200) return 0; __asm__ volatile("pause"); }
    return 1;
}
static int x_cmd(uint64_t p, uint32_t s, uint32_t c) {
    x_cmd_done = 0; ring_put(&cmdr, p, s, c); doorbell(0, 0);
    if (!wait_flag(&x_cmd_done)) return 0;
    return x_cc == 1;
}

/* ---------------------------------------------------------------- control transfers on endpoint 0 */
static int usb_ctrl(UDev *d, uint8_t rt, uint8_t rq, uint16_t val, uint16_t idx, void *buf, uint16_t len) {
    uint64_t setup = (uint64_t)rt | ((uint64_t)rq << 8) | ((uint64_t)val << 16) | ((uint64_t)idx << 32) | ((uint64_t)len << 48);
    int in = (rt & 0x80) != 0;
    ring_put(&d->ep0, setup, 8, (2u << 10) | (1u << 6) | (len ? (in ? 3u : 2u) << 16 : 0));
    if (len) ring_put(&d->ep0, (uint64_t)(uintptr_t)buf, len, (3u << 10) | (in ? 1u << 16 : 0));
    d->xfer_done = 0;
    ring_put(&d->ep0, 0, 0, (4u << 10) | (1u << 5) | ((len && in) ? 0 : 1u << 16));
    doorbell(d->slot, 1);
    if (!wait_flag(&d->xfer_done)) return 0;
    return d->xfer_cc == 1 || d->xfer_cc == 13;
}
/* configure one more endpoint (interrupt or bulk) */
static int ep_add(UDev *d, int dci, int type, int mps, int interval, Ring *r) {
    ring_init(r, RING_N);
    uint8_t *ic = d->ictx; for (int i = 0; i < 33 * x_csz; i++) ic[i] = 0;
    uint32_t *icc = (uint32_t *)ctx(ic, 0); icc[1] = 1u | (1u << dci);
    uint32_t *sl = (uint32_t *)ctx(ic, 1), *osl = (uint32_t *)ctx(d->octx, 0);
    for (int i = 0; i < 8; i++) sl[i] = osl[i];
    uint32_t ce = (sl[0] >> 27) & 31; if ((uint32_t)dci > ce) ce = (uint32_t)dci;
    sl[0] = (sl[0] & ~(31u << 27)) | (ce << 27); sl[3] = 0;
    uint32_t *ep = (uint32_t *)ctx(ic, dci + 1);
    ep[0] = (uint32_t)interval << 16;
    ep[1] = (3u << 1) | ((uint32_t)type << 3) | ((uint32_t)mps << 16);
    uint64_t dq = (uint64_t)(uintptr_t)r->base | 1; ep[2] = (uint32_t)dq; ep[3] = (uint32_t)(dq >> 32);
    ep[4] = (uint32_t)(type == 7 ? 8 : 1024) | ((uint32_t)(type == 7 ? mps : 0) << 16);
    return x_cmd((uint64_t)(uintptr_t)ic, 0, (12u << 10) | ((uint32_t)d->slot << 24));
}

/* ---------------------------------------------------------------- mass storage (bulk-only + SCSI) */
static int bulk(UDev *d, int dci, Ring *r, void *buf, uint32_t len) {
    d->xfer_done = 0;
    ring_put(r, (uint64_t)(uintptr_t)buf, len, (1u << 10) | (1u << 5));
    doorbell(d->slot, dci);
    if (!wait_flag(&d->xfer_done)) return -1;
    return (d->xfer_cc == 1 || d->xfer_cc == 13) ? (int)(len - d->xfer_left) : -1;
}
static uint8_t *msd_io, *msd_bounce;
static int scsi(UDev *d, const uint8_t *cb, int cbl, void *data, uint32_t len, int in) {
    uint8_t *cbw = msd_io; for (int i = 0; i < 31; i++) cbw[i] = 0;
    cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
    uint32_t tag = ++d->tag; kmemcpy(cbw + 4, &tag, 4); kmemcpy(cbw + 8, &len, 4);
    cbw[12] = in ? 0x80 : 0; cbw[14] = (uint8_t)cbl; kmemcpy(cbw + 15, cb, (uint32_t)cbl);
    if (bulk(d, d->bout_dci, &d->bout, cbw, 31) < 0) return 0;
    if (len) { if (bulk(d, in ? d->bin_dci : d->bout_dci, in ? &d->in : &d->bout, data, len) < 0) return 0; }
    uint8_t *csw = msd_io + 64;
    if (bulk(d, d->bin_dci, &d->in, csw, 13) < 13) return 0;
    return csw[0] == 'U' && csw[3] == 'S' && csw[12] == 0;
}
static int usb_disk_read(uint32_t lba, uint8_t *buf, int count) {
    if (!usb_msd) return 0;
    if (!msd_bounce) msd_bounce = kmalloc_a(64 * 512, 64);
    while (count > 0) {
        int n = count > 64 ? 64 : count;
        uint8_t cb[10] = { 0x28, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba, 0, (uint8_t)(n >> 8), (uint8_t)n, 0 };
        if (!scsi(usb_msd, cb, 10, msd_bounce, (uint32_t)n * 512, 1)) return 0;
        kmemcpy(buf, msd_bounce, (uint32_t)n * 512);
        buf += n * 512; lba += (uint32_t)n; count -= n;
    }
    return 1;
}
/* SCSI WRITE(10): same 64-sector bounce buffer as the read path, data direction host -> device */
static int usb_disk_write(uint32_t lba, uint8_t *buf, int count) {
    if (!usb_msd) return 0;
    if (!msd_bounce) msd_bounce = kmalloc_a(64 * 512, 64);
    while (count > 0) {
        int n = count > 64 ? 64 : count;
        uint8_t cb[10] = { 0x2A, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba, 0, (uint8_t)(n >> 8), (uint8_t)n, 0 };
        kmemcpy(msd_bounce, buf, (uint32_t)n * 512);
        if (!scsi(usb_msd, cb, 10, msd_bounce, (uint32_t)n * 512, 0)) return 0;
        buf += n * 512; lba += (uint32_t)n; count -= n;
    }
    return 1;
}

/* ---------------------------------------------------------------- one device: address, descriptors, set up */
static void usb_device(int port, int speed) {
    int di = -1; for (int i = 0; i < 8; i++) if (!udev[i].used) { di = i; break; }
    if (di < 0 || !x_cmd(0, 0, 9u << 10)) return;                                     /* Enable Slot */
    UDev *d = &udev[di]; d->used = 1; d->slot = (int)x_slot_done; d->port = port; d->speed = speed;
    d->ictx = kmalloc_a((uint32_t)(33 * x_csz), 64); d->octx = kmalloc_a((uint32_t)(32 * x_csz), 64);
    dcbaa[d->slot] = (uint64_t)(uintptr_t)d->octx;
    ring_init(&d->ep0, RING_N);
    uint32_t *icc = (uint32_t *)ctx(d->ictx, 0); icc[1] = 3;
    uint32_t *sl = (uint32_t *)ctx(d->ictx, 1); sl[0] = ((uint32_t)speed << 20) | (1u << 27); sl[1] = (uint32_t)port << 16;
    int mps = speed == 4 ? 512 : speed == 3 ? 64 : 8;
    uint32_t *ep = (uint32_t *)ctx(d->ictx, 2);
    ep[1] = (3u << 1) | (4u << 3) | ((uint32_t)mps << 16);
    uint64_t dq = (uint64_t)(uintptr_t)d->ep0.base | 1; ep[2] = (uint32_t)dq; ep[3] = (uint32_t)(dq >> 32); ep[4] = 8;
    if (!x_cmd((uint64_t)(uintptr_t)d->ictx, 0, (11u << 10) | ((uint32_t)d->slot << 24))) { dbg("usb: address failed\n"); d->used = 0; return; }
    uint8_t *buf = kmalloc_a(512, 64);
    if (!usb_ctrl(d, 0x80, 6, 0x0100, 0, buf, 18)) { dbg("usb: no device descriptor\n"); return; }
    uint16_t vid = (uint16_t)(buf[8] | (buf[9] << 8)), pid = (uint16_t)(buf[10] | (buf[11] << 8));
    if (!usb_ctrl(d, 0x80, 6, 0x0200, 0, buf, 9)) return;
    uint16_t tot = (uint16_t)(buf[2] | (buf[3] << 8)); if (tot > 512) tot = 512;
    if (!usb_ctrl(d, 0x80, 6, 0x0200, 0, buf, tot)) return;
    uint8_t cfg = buf[5];
    int icls = -1, isub = 0, iproto = 0, inum = 0; int ein = 0, eout = 0, eint = 0, mps_in = 0, mps_out = 0, mps_int = 0, ivl = 0;
    for (int o = 0; o + 2 <= tot && buf[o]; o += buf[o]) {
        if (buf[o + 1] == 4 && icls < 0) { inum = buf[o + 2]; icls = buf[o + 5]; isub = buf[o + 6]; iproto = buf[o + 7]; }
        else if (buf[o + 1] == 5 && icls >= 0) {
            uint8_t a = buf[o + 2], at = buf[o + 3] & 3; int m = buf[o + 4] | ((buf[o + 5] & 7) << 8);
            if (at == 3 && (a & 0x80) && !eint) { eint = a & 15; mps_int = m; ivl = buf[o + 6]; }
            if (at == 2 && (a & 0x80) && !ein) { ein = a & 15; mps_in = m; }
            if (at == 2 && !(a & 0x80) && !eout) { eout = a & 15; mps_out = m; }
        }
    }
    usb_ctrl(d, 0x00, 9, cfg, 0, 0, 0);                                                    /* SET_CONFIGURATION */
    char vb[12]; num_str(vid, vb); char pb[12]; num_str(pid, pb);
    if (icls == 3 && eint && (iproto == 1 || iproto == 2)) {                           /* HID keyboard / mouse */
        d->kind = iproto; d->in_dci = eint * 2 + 1; d->in_mps = mps_int > 8 ? 8 : mps_int;
        usb_ctrl(d, 0x21, 0x0B, 0, (uint16_t)inum, 0, 0);                                    /* SET_PROTOCOL: boot */
        usb_ctrl(d, 0x21, 0x0A, 0, (uint16_t)inum, 0, 0);                                    /* SET_IDLE */
        int iv = speed >= 3 ? (ivl ? ivl - 1 : 0) : 6;                                   /* ~8 ms polling */
        if (ep_add(d, d->in_dci, 7, mps_int, iv, &d->in)) {
            d->ibuf = kmalloc_a(64, 64);
            ring_put(&d->in, (uint64_t)(uintptr_t)d->ibuf, (uint32_t)d->in_mps, (1u << 10) | (1u << 5) | (1u << 2));
            doorbell(d->slot, d->in_dci);
            scpy(d->name, iproto == 1 ? "USB keyboard" : "USB mouse", 40);
        }
    } else if (icls == 8 && isub == 6 && iproto == 0x50 && ein && eout) {               /* mass storage, bulk-only */
        d->kind = 3; d->bin_dci = ein * 2 + 1; d->bout_dci = eout * 2;
        if (ep_add(d, d->bin_dci, 6, mps_in, 0, &d->in) && ep_add(d, d->bout_dci, 2, mps_out, 0, &d->bout)) {
            if (!msd_io) msd_io = kmalloc_a(512, 64);
            uint8_t inq[6] = { 0x12, 0, 0, 0, 36, 0 }, cap[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, tur[6] = { 0, 0, 0, 0, 0, 0 };
            uint8_t *r = kmalloc_a(64, 64);
            scsi(d, inq, 6, r, 36, 1);
            for (int t = 0; t < 3 && !scsi(d, tur, 6, 0, 0, 0); t++) ;
            if (scsi(d, cap, 10, r, 8, 1)) {
                usb_msd_blocks = ((uint32_t)r[0] << 24 | (uint32_t)r[1] << 16 | (uint32_t)r[2] << 8 | r[3]) + 1;
                usb_msd_bsize = (uint32_t)r[4] << 24 | (uint32_t)r[5] << 16 | (uint32_t)r[6] << 8 | r[7];
                if (usb_msd_bsize == 512) usb_msd = d;
            }
            scpy(d->name, "USB storage", 40);
        }
    } else { scpy(d->name, "USB device (no driver yet)", 40); }
    usb_ndev++;
    char line[64]; scpy(line, d->name, 64); scat(line, "  "); scat(line, vb); scat(line, ":"); scat(line, pb);
    scpy(usb_log[(usb_ndev - 1) & 7], line, 64);
    dbg("usb: "); dbg(line); dbg("\n");
}

/* ---------------------------------------------------------------- controller */
static void usb_init(void) {
    for (int bus = 0; bus < 4 && !x_ok; bus++) for (int dev = 0; dev < 32 && !x_ok; dev++) for (int fn = 0; fn < 8; fn++) {
        uint32_t id = pci_read(bus, dev, fn, 0); if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }
        uint32_t cls = pci_read(bus, dev, fn, 8);
        if ((cls >> 8) != 0x0C0330) continue;                                          /* serial bus / USB / xHCI */
        uint64_t bar = pci_read(bus, dev, fn, 0x10) & ~0xFull;
        if ((pci_read(bus, dev, fn, 0x10) & 6) == 4) bar |= (uint64_t)pci_read(bus, dev, fn, 0x14) << 32;
        if (!bar || bar >= 0x100000000ull) { dbg("usb: controller memory above 4 GB (not supported yet)\n"); return; }
        pci_write(bus, dev, fn, 4, pci_read(bus, dev, fn, 4) | 6);                     /* memory + bus master */
        xb = (volatile uint8_t *)(uintptr_t)bar; x_ok = 1; break;
    }
    if (!x_ok) { dbg("usb: no xHCI controller\n"); return; }
    x_ok = 0;
    volatile uint32_t *cap = (volatile uint32_t *)xb;
    uint32_t caplen = xb[0], hcs1 = cap[1], hcs2 = cap[2], hcc1 = cap[4];
    xop = (volatile uint32_t *)(xb + caplen); xrt = (volatile uint32_t *)(xb + (cap[6] & ~0x1Fu)); xdb = (volatile uint32_t *)(xb + (cap[5] & ~3u));
    x_ports = (int)(hcs1 >> 24); x_slots = (int)(hcs1 & 0xFF); if (x_slots > 16) x_slots = 16;
    x_csz = (hcc1 & 4) ? 64 : 32;
    if (x_r(xop, 0) & 1) { x_w(xop, 0, x_r(xop, 0) & ~1u); for (uint32_t t0 = ticks; !(x_r(xop, 4) & 1) && ticks - t0 < 50;) ; }
    x_w(xop, 0, 2);                                                                    /* reset */
    for (uint32_t t0 = ticks; (x_r(xop, 0) & 2 || x_r(xop, 4) & (1u << 11)) && ticks - t0 < 100;) ;
    x_w(xop, 0x38, (uint32_t)x_slots);
    dcbaa = kmalloc_a(256 * 8, 64);
    uint32_t nsp = ((hcs2 >> 27) & 31) | (((hcs2 >> 21) & 31) << 5);
    if (nsp) { uint64_t *sp = kmalloc_a(nsp * 8, 64); for (uint32_t i = 0; i < nsp; i++) sp[i] = (uint64_t)(uintptr_t)kmalloc_a(4096, 4096); dcbaa[0] = (uint64_t)(uintptr_t)sp; }
    x_w64(xop, 0x30, (uint64_t)(uintptr_t)dcbaa);
    ring_init(&cmdr, RING_N); x_w64(xop, 0x18, (uint64_t)(uintptr_t)cmdr.base | 1);
    evr = kmalloc_a(256 * 16, 64); ev_deq = 0; ev_cycle = 1;
    uint64_t *erst = kmalloc_a(16, 64); erst[0] = (uint64_t)(uintptr_t)evr; erst[1] = 256;
    x_w(xrt, 0x28, 1); x_w64(xrt, 0x38, (uint64_t)(uintptr_t)evr); x_w64(xrt, 0x30, (uint64_t)(uintptr_t)erst);
    x_w(xop, 0, 1);                                                                    /* run */
    for (uint32_t t0 = ticks; (x_r(xop, 4) & 1) && ticks - t0 < 50;) ;
    x_ok = 1;
    dbgn("usb: xHCI ready, ports ", (uint32_t)x_ports);
    for (uint32_t t0 = ticks; ticks - t0 < 10;) __asm__ volatile("hlt");              /* let devices settle */
    for (int p = 1; p <= x_ports; p++) {
        volatile uint32_t *ps = &xop[(0x400 + 0x10 * (p - 1)) / 4];
        uint32_t v = *ps; if (!(v & 1)) continue;                                      /* nothing plugged in */
        if (!(v & 2)) {                                                                /* USB 2: reset the port to enable it */
            *ps = (v & 0x0E00C3E0u) | (1u << 4);
            for (uint32_t t0 = ticks; !(*ps & (1u << 21)) && ticks - t0 < 50;) __asm__ volatile("pause");
        }
        v = *ps; *ps = (v & 0x0E00C3E0u) | (0x7Fu << 17);                              /* clear change bits */
        if (!(*ps & 2)) continue;
        usb_device(p, (int)((*ps >> 10) & 15));
    }
    xhci_events();
}
static void usb_poll(void) { if (x_ok) xhci_events(); }
static int usb_cmd(char *line) {
    if (!kstreq(line, "lsusb") && !kstreq(line, "usbinfo")) return 0;
    if (!x_ok) { puts("  no USB controller found"); putc(10); return 1; }
    puts("  USB 3 controller (xHCI): "); putu((uint32_t)x_ports); puts(" ports, "); putu((uint32_t)usb_ndev); puts(" device(s)"); putc(10);
    for (int i = 0; i < usb_ndev && i < 8; i++) { puts("    "); puts(usb_log[i]); putc(10); }
    puts("  keyboard reports: "); putu(usb_kbd_reports); puts("   mouse reports: "); putu(usb_mouse_reports); putc(10);
    dbgn("usb: keyboard reports ", usb_kbd_reports); dbgn("usb: mouse reports ", usb_mouse_reports);
    if (usb_msd) { puts("  USB storage: "); putu(usb_msd_blocks / 2048); puts(" MB - try: ls /usb"); putc(10); }
    return 1;
}
