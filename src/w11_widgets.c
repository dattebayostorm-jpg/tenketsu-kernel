/*
 * Tenketsu OS - Windows 11 style Widgets board (Win+W, or the weather button at the far left of the taskbar),
 * the Run box (Win+R) and the Win+X power-user menu. Written from scratch, included from desktop.c.
 *
 * Everything the board shows is real: the weather is the Weather app's last wttr.in answer, the tasks are the
 * To Do list (todo.txt), the headlines are the News Reader's 68k.news fetch, and the System card reads the
 * running kernel (uptime, memory, CPU). When something has not been loaded yet the card says so.
 *
 * Hooks called by the core: wg_draw, wg_click, wg_key, wg_shortcut, wg_close_all, wg_any_open,
 * wg_taskbar_draw / wg_taskbar_w / wg_taskbar_click.
 */
static void panels_close(void);                     /* desktop.c (defined after this file) */
static volatile int smp_online;                     /* smp.c: CPU cores running (tentative definition, set there) */

static int wgb_open, wgr_open, wgm_open;            /* board, Run box, Win+X menu */
static uint32_t wgb_t0, wgr_t0, wgm_t0;             /* when each was opened (slide-in animation) */

/* ================================================================== small helpers */
static char wg_lc(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int wg_ieq(const char *a, const char *b) { while (*a && *b && wg_lc(*a) == wg_lc(*b)) { a++; b++; } return !*a && !*b; }
static int wg_ipre(const char *s, const char *p) { for (; *p; s++, p++) if (wg_lc(*s) != wg_lc(*p)) return 0; return 1; }
static int wg_has(const char *s, const char *k) { for (; *s; s++) if (wg_ipre(s, k)) return 1; return 0; }
static int wg_app(const char *cmd) { for (int a = 0; a < NAPP; a++) if (AI[a].cmd && kstreq(AI[a].cmd, cmd)) return a; return -1; }
static void wg_close_all(void) { wgb_open = wgr_open = wgm_open = 0; }
static int wg_any_open(void) { return wgb_open || wgr_open || wgm_open; }

/* plain ASCII for our fonts: common UTF-8 punctuation becomes ' " - ..., anything else is dropped */
static void wg_ascii(char *out, int cap, const char *s) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < cap - 4; p++) {
        if (*p < 0x80) { out[n++] = (*p < 32 || *p == 127) ? ' ' : (char)*p; continue; }
        if (p[0] == 0xE2 && p[1] == 0x80 && p[2]) {
            unsigned c = p[2]; p += 2;
            if (c == 0x98 || c == 0x99) out[n++] = '\''; else if (c == 0x9C || c == 0x9D) out[n++] = '"';
            else if (c == 0x93 || c == 0x94) out[n++] = '-'; else if (c == 0xA6) { out[n++] = '.'; out[n++] = '.'; out[n++] = '.'; }
            continue;
        }
        if (p[0] == 0xC2 && p[1] == 0xA0) { p++; out[n++] = ' '; continue; }
        if (*p >= 0xC0) while ((p[1] & 0xC0) == 0x80) p++;
    }
    out[n] = 0;
}
/* fit a string into maxw pixels, ending in "..." when it had to be cut */
static void wg_fit(char *out, int cap, const char *s, int maxw, const Font *f) {
    char t[160]; wg_ascii(t, (int)sizeof t, s);
    if (ftw(t, f) <= maxw) { scpy(out, t, cap); return; }
    int dots = 3 * f->g['.' - 32][0], w = 0, n = 0;
    while (t[n] && n < cap - 4) { int adv = f->g[(unsigned char)t[n] - 32][0]; if (w + adv + dots > maxw) break; w += adv; n++; }
    scpy(out, t, n + 1);
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n++] = '.'; out[n++] = '.'; out[n++] = '.'; out[n] = 0;
}
static int wg_adv(const char *s, int n, const Font *f) { int w = 0; for (int i = 0; i < n && s[i]; i++) { unsigned c = (unsigned char)s[i]; if (c < 32 || c > 126) c = '?'; w += f->g[c - 32][0]; } return w; }

/* a rectangle with only its bottom corners rounded (dialog footers) */
static void wg_band(int x, int y, int w, int h, int r, uint32_t c, unsigned a) {
    for (int j = 0; j < h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        for (int i = 0; i < w; i++) { int px = x + i; if ((unsigned)px >= (unsigned)FW) continue; unsigned cv = rcov(i, j + r, w, h + r, r); if (cv) bl(tgt + py * FW + px, c, a * cv / 255); }
    }
}
/* Fluent buttons: accent (default action) or neutral */
static void wg_btn(int x, int y, int w, int h, const char *label, int accent) {
    int hov = inr(mx, my, x, y, w, h);
    if (accent) { rrect(x, y, w, h, 4, hov ? blend(ACC, 0xFFFFFF, 40) : ACC, 255); ftc(x + w / 2, y + (h - F_UI.h) / 2, label, 0x0B0F14, &F_UI); }
    else { rrect(x, y, w, h, 4, 0xFFFFFF, hov ? 28 : 16); rstroke(x, y, w, h, 4, 0xFFFFFF, 30); ftc(x + w / 2, y + (h - F_UI.h) / 2, label, C_TXT, &F_UI); }
}

