/*
 * Intel High Definition Audio driver - written from scratch. Almost every PC and laptop since 2004 has
 * an HD Audio controller (on the chipset) plus a codec chip (Realtek, Conexant, ...) wired to the speakers.
 *  - finds the controller on PCI (class 04:03), resets it, starts the command rings (CORB/RIRB)
 *  - talks to each codec: walks its widgets (converters, mixers, selectors, pins) and finds a path from a
 *    digital-to-analog converter to the speaker pin (or headphones / line out), unmuting every amp on it
 *  - plays 48 kHz 16-bit stereo through an output stream: a buffer in RAM the controller reads by DMA
 * Every app that used the old PC speaker (beep_on/beep_off) now plays through this when it is present.
 * Microphone input lives in hdamic.c.
 */
static volatile uint8_t *hd; static int hda_ok, hda_codec = -1, hda_dac, hda_pin, hda_playing, hda_osd;
static uint32_t *hda_corb; static uint64_t *hda_rirb; static int hda_rirb_rp;
static int16_t *hda_buf; static uint64_t *hda_bdl;
static uint32_t hda_vendor, hda_tones; static char hda_path[80];
#define HDA_FRAMES 4800                                    /* 0.1 s at 48 kHz: tones are rounded to 10 Hz so they loop cleanly */
static uint32_t hd_r32(int o) { return *(volatile uint32_t *)(hd + o); }
static void hd_w32(int o, uint32_t v) { *(volatile uint32_t *)(hd + o) = v; }
static uint16_t hd_r16(int o) { return *(volatile uint16_t *)(hd + o); }
static void hd_w16(int o, uint16_t v) { *(volatile uint16_t *)(hd + o) = v; }
static uint8_t hd_r8(int o) { return *(volatile uint8_t *)(hd + o); }
static void hd_w8(int o, uint8_t v) { *(volatile uint8_t *)(hd + o) = v; }
static void hda_wait(uint32_t n) { for (uint32_t t0 = ticks; ticks - t0 < n;) __asm__ volatile("pause"); }

