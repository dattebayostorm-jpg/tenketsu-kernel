/* Weather (live, over our own TCP/IP stack via wttr.in plain http), News (opens 68k.news in the Browser),
 * and the Snipping Tool (screenshots of the desktop). Written from scratch. Included from desktop.c. */

/* ---------------------------------------------------------------- Weather */
static char wx_city[40] = "New Delhi", wx_in[40]; static int wx_inn, wx_focus;
static char wx_f[8][64]; static int wx_ok, wx_busy; static char wx_err[64];
static uint8_t *wx_buf;
static void wx_fetch(void) {
    if (!wx_buf) wx_buf = kmalloc(16384);
    wx_ok = 0; wx_err[0] = 0; wx_busy = 1;
    if (!net_up) net_init();
    if (!net_found) { scpy(wx_err, "No network card", 64); wx_busy = 0; return; }
    uint32_t ip = dns_resolve("wttr.in");
    if (!ip) { scpy(wx_err, "Can't reach the weather service (DNS)", 64); wx_busy = 0; return; }
    char city[80]; urlenc(wx_city, city, 80);
    static char req[400];
    scpy(req, "GET /", 400); scat(req, city);
    scat(req, "?format=%l|%C|%t|%f|%h|%w|%p|%P HTTP/1.0\r\nHost: wttr.in\r\nUser-Agent: curl/8.0 (Tenketsu OS)\r\nConnection: close\r\n\r\n");
    uint32_t got = 0;
    if (tcp_get(ip, 80, req, wx_buf, 16000, &got) < 0 || !got) { scpy(wx_err, "The weather service did not answer", 64); wx_busy = 0; return; }
    wx_buf[got] = 0;
    char *b = (char *)wx_buf; int body = 0;
    for (uint32_t k = 0; k + 3 < got; k++) if (b[k] == '\r' && b[k + 1] == '\n' && b[k + 2] == '\r' && b[k + 3] == '\n') { body = (int)k + 4; break; }
    int f = 0, n = 0;
    for (int i = body; i < (int)got && f < 8; i++) {
        unsigned char c = (unsigned char)b[i];
        if (c == '|' || c == '\n') { wx_f[f][n] = 0; f++; n = 0; if (c == '\n') break; continue; }
        if (c == 0xC2 && (unsigned char)b[i + 1] == 0xB0) { i++; if (n < 60) wx_f[f][n++] = 'o'; continue; }   /* degree sign */
        if (c >= 0x80) continue;                                                                       /* arrows etc. */
        if (n < 60) wx_f[f][n++] = (char)c;
    }
    if (f < 8 && n) { wx_f[f][n] = 0; f++; }
    wx_ok = f >= 4; if (!wx_ok) scpy(wx_err, "Unknown city, try another name", 64);
    if (wx_ok) { scpy(weather_line, wx_f[0], 64); scat(weather_line, "  "); scat(weather_line, wx_f[2]); scat(weather_line, "  "); scat(weather_line, wx_f[1]); weather_ok = 1; }
    wx_busy = 0;
}
static void weather_open(void) { if (!wx_ok) wx_fetch(); }
static void weather_draw(int x, int y, int w, int h) {
    (void)h;
    rrect(x + 12, y + 8, w - 24, 34, 17, wx_focus ? 0x0B1220 : 0x1E293B, 240); rstroke(x + 12, y + 8, w - 24, 34, 17, wx_focus ? ACC : 0xFFFFFF, wx_focus ? 255 : 40);
    wx_in[wx_inn] = 0;
    if (wx_focus) { ftext(x + 28, y + 16, wx_inn ? wx_in : "", C_TXT, &F_UI); if ((ticks / 50) % 2 == 0) fill(x + 28 + ftw(wx_in, &F_UI), y + 16, 2, F_UI.h - 2, ACC); if (!wx_inn) ftext(x + 30, y + 16, "Type a city and press Enter", C_FAINT, &F_UI); }
    else ftext(x + 28, y + 16, "Search a city...", C_FAINT, &F_UI);
    int cx = x + 12, cy = y + 54, cw = w - 24;
    rrect(cx, cy, cw, 230, 18, 0x0EA5E9, 70); rstroke(cx, cy, cw, 230, 18, 0xFFFFFF, 40);
    if (wx_busy) { ftc(x + w / 2, cy + 100, "Loading...", C_TXT, &F_MID); return; }
    if (!wx_ok) { ftc(x + w / 2, cy + 90, wx_err[0] ? wx_err : "No data yet", C_TXT, &F_UIB); ftc(x + w / 2, cy + 120, "Weather needs the internet (network starts when you open this app)", C_DIM, &F_SM); return; }
    ftext(cx + 24, cy + 18, wx_f[0], C_TXT, &F_TITLE);
    ftext(cx + 24, cy + 52, wx_f[1], C_DIM, &F_UI);
    /* sun + cloud drawn with shapes */
    aadisc(cx + cw - 80, cy + 70, 34, 0xFACC15, 255); aadisc(cx + cw - 104, cy + 96, 22, 0xE2E8F0, 240); aadisc(cx + cw - 76, cy + 92, 26, 0xF1F5F9, 250); aadisc(cx + cw - 50, cy + 100, 18, 0xE2E8F0, 240);
    ftext(cx + 24, cy + 84, wx_f[2], 0xFFFFFF, &F_MID);
    char t[80];
    scpy(t, "Feels like ", 80); scat(t, wx_f[3]); ftext(cx + 24, cy + 126, t, C_TXT, &F_UI);
    static const char *const LAB[4] = { "Humidity", "Wind", "Rain", "Pressure" };
    for (int i = 0; i < 4; i++) {
        int bx = cx + 16 + i * ((cw - 32) / 4), bw = (cw - 32) / 4 - 8;
        rrect(bx, cy + 158, bw, 58, 12, 0x0B1020, 140);
        ftext(bx + 10, cy + 164, LAB[i], C_DIM, &F_SM); ftext(bx + 10, cy + 184, wx_f[4 + i], C_TXT, &F_UIB);
    }
    ftc(x + w / 2, y + 296, "Live data from wttr.in, fetched by Tenketsu's own network stack", C_FAINT, &F_SM);
    button(x + w / 2 - 50, y + 318, 100, 28, "Refresh", 0);
}
static void weather_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1) return;
    if (inr(lx, ly, 12, 8, w - 24, 34)) { wx_focus = 1; wx_inn = 0; return; }
    wx_focus = 0;
    if (inr(lx, ly, w / 2 - 50, 318, 100, 28)) wx_fetch();
}
static void weather_key(char c) {
    if (!wx_focus) { if (c >= ' ' && c < 127) { wx_focus = 1; wx_inn = 0; } else return; }
    if (c == '\n') { if (wx_inn) { wx_in[wx_inn] = 0; scpy(wx_city, wx_in, 40); } wx_focus = 0; wx_fetch(); return; }
    if (c == 27) { wx_focus = 0; return; }
    if (c == '\b') { if (wx_inn) wx_inn--; return; }
    if (c >= ' ' && c < 127 && wx_inn < 38) wx_in[wx_inn++] = c;
}