/* ================================================================== weather glyphs (shapes, no emoji) */
static int wg_wx_kind(const char *c) {                 /* 0 clear 1 partly 2 cloudy 3 rain 4 snow 5 storm 6 fog/haze */
    if (wg_has(c, "thunder")) return 5;
    if (wg_has(c, "snow") || wg_has(c, "sleet") || wg_has(c, "blizzard") || wg_has(c, "ice")) return 4;
    if (wg_has(c, "rain") || wg_has(c, "drizzle") || wg_has(c, "shower")) return 3;
    if (wg_has(c, "fog") || wg_has(c, "mist") || wg_has(c, "haze") || wg_has(c, "smoke") || wg_has(c, "dust") || wg_has(c, "sand")) return 6;
    if (wg_has(c, "partly")) return 1;
    if (wg_has(c, "cloud") || wg_has(c, "overcast")) return 2;
    if (wg_has(c, "clear") || wg_has(c, "sunny")) return 0;
    return 1;
}
static void wg_cloud(int cx, int cy, int s, uint32_t c) {          /* s = width; roughly centred on (cx, cy) */
    int bh = s * 34 / 100;
    rrect(cx - s / 2, cy, s, bh, bh / 2, c, 255);
    aadisc(cx - s * 16 / 100, cy + 2, s * 20 / 100, c, 255);
    aadisc(cx + s * 8 / 100, cy - s * 4 / 100, s * 27 / 100, c, 255);
}
static void wg_sun(int cx, int cy, int r) {
    static const int D[8][2] = { { 100, 0 }, { 71, 71 }, { 0, 100 }, { -71, 71 }, { -100, 0 }, { -71, -71 }, { 0, -100 }, { 71, -71 } };
    int t = r / 4; if (t < 2) t = 2;
    int r1 = r * 14 / 10, r2 = r * 19 / 10;
    for (int i = 0; i < 8; i++) tline(cx + D[i][0] * r1 / 100, cy + D[i][1] * r1 / 100, cx + D[i][0] * r2 / 100, cy + D[i][1] * r2 / 100, t, 0xFBBF24);
    aadisc(cx, cy, r, 0xFBBF24, 255);
}
static void wg_moon(int cx, int cy, int r) {                       /* crescent, 2x2 supersampled */
    int R = 4 * r, bx0 = R * 45 / 100, by0 = R * 30 / 100, RB = R * 80 / 100;
    for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) {
        int n = 0;
        for (int sj = 0; sj < 2; sj++) for (int si = 0; si < 2; si++) {
            int qx = 4 * i + 1 + 2 * si, qy = 4 * j + 1 + 2 * sj, bx = qx - bx0, by = qy + by0;
            if (qx * qx + qy * qy <= R * R && bx * bx + by * by > RB * RB) n++;
        }
        if (n) pbl(cx + i, cy + j, 0xE2E8F0, (uint32_t)(n * 255 / 4));
    }
}
static void wg_wx_glyph(int cx, int cy, int s, int kind) {
    int night = ch_ >= 19 || ch_ < 6, t = s / 14; if (t < 2) t = 2;
    if (kind == 0) { if (night) wg_moon(cx, cy, s * 30 / 100); else wg_sun(cx, cy, s * 22 / 100); return; }
    if (kind == 1) {
        if (night) wg_moon(cx - s * 12 / 100, cy - s * 14 / 100, s * 24 / 100); else wg_sun(cx - s * 14 / 100, cy - s * 14 / 100, s * 17 / 100);
        wg_cloud(cx + s * 8 / 100, cy + s * 6 / 100, s * 70 / 100, 0xF1F5F9); return;
    }
    if (kind == 2) { wg_cloud(cx + s * 12 / 100, cy - s * 10 / 100, s * 58 / 100, 0x94A3B8); wg_cloud(cx - s * 4 / 100, cy + s * 4 / 100, s * 80 / 100, 0xE2E8F0); return; }
    if (kind == 6) {
        for (int k = 0; k < 3; k++) { int bw = s * 76 / 100 - (k == 1 ? s * 18 / 100 : 0), bh = s / 10 < 3 ? 3 : s / 10;
            rrect(cx - s * 38 / 100 + (k == 1 ? s * 12 / 100 : 0), cy - s * 24 / 100 + k * s * 20 / 100, bw, bh, bh / 2, 0xCBD5E1, 235); }
        return;
    }
    wg_cloud(cx, cy - s * 18 / 100, s * 84 / 100, kind == 5 ? 0x94A3B8 : 0xCBD5E1);
    if (kind == 3) for (int k = 0; k < 3; k++) { int x0 = cx - s * 20 / 100 + k * s * 20 / 100, y0 = cy + s * 24 / 100; tline(x0, y0, x0 - s * 7 / 100, y0 + s * 16 / 100, t, 0x60A5FA); }
    if (kind == 4) for (int k = 0; k < 3; k++) { int x0 = cx - s * 20 / 100 + k * s * 20 / 100, y0 = cy + s * 26 / 100 + (k == 1 ? s * 10 / 100 : 0); aadisc(x0, y0, s / 18 + 1, 0xFFFFFF, 255); }
    if (kind == 5) {
        int ax = cx + s * 4 / 100, ay = cy + s * 14 / 100, bx = cx - s * 6 / 100, by = cy + s * 30 / 100, dx = cx + s * 6 / 100, ex = cx - s * 4 / 100, ey = cy + s * 46 / 100;
        tline(ax, ay, bx, by, t, 0xFACC15); tline(bx, by, dx, by, t, 0xFACC15); tline(dx, by, ex, ey, t, 0xFACC15);
    }
}
static void wg_widgets_glyph(int x, int y, int s) {               /* the Widgets mark: one tall + two small tiles */
    int g = 2, half = (s - g) / 2;
    rrect(x, y, half, s, 3, ACC, 255);
    rrect(x + half + g, y, half, half, 3, blend(ACC, 0xFFFFFF, 120), 255);
    rrect(x + half + g, y + half + g, half, half, 3, blend(ACC, 0x0B0F14, 70), 255);
}
/* "+60oF" (wttr.in, degree sign already turned into 'o') -> 60 with a drawn degree ring and the unit */
static int wg_temp(int x, int y, const char *s, uint32_t c, const Font *f) {
    char num[12]; int n = 0; char unit = 0; const char *s0 = s;
    for (; *s && n < 10; s++) {
        if (*s == '+' && !n) continue;
        if ((*s == '-' && !n) || (*s >= '0' && *s <= '9')) num[n++] = *s;
        else if (*s == 'o' && (s[1] == 'C' || s[1] == 'F')) { unit = s[1]; break; }
        else if (n) break;
    }
    num[n] = 0;
    if (!n) return ftext(x, y, s0, c, f);
    int w = ftext(x, y, num, c, f), d = f->h / 5; if (d < 4) d = 4;
    int dy = y + f->asc * 3 / 10;
    rstroke(x + w + 1, dy, d, d, d / 2, c, 255);
    if (d >= 7) rstroke(x + w + 2, dy + 1, d - 2, d - 2, (d - 2) / 2, c, 255);
    w += d + 3;
    if (unit) { char u[2] = { unit, 0 }; w += ftext(x + w, y, u, c, f); }
    return w;
}