/* one command to a codec through the CORB, its answer from the RIRB (0xFFFFFFFF = no answer) */
static uint32_t hda_cmd(int codec, int nid, uint32_t verb_payload) {
    uint32_t v = ((uint32_t)codec << 28) | ((uint32_t)nid << 20) | (verb_payload & 0xFFFFF);
    int wp = (hd_r16(0x48) + 1) & 255;
    hda_corb[wp] = v; __asm__ volatile("" ::: "memory");
    hd_w16(0x48, (uint16_t)wp);
    for (uint32_t t0 = ticks; ticks - t0 < 20;) {
        if ((hd_r16(0x58) & 255) != hda_rirb_rp) {
            hda_rirb_rp = (hda_rirb_rp + 1) & 255;
            return (uint32_t)hda_rirb[hda_rirb_rp];
        }
        __asm__ volatile("pause");
    }
    return 0xFFFFFFFF;
}
static uint32_t hda_param(int c, int nid, int p) { return hda_cmd(c, nid, (0xF00u << 8) | (uint32_t)p); }
static uint32_t hda_set(int c, int nid, uint32_t verb12, uint32_t payload8) { return hda_cmd(c, nid, (verb12 << 8) | (payload8 & 255)); }
static int hda_wtype(int c, int nid) { return (int)((hda_param(c, nid, 0x09) >> 20) & 15); }   /* 0 out, 1 in, 2 mixer, 3 selector, 4 pin */
static int hda_conns(int c, int nid, int *out, int max) {
    uint32_t len = hda_param(c, nid, 0x0E); int n = (int)(len & 0x7F), lng = (int)((len >> 7) & 1), k = 0;
    if (lng) return 0;                                      /* long-form lists are rare on outputs */
    for (int i = 0; i < n && k < max; i += 4) {
        uint32_t r = hda_cmd(c, nid, (0xF02u << 8) | (uint32_t)i);
        for (int j = 0; j < 4 && i + j < n && k < max; j++) out[k++] = (int)((r >> (j * 8)) & 255);
    }
    return k;
}
static int hda_afg;                                         /* the audio function group node (default amp caps) */
static void hda_unmute(int c, int nid) {
    uint32_t wc = hda_param(c, nid, 0x09);                  /* widget caps: bit 1 input amp, bit 2 output amp, bit 3 own amp caps */
    if (wc & 4) {                                           /* output amp: ~90 % of its steps, unmuted */
        uint32_t caps = hda_param(c, (wc & 8) ? nid : hda_afg, 0x12);
        uint32_t steps = (caps >> 8) & 0x7F, g = steps ? steps * 9 / 10 : (caps & 0x7F);
        hda_cmd(c, nid, (0x3u << 16) | 0xB000u | g);
    }
    if ((wc & 2) && ((wc >> 20) & 15) != 0) {               /* input amps (mixers, selectors, pins): 0 dB, unmuted */
        uint32_t g = hda_param(c, (wc & 8) ? nid : hda_afg, 0x0D) & 0x7F;
        int conn[16], n = hda_conns(c, nid, conn, 16); if (!n) n = 1;
        for (int i = 0; i < n; i++) hda_cmd(c, nid, (0x3u << 16) | 0x7000u | ((uint32_t)i << 8) | g);
    }
    hda_set(c, nid, 0x705, 0);                              /* power state D0 */
}
/* depth-first: from a pin/mixer/selector towards a DAC; selects the connection and unmutes on the way back */
static int hda_route(int c, int nid, int depth) {
    if (depth > 6) return 0;
    int t = hda_wtype(c, nid);
    if (t == 0) { hda_unmute(c, nid); return nid; }
    if (t == 1) return 0;
    int conn[16], n = hda_conns(c, nid, conn, 16);
    for (int i = 0; i < n; i++) {
        int dac = hda_route(c, conn[i], depth + 1);
        if (dac) { if (t != 2) hda_set(c, nid, 0x701, (uint32_t)i); hda_unmute(c, nid); return dac; }
    }
    return 0;
}
static int hda_setup_codec(int c) {
    uint32_t r = hda_param(c, 0, 0x04); int fs = (int)((r >> 16) & 255), fn = (int)(r & 255);
    hda_vendor = hda_param(c, 0, 0x00);
    for (int g = fs; g < fs + fn; g++) {
        if ((hda_param(c, g, 0x05) & 255) != 1) continue;   /* audio function group */
        hda_afg = g;
        hda_set(c, g, 0x705, 0);
        uint32_t w = hda_param(c, g, 0x04); int ws = (int)((w >> 16) & 255), wn = (int)(w & 255);
        static const int want[3] = { 1, 2, 0 };            /* speaker, then headphones, then line out */
        for (int pass = 0; pass < 3; pass++) for (int nid = ws; nid < ws + wn; nid++) {
            if (hda_wtype(c, nid) != 4 || !(hda_param(c, nid, 0x0C) & (1u << 4))) continue;   /* output-capable pin */
            uint32_t cfg = hda_cmd(c, nid, 0xF1C00);
            if (((cfg >> 30) & 3) == 1 || (int)((cfg >> 20) & 15) != want[pass]) continue; /* not connected / other device */
            int dac = hda_route(c, nid, 0);
            if (!dac) continue;
            hda_set(c, nid, 0x707, pass == 1 ? 0xC0 : 0x40);  /* pin: output on (+ headphone amp) */
            hda_set(c, nid, 0x70C, 2);                       /* EAPD: external amplifier on */
            hda_dac = dac; hda_pin = nid;
            static const char *pn[3] = { "speaker", "headphones", "line out" };
            char a[12], b[12]; num_str((uint32_t)dac, a); num_str((uint32_t)nid, b);
            scpy(hda_path, "DAC ", 80); scat(hda_path, a); scat(hda_path, " -> pin "); scat(hda_path, b); scat(hda_path, " ("); scat(hda_path, pn[pass]); scat(hda_path, ")");
            return 1;
        }
        for (int nid = ws; nid < ws + wn; nid++) {          /* simple codecs (e.g. in VMs): any output pin, any default */
            if (hda_wtype(c, nid) != 4 || !(hda_param(c, nid, 0x0C) & (1u << 4))) continue;
            int dac = hda_route(c, nid, 0); if (!dac) continue;
            hda_set(c, nid, 0x707, 0x40); hda_set(c, nid, 0x70C, 2);
            hda_dac = dac; hda_pin = nid; scpy(hda_path, "DAC -> output pin", 80); return 1;
        }
    }
    return 0;
}
static void hda_init(void) {
    uint64_t bar = 0;
    for (int bus = 0; bus < 4 && !bar; bus++) for (int dev = 0; dev < 32 && !bar; dev++) for (int fn = 0; fn < 8; fn++) {
        uint32_t id = pci_read(bus, dev, fn, 0); if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; continue; }
        if ((pci_read(bus, dev, fn, 8) >> 8) != 0x040300) continue;                  /* multimedia / HD Audio */
        uint32_t b0 = pci_read(bus, dev, fn, 0x10);
        bar = b0 & ~0xFull; if ((b0 & 6) == 4) bar |= (uint64_t)pci_read(bus, dev, fn, 0x14) << 32;
        pci_write(bus, dev, fn, 4, pci_read(bus, dev, fn, 4) | 6 | (1u << 10));    /* memory + bus master, no INTx (we poll) */
        break;
    }
    if (!bar) { dbg("audio: no HD Audio controller\n"); return; }
    if (bar >= 0x100000000ull) { dbg("audio: controller memory above 4 GB (not supported yet)\n"); return; }
    hd = (volatile uint8_t *)(uintptr_t)bar;
    hd_w32(0x08, 0); for (uint32_t t0 = ticks; (hd_r32(0x08) & 1) && ticks - t0 < 20;) ;   /* reset */
    hda_wait(1);
    hd_w32(0x08, 1); for (uint32_t t0 = ticks; !(hd_r32(0x08) & 1) && ticks - t0 < 20;) ;
    if (!(hd_r32(0x08) & 1)) { dbg("audio: controller did not come out of reset\n"); return; }
    hda_wait(2);                                             /* codecs need ~0.5 ms to say hello */
    uint16_t codecs = hd_r16(0x0E);
    hd_w8(0x4C, 0); hd_w8(0x5C, 0);                          /* stop the rings */
    hda_corb = kmalloc_a(1024, 128); hda_rirb = kmalloc_a(2048, 128);
    for (int i = 0; i < 256; i++) { hda_corb[i] = 0; hda_rirb[i] = 0; }
    hd_w8(0x4E, 2); hd_w8(0x5E, 2);                          /* 256 entries each */
    hd_w32(0x40, (uint32_t)(uintptr_t)hda_corb); hd_w32(0x44, 0);
    hd_w32(0x50, (uint32_t)(uintptr_t)hda_rirb); hd_w32(0x54, 0);
    hd_w16(0x4A, 0x8000); for (uint32_t t0 = ticks; !(hd_r16(0x4A) & 0x8000) && ticks - t0 < 5;) ;
    hd_w16(0x4A, 0);      for (uint32_t t0 = ticks; (hd_r16(0x4A) & 0x8000) && ticks - t0 < 5;) ;
    hd_w16(0x48, 0); hd_w16(0x58, 0x8000); hd_w16(0x5A, 0xFF); hda_rirb_rp = 0;
    hd_w8(0x4C, 2); hd_w8(0x5C, 2);                          /* run both rings */
    for (int c = 0; c < 15 && hda_codec < 0; c++) if ((codecs >> c) & 1) { if (hda_setup_codec(c)) hda_codec = c; }
    if (hda_codec < 0) { dbgn("audio: no usable output on the codecs, mask ", codecs); return; }
    int iss = (hd_r16(0x00) >> 8) & 15; hda_osd = 0x80 + iss * 0x20;     /* first output stream descriptor */
    hda_buf = kmalloc_a(HDA_FRAMES * 4, 128); hda_bdl = kmalloc_a(64, 128);
    for (int i = 0; i < HDA_FRAMES * 2; i++) hda_buf[i] = 0;
    uint32_t half = HDA_FRAMES * 2;                          /* bytes per half (2 descriptors, each 128-byte aligned) */
    hda_bdl[0] = (uint64_t)(uintptr_t)hda_buf; hda_bdl[1] = half;
    hda_bdl[2] = (uint64_t)(uintptr_t)hda_buf + half; hda_bdl[3] = half;
    hda_cmd(hda_codec, hda_dac, (0x2u << 16) | 0x0011);      /* converter: 48 kHz, 16-bit, 2 channels */
    hda_set(hda_codec, hda_dac, 0x706, 1u << 4);             /* converter listens to stream 1, channel 0 */
    hda_ok = 1;
    dbg("audio: HD Audio ready, codec vendor "); { char b[12]; num_str(hda_vendor >> 16, b); dbg(b); } dbg(", "); dbg(hda_path); dbg("\n");
}
static void hda_stop(void) {
    if (!hda_ok || !hda_playing) return;
    hd_w8(hda_osd, (uint8_t)(hd_r8(hda_osd) & ~2u)); hda_playing = 0;
}
static void hda_start(void) {
    int s = hda_osd;
    hd_w8(s, 1); for (uint32_t t0 = ticks; !(hd_r8(s) & 1) && ticks - t0 < 5;) ;    /* stream reset */
    hd_w8(s, 0); for (uint32_t t0 = ticks; (hd_r8(s) & 1) && ticks - t0 < 5;) ;
    hd_w32(s + 0x18, (uint32_t)(uintptr_t)hda_bdl); hd_w32(s + 0x1C, 0);
    hd_w32(s + 0x08, HDA_FRAMES * 4); hd_w16(s + 0x0C, 1); hd_w16(s + 0x12, 0x0011);
    hd_w8(s + 2, 1u << 4);                                   /* stream number 1 */
    hd_w8(s + 3, 0x1C);                                      /* clear status bits */
    hd_w8(s, 2);                                             /* run */
    hda_playing = 1;
}
/* a soft triangle-wave tone, looping until hda_stop() */
static void hda_tone(uint32_t hz) {
    if (!hda_ok) return;
    hz = (hz + 5) / 10 * 10; if (hz < 20) hz = 20; if (hz > 12000) hz = 12000;
    uint32_t inc = (uint32_t)(((uint64_t)hz << 32) / 48000), ph = 0;
    for (int i = 0; i < HDA_FRAMES; i++) {
        uint32_t p = ph >> 16, v = p < 32768 ? p : 65535 - p;
        int16_t smp = (int16_t)(((int32_t)v - 16384) * 7000 / 16384);
        hda_buf[i * 2] = smp; hda_buf[i * 2 + 1] = smp; ph += inc;
    }
    hda_tones++;
    if (!hda_playing) hda_start();
}
static int hda_cmd_term(char *line) {
    if (!kstreq(line, "sound") && !kstarts(line, "tone ") && !kstreq(line, "sound test")) return 0;
    if (!hda_ok) { puts("  no HD Audio sound card found (using the PC speaker)"); putc(10); return 1; }
    if (kstarts(line, "tone ")) {
        const char *q = line + 5; uint32_t hz = 0; while (*q >= '0' && *q <= '9') hz = hz * 10 + (uint32_t)(*q++ - '0');
        puts("  playing "); putu(hz); puts(" Hz for 1 second"); putc(10);
        hda_tone(hz); sleep_ms(1000); hda_stop();
        dbgn("audio: played a tone, Hz ", hz);
        return 1;
    }
    if (kstreq(line, "sound test")) {
        static const uint16_t mel[8] = { 523, 587, 659, 698, 784, 880, 988, 1047 };
        puts("  playing a scale..."); putc(10);
        for (int i = 0; i < 8; i++) { hda_tone(mel[i]); sleep_ms(250); }
        hda_stop(); dbg("audio: played the scale\n");
        return 1;
    }
    puts("  HD Audio: codec "); putu(hda_vendor >> 16); puts(":"); putu(hda_vendor & 0xFFFF); puts("   "); puts(hda_path); putc(10);
    puts("  48 kHz 16-bit stereo, tones played: "); putu(hda_tones); puts(". Try: tone 440, sound test"); putc(10);
    puts("  microphone: type mic, record, playback"); putc(10);
    return 1;
}
