/* Tenketsu OS — shell extras: OSK, magnifier, lock widgets, symbols, startup apps. */

static int ux_osk_open;
static int ux_mag_on;

/* ================================================================== shared chrome */
static void ux_panel(int x, int y, int w, int h, int r) {
    shadow(x, y, w, h, r);
    rrect(x, y, w, h, r, C_PANEL, 235);
    rstroke(x, y, w, h, r, 0xFFFFFF, 40);
}

static int ux_mdays(int m, int y) {
    static const int md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2) {
        int leap = ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    if (m < 1 || m > 12) return 30;
    return md[m - 1];
}

static void ux_date_line(char *out, int wd, int day, int month, int year) {
    static const char *const WDAY[7] = {
        "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
    };
    static const char *const MN[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    int i = 0, j;
    const char *w = WDAY[wd % 7];
    const char *m = MN[(month - 1) % 12];
    char num[12];
    while (w[i]) { out[i] = w[i]; i++; }
    out[i++] = ','; out[i++] = ' ';
    num_str((uint32_t)day, num);
    for (j = 0; num[j]; j++) out[i++] = num[j];
    out[i++] = ' ';
    j = 0;
    while (m[j]) out[i++] = m[j++];
    out[i++] = ' ';
    num_str((uint32_t)year, num);
    for (j = 0; num[j]; j++) out[i++] = num[j];
    out[i] = 0;
}

/* ================================================================== 1. On-screen keyboard */
static int ux_osk_shift;
static int ux_osk_flash_id = -1;
static uint32_t ux_osk_flash_t;

enum {
    UX_OK_CHAR = 0,
    UX_OK_BKSP = 1,
    UX_OK_ENTER = 2,
    UX_OK_SHIFT = 3,
    UX_OK_SPACE = 4
};

typedef struct {
    int row, col, span; /* span in half-key units; key unit ~56 */
    int kind;
    char ch;            /* lowercase letter / digit; ignored for specials */
    const char *lab;    /* label override; NULL => derive from ch */
} UxOskKey;

static const UxOskKey UX_OSK_KEYS[] = {
    /* row 0: numbers + backspace */
    { 0, 0, 2, UX_OK_CHAR, '1', 0 }, { 0, 2, 2, UX_OK_CHAR, '2', 0 },
    { 0, 4, 2, UX_OK_CHAR, '3', 0 }, { 0, 6, 2, UX_OK_CHAR, '4', 0 },
    { 0, 8, 2, UX_OK_CHAR, '5', 0 }, { 0, 10, 2, UX_OK_CHAR, '6', 0 },
    { 0, 12, 2, UX_OK_CHAR, '7', 0 }, { 0, 14, 2, UX_OK_CHAR, '8', 0 },
    { 0, 16, 2, UX_OK_CHAR, '9', 0 }, { 0, 18, 2, UX_OK_CHAR, '0', 0 },
    { 0, 20, 4, UX_OK_BKSP, 0, "Bksp" },
    /* row 1: QWERTY */
    { 1, 0, 2, UX_OK_CHAR, 'q', 0 }, { 1, 2, 2, UX_OK_CHAR, 'w', 0 },
    { 1, 4, 2, UX_OK_CHAR, 'e', 0 }, { 1, 6, 2, UX_OK_CHAR, 'r', 0 },
    { 1, 8, 2, UX_OK_CHAR, 't', 0 }, { 1, 10, 2, UX_OK_CHAR, 'y', 0 },
    { 1, 12, 2, UX_OK_CHAR, 'u', 0 }, { 1, 14, 2, UX_OK_CHAR, 'i', 0 },
    { 1, 16, 2, UX_OK_CHAR, 'o', 0 }, { 1, 18, 2, UX_OK_CHAR, 'p', 0 },
    /* row 2: ASDF + Enter */
    { 2, 1, 2, UX_OK_CHAR, 'a', 0 }, { 2, 3, 2, UX_OK_CHAR, 's', 0 },
    { 2, 5, 2, UX_OK_CHAR, 'd', 0 }, { 2, 7, 2, UX_OK_CHAR, 'f', 0 },
    { 2, 9, 2, UX_OK_CHAR, 'g', 0 }, { 2, 11, 2, UX_OK_CHAR, 'h', 0 },
    { 2, 13, 2, UX_OK_CHAR, 'j', 0 }, { 2, 15, 2, UX_OK_CHAR, 'k', 0 },
    { 2, 17, 2, UX_OK_CHAR, 'l', 0 }, { 2, 19, 4, UX_OK_ENTER, 0, "Enter" },
    /* row 3: Shift + ZXCV */
    { 3, 0, 3, UX_OK_SHIFT, 0, "Shift" },
    { 3, 3, 2, UX_OK_CHAR, 'z', 0 }, { 3, 5, 2, UX_OK_CHAR, 'x', 0 },
    { 3, 7, 2, UX_OK_CHAR, 'c', 0 }, { 3, 9, 2, UX_OK_CHAR, 'v', 0 },
    { 3, 11, 2, UX_OK_CHAR, 'b', 0 }, { 3, 13, 2, UX_OK_CHAR, 'n', 0 },
    { 3, 15, 2, UX_OK_CHAR, 'm', 0 },
    { 3, 17, 2, UX_OK_CHAR, ',', 0 }, { 3, 19, 2, UX_OK_CHAR, '.', 0 },
    { 3, 21, 2, UX_OK_CHAR, '?', 0 },
    /* row 4: space */
    { 4, 4, 16, UX_OK_SPACE, ' ', "Space" },
};

#define UX_NOSK ((int)(sizeof(UX_OSK_KEYS) / sizeof(UX_OSK_KEYS[0])))

static void ux_osk_geom(int *x, int *y, int *w, int *h) {
    *w = 760; *h = 250;
    *x = (FW - *w) / 2;
    *y = FH - *h - 96;
    if (*y < TOPH + 8) *y = TOPH + 8;
}

static void ux_osk_key_rect(int px, int py, int pw, const UxOskKey *k, int *kx, int *ky, int *kw, int *kh) {
    int unit = (pw - 28) / 24;
    int gap = 4;
    int row_h = 38;
    *kw = k->span * unit - gap;
    *kh = row_h;
    *kx = px + 14 + k->col * unit;
    *ky = py + 40 + k->row * (row_h + 6);
    (void)pw;
}

static char ux_osk_out_ch(const UxOskKey *k) {
    char c = k->ch;
    if (k->kind == UX_OK_CHAR && c >= 'a' && c <= 'z' && ux_osk_shift)
        return (char)(c - 'a' + 'A');
    if (k->kind == UX_OK_CHAR && c == ',' && ux_osk_shift) return ';';
    if (k->kind == UX_OK_CHAR && c == '.' && ux_osk_shift) return ':';
    if (k->kind == UX_OK_CHAR && c == '?' && ux_osk_shift) return '!';
    return c;
}

static void ux_osk_label(const UxOskKey *k, char *tmp, const char **out) {
    if (k->lab) { *out = k->lab; return; }
    tmp[0] = ux_osk_out_ch(k);
    tmp[1] = 0;
    *out = tmp;
}

static void ux_osk_draw(void) {
    int x, y, w, h, i;
    char tmp[4];
    if (!ux_osk_open) return;
    ux_osk_geom(&x, &y, &w, &h);
    ux_panel(x, y, w, h, 16);
    ftext(x + 18, y + 12, "Keyboard", C_TXT, &F_UIB);
    ftext(x + 110, y + 14, "Win + Ctrl + O", C_DIM, &F_SM);
    if (ux_osk_shift) {
        rrect(x + w - 88, y + 10, 70, 22, 8, ACC, 200);
        ftc(x + w - 53, y + 13, "SHIFT", 0x06121A, &F_SM);
    }

    for (i = 0; i < UX_NOSK; i++) {
        const UxOskKey *k = &UX_OSK_KEYS[i];
        int kx, ky, kw, kh, hov, flash;
        const char *lab;
        uint32_t fillc;
        unsigned fa;
        ux_osk_key_rect(x, y, w, k, &kx, &ky, &kw, &kh);
        hov = inr(mx, my, kx, ky, kw, kh);
        flash = (i == ux_osk_flash_id && (ticks - ux_osk_flash_t) < 18u);
        if (k->kind == UX_OK_SHIFT && ux_osk_shift) {
            fillc = ACC; fa = 230;
        } else if (flash) {
            fillc = ACC; fa = 240;
        } else {
            fillc = hov ? 0x2A3350 : 0x222A40;
            fa = hov ? 235u : 210u;
        }
        rrect(kx, ky, kw, kh, 10, fillc, fa);
        rstroke(kx, ky, kw, kh, 10, 0xFFFFFF, flash || (k->kind == UX_OK_SHIFT && ux_osk_shift) ? 70 : (hov ? 50 : 28));
        ux_osk_label(k, tmp, &lab);
        ftc(kx + kw / 2, ky + (kh - F_UI.h) / 2, lab,
            (flash || (k->kind == UX_OK_SHIFT && ux_osk_shift)) ? 0x06121A : C_TXT, &F_UI);
    }
}

static int ux_osk_click(int x, int y) {
    int px, py, w, h, i;
    if (!ux_osk_open) return 0;
    ux_osk_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) return 0;

    for (i = 0; i < UX_NOSK; i++) {
        const UxOskKey *k = &UX_OSK_KEYS[i];
        int kx, ky, kw, kh;
        char s[2];
        ux_osk_key_rect(px, py, w, k, &kx, &ky, &kw, &kh);
        if (!inr(x, y, kx, ky, kw, kh)) continue;
        ux_osk_flash_id = i;
        ux_osk_flash_t = ticks;
        if (k->kind == UX_OK_SHIFT) {
            ux_osk_shift = !ux_osk_shift;
            return 1;
        }
        if (k->kind == UX_OK_BKSP) {
            paste_text("\b");
            return 1;
        }
        if (k->kind == UX_OK_ENTER) {
            paste_text("\n");
            return 1;
        }
        if (k->kind == UX_OK_SPACE) {
            paste_text(" ");
            return 1;
        }
        s[0] = ux_osk_out_ch(k);
        s[1] = 0;
        paste_text(s);
        if (ux_osk_shift && k->ch >= 'a' && k->ch <= 'z')
            ux_osk_shift = 0; /* one-shot caps like a soft keyboard */
        return 1;
    }
    return 1;
}