/* ================================================================== the taskbar button (far left) */
static int wg_taskbar_w(void) {                          /* full button, icon only when the centre gets crowded, or none */
    int it[NMAX + TB_PINNED], n = dock_items(it), x0 = tb_x0(n);
    if (x0 >= 8 + 136 + 8) return 136;
    if (x0 >= 8 + 44 + 6) return 44;
    return 0;
}
static void wg_taskbar_draw(int x, int y, int w, int h) {
    int hov = inr(mx, my, x, y, w, h);
    if (hov || wgb_open) rrect(x, y, w, h, 6, 0xFFFFFF, wgb_open ? 26 : 18);
    if (wx_ok) {
        wg_wx_glyph(w > 60 ? x + 20 : x + w / 2, y + h / 2, 28, wg_wx_kind(wx_f[1]));
        if (w > 60) {
            wg_temp(x + 40, y + 1, wx_f[2], C_TXT, &F_UIB);
            char c[40]; wg_fit(c, 40, wx_f[1], w - 46, &F_SM); ftext(x + 40, y + 21, c, C_DIM, &F_SM);
        }
    } else {
        wg_widgets_glyph(w > 60 ? x + 10 : x + w / 2 - 10, y + (h - 20) / 2, 20);
        if (w > 60) ftext(x + 40, y + (h - F_UI.h) / 2, "Widgets", C_TXT, &F_UI);
    }
}

/* ================================================================== Widgets board */
static void wgb_show(void) {
    panels_close(); launcher = 0;
    wgb_open = 1; wgb_t0 = ticks;
    if (!W[A_TODO].open) todo_load();                     /* the To Do app keeps its list live while it is open */
}
static void wg_taskbar_click(void) { if (wgb_open) wgb_open = 0; else wgb_show(); }
static void wgb_geom(int *x, int *y, int *w, int *h) {
    *w = 560; if (*w > FW - 24) *w = FW - 24;
    *x = 12; *y = 12; *h = FH - TBH - 24;
    uint32_t t = ticks - wgb_t0;
    if (t < 16) { int k = 16 - (int)t; *x -= (*w + 24) * k * k / 256; }   /* slides in from the left */
}
enum { WGC_WEATHER, WGC_CAL, WGC_TODO, WGC_SYS, WGC_NEWS };
static int wgb_cards(int r[5][4]) {                       /* returns how many cards fit (News needs the room) */
    int x, y, w, h; wgb_geom(&x, &y, &w, &h);
    int cw = (w - 48) / 2, lx = x + 16, rx = x + 32 + cw, top = y + 84;
    r[WGC_WEATHER][0] = lx; r[WGC_WEATHER][1] = top;       r[WGC_WEATHER][2] = cw; r[WGC_WEATHER][3] = 176;
    r[WGC_TODO][0] = lx;    r[WGC_TODO][1] = top + 188;    r[WGC_TODO][2] = cw;    r[WGC_TODO][3] = 236;
    r[WGC_CAL][0] = rx;     r[WGC_CAL][1] = top;           r[WGC_CAL][2] = cw;     r[WGC_CAL][3] = 256;
    r[WGC_SYS][0] = rx;     r[WGC_SYS][1] = top + 268;     r[WGC_SYS][2] = cw;     r[WGC_SYS][3] = 156;
    int ny = top + 436, nh = y + h - 16 - ny;
    r[WGC_NEWS][0] = lx; r[WGC_NEWS][1] = ny; r[WGC_NEWS][2] = w - 32; r[WGC_NEWS][3] = nh;
    return nh >= 120 ? 5 : 4;
}
static void wg_card(const int *r, int hov) {
    rrect(r[0], r[1], r[2], r[3], 8, 0xFFFFFF, hov ? 20 : 12);
    rstroke(r[0], r[1], r[2], r[3], 8, 0xFFFFFF, hov ? 36 : 22);
}
static void wg_card_head(const int *r, int app, const char *title, const char *right) {
    int x = r[0], y = r[1], w = r[2];
    if (app >= 0) aicon(app, 0, x + 12, y + 10, 255);
    ftext(x + (app >= 0 ? 42 : 14), y + 12, title, C_DIM, &F_SM);
    if (right && right[0]) { char t[64]; wg_fit(t, 64, right, w / 2 - 6, &F_SM); ftr(x + w - 14, y + 12, t, C_FAINT, &F_SM); }
}
static int wgb_news_app(void) { int a = wg_app("headlines"); return a >= 0 ? a : A_NEWS; }
static void wgb_news_btn(const int *r, int *bx, int *by, int *bw, int *bh) { *bx = r[0] + 14; *by = r[1] + 100; *bw = 148; *bh = 30; }

/* To Do rows: open tasks first (all lists), then finished ones */
static int wgb_todo_pick(int *L, int *I, int max) {
    int n = 0;
    for (int pass = 0; pass < 2; pass++) for (int l = 0; l < TODO_LISTS; l++) for (int i = 0; i < todo_n[l] && n < max; i++) if ((todo_done[l][i] != 0) == pass) { L[n] = l; I[n] = i; n++; }
    return n;
}
#define WGB_TODO_ROWS 5

static uint32_t wg_mem_t = 0xFFFF0000u, wg_mem_used_kb;
static uint32_t wg_mem_used(void) {                       /* kernel heap in use + page frames handed to programs */
    if (ticks - wg_mem_t >= 50) {
        wg_mem_t = ticks;
        uint32_t hk = heap - heap_start, fr = kheap_free_bytes(); if (fr > hk) fr = hk;
        wg_mem_used_kb = (hk - fr) / 1024 + pmm_used * 4;
    }
    return wg_mem_used_kb;
}

