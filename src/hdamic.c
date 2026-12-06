/*
 * HD Audio microphone (input streams) - written from scratch, on top of hda.c.
 *  - finds an input converter (ADC) and walks its connections to a microphone pin
 *    (then line in, then any input pin), selecting and unmuting everything on the way
 *  - records 48 kHz 16-bit stereo by DMA into a 3-second buffer through the first input stream
 *  - measures the level and plays the recording back through the speakers
 * Terminal: mic, record, playback.
 */
static int hda_adc, hda_mpin, hda_mic_ok, hda_isd, hda_rec_bytes, hda_rec_peak, hda_rec_avg;
static int16_t *hda_rec; static uint64_t *hda_rbdl, *hda_pbdl;
static char hda_mpath[80];
#define HDA_REC_BYTES (3 * 48000 * 4)                         /* 3 seconds of 48 kHz 16-bit stereo */

static int hda_route_in(int c, int nid, int depth, int want) {
    if (depth > 6) return 0;
    int t = hda_wtype(c, nid);
    if (t == 4) {
        if (!(hda_param(c, nid, 0x0C) & (1u << 5))) return 0;  /* not input-capable */
        uint32_t cfg = hda_cmd(c, nid, 0xF1C00);
        if (((cfg >> 30) & 3) == 1) return 0;                   /* nothing plugged into this jack, ever */
        if (want >= 0 && (int)((cfg >> 20) & 15) != want) return 0;
        hda_unmute(c, nid); return nid;
    }
    if (t == 0 || t > 4) return 0;                             /* output converters, power, knobs, beep */
    int conn[16], n = hda_conns(c, nid, conn, 16);
    for (int i = 0; i < n; i++) {
        int pin = hda_route_in(c, conn[i], depth + 1, want);
        if (pin) { if (t != 2) hda_set(c, nid, 0x701, (uint32_t)i); hda_unmute(c, nid); return pin; }
    }
    return 0;
}
static int hda_setup_mic(int c) {
    uint32_t w = hda_param(c, hda_afg, 0x04); int ws = (int)((w >> 16) & 255), wn = (int)(w & 255);
    static const int want[3] = { 0xA, 0x8, -1 };              /* microphone, then line in, then any input pin */
    static const char *wn_[3] = { "microphone", "line in", "input" };
    for (int pass = 0; pass < 3; pass++) for (int nid = ws; nid < ws + wn; nid++) {
        if (hda_wtype(c, nid) != 1) continue;                   /* input converter (ADC) */
        int pin = hda_route_in(c, nid, 0, want[pass]);
        if (!pin) continue;
        hda_set(c, pin, 0x707, pass == 0 ? 0x24 : 0x20);        /* pin: input on (+ 80 % mic bias for microphones) */
        hda_adc = nid; hda_mpin = pin;
        char a[12], b[12]; num_str((uint32_t)pin, a); num_str((uint32_t)nid, b);
        scpy(hda_mpath, "pin ", 80); scat(hda_mpath, a); scat(hda_mpath, " ("); scat(hda_mpath, wn_[pass]); scat(hda_mpath, ") -> ADC "); scat(hda_mpath, b);
        return 1;
    }
    return 0;
}
static void hda_mic_init(void) {
    if (!hda_ok) return;
    if (!hda_setup_mic(hda_codec)) { dbg("audio: no microphone input found\n"); return; }
    hda_isd = 0x80;                                            /* the first input stream descriptor */
    if (((hd_r16(0x00) >> 8) & 15) == 0) { dbg("audio: controller has no input streams\n"); return; }
    hda_rec = kmalloc_a(HDA_REC_BYTES, 128); hda_rbdl = kmalloc_a(64, 128); hda_pbdl = kmalloc_a(64, 128);
    if (!hda_rec || !hda_rbdl || !hda_pbdl) { dbg("audio: no memory for the microphone buffer\n"); return; }
    hda_rbdl[0] = (uint64_t)(uintptr_t)hda_rec; hda_rbdl[1] = HDA_REC_BYTES / 2;
    hda_rbdl[2] = (uint64_t)(uintptr_t)hda_rec + HDA_REC_BYTES / 2; hda_rbdl[3] = HDA_REC_BYTES / 2;
    hda_cmd(hda_codec, hda_adc, (0x2u << 16) | 0x0011);        /* converter: 48 kHz, 16-bit, 2 channels */
    hda_set(hda_codec, hda_adc, 0x706, 2u << 4);               /* converter sends to stream 2, channel 0 */
    hda_mic_ok = 1;
    dbg("audio: microphone ready, "); dbg(hda_mpath); dbg("\n");
}
static void hda_stream_setup(int s, uint64_t *bdl, uint32_t cbl, int stream) {
    hd_w8(s, 0); for (uint32_t t0 = ticks; (hd_r8(s) & 2) && ticks - t0 < 5;) ;
    hd_w8(s, 1); for (uint32_t t0 = ticks; !(hd_r8(s) & 1) && ticks - t0 < 5;) ;   /* stream reset */
    hd_w8(s, 0); for (uint32_t t0 = ticks; (hd_r8(s) & 1) && ticks - t0 < 5;) ;
    hd_w32(s + 0x18, (uint32_t)(uintptr_t)bdl); hd_w32(s + 0x1C, 0);
    hd_w32(s + 0x08, cbl); hd_w16(s + 0x0C, 1); hd_w16(s + 0x12, 0x0011);
    hd_w8(s + 2, (uint8_t)(stream << 4));
    hd_w8(s + 3, 0x1C);
}
static void hda_record(uint32_t ms) {
    if (!hda_mic_ok) return;
    if (ms > 2900) ms = 2900;
    for (int i = 0; i < HDA_REC_BYTES / 2; i++) hda_rec[i] = 0;
    hda_stream_setup(hda_isd, hda_rbdl, HDA_REC_BYTES, 2);
    hd_w8(hda_isd, 2);                                         /* run: the controller writes into hda_rec */
    sleep_ms(ms);
    uint32_t pos = hd_r32(hda_isd + 0x04);                     /* link position: bytes captured so far */
    hd_w8(hda_isd, 0);
    if (pos > HDA_REC_BYTES) pos = HDA_REC_BYTES;
    hda_rec_bytes = (int)(pos & ~255u);
    uint32_t peak = 0; uint64_t sum = 0; int n = hda_rec_bytes / 2;
    for (int i = 0; i < n; i++) { int v = hda_rec[i]; uint32_t a = (uint32_t)(v < 0 ? -v : v); if (a > peak) peak = a; sum += a; }
    hda_rec_peak = (int)peak; hda_rec_avg = n ? (int)(sum / (uint64_t)n) : 0;
}
static void hda_playback(void) {
    if (!hda_mic_ok || hda_rec_bytes < 512) return;
    hda_stop();
    uint32_t half = (uint32_t)hda_rec_bytes / 2;
    hda_pbdl[0] = (uint64_t)(uintptr_t)hda_rec; hda_pbdl[1] = half;
    hda_pbdl[2] = (uint64_t)(uintptr_t)hda_rec + half; hda_pbdl[3] = half;
    hda_stream_setup(hda_osd, hda_pbdl, (uint32_t)hda_rec_bytes, 1);
    hd_w8(hda_osd, 2);
    sleep_ms((uint32_t)hda_rec_bytes / 192);                    /* 192 bytes per millisecond */
    hd_w8(hda_osd, 0);
}
static int hda_mic_term(char *line) {
    if (!kstreq(line, "mic") && !kstreq(line, "record") && !kstreq(line, "playback")) return 0;
    if (!hda_mic_ok) { puts(hda_ok ? "  no microphone input on this sound card" : "  no HD Audio sound card found"); putc(10); return 1; }
    if (kstreq(line, "record")) {
        puts("  recording 2 seconds... speak now"); putc(10);
        hda_record(2000);
        puts("  recorded "); putu((uint32_t)hda_rec_bytes / 192); puts(" ms   peak level "); putu((uint32_t)hda_rec_peak);
        puts("   average "); putu((uint32_t)hda_rec_avg); putc(10);
        int bars = hda_rec_peak / 1024; if (bars > 32) bars = 32;
        puts("  ["); for (int i = 0; i < 32; i++) putc(i < bars ? '#' : '.'); puts("]"); putc(10);
        puts(hda_rec_peak < 64 ? "  (silence - is the microphone muted or unplugged?)" : "  type playback to hear it"); putc(10);
        dbgn("audio: recorded bytes ", (uint32_t)hda_rec_bytes); dbgn("audio: recording peak ", (uint32_t)hda_rec_peak);
        return 1;
    }
    if (kstreq(line, "playback")) {
        if (hda_rec_bytes < 512) { puts("  nothing recorded yet - type record first"); putc(10); return 1; }
        puts("  playing the recording..."); putc(10);
        hda_playback(); dbgn("audio: played back bytes ", (uint32_t)hda_rec_bytes);
        return 1;
    }
    puts("  microphone: "); puts(hda_mpath); putc(10);
    puts("  48 kHz 16-bit stereo, 3-second buffer. Try: record, then playback"); putc(10);
    return 1;
}