/* ================================================================== 2. Magnifier */
#define UX_MAG_R 130
#define UX_MAG_SRC 130 /* source patch diameter; lens is 2x */

static uint32_t ux_mag_buf[UX_MAG_SRC * UX_MAG_SRC];

static void ux_mag_draw(void) {
    int cx, cy, r = UX_MAG_R, src_w = UX_MAG_SRC, src_h = UX_MAG_SRC, sx0, sy0, i, j;
    int half = UX_MAG_SRC / 2;
    if (!ux_mag_on) return;

    /* place lens offset from pointer so it does not cover it */
    cx = mx + 150;
    cy = my - 140;
    if (cx + r + 4 > FW) cx = mx - 150;
    if (cx - r < 4) cx = r + 4;
    if (cy - r < TOPH + 4) cy = my + 150;
    if (cy + r + 4 > FH) cy = FH - r - 4;
    if (cy - r < TOPH + 4) cy = TOPH + r + 4;

    sx0 = mx - half;
    sy0 = my - half;

    /* sample bb into a private buffer before drawing into the frame */
    for (j = 0; j < src_h; j++) {
        int sy = sy0 + j;
        for (i = 0; i < src_w; i++) {
            int sx = sx0 + i;
            uint32_t c = 0x0B0F1A;
            if ((unsigned)sx < (unsigned)FW && (unsigned)sy < (unsigned)FH)
                c = bb[sy * FW + sx];
            ux_mag_buf[j * src_w + i] = c;
        }
    }

    /* draw 2x circle from the buffer */
    for (j = -r; j <= r; j++) {
        int py = cy + j;
        if ((unsigned)py >= (unsigned)FH) continue;
        for (i = -r; i <= r; i++) {
            int px = cx + i;
            int d2, si, sj;
            uint32_t c;
            if ((unsigned)px >= (unsigned)FW) continue;
            d2 = i * i + j * j;
            if (d2 > r * r) continue;
            si = half + i / 2;
            sj = half + j / 2;
            if (si < 0) si = 0;
            if (sj < 0) sj = 0;
            if (si >= src_w) si = src_w - 1;
            if (sj >= src_h) sj = src_h - 1;
            c = ux_mag_buf[sj * src_w + si];
            if (d2 > (r - 3) * (r - 3))
                c = blend(c, ACC, 90);
            tgt[py * FW + px] = c;
        }
    }
    rstroke(cx - r, cy - r, r * 2, r * 2, r, ACC, 200);
    rstroke(cx - r + 2, cy - r + 2, r * 2 - 4, r * 2 - 4, r - 2, 0xFFFFFF, 70);
}