static void wgb_draw_weather(const int *r) {
    int x = r[0], y = r[1], w = r[2];
    wg_card(r, inr(mx, my, x, y, w, r[3]));
    wg_card_head(r, A_WEATHER, "Weather", wx_ok ? wx_f[0] : "");
    if (wx_ok) {
        wg_wx_glyph(x + 48, y + 76, 60, wg_wx_kind(wx_f[1]));
        int tx = x + 94;
        wg_temp(tx, y + 42, wx_f[2], C_TXT, &F_MID);
        char c[64]; wg_fit(c, 64, wx_f[1], w - (tx - x) - 12, &F_UI); ftext(tx, y + 80, c, C_TXT, &F_UI);
        int fw = ftext(tx, y + 102, "Feels like ", C_DIM, &F_SM); wg_temp(tx + fw, y + 102, wx_f[3], C_DIM, &F_SM);
        static const char *const LAB[3] = { "Humidity", "Wind", "Rain" };
        int colw = (w - 28) / 3;
        for (int i = 0; i < 3; i++) {
            int cx = x + 14 + i * colw; char v[32];
            ftext(cx, y + 128, LAB[i], C_FAINT, &F_SM);
            wg_fit(v, 32, wx_f[4 + i], colw - 6, &F_UIB); ftext(cx, y + 146, v, C_TXT, &F_UIB);
        }
    } else {
        wg_cloud(x + 46, y + 74, 58, 0x475569);
        const char *t1 = wx_busy ? "Loading weather..." : wx_err[0] ? "Weather isn't available" : "No weather yet";
        char e[64]; wg_fit(e, 64, t1, w - 100, &F_UIB); ftext(x + 92, y + 50, e, C_TXT, &F_UIB);
        if (wx_err[0]) { wg_fit(e, 64, wx_err, w - 100, &F_SM); ftext(x + 92, y + 74, e, C_DIM, &F_SM); }
        else { ftext(x + 92, y + 74, "Open Weather to load", C_DIM, &F_SM); ftext(x + 92, y + 92, "live conditions", C_DIM, &F_SM); }
        wg_btn(x + 14, y + r[3] - 46, 128, 30, "Open Weather", 1);
    }
}
static void wgb_draw_cal(const int *r) {
    int x = r[0], y = r[1], w = r[2];
    static const char *const WD[7] = { "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su" };
    char t[48], n[8];
    wg_card(r, inr(mx, my, x, y, w, r[3]));
    scpy(t, MONTH[(cmo_ + 11) % 12], 48); scat(t, " "); num_str((uint32_t)cy_, n); scat(t, n);
    wg_card_head(r, A_CAL, "Calendar", t);
    date_str(t, 1); ftext(x + 14, y + 40, t, C_TXT, &F_UIB);
    int gx = x + 10, cellw = (w - 20) / 7, hdr = y + 70, gy = y + 92, cellh = 26;
    for (int i = 0; i < 7; i++) ftc(gx + i * cellw + cellw / 2, hdr, WD[i], C_FAINT, &F_SM);
    int sun = weekday(cy_, cmo_, 1), start = sun == 0 ? 6 : sun - 1, days = ux_mdays(cmo_, cy_);
    int pm = cmo_ == 1 ? 12 : cmo_ - 1, pdays = ux_mdays(pm, cmo_ == 1 ? cy_ - 1 : cy_);
    int cells = (start + days + 6) / 7 * 7;
    for (int k = 0; k < cells; k++) {
        int cx = gx + (k % 7) * cellw + cellw / 2, cyy = gy + (k / 7) * cellh, d = k - start + 1;
        if (d < 1) { num_str((uint32_t)(pdays + d), n); ftc(cx, cyy, n, C_FAINT, &F_SM); continue; }
        if (d > days) { num_str((uint32_t)(d - days), n); ftc(cx, cyy, n, C_FAINT, &F_SM); continue; }
        num_str((uint32_t)d, n);
        if (d == cd_) { aadisc(cx, cyy + F_UI.h / 2, 12, ACC, 255); ftc(cx, cyy, n, 0x0B0F14, &F_UIB); }
        else ftc(cx, cyy, n, C_TXT, &F_UI);
    }
}
static void wgb_draw_todo(const int *r) {
    int x = r[0], y = r[1], w = r[2], h = r[3];
    int L[WGB_TODO_ROWS], I[WGB_TODO_ROWS], n = wgb_todo_pick(L, I, WGB_TODO_ROWS), left = 0;
    for (int l = 0; l < TODO_LISTS; l++) for (int i = 0; i < todo_n[l]; i++) if (!todo_done[l][i]) left++;
    char t[48];
    if (left) { num_str((uint32_t)left, t); scat(t, left == 1 ? " task left" : " tasks left"); } else scpy(t, n ? "All done" : "", 48);
    wg_card(r, inr(mx, my, x, y, w, h));
    wg_card_head(r, A_TODO, "To Do", t);
    for (int k = 0; k < n; k++) {
        int ry = y + 40 + k * 30, done = todo_done[L[k]][I[k]];
        if (inr(mx, my, x + 6, ry, w - 12, 28)) rrect(x + 6, ry, w - 12, 28, 4, 0xFFFFFF, 12);
        int ccx = x + 24, ccy = ry + 14;
        if (done) { aadisc(ccx, ccy, 8, ACC, 255); tline(ccx - 4, ccy, ccx - 1, ccy + 3, 2, 0x0B0F14); tline(ccx - 1, ccy + 3, ccx + 4, ccy - 3, 2, 0x0B0F14); }
        else { rstroke(ccx - 8, ccy - 8, 16, 16, 8, inr(mx, my, x + 10, ry, 28, 28) ? ACC : C_DIM, 255); }
        char s[80]; wg_fit(s, 80, todo_text[L[k]][I[k]], w - 56, &F_UI);
        int tw = ftext(x + 42, ry + (28 - F_UI.h) / 2, s, done ? C_FAINT : C_TXT, &F_UI);
        if (done) fill(x + 42, ry + 14, tw, 1, C_FAINT);
    }
    if (!n) { ftext(x + 14, y + 48, "No tasks yet", C_TXT, &F_UI); ftext(x + 14, y + 72, "Tasks you add in To Do show up here.", C_DIM, &F_SM); }
    int fy = y + h - 36, hov = inr(mx, my, x + 8, fy, 130, 28);
    if (hov) rrect(x + 8, fy, 130, 28, 4, 0xFFFFFF, 14);
    fill(x + 18, fy + 13, 11, 2, ACC); fill(x + 22, fy + 9, 2, 11, ACC);
    ftext(x + 38, fy + (28 - F_UI.h) / 2, "Add a task", ACC, &F_UI);
}
static void wgb_draw_sys(const int *r) {
    int x = r[0], y = r[1], w = r[2];
    char b[64], t[16];
    wg_card(r, inr(mx, my, x, y, w, r[3]));
    wg_card_head(r, A_TASK, "System", "Task Manager");
    const char *cn = cpu_name; while (*cn == ' ') cn++;
    wg_fit(b, 64, *cn ? cn : "x86-64 processor", w - 28, &F_SM); ftext(x + 14, y + 40, b, C_TXT, &F_SM);
    uint32_t s = ticks / 100;
    if (s >= 3600) { num_str(s / 3600, b); scat(b, " h "); num_str(s / 60 % 60, t); scat(b, t); scat(b, " min"); }
    else { num_str(s / 60, b); scat(b, " min "); num_str(s % 60, t); scat(b, t); scat(b, " s"); }
    int c2 = x + 14 + (w - 28) / 2;
    ftext(x + 14, y + 62, "Uptime", C_FAINT, &F_SM); ftext(x + 14, y + 78, b, C_TXT, &F_UIB);
    num_str((uint32_t)(smp_online > 0 ? smp_online : 1), b); scat(b, " online");
    ftext(c2, y + 62, "CPU cores", C_FAINT, &F_SM); ftext(c2, y + 78, b, C_TXT, &F_UIB);
    uint32_t used = wg_mem_used(), tot = mem_total_kb;
    ftext(x + 14, y + 106, "Memory", C_FAINT, &F_SM);
    if (tot) {
        if (used > tot) used = tot;
        num_str(used / 1024, b); scat(b, " MB of "); num_str(tot / 1024, t); scat(b, t); scat(b, " MB");
        ftr(x + w - 14, y + 106, b, C_TXT, &F_SM);
        int bw = w - 28, fw = (int)((uint64_t)bw * used / tot); if (fw < 6) fw = 6;
        rrect(x + 14, y + 130, bw, 6, 3, 0xFFFFFF, 30); rrect(x + 14, y + 130, fw, 6, 3, ACC, 255);
    } else ftr(x + w - 14, y + 106, "unknown", C_DIM, &F_SM);
}
static void wgb_draw_news(const int *r) {
    int x = r[0], y = r[1], w = r[2], h = r[3];
    static const uint32_t BAR[6] = { 0xF43F5E, 0xF59E0B, 0x22C55E, 0x3B82F6, 0xA855F7, 0x06B6D4 };
    wg_card(r, 0);
    wg_card_head(r, wgb_news_app(), "News", "68k.news");
    if (headlines_ok && headlines_n) {
        int rows = (h - 46) / 36;
        for (int i = 0; i < headlines_n && i < rows; i++) {
            int ry = y + 40 + i * 36;
            if (inr(mx, my, x + 6, ry, w - 12, 34)) rrect(x + 6, ry, w - 12, 34, 4, 0xFFFFFF, 14);
            rrect(x + 16, ry + 9, 3, 16, 1, BAR[i % 6], 255);
            char t[120]; wg_fit(t, 120, headlines_title[i], w - 48, &F_UI);
            ftext(x + 30, ry + (34 - F_UI.h) / 2, t, C_TXT, &F_UI);
        }
        return;
    }
    char e[96]; wg_fit(e, 96, headlines_err[0] ? headlines_err : "Top stories aren't loaded yet", w - 28, &F_UI);
    ftext(x + 14, y + 46, e, C_TXT, &F_UI);
    ftext(x + 14, y + 70, "Headlines come from 68k.news, fetched by Tenketsu's own network stack.", C_DIM, &F_SM);
    int bx, by, bw, bh; wgb_news_btn(r, &bx, &by, &bw, &bh);
    wg_btn(bx, by, bw, bh, headlines_err[0] ? "Try again" : "Load headlines", 1);
}
static void wgb_draw(void) {
    int x, y, w, h; wgb_geom(&x, &y, &w, &h);
    shadow(x, y, w, h, 8);
    glass(x, y, w, h, 8, 0x1C1E23, 228, 255);
    rstroke(x, y, w, h, 8, 0xFFFFFF, 34);
    char t[48];                                                    /* header: time, greeting, date, the user */
    clock_str(t); int tw = ftext(x + 24, y + 20, t, C_TXT, &F_MID);
    const char *g = ch_ < 5 ? "Good evening" : ch_ < 12 ? "Good morning" : ch_ < 17 ? "Good afternoon" : "Good evening";
    char gr[64]; scpy(gr, g, 64); if (acct_name[0]) { scat(gr, ", "); scat(gr, acct_name); }
    char gf[64]; wg_fit(gf, 64, gr, w - tw - 110, &F_UIB);
    ftext(x + 24 + tw + 18, y + 22, gf, C_TXT, &F_UIB);
    date_str(t, 1); ftext(x + 24 + tw + 18, y + 44, t, C_DIM, &F_SM);
    int ax = x + w - 44, ay = y + 38;
    if (inr(mx, my, ax - 20, ay - 20, 40, 40)) aadisc(ax, ay, 20, 0xFFFFFF, 26);
    aadisc(ax, ay, 16, ACC, 255);
    char ini[2] = { acct_name[0] ? acct_name[0] : 'T', 0 }; if (ini[0] >= 'a' && ini[0] <= 'z') ini[0] = (char)(ini[0] - 32);
    ftc(ax, ay - F_UIB.h / 2, ini, 0x0B0F14, &F_UIB);
    int r[5][4], nc = wgb_cards(r);
    wgb_draw_weather(r[WGC_WEATHER]); wgb_draw_cal(r[WGC_CAL]); wgb_draw_todo(r[WGC_TODO]); wgb_draw_sys(r[WGC_SYS]);
    if (nc > 4) wgb_draw_news(r[WGC_NEWS]);
}
static void wgb_launch(int a) { wgb_open = 0; open_app(a); }
static int wgb_click(int x, int y) {
    int bx, by, bw, bh; wgb_geom(&bx, &by, &bw, &bh);
    if (!inr(x, y, bx, by, bw, bh)) {
        wgb_open = 0;
        int tw = wg_taskbar_w();                                    /* its own taskbar button toggles it shut */
        return tw > 0 && inr(x, y, 8, FH - TBH + (TBH - 40) / 2, tw, 40);
    }
    if (inr(x, y, bx + bw - 64, by + 18, 40, 40)) { wgb_launch(A_SET); return 1; }
    int r[5][4], nc = wgb_cards(r);
    #define WG_IN(k) inr(x, y, r[k][0], r[k][1], r[k][2], r[k][3])
    if (WG_IN(WGC_WEATHER)) { wgb_launch(A_WEATHER); return 1; }
    if (WG_IN(WGC_CAL)) { wgb_launch(A_CAL); return 1; }
    if (WG_IN(WGC_SYS)) { wgb_launch(A_TASK); return 1; }
    if (WG_IN(WGC_TODO)) {
        int L[WGB_TODO_ROWS], I[WGB_TODO_ROWS], n = wgb_todo_pick(L, I, WGB_TODO_ROWS);
        for (int k = 0; k < n; k++) {
            int ry = r[WGC_TODO][1] + 40 + k * 30;
            if (inr(x, y, r[WGC_TODO][0] + 10, ry, 28, 28)) { todo_done[L[k]][I[k]] = !todo_done[L[k]][I[k]]; todo_save(); return 1; }
        }
        wgb_launch(A_TODO); return 1;
    }
    if (nc > 4 && WG_IN(WGC_NEWS)) {
        const int *nr = r[WGC_NEWS];
        if (headlines_ok && headlines_n) {
            int rows = (nr[3] - 46) / 36;
            for (int i = 0; i < headlines_n && i < rows; i++)
                if (inr(x, y, nr[0] + 6, nr[1] + 40 + i * 36, nr[2] - 12, 34)) { wgb_open = 0; open_app(A_BROWSER); browser_open(); b_navigate(headlines_href[i], 1); return 1; }
        } else {
            int qx, qy, qw, qh; wgb_news_btn(nr, &qx, &qy, &qw, &qh);
            if (inr(x, y, qx, qy, qw, qh)) { headlines_fetch(); return 1; }   /* same fetch the News Reader does */
        }
        wgb_launch(wgb_news_app()); return 1;
    }
    #undef WG_IN
    return 1;
}

