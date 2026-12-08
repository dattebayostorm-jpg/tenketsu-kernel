/*
 * Tenketsu OS networking - written from scratch.
 *   PCI scan -> RTL8139 network card driver -> Ethernet -> ARP -> IPv4 -> ICMP (ping) / UDP (DHCP, DNS) / TCP -> HTTP
 * The browser's own TCP is one connection at a time. Programs get their own sockets (a few TCP clients,
 * UDP for DNS) which the desktop polls; a waiting program sleeps and retries (see linuxfs.c).
 * Included from desktop.c.
 */
static inline void outw(uint16_t p, uint16_t v) { __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(p)); }
static inline void outl(uint16_t p, uint32_t v) { __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint16_t inw(uint16_t p) { uint16_t r; __asm__ volatile("inw %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline uint32_t inl(uint16_t p) { uint32_t r; __asm__ volatile("inl %1, %0" : "=a"(r) : "Nd"(p)); return r; }

static uint32_t pci_read(int bus, int dev, int fn, int off) { outl(0xCF8, 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) | ((uint32_t)off & 0xFC)); return inl(0xCFC); }
static void pci_write(int bus, int dev, int fn, int off, uint32_t v) { outl(0xCF8, 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) | ((uint32_t)off & 0xFC)); outl(0xCFC, v); }

/* ------------------------------------------------------------------ state */
static uint16_t nio;                       /* card I/O base */
static uint8_t mac[6], gwmac[6];
static uint32_t myip, gwip, dnsip, netmask = 0xFFFFFF00u;
static int net_found, net_up;
static char net_err[64];
#define RXSZ 32768
static uint8_t rxbuf[RXSZ + 16 + 2048] __attribute__((aligned(16)));
static uint8_t txb[4][1600] __attribute__((aligned(16)));
static int txi; static uint32_t rxoff;
static uint32_t net_rx, net_tx;            /* packet counters */

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t get16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t csum_add(uint32_t s, const uint8_t *p, int n) { for (int i = 0; i + 1 < n; i += 2) s += get16(p + i); if (n & 1) s += (uint32_t)p[n - 1] << 8; return s; }
static uint16_t csum_fin(uint32_t s) { while (s >> 16) s = (s & 0xFFFF) + (s >> 16); return (uint16_t)~s; }
static void ip_str(uint32_t ip, char *o) { o[0] = 0; for (int i = 3; i >= 0; i--) { char b[4]; num_str((ip >> (i * 8)) & 255, b); scat(o, b); if (i) scat(o, "."); } }

/* ------------------------------------------------------------------ RTL8139 driver */
static int rtl_init(void) {
    for (int bus = 0; bus < 8; bus++) for (int dev = 0; dev < 32; dev++) {
        uint32_t id = pci_read(bus, dev, 0, 0);
        if ((id & 0xFFFF) != 0x10EC || (id >> 16) != 0x8139) continue;
        nio = (uint16_t)(pci_read(bus, dev, 0, 0x10) & ~3u);
        pci_write(bus, dev, 0, 0x04, pci_read(bus, dev, 0, 0x04) | 0x5);   /* I/O space + bus mastering (DMA) */
        outb((uint16_t)(nio + 0x52), 0);                                 /* power on */
        outb((uint16_t)(nio + 0x37), 0x10);                              /* reset */
        for (int t = 0; t < 1000000 && (inb((uint16_t)(nio + 0x37)) & 0x10); t++) ;
        for (int i = 0; i < 6; i++) mac[i] = inb((uint16_t)(nio + i));
        outl((uint16_t)(nio + 0x30), (uint32_t)rxbuf);                    /* receive buffer (physical = virtual here) */
        outw((uint16_t)(nio + 0x3C), 0);                                 /* no interrupts: we poll */
        outl((uint16_t)(nio + 0x44), 0xF | (1 << 7) | (2 << 11));         /* accept broadcast/multicast/us, wrap, 32 KB ring */
        outb((uint16_t)(nio + 0x37), 0x0C);                              /* receiver + transmitter on */
        rxoff = 0;
        return 1;
    }
    return 0;
}
/* ------------------------------------------------------------------ Intel Ethernet (e1000 / e1000e) driver - from scratch
   Intel's gigabit cards share one register layout: memory-mapped registers, a ring of receive descriptors and a
   ring of transmit descriptors in RAM that the card reads and writes by DMA. Polled, like the RTL8139 path.
   Tested in QEMU on the 82540EM (e1000) and 82574L (e1000e). Newer laptop chips (I219) also need PHY wake-up steps. */
static int net_card;                       /* 1 = RTL8139, 2 = Intel e1000 */
static const char *net_card_name = "none";
static volatile uint8_t *e1k;
typedef struct { uint64_t addr; uint16_t len, csum; uint8_t status, err; uint16_t special; } E1kRx;
typedef struct { uint64_t addr; uint16_t len; uint8_t cso, cmd, status, css; uint16_t special; } E1kTx;
#define E1K_NRX 32
#define E1K_NTX 8
static E1kRx e1k_rx[E1K_NRX] __attribute__((aligned(128)));
static E1kTx e1k_tx[E1K_NTX] __attribute__((aligned(128)));
static uint8_t e1k_rxb[E1K_NRX][2048] __attribute__((aligned(16)));
static uint8_t e1k_txb[E1K_NTX][1600] __attribute__((aligned(16)));
static int e1k_rxi, e1k_txi;
static uint32_t e1k_r(int o) { return *(volatile uint32_t *)(e1k + o); }
static void e1k_w(int o, uint32_t v) { *(volatile uint32_t *)(e1k + o) = v; }
static int e1k_known(uint32_t did) {
    static const uint16_t ids[] = { 0x100E, 0x100F, 0x1004, 0x100C, 0x1015, 0x1019, 0x101E, 0x1026, 0x1076, 0x107C, 0x10D3, 0x10F6, 0x150C,
        0x1502, 0x1503, 0x153A, 0x153B, 0x155A, 0x1559, 0x15A0, 0x15A1, 0x15A2, 0x15A3, 0x156F, 0x1570, 0x15B7, 0x15B8, 0x15B9, 0x15BB, 0x15BC,
        0x15BD, 0x15BE, 0x15D6, 0x15D7, 0x15D8, 0x15E3, 0x0D4C, 0x0D4D, 0x0D4E, 0x0D4F, 0x0D53, 0x0D55, 0x15FA, 0x15FB, 0x15FC, 0x15F9, 0x1A1C, 0x1A1D, 0x1A1E, 0x1A1F, 0 };
    for (int i = 0; ids[i]; i++) if (ids[i] == did) return 1;
    return 0;
}
static int e1k_init(void) {
    uint64_t bar = 0;
    for (int bus = 0; bus < 8 && !bar; bus++) for (int dev = 0; dev < 32 && !bar; dev++) {
        uint32_t id = pci_read(bus, dev, 0, 0);
        if ((id & 0xFFFF) != 0x8086 || !e1k_known(id >> 16)) continue;
        uint32_t b0 = pci_read(bus, dev, 0, 0x10);
        if (b0 & 1) continue;                                            /* we need the memory BAR */
        bar = b0 & ~0xFull; if ((b0 & 6) == 4) bar |= (uint64_t)pci_read(bus, dev, 0, 0x14) << 32;
        pci_write(bus, dev, 0, 0x04, pci_read(bus, dev, 0, 0x04) | 0x6);   /* memory space + bus mastering (DMA) */
    }
    if (!bar || bar >= 0x100000000ull) return 0;
    e1k = (volatile uint8_t *)(uintptr_t)bar;
    e1k_w(0x00D8, 0xFFFFFFFF);                                           /* mask all interrupts: we poll */
    e1k_w(0x0000, e1k_r(0x0000) | (1u << 26));                           /* reset */
    for (uint32_t t0 = ticks; (e1k_r(0x0000) & (1u << 26)) && ticks - t0 < 50;) __asm__ volatile("pause");
    for (uint32_t t0 = ticks; ticks - t0 < 2;) __asm__ volatile("pause");
    e1k_w(0x00D8, 0xFFFFFFFF); (void)e1k_r(0x00C0);
    e1k_w(0x0000, (e1k_r(0x0000) | (1u << 6) | (1u << 5)) & ~((1u << 3) | (1u << 31) | (1u << 7)));   /* link up, auto speed */
    uint32_t ral = e1k_r(0x5400), rah = e1k_r(0x5404);
    if (!(rah & (1u << 31))) {                                           /* no address loaded: read it from the EEPROM */
        uint16_t w[3];
        for (int i = 0; i < 3; i++) {
            e1k_w(0x0014, 1u | ((uint32_t)i << 8)); uint32_t v = 0;
            for (uint32_t t0 = ticks; !((v = e1k_r(0x0014)) & (1u << 4)) && ticks - t0 < 10;) ;
            w[i] = (uint16_t)(v >> 16);
        }
        ral = w[0] | ((uint32_t)w[1] << 16); rah = w[2] | (1u << 31);
        e1k_w(0x5400, ral); e1k_w(0x5404, rah);
    }
    for (int i = 0; i < 4; i++) mac[i] = (uint8_t)(ral >> (i * 8));
    mac[4] = (uint8_t)rah; mac[5] = (uint8_t)(rah >> 8);
    for (int i = 0; i < 128; i++) e1k_w(0x5200 + i * 4, 0);              /* clear the multicast table */
    for (int i = 0; i < E1K_NRX; i++) { e1k_rx[i].addr = (uint64_t)(uintptr_t)e1k_rxb[i]; e1k_rx[i].status = 0; }
    e1k_w(0x2800, (uint32_t)(uintptr_t)e1k_rx); e1k_w(0x2804, 0); e1k_w(0x2808, sizeof(e1k_rx));
    e1k_w(0x2810, 0); e1k_w(0x2818, E1K_NRX - 1); e1k_rxi = 0;
    e1k_w(0x0100, (1u << 1) | (1u << 4) | (1u << 15) | (1u << 26));     /* receive on: multicast, broadcast, 2 KB buffers, strip CRC */
    for (int i = 0; i < E1K_NTX; i++) { e1k_tx[i].addr = 0; e1k_tx[i].cmd = 0; e1k_tx[i].status = 1; }
    e1k_w(0x3800, (uint32_t)(uintptr_t)e1k_tx); e1k_w(0x3804, 0); e1k_w(0x3808, sizeof(e1k_tx));
    e1k_w(0x3810, 0); e1k_w(0x3818, 0); e1k_txi = 0;
    e1k_w(0x0400, (1u << 1) | (1u << 3) | (0x0Fu << 4) | (0x40u << 12)); /* transmit on, pad short frames */
    e1k_w(0x0410, 0x0060200A);
    net_card = 2; net_card_name = "Intel gigabit (e1000)";
    return 1;
}
static void e1k_send(const uint8_t *f, int n) {
    E1kTx *d = &e1k_tx[e1k_txi];
    for (uint32_t t0 = ticks; !(d->status & 1) && ticks - t0 < 20;) __asm__ volatile("pause");   /* wait: slot free */
    d->addr = (uint64_t)(uintptr_t)f; d->len = (uint16_t)n; d->cso = 0; d->css = 0; d->special = 0; d->status = 0;
    d->cmd = 1 | 2 | 8;                                                  /* end of packet, insert CRC, report status */
    e1k_txi = (e1k_txi + 1) % E1K_NTX;
    __asm__ volatile("" ::: "memory");
    e1k_w(0x3818, (uint32_t)e1k_txi);
}
static void net_card_off(void) {
    if (net_card == 2) { e1k_w(0x0100, 0); e1k_w(0x0400, 0); }
    else outb((uint16_t)(nio + 0x37), 0);
}
static void eth_send(const uint8_t *dst, uint32_t type, const uint8_t *data, int len) {
    if (!net_found || len > 1500) return;
    if (net_card == 2) {
        E1kTx *d = &e1k_tx[e1k_txi];
        for (uint32_t t0 = ticks; !(d->status & 1) && ticks - t0 < 20;) __asm__ volatile("pause");   /* slot (and its buffer) free */
        uint8_t *f = e1k_txb[e1k_txi];
        kmemcpy(f, dst, 6); kmemcpy(f + 6, mac, 6); put16(f + 12, type); kmemcpy(f + 14, data, (uint32_t)len);
        int n = len + 14; while (n < 60) f[n++] = 0;
        e1k_send(f, n); net_tx++;
        return;
    }
    uint8_t *f = txb[txi];
    for (int t = 0; t < 200000; t++) { uint32_t s = inl((uint16_t)(nio + 0x10 + txi * 4)); if (s & (1 << 13)) break; }   /* wait: slot free */
    kmemcpy(f, dst, 6); kmemcpy(f + 6, mac, 6); put16(f + 12, type); kmemcpy(f + 14, data, (uint32_t)len);
    int n = len + 14; while (n < 60) f[n++] = 0;
    outl((uint16_t)(nio + 0x20 + txi * 4), (uint32_t)f);
    outl((uint16_t)(nio + 0x10 + txi * 4), (uint32_t)n);
    txi = (txi + 1) & 3; net_tx++;
}

/* ------------------------------------------------------------------ ARP */
static struct { uint32_t ip; uint8_t mac[6]; } arpc[8]; static int arpn;
static const uint8_t BCAST[6] = { 255, 255, 255, 255, 255, 255 };
static void arp_learn(uint32_t ip, const uint8_t *m) {
    for (int i = 0; i < arpn; i++) if (arpc[i].ip == ip) { kmemcpy(arpc[i].mac, m, 6); return; }
    int i = arpn < 8 ? arpn++ : 7; arpc[i].ip = ip; kmemcpy(arpc[i].mac, m, 6);
}
static void arp_send(int op, const uint8_t *tmac, uint32_t tip) {
    uint8_t p[28];
    put16(p, 1); put16(p + 2, 0x0800); p[4] = 6; p[5] = 4; put16(p + 6, (uint32_t)op);
    kmemcpy(p + 8, mac, 6); put32(p + 14, myip); kmemcpy(p + 18, tmac, 6); put32(p + 24, tip);
    eth_send(op == 1 ? BCAST : tmac, 0x0806, p, 28);
}
static void net_poll(void);
static int arp_lookup(uint32_t ip, uint8_t *out) {
    if (ip == 0xFFFFFFFFu) { kmemcpy(out, BCAST, 6); return 1; }
    uint32_t hop = ((ip & netmask) == (myip & netmask)) ? ip : gwip;
    for (int tries = 0; tries < 3; tries++) {
        for (int i = 0; i < arpn; i++) if (arpc[i].ip == hop) { kmemcpy(out, arpc[i].mac, 6); return 1; }
        static const uint8_t Z6[6] = { 0 }; arp_send(1, Z6, hop);
        uint32_t t0 = ticks; while (ticks - t0 < 50) { net_poll(); for (int i = 0; i < arpn; i++) if (arpc[i].ip == hop) { kmemcpy(out, arpc[i].mac, 6); return 1; } }
    }
    return 0;
}

/* ------------------------------------------------------------------ IPv4 / UDP / ICMP */
static uint16_t ipid = 1;
static uint8_t pkt[1600];
static int ip_send(uint32_t dst, int proto, const uint8_t *data, int len) {
    uint8_t m[6]; if (!arp_lookup(dst, m)) return 0;
    uint8_t *h = pkt;
    h[0] = 0x45; h[1] = 0; put16(h + 2, (uint32_t)(20 + len)); put16(h + 4, ipid++); put16(h + 6, 0x4000); h[8] = 64; h[9] = (uint8_t)proto;
    put16(h + 10, 0); put32(h + 12, myip); put32(h + 16, dst); put16(h + 10, csum_fin(csum_add(0, h, 20)));
    kmemcpy(h + 20, data, (uint32_t)len);
    eth_send(m, 0x0800, h, 20 + len);
    return 1;
}
static uint8_t ubuf[1600];
static void udp_send(uint32_t dst, int sport, int dport, const uint8_t *data, int len) {
    put16(ubuf, (uint32_t)sport); put16(ubuf + 2, (uint32_t)dport); put16(ubuf + 4, (uint32_t)(8 + len)); put16(ubuf + 6, 0);
    kmemcpy(ubuf + 8, data, (uint32_t)len);
    ip_send(dst, 17, ubuf, 8 + len);
}
static volatile int ping_ok; static uint16_t ping_seq;
static void ping_send(uint32_t dst) {
    uint8_t p[40]; p[0] = 8; p[1] = 0; put16(p + 2, 0); put16(p + 4, 0x7E57); put16(p + 6, ++ping_seq);
    for (int i = 8; i < 40; i++) p[i] = (uint8_t)('a' + i % 26);
    put16(p + 2, csum_fin(csum_add(0, p, 40))); ping_ok = 0; ip_send(dst, 1, p, 40);
}

/* ------------------------------------------------------------------ DHCP + DNS (UDP handlers) */
static uint32_t dhcp_xid, dhcp_offer, dhcp_server; static int dhcp_state;
static uint32_t dns_ans; static uint16_t dns_id; static int dns_done;
static void dhcp_send(int type) {
    static uint8_t d[300];
    for (int i = 0; i < 300; i++) d[i] = 0;
    d[0] = 1; d[1] = 1; d[2] = 6; put32(d + 4, dhcp_xid); put16(d + 10, 0x8000); kmemcpy(d + 28, mac, 6);
    put32(d + 236, 0x63825363); int o = 240;
    d[o++] = 53; d[o++] = 1; d[o++] = (uint8_t)type;
    if (type == 3) { d[o++] = 50; d[o++] = 4; put32(d + o, dhcp_offer); o += 4; d[o++] = 54; d[o++] = 4; put32(d + o, dhcp_server); o += 4; }
    d[o++] = 55; d[o++] = 3; d[o++] = 1; d[o++] = 3; d[o++] = 6;
    d[o++] = 255;
    udp_send(0xFFFFFFFFu, 68, 67, d, 300);
}
static void dhcp_recv(const uint8_t *d, int len) {
    if (len < 240 || get32(d + 4) != dhcp_xid) return;
    uint32_t yi = get32(d + 16); int type = 0; uint32_t router = 0, dns = 0, mask = 0, sid = 0;
    for (int o = 240; o < len && d[o] != 255; ) {
        int t = d[o]; if (!t) { o++; continue; } int l = d[o + 1];
        if (t == 53) type = d[o + 2]; else if (t == 3 && l >= 4) router = get32(d + o + 2); else if (t == 6 && l >= 4) dns = get32(d + o + 2);
        else if (t == 1 && l >= 4) mask = get32(d + o + 2); else if (t == 54 && l >= 4) sid = get32(d + o + 2);
        o += 2 + l;
    }
    if (type == 2 && dhcp_state == 1) { dhcp_offer = yi; dhcp_server = sid; dhcp_state = 2; }
    else if (type == 5 && dhcp_state == 2) { myip = yi; if (router) gwip = router; if (dns) dnsip = dns; if (mask) netmask = mask; dhcp_state = 3; }
}
/* a DNS name is labels, or a pointer, or labels that end in a pointer. Stop after the name. */
static int dns_skip_name(const uint8_t *d, int len, int o) {
    int hops = 0;
    while (o < len && hops < 16) {
        if (!d[o]) return o + 1;
        if ((d[o] & 0xC0) == 0xC0) return (o + 2 <= len) ? o + 2 : len;
        int n = d[o]; if (o + 1 + n > len) return len;
        o += 1 + n; hops++;
    }
    return o;
}
static void dns_recv(const uint8_t *d, int len) {
    if (len < 12 || get16(d) != dns_id) return;
    int qd = (int)get16(d + 4), an = (int)get16(d + 6), o = 12;
    for (int q = 0; q < qd; q++) { o = dns_skip_name(d, len, o); o += 4; }   /* type + class follow the name */
    for (int a = 0; a < an && o + 10 < len; a++) {
        o = dns_skip_name(d, len, o);
        if (o + 10 > len) break;
        int type = (int)get16(d + o), rl = (int)get16(d + o + 8); o += 10;
        if (o + rl > len) break;
        if (type == 1 && rl == 4) { dns_ans = get32(d + o); dns_done = 1; return; }   /* skip a CNAME and take the address */
        o += rl;
    }
    dns_done = -1;
}

/* ------------------------------------------------------------------ TCP (one connection) */
enum { T_CLOSED, T_SYN, T_EST, T_DONE, T_RESET };
static int tst; static uint32_t t_rip; static int t_rport, t_lport = 40000;
static uint32_t snd_nxt, rcv_nxt;
static uint8_t *tbuf_in; static uint32_t tin_len, tin_cap;
static uint8_t tseg[1600];
static void sock_tcp_input(uint32_t src, const uint8_t *t, int len);   /* program sockets, defined below */
static void sock_udp_input(uint32_t src, int sport, int dport, const uint8_t *data, int len);
static void tcp_send(int flags, const uint8_t *data, int len) {
    uint8_t *t = tseg;
    put16(t, (uint32_t)t_lport); put16(t + 2, (uint32_t)t_rport); put32(t + 4, snd_nxt); put32(t + 8, rcv_nxt);
    t[12] = 5 << 4; t[13] = (uint8_t)flags; put16(t + 14, 65535); put16(t + 16, 0); put16(t + 18, 0);
    if (len) kmemcpy(t + 20, data, (uint32_t)len);
    uint8_t ph[12]; put32(ph, myip); put32(ph + 4, t_rip); ph[8] = 0; ph[9] = 6; put16(ph + 10, (uint32_t)(20 + len));
    put16(t + 16, csum_fin(csum_add(csum_add(0, ph, 12), t, 20 + len)));
    ip_send(t_rip, 6, t, 20 + len);
}
#define TF_FIN 1
#define TF_SYN 2
#define TF_RST 4
#define TF_PSH 8
#define TF_ACK 16
static void tcp_recv(uint32_t src, const uint8_t *t, int len) {
    if (src != t_rip || (int)get16(t) != t_rport || (int)get16(t + 2) != t_lport || tst == T_CLOSED) {
        sock_tcp_input(src, t, len);                                 /* not the browser's connection: a program's socket */
        return;
    }
    int hl = (t[12] >> 4) * 4, fl = t[13]; uint32_t seq = get32(t + 4), ack = get32(t + 8);
    const uint8_t *data = t + hl; int dl = len - hl; if (dl < 0) return;
    if (fl & TF_RST) { tst = T_RESET; return; }
    if (tst == T_SYN) {
        if ((fl & TF_SYN) && (fl & TF_ACK)) { rcv_nxt = seq + 1; snd_nxt = ack; tst = T_EST; tcp_send(TF_ACK, 0, 0); }
        return;
    }
    if (tst != T_EST) return;
    if (dl > 0) {
        if (seq == rcv_nxt) {
            uint32_t n = (uint32_t)dl; if (tin_len + n > tin_cap) n = tin_cap - tin_len;
            kmemcpy(tbuf_in + tin_len, data, n); tin_len += n; rcv_nxt += (uint32_t)dl;
        }
        tcp_send(TF_ACK, 0, 0);
    }
    if ((fl & TF_FIN) && seq + (uint32_t)dl == rcv_nxt) { rcv_nxt++; tcp_send(TF_ACK | TF_FIN, 0, 0); snd_nxt++; tst = T_DONE; }
}

/* ------------------------------------------------------------------ receive path */
static void ip_recv(const uint8_t *p, int len) {
    if (len < 20 || (p[0] >> 4) != 4) return;
    int hl = (p[0] & 15) * 4, tl = (int)get16(p + 2); if (tl < len) len = tl;
    uint32_t src = get32(p + 12), dst = get32(p + 16); int proto = p[9];
    if (myip && dst != myip && dst != 0xFFFFFFFFu) return;
    const uint8_t *d = p + hl; int dl = len - hl; if (dl < 0) return;
    if (proto == 1) { if (dl >= 8 && d[0] == 0) ping_ok = 1; else if (dl >= 8 && d[0] == 8 && myip) { static uint8_t r[1500]; if (dl > 1400) dl = 1400; kmemcpy(r, d, (uint32_t)dl); r[0] = 0; put16(r + 2, 0); put16(r + 2, csum_fin(csum_add(0, r, dl))); ip_send(src, 1, r, dl); } }
    else if (proto == 17 && dl >= 8) {
        int sport = (int)get16(d), dport = (int)get16(d + 2), ul = (int)get16(d + 4) - 8;
        if (ul > dl - 8) ul = dl - 8; if (ul < 0) ul = 0;
        if (dport == 68) dhcp_recv(d + 8, ul);
        else if (dport == 5353 || dport == 53000) dns_recv(d + 8, ul);   /* the kernel's own DNS, source port 53000 */
        else sock_udp_input(src, sport, dport, d + 8, ul);
    } else if (proto == 6 && dl >= 20) tcp_recv(src, d, dl);
}
static void net_frame(const uint8_t *f, int fl) {
    net_rx++;
    uint32_t type = get16(f + 12);
    if (type == 0x0806 && fl >= 42) {
        const uint8_t *a = f + 14; uint32_t sip = get32(a + 14), tip = get32(a + 24);
        arp_learn(sip, a + 8);
        if (get16(a + 6) == 1 && myip && tip == myip) arp_send(2, a + 8, sip);
    } else if (type == 0x0800) ip_recv(f + 14, fl - 14);
}
static void net_poll(void) {
    if (!net_found) return;
    if (net_card == 2) {
        for (int guard = 0; guard < 64; guard++) {
            E1kRx *d = &e1k_rx[e1k_rxi];
            if (!(d->status & 1)) break;                              /* descriptor done? */
            if ((d->status & 2) && !d->err && d->len >= 14) net_frame(e1k_rxb[e1k_rxi], d->len);
            d->status = 0;
            e1k_w(0x2818, (uint32_t)e1k_rxi);                         /* give it back to the card */
            e1k_rxi = (e1k_rxi + 1) % E1K_NRX;
        }
        return;
    }
    for (int guard = 0; guard < 64; guard++) {
        if (inb((uint16_t)(nio + 0x37)) & 1) break;                  /* receive buffer empty */
        uint8_t *h = rxbuf + rxoff;
        uint32_t status = (uint32_t)h[0] | ((uint32_t)h[1] << 8), len = (uint32_t)h[2] | ((uint32_t)h[3] << 8);
        if (!(status & 1) || len < 18 || len > 1600) {               /* bad frame: resync the ring */
            outb((uint16_t)(nio + 0x37), 0x04); outb((uint16_t)(nio + 0x37), 0x0C); outl((uint16_t)(nio + 0x44), 0xF | (1 << 7) | (2 << 11)); rxoff = 0; outw((uint16_t)(nio + 0x38), (uint16_t)(0 - 16)); break;
        }
        net_frame(h + 4, (int)len - 4);
        rxoff = (rxoff + len + 4 + 3) & ~3u; rxoff %= RXSZ;
        outw((uint16_t)(nio + 0x38), (uint16_t)(rxoff - 16));
        outw((uint16_t)(nio + 0x3E), inw((uint16_t)(nio + 0x3E)));
    }
}

/* ------------------------------------------------------------------ connection log (shown in the Security app) */
#define NLOG 24
static char nlog[NLOG][72]; static uint32_t nlog_t[NLOG]; static int nlog_n;
static void net_log(const char *a, const char *b) {
    int i = nlog_n < NLOG ? nlog_n++ : NLOG - 1;
    if (nlog_n >= NLOG && i == NLOG - 1) { for (int k = 1; k < NLOG; k++) { scpy(nlog[k - 1], nlog[k], 72); nlog_t[k - 1] = nlog_t[k]; } }
    scpy(nlog[i], a, 72); scat(nlog[i], b); nlog_t[i] = ticks;
}

/* ------------------------------------------------------------------ high level */
static void dbg(const char *s);
static void net_init(void) {
    net_found = rtl_init(); if (net_found) { net_card = 1; net_card_name = "Realtek RTL8139"; }
    if (!net_found) net_found = e1k_init();
    if (!net_found) { scpy(net_err, "no network card found", 64); return; }
    myip = 0; dhcp_xid = 0x7E000000u ^ (ticks * 2654435761u); dhcp_state = 1;
    for (int tries = 0; tries < 3 && dhcp_state != 3; tries++) {
        dhcp_state = 1; dhcp_send(1);
        uint32_t t0 = ticks; while (ticks - t0 < 100 && dhcp_state < 2) net_poll();
        if (dhcp_state == 2) { dhcp_send(3); t0 = ticks; while (ticks - t0 < 100 && dhcp_state < 3) net_poll(); }
    }
    if (dhcp_state != 3) { myip = 0x0A00020F; gwip = 0x0A000202; dnsip = 0x0A000203; }   /* QEMU defaults */
    if (!gwip) gwip = 0x0A000202; if (!dnsip) dnsip = 0x0A000203;
    net_up = 1;
    { char b[24]; ip_str(myip, b); net_log("network on, address ", b); dbg("net: card "); dbg(net_card_name); dbg(", address "); dbg(b); dbg(dhcp_state == 3 ? " (from DHCP)\n" : " (fallback)\n"); }
}
static uint32_t parse_ip(const char *s) {
    uint32_t ip = 0; for (int k = 0; k < 4; k++) { int v = 0, n = 0; while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); n++; } if (!n || v > 255) return 0; ip = (ip << 8) | (uint32_t)v; if (k < 3) { if (*s != '.') return 0; s++; } } return *s ? 0 : ip;
}
static uint32_t dns_resolve(const char *name) {
    uint32_t ip = parse_ip(name); if (ip) return ip;
    if (!net_up) return 0;
    static uint8_t q[300]; int o = 12;
    dns_id = (uint16_t)(ticks * 7 + 1); for (int i = 0; i < 12; i++) q[i] = 0; put16(q, dns_id); put16(q + 2, 0x0100); put16(q + 4, 1);
    const char *p = name;
    while (*p && o < 270) { int k = 0; while (p[k] && p[k] != '.') k++; q[o++] = (uint8_t)k; for (int i = 0; i < k; i++) q[o++] = (uint8_t)p[i]; p += k; if (*p == '.') p++; }
    q[o++] = 0; put16(q + o, 1); put16(q + o + 2, 1); o += 4;
    for (int tries = 0; tries < 3; tries++) {
        dns_done = 0; udp_send(dnsip, 53000, 53, q, o);
        uint32_t t0 = ticks; while (ticks - t0 < 150 && !dns_done) net_poll();
        if (dns_done == 1) { char b[24]; ip_str(dns_ans, b); char t[72]; scpy(t, "DNS lookup  ", 72); scat(t, name); scat(t, " -> "); net_log(t, b); return dns_ans; }
        if (dns_done == -1) return 0;
    }
    return 0;
}
/* blocking HTTP GET into buf. returns body offset (>=0) or -1, status in *code, total length in *outlen */
static int tcp_get(uint32_t ip, int port, const char *req, uint8_t *buf, uint32_t cap, uint32_t *outlen) {
    { char b[24], t[72]; ip_str(ip, b); scpy(t, "connect  ", 72); scat(t, b); scat(t, " port "); char pn[8]; num_str((uint32_t)port, pn); scat(t, pn); net_log(t, ""); }
    t_rip = ip; t_rport = port; t_lport = 40000 + (int)(ticks % 20000); tbuf_in = buf; tin_len = 0; tin_cap = cap;
    snd_nxt = ticks * 2654435761u; rcv_nxt = 0; tst = T_SYN;
    for (int tries = 0; tries < 3 && tst == T_SYN; tries++) { tcp_send(TF_SYN, 0, 0); uint32_t t0 = ticks; while (ticks - t0 < 150 && tst == T_SYN) net_poll(); }
    if (tst != T_EST) { tst = T_CLOSED; return -1; }
    int rl = (int)kstrlen(req); tcp_send(TF_PSH | TF_ACK, (const uint8_t *)req, rl); snd_nxt += (uint32_t)rl;
    uint32_t t0 = ticks, last = 0;
    while (tst == T_EST && ticks - t0 < 1500) { net_poll(); if (tin_len != last) { last = tin_len; t0 = ticks; } if (tin_len >= cap) break; }
    if (tst == T_EST) tcp_send(TF_RST | TF_ACK, 0, 0);
    tst = T_CLOSED; *outlen = tin_len;
    return 0;
}