/* ================================================================== 3. Lock-screen widgets */
static void ux_mini_cal(int x, int y, int w, int year, int month, int today_d, int today_m, int today_y) {
    static const char *const WD[7] = { "M", "T", "W", "T", "F", "S", "S" };
    static const char *const MN[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    char title[40], num[8];
    int i, day, days, start, sun, cell_w, cell_h, gx, gy, hdr, ti = 0, j;
    const char *mn = MN[(month - 1) % 12];

    while (mn[ti]) { title[ti] = mn[ti]; ti++; }
    title[ti++] = ' ';
    num_str((uint32_t)year, num);
    for (j = 0; num[j]; j++) title[ti++] = num[j];
    title[ti] = 0;

    ftc(x + w / 2, y + 4, title, C_TXT, &F_UIB);
    hdr = y + 26;
    gx = x + 6;
    gy = hdr + 18;
    cell_w = (w - 12) / 7;
    cell_h = 18;

    for (i = 0; i < 7; i++)
        ftc(gx + i * cell_w + cell_w / 2, hdr, WD[i], C_DIM, &F_SM);

    sun = weekday(year, month, 1);
    start = sun == 0 ? 6 : sun - 1;
    days = ux_mdays(month, year);

    for (day = 1; day <= days; day++) {
        int idx = start + day - 1;
        int col = idx % 7;
        int row = idx / 7;
        int cx = gx + col * cell_w + cell_w / 2;
        int cy = gy + row * cell_h;
        num_str((uint32_t)day, num);
        if (day == today_d && month == today_m && year == today_y) {
            aadisc(cx, cy + F_SM.h / 2, 9, ACC, 220);
            ftc(cx, cy, num, C_TXT, &F_SM);
        } else {
            ftc(cx, cy, num, C_TXT, &F_SM);
        }
    }
}

static void ux_lock_widgets(int off_y) {
    int hh, mm, ss, dd, mo, yr, wd;
    char dline[48];
    int base_y = FH - 250 - off_y;
    int c1x = 18, c1w = 210, c1h = 230;
    int c2x = 240, c2w = 220, c2h = 108;
    int c3x = 240, c3w = 220, c3h = 108;
    int c3y = base_y;
    int c2y = base_y + 122;

    if (base_y < 8 - off_y) base_y = 8 - off_y;

    rtc_read(&hh, &mm, &ss, &dd, &mo, &yr);
    (void)hh; (void)mm; (void)ss;
    wd = weekday(yr, mo, dd);
    ux_date_line(dline, wd, dd, mo, yr);

    /* calendar card */
    ux_panel(c1x, base_y, c1w, c1h, 16);
    ftext(c1x + 14, base_y + 12, dline, C_TXT, &F_SM);
    shade(c1x + 12, base_y + 34, c1w - 24, 1, 0xFFFFFF, 28);
    ux_mini_cal(c1x + 8, base_y + 42, c1w - 16, yr, mo, dd, mo, yr);

    /* privacy card */
    ux_panel(c3x, c3y, c3w, c3h, 16);
    rrect(c3x + 14, c3y + 16, 8, 8, 4, ACC, 255);
    ftext(c3x + 30, c3y + 14, "Tenketsu OS", C_TXT, &F_UIB);
    ftext(c3x + 14, c3y + 42, "private by design", C_DIM, &F_UI);
    ftext(c3x + 14, c3y + 68, "Local-first. No accounts.", C_FAINT, &F_SM);
    ftext(c3x + 14, c3y + 86, "Your machine, your data.", C_FAINT, &F_SM);

    /* weather card */
    ux_panel(c2x, c2y, c2w, c2h, 16);
    ftext(c2x + 14, c2y + 14, "Weather", C_TXT, &F_UIB);
    if (weather_ok) {
        ftext(c2x + 14, c2y + 44, weather_line, C_TXT, &F_UI);
    } else {
        ftext(c2x + 14, c2y + 44, "Weather: open the", C_DIM, &F_SM);
        ftext(c2x + 14, c2y + 64, "Weather app", C_DIM, &F_SM);
    }
}

/* ================================================================== 4. Symbols & kaomoji */
static const char *const ux_symbols[] = {
    "->", "<-", "<=>", "=>", "<=", "<>",
    "(c)", "(TM)", "(R)", "+/-", "x", "deg",
    "...", "*", "#", "@", "&", "%",
    "~", "^", "|", "_", "+", "=",
    "<<", ">>", "!=", ">=", "::", "--",
    "**", "1/2"
};
static const char *const ux_kaomoji[] = {
    "(^_^)", "(T_T)", "\\(^o^)/", "(>_<)",
    "(-_-)zzz", "<(o_o<)", "(*_*)", "( ._.)",
    "(^o^)", "(>_<)/", "(-_-)", "(^_~)",
    "\\(^_^)/", "(;_;)", "(o_o)", "(^_^;)",
    "(=_=)", "(>_<;)", "\\(o_o)/", "(~_~)"
};
static int ux_nsym = (int)(sizeof(ux_symbols) / sizeof(ux_symbols[0]));
static int ux_nkao = (int)(sizeof(ux_kaomoji) / sizeof(ux_kaomoji[0]));

static void ux_symbols_draw(int x, int y, int w, int h, int tab) {
    const char *const *list = tab ? ux_kaomoji : ux_symbols;
    int n = tab ? ux_nkao : ux_nsym;
    int cols = tab ? 2 : 4;
    int cell_w = (w - 24) / cols;
    int cell_h = tab ? 34 : 30;
    int i, gx = x + 12, gy = y + 12;
    int max_rows = (h - 24) / cell_h;
    if (max_rows < 1) max_rows = 1;

    for (i = 0; i < n; i++) {
        int col = i % cols;
        int row = i / cols;
        int cx, cy, hov, tw;
        if (row >= max_rows) break;
        cx = gx + col * cell_w;
        cy = gy + row * cell_h;
        hov = inr(mx, my, cx, cy, cell_w - 6, cell_h - 4);
        if (hov) {
            rrect(cx, cy, cell_w - 6, cell_h - 4, 8, ACC, 70);
            rstroke(cx, cy, cell_w - 6, cell_h - 4, 8, ACC, 140);
        } else {
            rrect(cx, cy, cell_w - 6, cell_h - 4, 8, 0x222A40, 180);
            rstroke(cx, cy, cell_w - 6, cell_h - 4, 8, 0xFFFFFF, 22);
        }
        tw = ftw(list[i], &F_SM);
        ftext(cx + (cell_w - 6 - tw) / 2, cy + (cell_h - 4 - F_SM.h) / 2, list[i], C_TXT, &F_SM);
    }
}

static int ux_symbols_click(int lx, int ly, int w, int tab) {
    const char *const *list = tab ? ux_kaomoji : ux_symbols;
    int n = tab ? ux_nkao : ux_nsym;
    int cols = tab ? 2 : 4;
    int cell_w = (w - 24) / cols;
    int cell_h = tab ? 34 : 30;
    int i, gx = 12, gy = 12;
    /* h is not passed; use a generous row budget for hit-testing */
    int max_rows = 12;

    for (i = 0; i < n; i++) {
        int col = i % cols;
        int row = i / cols;
        int cx, cy;
        if (row >= max_rows) break;
        cx = gx + col * cell_w;
        cy = gy + row * cell_h;
        if (inr(lx, ly, cx, cy, cell_w - 6, cell_h - 4)) {
            paste_text(list[i]);
            return 1;
        }
    }
    return 0;
}

/* ================================================================== 5. Startup apps panel */
static int ux_startup_scroll;
static int ux_startup_last_h = 360;

static int ux_startup_find(int a) {
    int i;
    for (i = 0; i < n_startup && i < 8; i++)
        if (startup_apps[i] == a) return i;
    return -1;
}

static void ux_startup_toggle(int a) {
    int idx = ux_startup_find(a);
    if (idx >= 0) {
        int j;
        for (j = idx; j < n_startup - 1; j++) startup_apps[j] = startup_apps[j + 1];
        if (n_startup > 0) n_startup--;
        return;
    }
    if (n_startup >= 8) return;
    startup_apps[n_startup++] = a;
}

static void ux_draw_switch(int x, int y, int on) {
    rrect(x, y, 46, 24, 12, on ? ACC : 0x475569, 255);
    aadisc(on ? x + 34 : x + 12, y + 12, 9, 0xFFFFFF, 255);
}

static void ux_startup_draw(int x, int y, int w, int h) {
    int row_h = 40;
    int top = 44;
    int vis = (h - top - 16) / row_h;
    int max_scroll, i, gy;
    char sub[40];
    int nshow;

    ux_startup_last_h = h;
    if (vis < 1) vis = 1;
    max_scroll = napp - vis;
    if (max_scroll < 0) max_scroll = 0;
    if (ux_startup_scroll > max_scroll) ux_startup_scroll = max_scroll;
    if (ux_startup_scroll < 0) ux_startup_scroll = 0;

    ftext(x + 16, y + 12, "Startup apps", C_TXT, &F_UIB);
    {
        char nbuf[12];
        int k = 0;
        num_str((uint32_t)n_startup, nbuf);
        sub[0] = 0;
        while (nbuf[k]) { sub[k] = nbuf[k]; k++; }
        sub[k++] = '/'; sub[k++] = '8'; sub[k++] = ' ';
        sub[k++] = 's'; sub[k++] = 'e'; sub[k++] = 'l'; sub[k++] = 'e';
        sub[k++] = 'c'; sub[k++] = 't'; sub[k++] = 'e'; sub[k++] = 'd';
        sub[k] = 0;
        ftext(x + 140, y + 14, sub, C_DIM, &F_SM);
    }

    {
        int up_hov = inr(mx, my, x + w - 52, y + 10, 18, 18);
        int dn_hov = inr(mx, my, x + w - 30, y + 10, 18, 18);
        rrect(x + w - 52, y + 10, 18, 18, 6, up_hov ? 0x2A3350 : 0x222A40, 220);
        rrect(x + w - 30, y + 10, 18, 18, 6, dn_hov ? 0x2A3350 : 0x222A40, 220);
        ftc(x + w - 43, y + 11, "^", C_TXT, &F_SM);
        ftc(x + w - 21, y + 11, "v", C_TXT, &F_SM);
    }

    shade(x + 14, y + 38, w - 28, 1, 0xFFFFFF, 24);

    gy = y + top;
    nshow = 0;
    for (i = ux_startup_scroll; i < napp && nshow < vis; i++) {
        int on = ux_startup_find(i) >= 0;
        int hov = inr(mx, my, x + 12, gy, w - 24, row_h - 4);
        int ry = gy;
        rrect(x + 12, ry, w - 24, row_h - 4, 12, hov ? 0x2A3350 : 0x1C2438, hov ? 230 : 200);
        if (on) rstroke(x + 12, ry, w - 24, row_h - 4, 12, ACC, 100);
        else rstroke(x + 12, ry, w - 24, row_h - 4, 12, 0xFFFFFF, 22);
        aicon(i, 0, x + 22, ry + (row_h - 4 - 22) / 2, 255);
        ftext(x + 52, ry + (row_h - 4 - F_UI.h) / 2, AI[i].name, C_TXT, &F_UI);
        ux_draw_switch(x + w - 70, ry + (row_h - 4 - 24) / 2, on);
        gy += row_h;
        nshow++;
    }

    if (n_startup >= 8)
        ftc(x + w / 2, y + h - 18, "Maximum of 8 startup apps", C_FAINT, &F_SM);
}

static int ux_startup_click(int lx, int ly, int w) {
    int row_h = 40;
    int top = 44;
    int h = ux_startup_last_h;
    int vis = (h - top - 16) / row_h;
    int i, nshow, gy;
    if (vis < 1) vis = 1;

    if (inr(lx, ly, w - 52, 10, 18, 18)) {
        if (ux_startup_scroll > 0) ux_startup_scroll--;
        return 1;
    }
    if (inr(lx, ly, w - 30, 10, 18, 18)) {
        ux_startup_scroll++;
        return 1;
    }

    gy = top;
    nshow = 0;
    for (i = ux_startup_scroll; i < napp && nshow < vis; i++) {
        if (inr(lx, ly, 12, gy, w - 24, row_h - 4)) {
            ux_startup_toggle(i);
            return 1;
        }
        gy += row_h;
        nshow++;
    }
    return 0;
}