/* ================================================================== Run box (Win+R) */
static char wgr_buf[72], wgr_last[72], wgr_err[96];
static int wgr_n, wgr_cur, wgr_sel;
static void wgr_show(void) {
    panels_close(); launcher = 0;
    wgr_open = 1; wgr_t0 = ticks; wgr_err[0] = 0;
    scpy(wgr_buf, wgr_last, 72); wgr_n = wgr_cur = (int)kstrlen(wgr_buf); wgr_sel = wgr_n > 0;   /* last command, selected */
}
static void wgr_geom(int *x, int *y, int *w, int *h) {
    *w = 420; *h = 216; *x = 12; *y = FH - TBH - 12 - *h;
    uint32_t t = ticks - wgr_t0; if (t < 12) { int k = 12 - (int)t; *y += k * k * 12 / 144; }
}
static void wgr_field(int x, int y, int w, int *fx, int *fy, int *fw, int *fh) { *fx = x + 70; *fy = y + 102; *fw = w - 70 - 20; *fh = 32; }
static void wgr_icon(int x, int y, int s) {
    rrect(x, y, s, s, s / 5, ACC, 255);
    int t = s >= 24 ? 3 : 2;
    tline(x + s * 32 / 100, y + s * 68 / 100, x + s * 68 / 100, y + s * 32 / 100, t, 0x0B0F14);
    tline(x + s * 40 / 100, y + s * 32 / 100, x + s * 68 / 100, y + s * 32 / 100, t, 0x0B0F14);
    tline(x + s * 68 / 100, y + s * 32 / 100, x + s * 68 / 100, y + s * 60 / 100, t, 0x0B0F14);
}
static void wgr_btns(int x, int y, int w, int h, int bx[3], int *by) { int bw = 86; *by = y + h - 44; bx[2] = x + w - 16 - bw; bx[1] = bx[2] - 8 - bw; bx[0] = bx[1] - 8 - bw; }
static void wgr_draw(void) {
    int x, y, w, h; wgr_geom(&x, &y, &w, &h);
    shadow(x, y, w, h, 8);
    glass(x, y, w, h, 8, 0x202226, 242, 255);
    wg_band(x + 1, y + h - 58, w - 2, 57, 7, 0x000000, 60);
    shade(x + 1, y + h - 58, w - 2, 1, 0xFFFFFF, 16);
    rstroke(x, y, w, h, 8, 0xFFFFFF, 36);
    wgr_icon(x + 12, y + 9, 16);                                   /* title bar */
    ftext(x + 36, y + (34 - F_SM.h) / 2, "Run", C_TXT, &F_SM);
    int cx = x + w - 42, chov = inr(mx, my, cx, y + 4, 38, 26);
    if (chov) rrect(cx, y + 4, 38, 26, 4, 0xC42B1C, 255);
    tline(cx + 14, y + 12, cx + 23, y + 21, 1, C_TXT); tline(cx + 23, y + 12, cx + 14, y + 21, 1, C_TXT);
    wgr_icon(x + 20, y + 46, 32);                                  /* body */
    ftext(x + 70, y + 44, "Type the name of a program, folder, document or", C_TXT, &F_SM);
    ftext(x + 70, y + 62, "website, and Tenketsu will open it for you.", C_TXT, &F_SM);
    int fx, fy, fw, fh; wgr_field(x, y, w, &fx, &fy, &fw, &fh);
    ftext(x + 20, fy + (fh - F_UI.h) / 2, "Open:", C_TXT, &F_UI);
    rrect(fx, fy, fw, fh, 4, 0x15171B, 255); rstroke(fx, fy, fw, fh, 4, 0xFFFFFF, 34);
    fill(fx + 2, fy + fh - 2, fw - 4, 2, ACC);                    /* focused text box: accent underline */
    wgr_buf[wgr_n] = 0;
    int st = 0; while (st < wgr_n && wg_adv(wgr_buf + st, wgr_n - st, &F_UI) > fw - 22) st++;   /* keep the end in view */
    if (wgr_cur < st) st = wgr_cur;
    int tx = fx + 10, ty = fy + (fh - F_UI.h) / 2;
    char vis[72]; int vn = 0; while (st + vn < wgr_n && wg_adv(wgr_buf + st, vn + 1, &F_UI) <= fw - 22) { vis[vn] = wgr_buf[st + vn]; vn++; } vis[vn] = 0;
    if (wgr_sel && wgr_n) { int sw = ftw(vis, &F_UI); rrect(tx - 1, fy + 6, sw + 2, fh - 12, 2, ACC, 210); ftext(tx, ty, vis, 0x0B0F14, &F_UI); }
    else {
        ftext(tx, ty, vis, C_TXT, &F_UI);
        if ((ticks / 50) % 2 == 0) fill(tx + wg_adv(wgr_buf + st, wgr_cur - st, &F_UI), fy + 7, 1, fh - 14, C_TXT);
    }
    if (wgr_err[0]) {
        aadisc(x + 77, y + 150, 7, 0xFF99A4, 255); fill(x + 76, y + 146, 2, 5, 0x15171B); fill(x + 76, y + 152, 2, 2, 0x15171B);
        char e[96]; wg_fit(e, 96, wgr_err, w - 110, &F_SM); ftext(x + 90, y + 150 - F_SM.h / 2, e, 0xFF99A4, &F_SM);
    }
    int bx[3], by; wgr_btns(x, y, w, h, bx, &by);
    wg_btn(bx[0], by, 86, 32, "OK", 1); wg_btn(bx[1], by, 86, 32, "Cancel", 0); wg_btn(bx[2], by, 86, 32, "Browse...", 0);
}
static int wgr_alias(const char *s) {
    static const struct { const char *k; int a; } AL[] = {
        { "cmd", A_TERM }, { "terminal", A_TERM }, { "powershell", A_TERM }, { "pwsh", A_TERM }, { "wt", A_TERM }, { "bash", A_TERM },
        { "sh", A_TERM }, { "tsh", A_TERM }, { "explorer", A_FILES }, { "file explorer", A_FILES }, { "control", A_SET },
        { "control panel", A_SET }, { "ms-settings:", A_SET }, { "settings", A_SET }, { "taskmgr", A_TASK }, { "task manager", A_TASK },
        { "notepad", A_EDIT }, { "wordpad", A_EDIT }, { "write", A_EDIT }, { "calc", A_CALC }, { "mspaint", A_PAINT },
        { "winver", A_ABOUT }, { "msinfo32", A_ABOUT }, { "msedge", A_BROWSER }, { "chrome", A_BROWSER }, { "firefox", A_BROWSER },
        { "iexplore", A_BROWSER }, { "snippingtool", A_SNIP }, { "stikynot", A_NOTES }, { "diskmgmt.msc", A_DISK }, { "ncpa.cpl", A_SEC },
    };
    for (int i = 0; i < (int)(sizeof AL / sizeof AL[0]); i++) if (wg_ieq(s, AL[i].k)) return AL[i].a;
    return -1;
}
static int wgr_is_url(const char *t) {
    if (wg_ipre(t, "http://") || wg_ipre(t, "https://") || wg_ipre(t, "www.")) return 1;
    static const char *const TLD[] = { ".com", ".org", ".net", ".in", ".io", ".ch", ".edu", ".gov", ".dev", ".news", ".co.uk" };
    int n = (int)kstrlen(t); for (int i = 0; i < n; i++) if (t[i] == ' ') return 0;
    for (int i = 0; i < (int)(sizeof TLD / sizeof TLD[0]); i++) { int k = (int)kstrlen(TLD[i]); if (n > k && wg_ieq(t + n - k, TLD[i])) return 1; }
    return 0;
}
static int wgr_launch(const char *t) {                          /* 1 = something opened */
    if (wgr_is_url(t)) { open_app(A_BROWSER); browser_open(); b_navigate(t, 1); return 1; }
    char base[72]; scpy(base, t, 72); int L = (int)kstrlen(base);
    if (L > 4 && wg_ieq(base + L - 4, ".exe")) base[L - 4] = 0;
    int a = wgr_alias(base);
    for (int i = 0; i < NAPP && a < 0; i++) if (AI[i].cmd && AI[i].cmd[0] != '_' && (wg_ieq(AI[i].cmd, base) || wg_ieq(AI[i].name, base))) a = i;
    if (a < 0) { int fi = fs_find(t); if (fi >= 0) { edit_load(fi); open_app(A_EDIT); return 1; } }
    if (a < 0 && kstrlen(base) >= 3) for (int i = 0; i < NAPP && a < 0; i++) if (AI[i].cmd && AI[i].cmd[0] != '_' && (wg_ipre(AI[i].cmd, base) || wg_ipre(AI[i].name, base))) a = i;
    if (a < 0) return 0;
    open_app(a);
    return 1;
}
static void wgr_exec(void) {
    char t[72]; int s = 0, e = wgr_n;
    wgr_buf[wgr_n] = 0;
    while (s < e && wgr_buf[s] == ' ') s++;
    while (e > s && wgr_buf[e - 1] == ' ') e--;
    scpy(t, wgr_buf + s, e - s + 1);
    if (!t[0]) return;
    if (wgr_launch(t)) { scpy(wgr_last, t, 72); wgr_open = 0; return; }
    char q[28]; scpy(q, t, 25); if (kstrlen(t) > 24) scat(q, "..");
    scpy(wgr_err, "Can't find '", 96); scat(wgr_err, q); scat(wgr_err, "'. Check the name and try again.");
    wgr_sel = 1; wgr_cur = wgr_n;
}
static void wgr_insert(char c) {
    if (wgr_sel) { wgr_n = wgr_cur = 0; wgr_sel = 0; }
    if (wgr_n >= 70) return;
    for (int i = wgr_n; i > wgr_cur; i--) wgr_buf[i] = wgr_buf[i - 1];
    wgr_buf[wgr_cur++] = c; wgr_n++; wgr_buf[wgr_n] = 0; wgr_err[0] = 0;
}
static int wgr_key(char c) {
    if (c == 27) { wgr_open = 0; return 1; }
    if (c == '\n') { wgr_exec(); return 1; }
    if (c == K_CA) { wgr_sel = 1; wgr_cur = wgr_n; return 1; }
    if (c == '\b') {
        if (wgr_sel) { wgr_n = wgr_cur = 0; wgr_sel = 0; }
        else if (wgr_cur > 0) { for (int i = wgr_cur - 1; i < wgr_n - 1; i++) wgr_buf[i] = wgr_buf[i + 1]; wgr_n--; wgr_cur--; }
        wgr_buf[wgr_n] = 0; wgr_err[0] = 0; return 1;
    }
    if (c == K_LEFT) { wgr_sel = 0; if (wgr_cur > 0) wgr_cur--; return 1; }
    if (c == K_RIGHT) { wgr_sel = 0; if (wgr_cur < wgr_n) wgr_cur++; return 1; }
    if (c == K_UP || c == K_DOWN) { if (wgr_last[0]) { scpy(wgr_buf, wgr_last, 72); wgr_n = wgr_cur = (int)kstrlen(wgr_buf); wgr_sel = 1; } return 1; }
    if (c >= ' ' && c < 127) wgr_insert(c);
    return 1;
}
static int wgr_click(int x, int y) {
    int px, py, w, h; wgr_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) { wgr_open = 0; return 0; }
    if (inr(x, y, px + w - 42, py + 4, 38, 26)) { wgr_open = 0; return 1; }
    int fx, fy, fw, fh; wgr_field(px, py, w, &fx, &fy, &fw, &fh);
    if (inr(x, y, fx, fy, fw, fh)) {                                /* caret to the clicked character */
        wgr_sel = 0; wgr_cur = 0;
        while (wgr_cur < wgr_n && wg_adv(wgr_buf, wgr_cur + 1, &F_UI) - F_UI.g[(unsigned char)wgr_buf[wgr_cur] - 32][0] / 2 < x - fx - 10) wgr_cur++;
        return 1;
    }
    int bx[3], by; wgr_btns(px, py, w, h, bx, &by);
    if (inr(x, y, bx[0], by, 86, 32)) { wgr_exec(); return 1; }
    if (inr(x, y, bx[1], by, 86, 32)) { wgr_open = 0; return 1; }
    if (inr(x, y, bx[2], by, 86, 32)) { wgr_open = 0; open_app(A_FILES); return 1; }
    return 1;
}