/* ------------------------------------------------------------------ streaming TCP (used by TLS) */
static int tcp_open(uint32_t ip, int port, uint8_t *buf, uint32_t cap) {
    { char b[24], t[72]; ip_str(ip, b); scpy(t, "connect  ", 72); scat(t, b); scat(t, " port "); char pn[8]; num_str((uint32_t)port, pn); scat(t, pn); net_log(t, ""); }
    t_rip = ip; t_rport = port; t_lport = 40000 + (int)(ticks % 20000); tbuf_in = buf; tin_len = 0; tin_cap = cap;
    snd_nxt = ticks * 2654435761u; rcv_nxt = 0; tst = T_SYN;
    for (int tries = 0; tries < 3 && tst == T_SYN; tries++) { tcp_send(TF_SYN, 0, 0); uint32_t t0 = ticks; while (ticks - t0 < 150 && tst == T_SYN) net_poll(); }
    if (tst != T_EST) { tst = T_CLOSED; return 0; }
    return 1;
}
static void tcp_write(const uint8_t *d, int n) {
    while (n > 0 && tst == T_EST) { int k = n > 1400 ? 1400 : n; tcp_send(TF_PSH | TF_ACK, d, k); snd_nxt += (uint32_t)k; d += k; n -= k; net_poll(); }
}
static void tcp_close(void) { if (tst == T_EST) tcp_send(TF_RST | TF_ACK, 0, 0); tst = T_CLOSED; }
/* serial port debug log (COM1) - CI captures it */
static void ser_putc(char c) { for (int i = 0; i < 100000 && !(inb(0x3FD) & 0x20); i++) ; outb(0x3F8, (uint8_t)c); }
static void dbg(const char *s) { while (*s) ser_putc(*s++); }
static void dbgn(const char *s, uint32_t v) { dbg(s); char b[12]; num_str(v, b); dbg(b); dbg("\n"); }