/* ---------------------------------------------------------------- Snipping Tool */
#define NSNAP 4
static uint32_t *snaps[NSNAP]; static int nsnap, snap_sel, snap_wait; static uint32_t snap_t;
static int snap_due(void) { return snap_wait && ticks - snap_t >= 300; }
static void snap_take(void) {                       /* called by the desktop right after a frame is drawn (no cursor) */
    snap_wait = 0;
    int i = nsnap < NSNAP ? nsnap++ : NSNAP - 1;
    if (!snaps[i]) snaps[i] = kmalloc((uint32_t)(FW * FH * 4));
    cpy32(snaps[i], bb, (uint32_t)(FW * FH));
    snap_sel = i;
}
static void snip_open(void) { }
static void snip_draw(int x, int y, int w, int h) {
    button(x + 12, y + 10, 170, 30, snap_wait ? "Taking in 3 s..." : "New screenshot", 1);
    if (nsnap) button(x + w - 170, y + 10, 158, 30, "Set as wallpaper", 0);
    if (snap_wait) { char b[8]; num_str(3 - (ticks - snap_t) / 100, b); ftext(x + 196, y + 15, b, ACC, &F_UIB); }
    ftext(x + 230, y + 16, "The window hides itself, waits 3 s, then captures the screen", C_DIM, &F_SM);
    int px = x + 12, py = y + 50, pw = w - 24, ph = h - 130;
    rrect(px, py, pw, ph, 12, 0x070A12, 200);
    if (nsnap) {
        const uint32_t *s = snaps[snap_sel]; int vw = pw - 20, vh = vw * FH / FW; if (vh > ph - 20) { vh = ph - 20; vw = vh * FW / FH; }
        int ox = px + (pw - vw) / 2, oy = py + (ph - vh) / 2;
        for (int j = 0; j < vh; j++) { int sy = j * FH / vh; uint32_t *row = tgt + (oy + j) * FW; for (int i = 0; i < vw; i++) row[ox + i] = s[sy * FW + i * FW / vw]; }
        rstroke(ox - 1, oy - 1, vw + 2, vh + 2, 4, 0xFFFFFF, 60);
    } else ftc(px + pw / 2, py + ph / 2 - 10, "No screenshots yet", C_DIM, &F_UI);
    for (int i = 0; i < nsnap; i++) {
        int tx = x + 12 + i * 120, ty = y + h - 72; const uint32_t *s = snaps[i];
        for (int j = 0; j < 60; j++) { uint32_t *row = tgt + (ty + j) * FW; for (int k = 0; k < 80; k++) row[tx + k] = s[(j * FH / 60) * FW + k * FW / 80]; }
        rstroke(tx - 2, ty - 2, 84, 64, 4, i == snap_sel ? ACC : 0xFFFFFF, i == snap_sel ? 255 : 50);
    }
}
static void snip_mouse(int lx, int ly, int kind, int w, int h) {
    if (kind != 1) return;
    if (inr(lx, ly, 12, 10, 170, 30) && !snap_wait) { snap_wait = 1; snap_t = ticks; return; }
    if (nsnap && inr(lx, ly, w - 170, 10, 158, 30)) { set_custom_wallpaper(snaps[snap_sel], FW, FH, FW); return; }
    for (int i = 0; i < nsnap; i++) if (inr(lx, ly, 12 + i * 120, h - 72, 80, 60)) snap_sel = i;
}