/* ================================================================== Win+X power-user menu */
static const struct { const char *l; int k; } WGM[] = {          /* k = the underlined access key's index */
    { "Installed apps", 10 }, { "System", 1 }, { "Network Connections", 3 }, { "Disk Management", 3 }, { "Terminal", 5 }, { 0, 0 },
    { "Task Manager", 0 }, { "Settings", 5 }, { "File Explorer", 5 }, { "Search", 0 }, { "Run", 0 }, { 0, 0 },
    { "Shut down or sign out", 2 }, { "Desktop", 0 },
};
#define WGM_N (int)(sizeof WGM / sizeof WGM[0])
#define WGM_ROW 30
#define WGM_SEP 9
static int wgm_sel = -1, wgm_lmx, wgm_lmy;
static void wgm_show(void) { panels_close(); launcher = 0; wgm_open = 1; wgm_t0 = ticks; wgm_sel = -1; wgm_lmx = mx; wgm_lmy = my; }
static void wgm_geom(int *x, int *y, int *w, int *h) {
    *w = 256; *h = 8; for (int i = 0; i < WGM_N; i++) *h += WGM[i].l ? WGM_ROW : WGM_SEP;
    int it[NMAX + TB_PINNED], n = dock_items(it);
    *x = tb_slot_x(n, 0); if (*x > FW - *w - 8) *x = FW - *w - 8; if (*x < 8) *x = 8;   /* above the Start button */
    *y = FH - TBH - 8 - *h;
    uint32_t t = ticks - wgm_t0; if (t < 12) { int k = 12 - (int)t; *y += k * k * 14 / 144; }
}
static int wgm_row_y(int y, int i) { int ry = y + 4; for (int k = 0; k < i; k++) ry += WGM[k].l ? WGM_ROW : WGM_SEP; return ry; }
static void wgm_draw(void) {
    int x, y, w, h; wgm_geom(&x, &y, &w, &h);
    int moved = mx != wgm_lmx || my != wgm_lmy; wgm_lmx = mx; wgm_lmy = my;
    shadow(x, y, w, h, 8);
    glass(x, y, w, h, 8, 0x202226, 238, 255);
    rstroke(x, y, w, h, 8, 0xFFFFFF, 36);
    for (int i = 0; i < WGM_N; i++) {
        int ry = wgm_row_y(y, i);
        if (!WGM[i].l) { shade(x + 1, ry + WGM_SEP / 2, w - 2, 1, 0xFFFFFF, 26); continue; }
        if (moved && inr(mx, my, x + 4, ry, w - 8, WGM_ROW)) wgm_sel = i;
        if (i == wgm_sel) rrect(x + 4, ry + 1, w - 8, WGM_ROW - 2, 4, 0xFFFFFF, 22);
        int ty = ry + (WGM_ROW - F_UI.h) / 2;
        ftext(x + 16, ty, WGM[i].l, C_TXT, &F_UI);
        int k = WGM[i].k, ux = x + 16 + wg_adv(WGM[i].l, k, &F_UI), uw = F_UI.g[(unsigned char)WGM[i].l[k] - 32][0];
        fill(ux, ty + F_UI.asc + 2, uw, 1, C_TXT);                    /* access key */
        if (i == 12) { int cx = x + w - 22, cy = ry + WGM_ROW / 2; tline(cx - 2, cy - 4, cx + 2, cy, 1, C_DIM); tline(cx + 2, cy, cx - 2, cy + 4, 1, C_DIM); }
    }
}
static void wgm_do(int i) {
    wgm_open = 0;
    switch (i) {
    case 0: start_open(); lall = 1; break;                                         /* Start, All apps */
    case 1: open_app(A_ABOUT); break;
    case 2: { int a = wg_app("network"); open_app(a >= 0 ? a : A_SEC); } break;
    case 3: open_app(A_DISK); break;
    case 4: open_app(A_TERM); break;
    case 6: open_app(A_TASK); break;
    case 7: open_app(A_SET); break;
    case 8: open_app(A_FILES); break;
    case 9: start_open(); break;
    case 10: wgr_show(); break;
    case 12: ui_qs_open = ui_nc_open = 0; ui_power_open = 1; break;
    case 13: show_desktop(); break;
    default: break;
    }
}
static int wgm_key(char c) {
    if (c == 27) { wgm_open = 0; return 1; }
    if (c == K_DOWN || c == K_UP) {
        int d = c == K_DOWN ? 1 : WGM_N - 1, i = wgm_sel < 0 ? (c == K_DOWN ? WGM_N - 1 : 0) : wgm_sel;
        do i = (i + d) % WGM_N; while (!WGM[i].l);
        wgm_sel = i; return 1;
    }
    if ((c == '\n' || c == ' ') && wgm_sel >= 0) { wgm_do(wgm_sel); return 1; }
    if (c == K_RIGHT && wgm_sel == 12) { wgm_do(12); return 1; }
    for (int i = 0; i < WGM_N; i++) if (WGM[i].l && wg_lc(WGM[i].l[WGM[i].k]) == wg_lc(c)) { wgm_do(i); return 1; }
    return 1;
}
static int wgm_click(int x, int y) {
    int px, py, w, h; wgm_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) { wgm_open = 0; return 0; }
    for (int i = 0; i < WGM_N; i++) if (WGM[i].l && inr(x, y, px + 4, wgm_row_y(py, i), w - 8, WGM_ROW)) { wgm_do(i); return 1; }
    return 1;
}