/* ------------------------------------------------------------------ sockets for programs
 * A handful of TCP clients and UDP sockets, separate from the browser's one connection above.
 * The desktop calls sock_tick() every frame (that is where the card is polled). A program that
 * must wait goes to sleep and runs the same system call again; it never spins inside the call.
 */
static void wake_blocked(void);
#define NSOCK 8
#define SOCKRX 8192
#define UDPN 4
#define UDPSZ 1232                                       /* glibc's usual EDNS size; a DNS answer has to fit in one datagram */
enum { SK_STREAM = 1, SK_DGRAM = 2 };
enum { SS_NONE, SS_SYN, SS_CONN, SS_LISTEN, SS_FAIL };
typedef struct {
    uint8_t used, type, state, fin_recv, fin_sent, bound;
    int refs, err, rcv_ticks;
    uint32_t lip, rip, snd_nxt, rcv_nxt, syn_time, wait_t;
    int lport, rport, syn_tries, un, ur, qn;
    uint8_t rx[SOCKRX];
    uint32_t rx_len;
    uint8_t uq[UDPN][UDPSZ];
    uint16_t ulen[UDPN], uport[UDPN];
    uint32_t uip[UDPN];
    int q[4];
} Sock;
static Sock socks[NSOCK];
static int sock_note;                                   /* something a waiting program should look at again */
static int sock_eph_next = 20000;