/* ---------------------------------------------------------------- Security (honest: what the system is actually doing) */
static void sec_shield(int cx, int cy, int r, uint32_t c) {
    rrect(cx - r, cy - r, r * 2, r + r / 2, r / 3, c, 255);
    for (int k = 0; k < r; k++) fill(cx - r + k, cy + r / 2 + k * 0 + (k * r) / r / 2 * 0, 0, 0, c);
    for (int j = 0; j < r; j++) { int hw = r - j; fill(cx - hw, cy + r / 2 + j - 2, hw * 2, 1, c); }
    tline(cx - r / 3, cy, cx - r / 10, cy + r / 4, 3, 0xFFFFFF); tline(cx - r / 10, cy + r / 4, cx + r / 3, cy - r / 4, 3, 0xFFFFFF);
}
static void security_open(void) { }
static void security_draw(int x, int y, int w, int h) {
    rrect(x + 12, y + 8, w - 24, 76, 16, C_PANEL, 230);
    sec_shield(x + 50, y + 40, 22, 0x22C55E);
    ftext(x + 88, y + 18, "Your system is protected", C_TXT, &F_TITLE);
    ftext(x + 88, y + 52, "Real status from the running system - nothing here is simulated", C_DIM, &F_SM);
    static const char *const T[3] = { "Firewall", "Network", "Background activity" };
    char v[3][64];
    scpy(v[0], "No open ports - nothing can connect in", 64);
    if (!net_found) scpy(v[1], "No network card", 64);
    else if (net_up) { char b[24]; ip_str(myip, b); scpy(v[1], "On  -  ", 64); scat(v[1], b); }
    else scpy(v[1], "Off - starts only when you use the internet", 64);
    scpy(v[2], "None - apps only connect when you ask", 64);
    for (int i = 0; i < 3; i++) {
        int cy = y + 96 + i * 52;
        rrect(x + 12, cy, w - 24, 44, 12, C_PANEL, 210);
        aadisc(x + 34, cy + 22, 7, (i == 1 && net_up) ? 0xFACC15 : 0x22C55E, 255);
        ftext(x + 52, cy + 6, T[i], C_TXT, &F_UIB); ftext(x + 52, cy + 25, v[i], C_DIM, &F_SM);
    }
    if (net_found) button(x + w - 150, y + 96 + 52 + 9, 126, 26, net_up ? "Turn off" : "Turn on", net_up ? 2 : 1);
    ftext(x + 16, y + 260, "Connection log", C_TXT, &F_UIB);
    char pk[64]; num_str(net_rx, pk); scat(pk, " packets in  -  "); char o[12]; num_str(net_tx, o); scat(pk, o); scat(pk, " out");
    ftr(x + w - 16, y + 262, pk, C_FAINT, &F_SM);
    rrect(x + 12, y + 282, w - 24, h - 292, 12, 0x070A12, 200);
    if (!nlog_n) ftc(x + w / 2, y + 282 + (h - 292) / 2 - 8, "No connections yet", C_FAINT, &F_UI);
    int rows = (h - 300) / 20, start = nlog_n > rows ? nlog_n - rows : 0;
    for (int i = start; i < nlog_n; i++) {
        int ry = y + 290 + (i - start) * 20; uint32_t s = nlog_t[i] / 100; char ts[16]; two(ts, (int)(s / 60 % 60)); ts[2] = ':'; two(ts + 3, (int)(s % 60));
        ftext(x + 24, ry, ts, C_FAINT, &F_MONO); ftext(x + 84, ry, nlog[i], 0xDCE3EE, &F_MONO);
    }
}
static void security_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1 || !net_found) return;
    if (inr(lx, ly, w - 150, 96 + 52 + 9, 126, 26)) {
        if (net_up) { outb((uint16_t)(nio + 0x37), 0); net_up = 0; net_log("network turned off by you", ""); }
        else net_init();
    }
}