/* ================================================================== hooks */
static void wg_draw(void) {
    if (vd_open || launcher) { wg_close_all(); return; }          /* Task View or Start took over */
    if (wgb_open) wgb_draw();
    if (wgr_open) wgr_draw();
    if (wgm_open) wgm_draw();
}
static int wg_click(int x, int y) {
    if (wgm_open) return wgm_click(x, y);
    if (wgr_open) return wgr_click(x, y);
    if (wgb_open) return wgb_click(x, y);
    return 0;
}
static int wg_key(char c) {
    if (wgm_open) return wgm_key(c);
    if (wgr_open) return wgr_key(c);
    if (wgb_open) { if (c == 27) wgb_open = 0; return 1; }       /* the board has the focus while it is open */
    return 0;
}
static int wg_shortcut(int sc) {
    if (sc == SC_WIN_W) { if (wgb_open) wgb_open = 0; else wgb_show(); return 1; }
    if (sc == SC_WIN_R) { wgr_show(); return 1; }
    if (sc == SC_WIN_X) { if (wgm_open) wgm_open = 0; else wgm_show(); return 1; }
    if (sc == SC_CTRL_V && wgr_open) { if (clip_n) for (const char *p = clip_hist[0]; *p; p++) if (*p >= ' ' && *p < 127) wgr_insert(*p); return 1; }
    if (sc != SC_ALT_UP && sc != SC_PRTSC && wg_any_open()) wg_close_all();   /* any other shortcut takes over */
    return 0;
}