static void sock_zero(Sock *s) { uint8_t *b = (uint8_t *)s; for (uint32_t i = 0; i < sizeof(Sock); i++) b[i] = 0; }
static int sock_slot(void) {
    for (int i = 0; i < NSOCK; i++) if (!socks[i].used) { sock_zero(&socks[i]); socks[i].used = 1; socks[i].refs = 1; return i; }
    return -105;                                        /* ENOBUFS */
}
static Sock *sock_p(int id) { if (id < 0 || id >= NSOCK || !socks[id].used) return 0; return &socks[id]; }
static int sock_eph(void) {
    for (int t = 0; t < 800; t++) {
        int p = sock_eph_next++; if (sock_eph_next > 39000) sock_eph_next = 20000;
        if (p == 53 || p == 68 || p == 5353 || p == 53000) continue;   /* DNS, DHCP, mDNS, and the kernel resolver's own port */
        int busy = (p == t_lport);
        for (int i = 0; i < NSOCK && !busy; i++) if (socks[i].used && socks[i].lport == p) busy = 1;
        if (!busy) return p;
    }
    return 0;
}
static int sock_port_busy(int port, int except) {
    if (port == t_lport && tst != T_CLOSED) return 1;
    for (int i = 0; i < NSOCK; i++) if (i != except && socks[i].used && socks[i].lport == port) return 1;
    return 0;
}
/* one TCP segment from a program socket. Returns 1 if the card took it. */
static int sock_tcp_send(Sock *s, int flags, const uint8_t *data, int len) {
    if (!net_up || !myip || !s->rip || !s->lport || !s->rport) return 0;
    if (len < 0) len = 0;
    if (len > 1360) len = 1360;
    uint8_t t[1500];
    put16(t, (uint32_t)s->lport); put16(t + 2, (uint32_t)s->rport);
    put32(t + 4, s->snd_nxt); put32(t + 8, s->rcv_nxt);
    t[12] = 5 << 4; t[13] = (uint8_t)flags;
    uint32_t win = SOCKRX - s->rx_len; if (win > 65535) win = 65535;
    put16(t + 14, win); put16(t + 16, 0); put16(t + 18, 0);
    if (len) kmemcpy(t + 20, data, (uint32_t)len);
    uint8_t ph[12]; put32(ph, myip); put32(ph + 4, s->rip); ph[8] = 0; ph[9] = 6; put16(ph + 10, (uint32_t)(20 + len));
    put16(t + 16, csum_fin(csum_add(csum_add(0, ph, 12), t, 20 + len)));
    return ip_send(s->rip, 6, t, 20 + len);
}
static int sock_udp_send(uint32_t dst, int sport, int dport, const uint8_t *data, int len) {
    if (!net_up || !myip || !dst || !sport || !dport) return 0;
    if (len < 0 || len > 1400) return 0;
    uint8_t u[1500];
    put16(u, (uint32_t)sport); put16(u + 2, (uint32_t)dport); put16(u + 4, (uint32_t)(8 + len)); put16(u + 6, 0);
    if (len) kmemcpy(u + 8, data, (uint32_t)len);
    uint8_t ph[12]; put32(ph, myip); put32(ph + 4, dst); ph[8] = 0; ph[9] = 17; put16(ph + 10, (uint32_t)(8 + len));
    uint16_t c = csum_fin(csum_add(csum_add(0, ph, 12), u, 8 + len)); if (!c) c = 0xFFFF;
    put16(u + 6, c);
    if (dport == 53 || sport == 53) dbgn("sock: udp dns out, bytes ", (uint32_t)len);
    return ip_send(dst, 17, u, 8 + len);
}
static int sock_prepare(void) {
    if (!net_up) net_init();
    if (!net_up || !myip) return -101;                   /* ENETUNREACH */
    return 0;
}
static void sock_hold(int id) { Sock *s = sock_p(id); if (s) s->refs++; }
static void sock_release(int id);
static void sock_accept_syn(Sock *lst, uint32_t src, int sport, uint32_t seq) {
    if (lst->qn >= 4) return;
    int id = sock_slot(); if (id < 0) return;
    Sock *c = &socks[id];
    c->type = SK_STREAM; c->state = SS_CONN; c->refs = 1;
    c->lip = myip; c->rip = src; c->lport = lst->lport; c->rport = sport;
    c->rcv_nxt = seq + 1; c->snd_nxt = (ticks * 2654435761u) | 1u;
    if (!sock_tcp_send(c, TF_SYN | TF_ACK, 0, 0)) { c->used = 0; return; }
    c->snd_nxt += 1;
    lst->q[lst->qn++] = id; sock_note = 1;
    dbg("sock: incoming connection\n");
}
static void sock_tcp_input(uint32_t src, const uint8_t *t, int len) {
    if (len < 20) return;
    int hl = (t[12] >> 4) * 4; if (hl < 20 || hl > len) return;
    int sport = (int)get16(t), dport = (int)get16(t + 2), fl = t[13];
    uint32_t seq = get32(t + 4), ack = get32(t + 8);
    const uint8_t *data = t + hl; int dl = len - hl; if (dl < 0) return;
    Sock *s = 0, *lst = 0;
    for (int i = 0; i < NSOCK; i++) {
        Sock *c = &socks[i];
        if (!c->used || c->type != SK_STREAM || c->lport != dport) continue;
        if (c->state == SS_LISTEN) { lst = c; continue; }
        if (c->rip == src && c->rport == sport && (c->state == SS_SYN || c->state == SS_CONN)) { s = c; break; }
    }
    if (!s && lst && (fl & TF_SYN) && !(fl & TF_ACK)) { sock_accept_syn(lst, src, sport, seq); return; }
    if (!s) return;
    if (fl & TF_RST) {
        int was = s->state; s->state = SS_FAIL; s->err = was == SS_SYN ? 111 : 104; sock_note = 1;
        dbg("sock: reset\n"); return;
    }
    if (s->state == SS_SYN) {
        if ((fl & (TF_SYN | TF_ACK)) == (TF_SYN | TF_ACK) && ack == s->snd_nxt + 1) {
            s->rcv_nxt = seq + 1; s->snd_nxt = ack; s->state = SS_CONN;
            sock_tcp_send(s, TF_ACK, 0, 0); sock_note = 1;
            dbg("sock: connected\n");
        }
        return;
    }
    if (s->state != SS_CONN) return;
    if ((fl & TF_SYN) && seq + 1 == s->rcv_nxt) {       /* the server repeated its SYN-ACK: answer again */
        uint32_t save = s->snd_nxt; s->snd_nxt = save - 1; sock_tcp_send(s, TF_SYN | TF_ACK, 0, 0); s->snd_nxt = save; return;
    }
    int fin_ok = 0;
    if (dl > 0 && seq == s->rcv_nxt) {
        if (s->rx_len + (uint32_t)dl <= SOCKRX) {
            kmemcpy(s->rx + s->rx_len, data, (uint32_t)dl);
            s->rx_len += (uint32_t)dl; s->rcv_nxt += (uint32_t)dl; sock_note = 1; fin_ok = 1;
        }
    } else if (dl == 0 || seq + (uint32_t)dl <= s->rcv_nxt) fin_ok = 1;
    if ((fl & TF_FIN) && fin_ok && !s->fin_recv && seq + (uint32_t)dl == s->rcv_nxt) {
        s->rcv_nxt++; s->fin_recv = 1; sock_note = 1;
    }
    sock_tcp_send(s, TF_ACK, 0, 0);
}
static void sock_uq_push(Sock *s, uint32_t ip, int port, const uint8_t *d, int len) {
    if (s->un >= UDPN || len < 0) return;
    if (len > UDPSZ) len = UDPSZ;
    int i = (s->ur + s->un) % UDPN;
    if (len) kmemcpy(s->uq[i], d, (uint32_t)len);
    s->ulen[i] = (uint16_t)len; s->uport[i] = (uint16_t)port; s->uip[i] = ip; s->un++; sock_note = 1;
}
static void sock_udp_input(uint32_t src, int sport, int dport, const uint8_t *data, int len) {
    for (int i = 0; i < NSOCK; i++) {
        Sock *s = &socks[i];
        if (!s->used || s->type != SK_DGRAM || s->lport != dport) continue;
        if (s->rport && (s->rip != src || s->rport != sport)) continue;   /* connected UDP: only that peer */
        if (sport == 53) dbgn("sock: udp dns in, bytes ", (uint32_t)len);
        sock_uq_push(s, src, sport, data, len); return;
    }
}
static int sock_create(int domain, int type, int proto) {
    int ty = type & 0xFF;
    if (domain != 2) return -97;                         /* EAFNOSUPPORT: IPv4 only */
    if (ty != SK_STREAM && ty != SK_DGRAM) return -94;
    if (proto && ty == SK_STREAM && proto != 6) return -93;
    if (proto && ty == SK_DGRAM && proto != 17) return -93;
    int up = sock_prepare(); if (up < 0) return up;
    int id = sock_slot(); if (id < 0) return id;
    socks[id].type = (uint8_t)ty; socks[id].state = SS_NONE;
    dbg(ty == SK_STREAM ? "sock: new tcp\n" : "sock: new udp\n");
    return id;
}
static void sock_release(int id) {
    Sock *s = sock_p(id); if (!s) return;
    if (s->refs > 0) s->refs--;
    if (s->refs > 0) return;
    if (s->type == SK_STREAM && s->state == SS_CONN && !s->fin_sent) { sock_tcp_send(s, TF_FIN | TF_ACK, 0, 0); s->fin_sent = 1; }
    else if (s->type == SK_STREAM && s->state == SS_SYN) sock_tcp_send(s, TF_RST | TF_ACK, 0, 0);
    if (s->state == SS_LISTEN) { for (int i = 0; i < s->qn; i++) { socks[s->q[i]].refs = 1; sock_release(s->q[i]); } }
    s->used = 0;
}
static int sock_bind_ip(int id, uint32_t ip, int port) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (s->bound) return -22;
    if (port < 0 || port > 65535) return -22;
    if (!port) { port = sock_eph(); if (!port) return -105; }
    else if (sock_port_busy(port, id)) return -98;       /* EADDRINUSE */
    s->lip = ip; s->lport = port; s->bound = 1; return 0;
}
static int sock_connect_ip(int id, uint32_t ip, int port) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (port <= 0 || port > 65535 || !ip) return -22;
    if (s->type == SK_DGRAM) {                           /* UDP connect only remembers the peer */
        if (!s->lport) { int p = sock_eph(); if (!p) return -105; s->lport = p; }
        s->rip = ip; s->rport = port; s->state = SS_CONN; s->lip = myip; return 0;
    }
    if (s->state == SS_LISTEN) return -22;
    if (s->state == SS_CONN) return 0;                   /* the call ran again after the handshake finished */
    if (s->state == SS_SYN) return -115;                 /* EINPROGRESS: still waiting */
    if (s->state == SS_FAIL) return -s->err;
    if (!s->lport) { int p = sock_eph(); if (!p) return -105; s->lport = p; }
    s->lip = myip; s->rip = ip; s->rport = port;
    s->snd_nxt = (ticks * 2654435761u) | 1u; s->rcv_nxt = 0; s->rx_len = 0; s->fin_recv = s->fin_sent = 0;
    s->state = SS_SYN; s->syn_tries = 1; s->syn_time = ticks; s->err = 0;
    { char b[24]; ip_str(ip, b); dbg("sock: connect "); dbg(b); dbgn(" port ", (uint32_t)port); }
    if (!sock_tcp_send(s, TF_SYN, 0, 0)) { s->syn_time = ticks - 100; }   /* ARP not ready: the desktop tick retries */
    for (int i = 0; i < 4; i++) net_poll();              /* a fast reply can finish the call on the spot */
    if (s->state == SS_CONN) return 0;
    if (s->state == SS_FAIL) return -s->err;
    return -115;
}
static int sock_listen(int id, int backlog) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (s->type != SK_STREAM) return -95;
    if (!s->bound || !s->lport) return -22;
    (void)backlog; s->state = SS_LISTEN; s->qn = 0; return 0;
}
static int sock_take(int id) {                           /* accept: id of a new socket, -11 if none yet, or an error */
    Sock *s = sock_p(id); if (!s) return -9;
    if (s->state != SS_LISTEN) return -22;
    if (!s->qn) return -11;
    int n = s->q[0]; for (int i = 1; i < s->qn; i++) s->q[i - 1] = s->q[i]; s->qn--;
    return n;
}
static int sock_send(int id, const uint8_t *p, int n) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (n < 0) return -22;
    if (!n) return 0;
    if (s->type == SK_DGRAM) {
        if (s->state != SS_CONN || !s->rip) return -89;  /* EDESTADDRREQ */
        if (n > 1400) return -90;
        if (!sock_udp_send(s->rip, s->lport, s->rport, p, n)) return -11;
        return n;
    }
    if (s->state == SS_SYN) return -11;
    if (s->state == SS_FAIL) return s->err == 104 ? -104 : -32;
    if (s->state != SS_CONN) return -107;
    if (s->fin_sent) return -32;
    if (n > 1360) n = 1360;
    if (!sock_tcp_send(s, TF_PSH | TF_ACK, p, n)) return -11;
    s->snd_nxt += (uint32_t)n;
    return n;
}
static int sock_sendto(int id, const uint8_t *p, int n, uint32_t ip, int port) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (s->type == SK_STREAM) return sock_send(id, p, n);   /* address on a tcp socket is ignored by Linux when connected */
    if (n < 0) return -22;
    if (!n) return 0;
    if (n > 1400) return -90;
    if (!ip || port <= 0 || port > 65535) return -22;
    if (!s->lport) { int lp = sock_eph(); if (!lp) return -105; s->lport = lp; s->bound = 1; s->lip = myip; }
    if (!sock_udp_send(ip, s->lport, port, p, n)) return -11;
    return n;
}
static int sock_recv(int id, uint8_t *p, int n, int flags, uint32_t *from_ip, int *from_port, int nb) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (n < 0) return -22;
    if (from_ip) *from_ip = 0;
    if (from_port) *from_port = 0;
    if (s->type == SK_DGRAM) {
        if (!s->un) {
            if (s->state == SS_FAIL) return -s->err;
            if (nb) return -11;
            if (s->rcv_ticks < 0) return -110;
            if (!s->wait_t) s->wait_t = ticks ? ticks : 1;
            if (s->rcv_ticks && (int32_t)(ticks - s->wait_t) >= s->rcv_ticks) { s->wait_t = 0; return -110; }
            return -11;
        }
        s->wait_t = 0;
        int i = s->ur % UDPN;
        int L = s->ulen[i]; if (L > n) L = n;
        if (L && p) kmemcpy(p, s->uq[i], (uint32_t)L);
        if (from_ip) *from_ip = s->uip[i];
        if (from_port) *from_port = s->uport[i];
        if (!(flags & 2)) { s->ur = (s->ur + 1) % UDPN; s->un--; }   /* MSG_PEEK keeps it */
        return L;
    }
    if (s->rx_len) {
        s->wait_t = 0;
        uint32_t L = s->rx_len; if ((uint32_t)n < L) L = (uint32_t)n;
        if (L && p) kmemcpy(p, s->rx, L);
        if (!(flags & 2)) {
            uint32_t rest = s->rx_len - L;
            for (uint32_t k = 0; k < rest; k++) s->rx[k] = s->rx[L + k];
            s->rx_len = rest;
            if (s->state == SS_CONN) sock_tcp_send(s, TF_ACK, 0, 0);   /* tell the server the window moved */
        }
        return (int)L;
    }
    if (s->fin_recv) return 0;
    if (s->state == SS_FAIL) return -s->err;
    if (s->state != SS_CONN && s->state != SS_SYN) return -107;
    if (nb) return -11;
    if (s->rcv_ticks < 0) return -110;
    if (!s->wait_t) s->wait_t = ticks ? ticks : 1;
    if (s->rcv_ticks && (int32_t)(ticks - s->wait_t) >= s->rcv_ticks) { s->wait_t = 0; return -110; }
    return -11;
}
static int sock_shutdown_s(int id, int how) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (how < 0 || how > 2) return -22;
    if (s->type == SK_STREAM && (how == 1 || how == 2) && s->state == SS_CONN && !s->fin_sent) {
        sock_tcp_send(s, TF_FIN | TF_ACK, 0, 0); s->snd_nxt++; s->fin_sent = 1;
    }
    if (how == 0 || how == 2) s->fin_recv = 1;           /* further reads see end of file */
    return 0;
}
static int sock_getsockname(int id, uint32_t *ip, int *port) {
    Sock *s = sock_p(id); if (!s) return -9;
    *ip = s->lip ? s->lip : myip; *port = s->lport; return 0;
}
static int sock_getpeername(int id, uint32_t *ip, int *port) {
    Sock *s = sock_p(id); if (!s) return -9;
    if (s->state != SS_CONN || !s->rip) return -107;
    *ip = s->rip; *port = s->rport; return 0;
}
static int sock_avail(int id) {
    Sock *s = sock_p(id); if (!s) return 0;
    if (s->type == SK_DGRAM) return s->un ? s->ulen[s->ur % UDPN] : 0;
    return (int)s->rx_len;
}
static int sock_events(int id) {
    Sock *s = sock_p(id); if (!s) return 0x20;           /* POLLNVAL */
    int ev = 0;
    if (s->state == SS_FAIL) ev |= 0x8;                  /* POLLERR */
    if (s->type == SK_DGRAM) { ev |= 0x4; if (s->un) ev |= 0x1; return ev; }
    if (s->state == SS_LISTEN) { if (s->qn) ev |= 0x1; return ev; }
    if (s->state == SS_CONN) {
        ev |= 0x4;                                       /* POLLOUT */
        if (s->rx_len || s->fin_recv) ev |= 0x1;         /* POLLIN */
        if (s->fin_recv && !s->rx_len) ev |= 0x10;       /* POLLHUP */
    }
    return ev;
}
static int sock_setopt(int id, int level, int opt, const uint8_t *v, int len) {
    Sock *s = sock_p(id); if (!s) return -9;
    (void)level;
    if (opt == 20 || opt == 21) {                        /* SO_RCVTIMEO / SO_SNDTIMEO (snd is accepted, rcv is real) */
        int sec = 0, usec = 0;
        if (len >= 16) { sec = (int)(v[0] | (v[1] << 8) | (v[2] << 16) | (v[3] << 24)); usec = (int)(v[8] | (v[9] << 8) | (v[10] << 16) | (v[11] << 24)); }
        else if (len >= 8) { sec = (int)(v[0] | (v[1] << 8) | (v[2] << 16) | (v[3] << 24)); usec = (int)(v[4] | (v[5] << 8) | (v[6] << 16) | (v[7] << 24)); }
        else return -22;
        if (sec < 0) sec = 0; if (usec < 0) usec = 0;
        if (opt == 20) {
            if (!sec && !usec) s->rcv_ticks = -1;        /* zero means "do not wait" */
            else { s->rcv_ticks = sec * 100 + (usec + 9999) / 10000; if (!s->rcv_ticks) s->rcv_ticks = 1; }
        }
        return 0;
    }
    return 0;                                            /* REUSEADDR, KEEPALIVE, NODELAY, buffers: nothing to do */
}
static int sock_getopt(int id, int level, int opt, uint8_t *v, int cap, int *outlen) {
    Sock *s = sock_p(id); if (!s) return -9;
    (void)level;
    if (opt == 3) {                                      /* SO_TYPE */
        if (cap < 4) return -22;
        v[0] = s->type; v[1] = v[2] = v[3] = 0; *outlen = 4; return 0;
    }
    if (opt == 4) {                                      /* SO_ERROR, cleared once read */
        if (cap < 4) return -22;
        int e = s->err; s->err = 0; if (s->state == SS_FAIL) s->state = SS_NONE;
        v[0] = (uint8_t)e; v[1] = (uint8_t)(e >> 8); v[2] = (uint8_t)(e >> 16); v[3] = (uint8_t)(e >> 24);
        *outlen = 4; return 0;
    }
    if (opt == 7 || opt == 8) {                          /* SO_SNDBUF / SO_RCVBUF */
        if (cap < 4) return -22;
        uint32_t n = opt == 8 ? SOCKRX : 16384; v[0] = (uint8_t)n; v[1] = (uint8_t)(n >> 8); v[2] = (uint8_t)(n >> 16); v[3] = 0;
        *outlen = 4; return 0;
    }
    return -92;                                          /* ENOPROTOOPT */
}
static void sock_tick(void) {
    int any = 0; for (int i = 0; i < NSOCK; i++) if (socks[i].used) any = 1;
    if (!any || !net_up) { sock_note = 0; return; }
    net_poll();
    for (int i = 0; i < NSOCK; i++) {
        Sock *s = &socks[i];
        if (!s->used || s->state != SS_SYN) continue;
        if ((int32_t)(ticks - s->syn_time) < 100) continue;
        if (s->syn_tries >= 5) { s->state = SS_FAIL; s->err = 110; sock_note = 1; dbg("sock: timed out\n"); continue; }
        sock_tcp_send(s, TF_SYN, 0, 0); s->syn_tries++; s->syn_time = ticks;
    }
    if (sock_note) { sock_note = 0; wake_blocked(); }
}
/* small files glibc and BusyBox read before they look a name up.
   /etc/hosts is only localhost. Every other name goes to the nameserver DHCP provided,
   over UDP port 53 (glibc getaddrinfo and BusyBox nslookup both do that themselves). */
static char etc_cache[8][480];
static int etc_len[8], etc_ok[8];
static int etc_text(int id, char *buf, int cap) {
    if (id < 1 || id > 7 || cap < 2) { if (cap > 0) buf[0] = 0; return 0; }
    if (!etc_ok[id]) {
        char *t = etc_cache[id]; t[0] = 0;
        if (id == 1) scpy(t, "127.0.0.1 localhost\n", 480);
        else if (id == 2) {
            if (!net_up) net_init();
            uint32_t ip = dnsip ? dnsip : 0x0A000203u; char b[24]; ip_str(ip, b);
            /* no-aaaa: this stack has no IPv6 route, so getaddrinfo must not return one first.
               single-request: one query at a time, which is all a small UDP queue needs. */
            scpy(t, "nameserver ", 480); scat(t, b); scat(t, "\noptions no-aaaa single-request\n");
            dbg("dns: nameserver "); dbg(b); dbg("\n");
        } else if (id == 3) scpy(t, "passwd: files\ngroup: files\nhosts: files dns\nnetworks: files\nprotocols: files\nservices: files\n", 480);
        else if (id == 4) scpy(t, "http 80/tcp www\ndomain 53/tcp\ndomain 53/udp\nhttps 443/tcp\n", 480);
        else if (id == 5) scpy(t, "order hosts,bind\nmulti on\n", 480);
        else if (id == 6) scpy(t, "ip 0 IP\nicmp 1 ICMP\ntcp 6 TCP\nudp 17 UDP\n", 480);
        else scpy(t, "precedence ::ffff:0:0/96 100\n", 480);   /* gai.conf: prefer IPv4 when both families come back */
        etc_len[id] = (int)kstrlen(t); etc_ok[id] = 1;
    }
    scpy(buf, etc_cache[id], cap); return etc_len[id];
}
