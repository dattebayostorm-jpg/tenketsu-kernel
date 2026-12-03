/* Tenketsu OS — Tools batch D: colorpick, banner, dice, coin, bmi, age, emi, tip, wordcount, caseconv. */

/* ================================================================== colorpick */
static int colorpick_r = 34, colorpick_g = 211, colorpick_b = 238;
static int colorpick_drag; /* 1=R 2=G 3=B */
static uint32_t colorpick_saved[12];
static int colorpick_nsave;

static uint32_t colorpick_rgb(void) {
    return ((uint32_t)colorpick_r << 16) | ((uint32_t)colorpick_g << 8) | (uint32_t)colorpick_b;
}

static void colorpick_hex(char *o) {
    static const char *H = "0123456789ABCDEF";
    uint32_t c = colorpick_rgb();
    o[0] = '#';
    o[1] = H[(c >> 20) & 15]; o[2] = H[(c >> 16) & 15];
    o[3] = H[(c >> 12) & 15]; o[4] = H[(c >> 8) & 15];
    o[5] = H[(c >> 4) & 15];  o[6] = H[c & 15];
    o[7] = 0;
}

static void colorpick_open(void) {
    colorpick_drag = 0;
    if (!colorpick_nsave) {
        colorpick_saved[0] = 0xEF4444; colorpick_saved[1] = 0xF59E0B;
        colorpick_saved[2] = 0x22C55E; colorpick_saved[3] = 0x22D3EE;
        colorpick_saved[4] = 0x3B82F6; colorpick_saved[5] = 0xA855F7;
        colorpick_saved[6] = 0xEC4899; colorpick_saved[7] = 0xF8FAFC;
        colorpick_saved[8] = 0x94A3B8; colorpick_saved[9] = 0x1E293B;
        colorpick_saved[10] = 0x0F172A; colorpick_saved[11] = ACC;
        colorpick_nsave = 12;
    }
}

static void colorpick_set_slider(int which, int lx, int x0, int sw) {
    int v = (lx - x0) * 255 / sw;
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    if (which == 1) colorpick_r = v;
    else if (which == 2) colorpick_g = v;
    else if (which == 3) colorpick_b = v;
}

static void colorpick_draw_slider(int x, int y, int w, int val, uint32_t col, const char *lab) {
    char n[8];
    ftext(x, y - 2, lab, C_DIM, &F_SM);
    rrect(x + 28, y, w - 80, 14, 7, 0x0E1424, 220);
    if (val > 0) rrect(x + 28, y, val * (w - 80) / 255, 14, 7, col, 240);
    aadisc(x + 28 + val * (w - 80) / 255, y + 7, 8, C_TXT, 255);
    aadisc(x + 28 + val * (w - 80) / 255, y + 7, 5, col, 255);
    num_str((uint32_t)val, n);
    ftr(x + w, y, n, C_TXT, &F_SM);
}

static void colorpick_draw(int x, int y, int w, int h) {
    int pad = 16, i, sx, sy, sc = 36;
    char hex[10];
    uint32_t col = colorpick_rgb();
    (void)h;

    ftext(x + pad, y + 12, "Color Picker", C_TXT, &F_TITLE);

    rrect(x + pad, y + 48, w - 2 * pad, 110, 14, C_PANEL, 230);
    rrect(x + pad + 14, y + 60, 120, 86, 12, col, 255);
    rstroke(x + pad + 14, y + 60, 120, 86, 12, 0xFFFFFF, 50);
    colorpick_hex(hex);
    ftext(x + pad + 150, y + 78, hex, C_TXT, &F_TITLE);
    ftext(x + pad + 150, y + 112, "Current colour", C_DIM, &F_SM);

    rrect(x + pad, y + 172, w - 2 * pad, 140, 12, C_PANEL, 230);
    colorpick_draw_slider(x + pad + 14, y + 190, w - 2 * pad - 28, colorpick_r, 0xEF4444, "R");
    colorpick_draw_slider(x + pad + 14, y + 230, w - 2 * pad - 28, colorpick_g, 0x22C55E, "G");
    colorpick_draw_slider(x + pad + 14, y + 270, w - 2 * pad - 28, colorpick_b, 0x3B82F6, "B");

    ftext(x + pad, y + 328, "Saved swatches", C_DIM, &F_SM);
    for (i = 0; i < 12; i++) {
        sx = x + pad + (i % 6) * (sc + 8);
        sy = y + 352 + (i / 6) * (sc + 8);
        rrect(sx, sy, sc, sc, 8, colorpick_saved[i], 255);
        rstroke(sx, sy, sc, sc, 8, 0xFFFFFF, 40);
    }
    button(x + w - pad - 110, y + 448, 110, 30, "Save colour", 1);
}

static void colorpick_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 420, i, sx, sy, sc = 36, sw;
    if (kind == 3) { colorpick_drag = 0; return; }
    if (kind == 2 && colorpick_drag) {
        sw = w - 2 * pad - 28 - 80;
        colorpick_set_slider(colorpick_drag, lx, pad + 14 + 28, sw > 1 ? sw : 1);
        return;
    }
    if (kind != 1) return;
    sw = w - 2 * pad - 28 - 80;
    if (inr(lx, ly, pad + 14 + 28, 190, sw, 14)) {
        colorpick_drag = 1; colorpick_set_slider(1, lx, pad + 14 + 28, sw); return;
    }
    if (inr(lx, ly, pad + 14 + 28, 230, sw, 14)) {
        colorpick_drag = 2; colorpick_set_slider(2, lx, pad + 14 + 28, sw); return;
    }
    if (inr(lx, ly, pad + 14 + 28, 270, sw, 14)) {
        colorpick_drag = 3; colorpick_set_slider(3, lx, pad + 14 + 28, sw); return;
    }
    for (i = 0; i < 12; i++) {
        sx = pad + (i % 6) * (sc + 8);
        sy = 352 + (i / 6) * (sc + 8);
        if (inr(lx, ly, sx, sy, sc, sc)) {
            uint32_t c = colorpick_saved[i];
            colorpick_r = (int)((c >> 16) & 255);
            colorpick_g = (int)((c >> 8) & 255);
            colorpick_b = (int)(c & 255);
            return;
        }
    }
    if (inr(lx, ly, w - pad - 110, 448, 110, 30)) {
        colorpick_saved[colorpick_nsave % 12] = colorpick_rgb();
        colorpick_nsave++;
    }
}

static void colorpick_key(char c) { (void)c; }
static void colorpick_tick(void) { }

/* ================================================================== banner */
#define BANNER_MAX 12
static char banner_text[BANNER_MAX];
static int banner_n;

/* 5-wide rows, bit4 = left. A-Z then 0-9 */
static const unsigned char banner_glyph[36][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x01,0x01,0x01,0x01,0x11,0x11,0x0E},
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F},
    {0x1F,0x01,0x02,0x06,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}
};

static int banner_idx(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= '0' && c <= '9') return 26 + (c - '0');
    return -1;
}

static void banner_open(void) {
    if (!banner_n) { scpy(banner_text, "TENKETSU", BANNER_MAX); banner_n = 8; }
}

static void banner_draw_glyph(int x, int y, int gi, int cell, uint32_t col) {
    int r, c;
    if (gi < 0) return;
    for (r = 0; r < 7; r++) {
        unsigned char row = banner_glyph[gi][r];
        for (c = 0; c < 5; c++) {
            if (row & (1 << (4 - c)))
                ftext(x + c * cell, y + r * cell, "#", col, &F_MONO);
        }
    }
}

static void banner_draw(int x, int y, int w, int h) {
    int pad = 16, i, px, total_w, gx, gy, gi;
    char show[BANNER_MAX];

    ftext(x + pad, y + 12, "ASCII Banner", C_TXT, &F_TITLE);
    rrect(x + pad, y + 48, w - 2 * pad, 36, 10, 0x0B1220, 240);
    rstroke(x + pad, y + 48, w - 2 * pad, 36, 10, ACC, 180);
    scpy(show, banner_text, BANNER_MAX);
    if (banner_n)
        ftext(x + pad + 14, y + 56, show, C_TXT, &F_UI);
    else
        ftext(x + pad + 14, y + 56, "Type text...", C_FAINT, &F_UI);
    if ((ticks / 50) % 2 == 0)
        fill(x + pad + 14 + ftw(show, &F_UI), y + 56, 2, F_UI.h - 2, ACC);

    rrect(x + pad, y + 100, w - 2 * pad, h - 116, 12, C_PANEL, 230);
    if (!banner_n) {
        ftc(x + w / 2, y + h / 2, "Letters become # art", C_DIM, &F_UI);
        return;
    }
    px = banner_n <= 6 ? 14 : (banner_n <= 9 ? 12 : 10);
    total_w = banner_n * (5 * px + px) - px;
    gx = x + (w - total_w) / 2;
    gy = y + 100 + (h - 116 - 7 * px) / 2;
    for (i = 0; i < banner_n; i++) {
        gi = banner_idx(banner_text[i]);
        if (gi >= 0) banner_draw_glyph(gx, gy, gi, px, ACC);
        gx += 5 * px + px;
    }
    ftc(x + w / 2, y + h - 28, "ASCII letters built from #", C_FAINT, &F_SM);
}

static void banner_mouse(int lx, int ly, int kind) { (void)lx; (void)ly; (void)kind; }

static void banner_key(char c) {
    if (c == '\b') {
        if (banner_n) banner_text[--banner_n] = 0;
        return;
    }
    if (c == 27) { banner_n = 0; banner_text[0] = 0; return; }
    if (c >= 32 && c < 127 && banner_n < BANNER_MAX - 1) {
        banner_text[banner_n++] = c;
        banner_text[banner_n] = 0;
    }
}

static void banner_tick(void) { }

/* ================================================================== dice */
static int dice_n = 2;
static int dice_vals[6];
static int dice_total;
static uint32_t dice_rng;
static int dice_spin;
static uint32_t dice_spin_t;

static uint32_t dice_rnd(void) {
    uint32_t x = dice_rng ? dice_rng : (ticks | 1u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    dice_rng = x ? x : 1u;
    return dice_rng;
}

static void dice_roll(void) {
    int i;
    dice_total = 0;
    for (i = 0; i < dice_n; i++) {
        dice_vals[i] = 1 + (int)(dice_rnd() % 6u);
        dice_total += dice_vals[i];
    }
    dice_spin = 1;
    dice_spin_t = ticks;
}

static void dice_open(void) {
    if (!dice_rng) dice_rng = ticks ? ticks : 1u;
    if (!dice_vals[0]) dice_roll();
    dice_spin = 0;
}

static void dice_draw_face(int x, int y, int s, int v) {
    int cx = x + s / 2, cy = y + s / 2, o = s / 4, r = s / 12;
    if (r < 3) r = 3;
    rrect(x, y, s, s, 10, 0xF8FAFC, 255);
    rstroke(x, y, s, s, 10, 0xCBD5E1, 200);
    if (v == 1 || v == 3 || v == 5) aadisc(cx, cy, r, 0x0F172A, 255);
    if (v >= 2) { aadisc(cx - o, cy - o, r, 0x0F172A, 255); aadisc(cx + o, cy + o, r, 0x0F172A, 255); }
    if (v >= 4) { aadisc(cx + o, cy - o, r, 0x0F172A, 255); aadisc(cx - o, cy + o, r, 0x0F172A, 255); }
    if (v == 6) { aadisc(cx - o, cy, r, 0x0F172A, 255); aadisc(cx + o, cy, r, 0x0F172A, 255); }
}

static void dice_draw(int x, int y, int w, int h) {
    int pad = 16, i, s, gap, tw, bx, show;
    char buf[24], a[8];

    ftext(x + pad, y + 12, "Dice", C_TXT, &F_TITLE);
    ftext(x + pad, y + 48, "How many", C_DIM, &F_SM);
    for (i = 1; i <= 6; i++) {
        bx = x + pad + (i - 1) * 44;
        rrect(bx, y + 70, 38, 28, 8, dice_n == i ? ACC : C_PANEL, 230);
        num_str((uint32_t)i, a);
        ftc(bx + 19, y + 76, a, dice_n == i ? 0x06121A : C_TXT, &F_UIB);
    }

    rrect(x + pad, y + 116, w - 2 * pad, h - 180, 12, C_PANEL, 230);
    s = dice_n <= 3 ? 88 : (dice_n <= 4 ? 72 : 58);
    gap = 12;
    tw = dice_n * s + (dice_n - 1) * gap;
    bx = x + (w - tw) / 2;
    for (i = 0; i < dice_n; i++) {
        show = dice_vals[i];
        if (dice_spin) show = 1 + (int)((ticks + (uint32_t)i * 17u) % 6u);
        dice_draw_face(bx + i * (s + gap), y + 116 + (h - 180 - s) / 2, s, show);
    }

    num_str((uint32_t)dice_total, a);
    scpy(buf, "Total  ", 24);
    scat(buf, a);
    ftc(x + w / 2, y + h - 52, dice_spin ? "Rolling..." : buf, C_TXT, &F_TITLE);
    button(x + w / 2 - 55, y + h - 36, 110, 28, "Roll", 1);
}

static void dice_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 440, h = 400, i, bx;
    if (kind != 1) return;
    for (i = 1; i <= 6; i++) {
        bx = pad + (i - 1) * 44;
        if (inr(lx, ly, bx, 70, 38, 28)) { dice_n = i; dice_roll(); return; }
    }
    if (inr(lx, ly, w / 2 - 55, h - 36, 110, 28)) dice_roll();
}

static void dice_key(char c) {
    if (c >= '1' && c <= '6') { dice_n = c - '0'; dice_roll(); }
    else if (c == ' ' || c == '\n') dice_roll();
}

static void dice_tick(void) {
    if (dice_spin && ticks - dice_spin_t > 35u) {
        dice_spin = 0;
        /* final values already set at roll start; re-roll once more for reveal */
        {
            int i, t = 0;
            for (i = 0; i < dice_n; i++) {
                dice_vals[i] = 1 + (int)(dice_rnd() % 6u);
                t += dice_vals[i];
            }
            dice_total = t;
        }
    }
}

/* ================================================================== coin */
static int coin_side;       /* 0 heads 1 tails */
static int coin_heads, coin_tails;
static int coin_anim;
static uint32_t coin_anim_t;
static uint32_t coin_rng;

static uint32_t coin_rnd(void) {
    uint32_t x = coin_rng ? coin_rng : (ticks | 1u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    coin_rng = x ? x : 1u;
    return coin_rng;
}

static void coin_flip(void) {
    coin_side = (int)(coin_rnd() & 1u);
    if (coin_side) coin_tails++; else coin_heads++;
    coin_anim = 1;
    coin_anim_t = ticks;
}

static void coin_open(void) {
    if (!coin_rng) coin_rng = ticks ? ticks : 1u;
    coin_anim = 0;
}

static void coin_draw(int x, int y, int w, int h) {
    int pad = 16, cx = x + w / 2, cy = y + 190, R = 70;
    int phase, flat;
    char a[8], b[8], buf[40];
    uint32_t gold = 0xFBBF24, dark = 0xB45309;

    ftext(x + pad, y + 12, "Coin Flip", C_TXT, &F_TITLE);

    rrect(x + pad, y + 48, (w - 2 * pad - 10) / 2, 54, 12, C_PANEL, 230);
    rrect(x + pad + (w - 2 * pad - 10) / 2 + 10, y + 48, (w - 2 * pad - 10) / 2, 54, 12, C_PANEL, 230);
    num_str((uint32_t)coin_heads, a);
    num_str((uint32_t)coin_tails, b);
    ftc(x + pad + (w - 2 * pad - 10) / 4, y + 56, "Heads", C_DIM, &F_SM);
    ftc(x + pad + (w - 2 * pad - 10) / 4, y + 74, a, C_TXT, &F_TITLE);
    ftc(x + w - pad - (w - 2 * pad - 10) / 4, y + 56, "Tails", C_DIM, &F_SM);
    ftc(x + w - pad - (w - 2 * pad - 10) / 4, y + 74, b, C_TXT, &F_TITLE);

    if (coin_anim) {
        phase = (int)((ticks - coin_anim_t) % 16u);
        flat = phase < 8 ? phase : 16 - phase;
        R = 70 - flat * 7;
        if (R < 8) R = 8;
        aadisc(cx, cy, R + 4, dark, 200);
        aadisc(cx, cy, R, gold, 255);
        if (flat < 3)
            ftc(cx, cy - 8, ((ticks / 4) & 1) ? "H" : "T", 0x78350F, &F_TITLE);
    } else {
        aadisc(cx, cy, R + 6, dark, 180);
        aadisc(cx, cy, R, gold, 255);
        aadisc(cx, cy, R - 10, 0xFDE68A, 200);
        ftc(cx, cy - 14, coin_side ? "TAILS" : "HEADS", 0x78350F, &F_TITLE);
    }

    scpy(buf, coin_anim ? "Flipping..." : (coin_side ? "Tails" : "Heads"), 40);
    ftc(cx, y + h - 70, buf, C_DIM, &F_UI);
    button(cx - 60, y + h - 40, 120, 30, "Flip", 1);
}

static void coin_mouse(int lx, int ly, int kind) {
    int w = 360, h = 420;
    if (kind != 1) return;
    if (coin_anim) return;
    if (inr(lx, ly, w / 2 - 60, h - 40, 120, 30)) coin_flip();
}

static void coin_key(char c) {
    if ((c == ' ' || c == '\n') && !coin_anim) coin_flip();
}

static void coin_tick(void) {
    if (coin_anim && ticks - coin_anim_t > 45u) coin_anim = 0;
}

/* ================================================================== bmi */
static int bmi_cm = 170, bmi_kg = 70;
static int bmi_field; /* 0 height 1 weight */

static int bmi_value10(void) {
    /* BMI * 10 = kg * 100000 / cm^2 */
    int h2 = bmi_cm * bmi_cm;
    if (h2 <= 0) return 0;
    return (bmi_kg * 100000) / h2;
}

static const char *bmi_cat(int v10) {
    if (v10 < 185) return "Underweight";
    if (v10 < 250) return "Normal";
    if (v10 < 300) return "Overweight";
    return "Obese";
}

static uint32_t bmi_cat_col(int v10) {
    if (v10 < 185) return 0x38BDF8;
    if (v10 < 250) return 0x22C55E;
    if (v10 < 300) return 0xF59E0B;
    return 0xEF4444;
}

static void bmi_open(void) { bmi_field = 0; }

static void bmi_draw_field(int x, int y, int w, const char *lab, int val, int on, const char *unit) {
    char n[12], buf[24];
    rrect(x, y, w, 64, 12, on ? 0x0B1220 : C_PANEL, 230);
    if (on) rstroke(x, y, w, 64, 12, ACC, 200);
    ftext(x + 14, y + 10, lab, C_DIM, &F_SM);
    num_str((uint32_t)val, n);
    scpy(buf, n, 24); scat(buf, " "); scat(buf, unit);
    ftext(x + 14, y + 30, buf, C_TXT, &F_TITLE);
    button(x + w - 84, y + 18, 32, 28, "-", 0);
    button(x + w - 44, y + 18, 32, 28, "+", 0);
}

static void bmi_draw(int x, int y, int w, int h) {
    int pad = 16, v10, bar_w, mark, i;
    char a[8], b[16];
    static const char *const labs[4] = { "<18.5", "18.5-25", "25-30", "30+" };
    static const uint32_t cols[4] = { 0x38BDF8, 0x22C55E, 0xF59E0B, 0xEF4444 };
    (void)h;

    ftext(x + pad, y + 12, "BMI Calculator", C_TXT, &F_TITLE);
    bmi_draw_field(x + pad, y + 52, w - 2 * pad, "Height", bmi_cm, bmi_field == 0, "cm");
    bmi_draw_field(x + pad, y + 128, w - 2 * pad, "Weight", bmi_kg, bmi_field == 1, "kg");

    v10 = bmi_value10();
    rrect(x + pad, y + 210, w - 2 * pad, 160, 12, C_PANEL, 230);
    num_str((uint32_t)(v10 / 10), a);
    scpy(b, a, 16); scat(b, ".");
    num_str((uint32_t)(v10 % 10), a); scat(b, a);
    ftc(x + w / 2, y + 250, b, C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 290, "BMI", C_DIM, &F_SM);
    ftc(x + w / 2, y + 330, bmi_cat(v10), bmi_cat_col(v10), &F_TITLE);

    bar_w = w - 2 * pad - 28;
    for (i = 0; i < 4; i++) {
        int bx = x + pad + 14 + i * (bar_w / 4);
        rrect(bx, y + 370, bar_w / 4 - 4, 12, 4, cols[i], 230);
        ftc(bx + (bar_w / 4 - 4) / 2, y + 388, labs[i], C_FAINT, &F_SM);
    }
    /* marker: map 15..35 onto bar */
    mark = v10 - 150;
    if (mark < 0) mark = 0;
    if (mark > 200) mark = 200;
    mark = x + pad + 14 + mark * bar_w / 200;
    aadisc(mark, y + 376, 6, C_TXT, 255);
}

static void bmi_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 400, fw;
    if (kind != 1) return;
    fw = w - 2 * pad;
    if (inr(lx, ly, pad, 52, fw, 64)) bmi_field = 0;
    if (inr(lx, ly, pad, 128, fw, 64)) bmi_field = 1;
    if (inr(lx, ly, pad + fw - 84, 52 + 18, 32, 28)) { bmi_field = 0; if (bmi_cm > 80) bmi_cm--; }
    if (inr(lx, ly, pad + fw - 44, 52 + 18, 32, 28)) { bmi_field = 0; if (bmi_cm < 250) bmi_cm++; }
    if (inr(lx, ly, pad + fw - 84, 128 + 18, 32, 28)) { bmi_field = 1; if (bmi_kg > 20) bmi_kg--; }
    if (inr(lx, ly, pad + fw - 44, 128 + 18, 32, 28)) { bmi_field = 1; if (bmi_kg < 300) bmi_kg++; }
}

static void bmi_key(char c) {
    int *v = bmi_field ? &bmi_kg : &bmi_cm;
    int lo = bmi_field ? 20 : 80, hi = bmi_field ? 300 : 250;
    if (c == K_LEFT || c == '-') { if (*v > lo) (*v)--; }
    else if (c == K_RIGHT || c == '+') { if (*v < hi) (*v)++; }
    else if (c == K_UP || c == K_DOWN) bmi_field = 1 - bmi_field;
    else if (c >= '0' && c <= '9') {
        int n = *v * 10 + (c - '0');
        if (n <= hi) *v = n;
    } else if (c == '\b') *v /= 10;
}

static void bmi_tick(void) { }

/* ================================================================== age */
static int age_d = 1, age_m = 1, age_y = 2000;
static int age_field; /* 0 day 1 month 2 year */

static int age_leap(int y) { return ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0)); }

static int age_mdays(int y, int m) {
    static const int d[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m == 2) return 28 + age_leap(y);
    if (m < 1 || m > 12) return 30;
    return d[m - 1];
}

static void age_clamp(void) {
    int md;
    if (age_m < 1) age_m = 1;
    if (age_m > 12) age_m = 12;
    if (age_y < 1900) age_y = 1900;
    if (age_y > 2100) age_y = 2100;
    md = age_mdays(age_y, age_m);
    if (age_d < 1) age_d = 1;
    if (age_d > md) age_d = md;
}

static void age_diff(int *oy, int *om, int *od) {
    int th, tm, ts, td, tmo, ty;
    int y, m, d;
    rtc_read(&th, &tm, &ts, &td, &tmo, &ty);
    (void)th; (void)tm; (void)ts;
    y = ty - age_y;
    m = tmo - age_m;
    d = td - age_d;
    if (d < 0) {
        m--;
        d += age_mdays(ty, tmo == 1 ? 12 : tmo - 1);
    }
    if (m < 0) { y--; m += 12; }
    if (y < 0) { y = 0; m = 0; d = 0; }
    *oy = y; *om = m; *od = d;
}

static void age_open(void) {
    int th, tm, ts, td, tmo, ty;
    rtc_read(&th, &tm, &ts, &td, &tmo, &ty);
    (void)th; (void)tm; (void)ts;
    if (age_y == 2000 && age_d == 1 && age_m == 1) {
        age_y = ty - 20; age_m = tmo; age_d = td;
    }
    age_clamp();
    age_field = 2;
}

static void age_stepper(int x, int y, int w, const char *lab, int val, int on) {
    char n[12];
    rrect(x, y, w, 70, 12, on ? 0x0B1220 : C_PANEL, 230);
    if (on) rstroke(x, y, w, 70, 12, ACC, 200);
    ftc(x + w / 2, y + 8, lab, C_DIM, &F_SM);
    if (lab[0] == 'Y') num_str((uint32_t)val, n);
    else { two(n, val); }
    ftc(x + w / 2, y + 28, n, C_TXT, &F_TITLE);
    button(x + 10, y + 36, 28, 24, "-", 0);
    button(x + w - 38, y + 36, 28, 24, "+", 0);
}

static void age_draw(int x, int y, int w, int h) {
    int pad = 16, fw, oy, om, od;
    int th, tm, ts, td, tmo, ty;
    char a[8], b[8], c[8], buf[48], today[40];

    ftext(x + pad, y + 12, "Age Calculator", C_TXT, &F_TITLE);
    ftext(x + pad, y + 48, "Birth date", C_DIM, &F_SM);

    fw = (w - 2 * pad - 16) / 3;
    age_stepper(x + pad, y + 70, fw, "Day", age_d, age_field == 0);
    age_stepper(x + pad + fw + 8, y + 70, fw, "Month", age_m, age_field == 1);
    age_stepper(x + pad + 2 * (fw + 8), y + 70, fw, "Year", age_y, age_field == 2);

    rtc_read(&th, &tm, &ts, &td, &tmo, &ty);
    (void)th; (void)tm; (void)ts;
    scpy(today, "Today  ", 40);
    two(a, td); scat(today, a); scat(today, "/");
    two(a, tmo); scat(today, a); scat(today, "/");
    num_str((uint32_t)ty, a); scat(today, a);
    ftc(x + w / 2, y + 156, today, C_FAINT, &F_SM);

    age_diff(&oy, &om, &od);
    rrect(x + pad, y + 184, w - 2 * pad, h - 200, 12, C_PANEL, 230);
    num_str((uint32_t)oy, a);
    num_str((uint32_t)om, b);
    num_str((uint32_t)od, c);
    scpy(buf, a, 48); scat(buf, " years");
    ftc(x + w / 2, y + 220, buf, C_TXT, &F_TITLE);
    scpy(buf, b, 48); scat(buf, " months  ·  "); scat(buf, c); scat(buf, " days");
    ftc(x + w / 2, y + 260, buf, ACC, &F_UIB);
    ftc(x + w / 2, y + 300, "From birthday to now", C_DIM, &F_SM);
}

static void age_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 420, fw;
    if (kind != 1) return;
    fw = (w - 2 * pad - 16) / 3;
    if (inr(lx, ly, pad, 70, fw, 70)) age_field = 0;
    if (inr(lx, ly, pad + fw + 8, 70, fw, 70)) age_field = 1;
    if (inr(lx, ly, pad + 2 * (fw + 8), 70, fw, 70)) age_field = 2;
    if (inr(lx, ly, pad + 10, 70 + 36, 28, 24)) { age_d--; age_clamp(); age_field = 0; }
    if (inr(lx, ly, pad + fw - 38, 70 + 36, 28, 24)) { age_d++; age_clamp(); age_field = 0; }
    if (inr(lx, ly, pad + fw + 8 + 10, 70 + 36, 28, 24)) { age_m--; age_clamp(); age_field = 1; }
    if (inr(lx, ly, pad + fw + 8 + fw - 38, 70 + 36, 28, 24)) { age_m++; age_clamp(); age_field = 1; }
    if (inr(lx, ly, pad + 2 * (fw + 8) + 10, 70 + 36, 28, 24)) { age_y--; age_clamp(); age_field = 2; }
    if (inr(lx, ly, pad + 2 * (fw + 8) + fw - 38, 70 + 36, 28, 24)) { age_y++; age_clamp(); age_field = 2; }
}

static void age_key(char c) {
    if (c == K_LEFT) { age_field = (age_field + 2) % 3; return; }
    if (c == K_RIGHT) { age_field = (age_field + 1) % 3; return; }
    if (c == '-' || c == K_DOWN) {
        if (age_field == 0) age_d--;
        else if (age_field == 1) age_m--;
        else age_y--;
        age_clamp(); return;
    }
    if (c == '+' || c == K_UP) {
        if (age_field == 0) age_d++;
        else if (age_field == 1) age_m++;
        else age_y++;
        age_clamp(); return;
    }
    if (c >= '0' && c <= '9') {
        int *v = age_field == 0 ? &age_d : (age_field == 1 ? &age_m : &age_y);
        int n = *v * 10 + (c - '0');
        if (age_field == 2) { if (n <= 2100) *v = n; }
        else if (n <= 31) *v = n;
        age_clamp();
    } else if (c == '\b') {
        if (age_field == 0) age_d /= 10;
        else if (age_field == 1) age_m /= 10;
        else age_y /= 10;
        age_clamp();
    }
}

static void age_tick(void) { }

/* ================================================================== emi */
static int emi_p = 500000;   /* principal */
static int emi_rate = 1200;  /* annual % * 100  (12.00%) */
static int emi_months = 60;
static int emi_field;        /* 0 P 1 rate 2 months */

/* monthly interest on balance: bal * rate / 120000 (rate is %*100) */
static int emi_interest(int bal) {
    return (bal / 120000) * emi_rate + ((bal % 120000) * emi_rate) / 120000;
}

/* binary-search EMI so amortisation clears in `emi_months` (no 64-bit, no float) */
static int emi_calc(void) {
    int lo, hi, mid, i, bal, passes;
    if (emi_months <= 0) return 0;
    if (emi_rate <= 0) return emi_p / emi_months;
    lo = 1;
    hi = emi_p + emi_interest(emi_p) + 1;
    while (lo < hi) {
        mid = lo + (hi - lo) / 2;
        bal = emi_p;
        passes = 0;
        for (i = 0; i < emi_months; i++) {
            bal = bal + emi_interest(bal) - mid;
            if (bal <= 0) { passes = 1; break; }
            if (bal > emi_p + emi_p / 2) break;
        }
        if (passes) hi = mid;
        else lo = mid + 1;
    }
    return lo < 1 ? 1 : lo;
}

static void emi_open(void) { emi_field = 0; }

static void emi_field_card(int x, int y, int w, const char *lab, const char *val, int on) {
    rrect(x, y, w, 56, 12, on ? 0x0B1220 : C_PANEL, 230);
    if (on) rstroke(x, y, w, 56, 12, ACC, 200);
    ftext(x + 12, y + 8, lab, C_DIM, &F_SM);
    ftext(x + 12, y + 26, val, C_TXT, &F_UIB);
    button(x + w - 84, y + 14, 32, 28, "-", 0);
    button(x + w - 44, y + 14, 32, 28, "+", 0);
}

static void emi_fmt_money(int n, char *o) {
    char tmp[16];
    int i = 0, c = 0, neg = 0;
    if (n < 0) { neg = 1; n = -n; }
    if (!n) { o[0] = '0'; o[1] = 0; return; }
    while (n > 0 && i < 14) { tmp[i++] = (char)('0' + n % 10); n /= 10; }
    if (neg) o[c++] = '-';
    while (i) o[c++] = tmp[--i];
    o[c] = 0;
}

static void emi_draw(int x, int y, int w, int h) {
    int pad = 16, e, total, interest;
    char a[24], b[24], buf[48], rate[24];

    ftext(x + pad, y + 12, "Loan EMI", C_TXT, &F_TITLE);

    emi_fmt_money(emi_p, a);
    emi_field_card(x + pad, y + 48, w - 2 * pad, "Principal", a, emi_field == 0);

    emi_fmt_money(emi_rate / 100, a);
    scpy(rate, a, 24); scat(rate, ".");
    num_str((uint32_t)((emi_rate / 10) % 10), a); scat(rate, a);
    num_str((uint32_t)(emi_rate % 10), a); scat(rate, a);
    scat(rate, "% / yr");
    emi_field_card(x + pad, y + 114, w - 2 * pad, "Interest rate (x100 input)", rate, emi_field == 1);

    num_str((uint32_t)emi_months, a);
    scpy(buf, a, 48); scat(buf, " months");
    emi_field_card(x + pad, y + 180, w - 2 * pad, "Tenure", buf, emi_field == 2);

    e = emi_calc();
    total = e * emi_months;
    interest = total - emi_p;
    if (interest < 0) interest = 0;

    rrect(x + pad, y + 250, w - 2 * pad, h - 266, 12, C_PANEL, 230);
    ftext(x + pad + 16, y + 266, "Monthly EMI", C_DIM, &F_SM);
    emi_fmt_money(e, a);
    ftext(x + pad + 16, y + 286, a, ACC, &F_TITLE);

    emi_fmt_money(total, a);
    emi_fmt_money(interest, b);
    scpy(buf, "Total  ", 48); scat(buf, a);
    ftext(x + pad + 16, y + 330, buf, C_TXT, &F_UI);
    scpy(buf, "Interest  ", 48); scat(buf, b);
    ftext(x + pad + 16, y + 356, buf, C_DIM, &F_UI);
}

static void emi_adj(int dir) {
    if (emi_field == 0) {
        emi_p += dir * (emi_p >= 100000 ? 10000 : 1000);
        if (emi_p < 1000) emi_p = 1000;
        if (emi_p > 50000000) emi_p = 50000000;
    } else if (emi_field == 1) {
        emi_rate += dir * 25;
        if (emi_rate < 0) emi_rate = 0;
        if (emi_rate > 5000) emi_rate = 5000;
    } else {
        emi_months += dir;
        if (emi_months < 1) emi_months = 1;
        if (emi_months > 360) emi_months = 360;
    }
}

static void emi_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 440, fw;
    if (kind != 1) return;
    fw = w - 2 * pad;
    if (inr(lx, ly, pad, 48, fw, 56)) emi_field = 0;
    if (inr(lx, ly, pad, 114, fw, 56)) emi_field = 1;
    if (inr(lx, ly, pad, 180, fw, 56)) emi_field = 2;
    if (inr(lx, ly, pad + fw - 84, 48 + 14, 32, 28)) { emi_field = 0; emi_adj(-1); }
    if (inr(lx, ly, pad + fw - 44, 48 + 14, 32, 28)) { emi_field = 0; emi_adj(1); }
    if (inr(lx, ly, pad + fw - 84, 114 + 14, 32, 28)) { emi_field = 1; emi_adj(-1); }
    if (inr(lx, ly, pad + fw - 44, 114 + 14, 32, 28)) { emi_field = 1; emi_adj(1); }
    if (inr(lx, ly, pad + fw - 84, 180 + 14, 32, 28)) { emi_field = 2; emi_adj(-1); }
    if (inr(lx, ly, pad + fw - 44, 180 + 14, 32, 28)) { emi_field = 2; emi_adj(1); }
}

static void emi_key(char c) {
    if (c == K_UP) { emi_field = (emi_field + 2) % 3; return; }
    if (c == K_DOWN) { emi_field = (emi_field + 1) % 3; return; }
    if (c == '-' || c == K_LEFT) emi_adj(-1);
    else if (c == '+' || c == K_RIGHT) emi_adj(1);
    else if (c >= '0' && c <= '9') {
        int d = c - '0';
        if (emi_field == 0) {
            int n = emi_p * 10 + d;
            if (n <= 50000000) emi_p = n;
        } else if (emi_field == 1) {
            int n = emi_rate * 10 + d;
            if (n <= 5000) emi_rate = n;
        } else {
            int n = emi_months * 10 + d;
            if (n <= 360) emi_months = n;
        }
    } else if (c == '\b') {
        if (emi_field == 0) emi_p /= 10;
        else if (emi_field == 1) emi_rate /= 10;
        else emi_months /= 10;
        if (emi_months < 1) emi_months = 1;
    }
}

static void emi_tick(void) { }

/* ================================================================== tip */
static int tip_bill = 2500;  /* cents / 100ths of currency unit — store as whole units */
static int tip_pct = 15;
static int tip_split = 2;
static int tip_field;

static void tip_open(void) { tip_field = 0; }

static void tip_card(int x, int y, int w, const char *lab, const char *val, int on) {
    rrect(x, y, w, 56, 12, on ? 0x0B1220 : C_PANEL, 230);
    if (on) rstroke(x, y, w, 56, 12, ACC, 200);
    ftext(x + 12, y + 8, lab, C_DIM, &F_SM);
    ftext(x + 12, y + 26, val, C_TXT, &F_UIB);
    button(x + w - 84, y + 14, 32, 28, "-", 0);
    button(x + w - 44, y + 14, 32, 28, "+", 0);
}

static void tip_draw(int x, int y, int w, int h) {
    int pad = 16, tip_amt, total, each;
    char a[16], b[16], buf[40];
    int i, presets[4] = { 10, 15, 18, 20 };

    ftext(x + pad, y + 12, "Tip & Split", C_TXT, &F_TITLE);

    num_str((uint32_t)tip_bill, a);
    tip_card(x + pad, y + 48, w - 2 * pad, "Bill amount", a, tip_field == 0);

    num_str((uint32_t)tip_pct, a); scpy(buf, a, 40); scat(buf, "% tip");
    tip_card(x + pad, y + 114, w - 2 * pad, "Tip percent", buf, tip_field == 1);

    for (i = 0; i < 4; i++) {
        int bx = x + pad + i * ((w - 2 * pad - 18) / 4 + 6);
        int bw = (w - 2 * pad - 18) / 4;
        num_str((uint32_t)presets[i], a); scat(a, "%");
        rrect(bx, y + 180, bw, 26, 8, tip_pct == presets[i] ? ACC : 0x0E1424, 230);
        ftc(bx + bw / 2, y + 185, a, tip_pct == presets[i] ? 0x06121A : C_DIM, &F_SM);
    }

    num_str((uint32_t)tip_split, a); scpy(buf, a, 40); scat(buf, " people");
    tip_card(x + pad, y + 220, w - 2 * pad, "Split between", buf, tip_field == 2);

    tip_amt = (tip_bill * tip_pct) / 100;
    total = tip_bill + tip_amt;
    each = tip_split > 0 ? total / tip_split : total;

    rrect(x + pad, y + 290, w - 2 * pad, h - 306, 12, C_PANEL, 230);
    num_str((uint32_t)tip_amt, a);
    num_str((uint32_t)total, b);
    scpy(buf, "Tip  ", 40); scat(buf, a);
    ftext(x + pad + 16, y + 308, buf, C_TXT, &F_UI);
    scpy(buf, "Total  ", 40); scat(buf, b);
    ftext(x + pad + 16, y + 336, buf, ACC, &F_TITLE);
    num_str((uint32_t)each, a);
    scpy(buf, "Each pays  ", 40); scat(buf, a);
    ftext(x + pad + 16, y + 372, buf, C_DIM, &F_UIB);
}

static void tip_adj(int dir) {
    if (tip_field == 0) {
        tip_bill += dir * (tip_bill >= 100 ? 50 : 1);
        if (tip_bill < 0) tip_bill = 0;
        if (tip_bill > 1000000) tip_bill = 1000000;
    } else if (tip_field == 1) {
        tip_pct += dir;
        if (tip_pct < 0) tip_pct = 0;
        if (tip_pct > 100) tip_pct = 100;
    } else {
        tip_split += dir;
        if (tip_split < 1) tip_split = 1;
        if (tip_split > 50) tip_split = 50;
    }
}

static void tip_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 400, fw, i, presets[4] = { 10, 15, 18, 20 };
    if (kind != 1) return;
    fw = w - 2 * pad;
    if (inr(lx, ly, pad, 48, fw, 56)) tip_field = 0;
    if (inr(lx, ly, pad, 114, fw, 56)) tip_field = 1;
    if (inr(lx, ly, pad, 220, fw, 56)) tip_field = 2;
    for (i = 0; i < 4; i++) {
        int bx = pad + i * ((fw - 18) / 4 + 6);
        int bw = (fw - 18) / 4;
        if (inr(lx, ly, bx, 180, bw, 26)) { tip_pct = presets[i]; tip_field = 1; return; }
    }
    if (inr(lx, ly, pad + fw - 84, 48 + 14, 32, 28)) { tip_field = 0; tip_adj(-1); }
    if (inr(lx, ly, pad + fw - 44, 48 + 14, 32, 28)) { tip_field = 0; tip_adj(1); }
    if (inr(lx, ly, pad + fw - 84, 114 + 14, 32, 28)) { tip_field = 1; tip_adj(-1); }
    if (inr(lx, ly, pad + fw - 44, 114 + 14, 32, 28)) { tip_field = 1; tip_adj(1); }
    if (inr(lx, ly, pad + fw - 84, 220 + 14, 32, 28)) { tip_field = 2; tip_adj(-1); }
    if (inr(lx, ly, pad + fw - 44, 220 + 14, 32, 28)) { tip_field = 2; tip_adj(1); }
}

static void tip_key(char c) {
    if (c == K_UP) { tip_field = (tip_field + 2) % 3; return; }
    if (c == K_DOWN) { tip_field = (tip_field + 1) % 3; return; }
    if (c == '-' || c == K_LEFT) tip_adj(-1);
    else if (c == '+' || c == K_RIGHT) tip_adj(1);
    else if (c >= '0' && c <= '9') {
        int d = c - '0', n;
        if (tip_field == 0) { n = tip_bill * 10 + d; if (n <= 1000000) tip_bill = n; }
        else if (tip_field == 1) { n = tip_pct * 10 + d; if (n <= 100) tip_pct = n; }
        else { n = tip_split * 10 + d; if (n <= 50) tip_split = n; }
    } else if (c == '\b') {
        if (tip_field == 0) tip_bill /= 10;
        else if (tip_field == 1) tip_pct /= 10;
        else { tip_split /= 10; if (tip_split < 1) tip_split = 1; }
    }
}

static void tip_tick(void) { }

/* ================================================================== wordcount */
#define WC_MAX 800
static char wc_text[WC_MAX];
static int wc_n;
static int wc_scroll;

static void wordcount_stats(int *words, int *chars, int *lines) {
    int i, w = 0, in = 0, L = 1;
    for (i = 0; i < wc_n; i++) {
        char c = wc_text[i];
        if (c == '\n') { L++; in = 0; }
        else if (c == ' ' || c == '\t') in = 0;
        else if (!in) { w++; in = 1; }
    }
    if (!wc_n) L = 0;
    *words = w; *chars = wc_n; *lines = L;
}

static void wordcount_open(void) {
    if (!wc_n) {
        scpy(wc_text, "Type or paste text here.\nCount words, characters and lines.", WC_MAX);
        wc_n = (int)kstrlen(wc_text);
    }
    wc_scroll = 0;
}

static void wordcount_draw(int x, int y, int w, int h) {
    int pad = 16, words, chars, lines, read_m, i, max_lines, line_h;
    char a[8], buf[48];
    int y0;

    ftext(x + pad, y + 12, "Word Count", C_TXT, &F_TITLE);
    wordcount_stats(&words, &chars, &lines);
    read_m = (words + 199) / 200; /* ~200 wpm, ceil */

    rrect(x + pad, y + 48, (w - 2 * pad - 18) / 4, 54, 10, C_PANEL, 230);
    rrect(x + pad + (w - 2 * pad - 18) / 4 + 6, y + 48, (w - 2 * pad - 18) / 4, 54, 10, C_PANEL, 230);
    rrect(x + pad + 2 * ((w - 2 * pad - 18) / 4 + 6), y + 48, (w - 2 * pad - 18) / 4, 54, 10, C_PANEL, 230);
    rrect(x + pad + 3 * ((w - 2 * pad - 18) / 4 + 6), y + 48, (w - 2 * pad - 18) / 4, 54, 10, C_PANEL, 230);

    num_str((uint32_t)words, a); ftc(x + pad + (w - 2 * pad - 18) / 8, y + 56, a, C_TXT, &F_TITLE);
    ftc(x + pad + (w - 2 * pad - 18) / 8, y + 82, "Words", C_DIM, &F_SM);
    num_str((uint32_t)chars, a); ftc(x + pad + (w - 2 * pad - 18) / 8 + (w - 2 * pad - 18) / 4 + 6, y + 56, a, C_TXT, &F_TITLE);
    ftc(x + pad + (w - 2 * pad - 18) / 8 + (w - 2 * pad - 18) / 4 + 6, y + 82, "Chars", C_DIM, &F_SM);
    num_str((uint32_t)lines, a); ftc(x + pad + (w - 2 * pad - 18) / 8 + 2 * ((w - 2 * pad - 18) / 4 + 6), y + 56, a, C_TXT, &F_TITLE);
    ftc(x + pad + (w - 2 * pad - 18) / 8 + 2 * ((w - 2 * pad - 18) / 4 + 6), y + 82, "Lines", C_DIM, &F_SM);
    num_str((uint32_t)read_m, a); scpy(buf, a, 48); scat(buf, "m");
    ftc(x + pad + (w - 2 * pad - 18) / 8 + 3 * ((w - 2 * pad - 18) / 4 + 6), y + 56, buf, ACC, &F_TITLE);
    ftc(x + pad + (w - 2 * pad - 18) / 8 + 3 * ((w - 2 * pad - 18) / 4 + 6), y + 82, "Read", C_DIM, &F_SM);

    rrect(x + pad, y + 116, w - 2 * pad, h - 132, 12, 0x0B1220, 240);
    rstroke(x + pad, y + 116, w - 2 * pad, h - 132, 12, ACC, 80);
    line_h = F_UI.h + 4;
    max_lines = (h - 148) / line_h;
    y0 = y + 128;
    i = 0;
    {
        int drawn = 0, skip = wc_scroll;
        char line[96];
        int lp = 0;
        while (i <= wc_n) {
            char ch = (i < wc_n) ? wc_text[i] : '\n';
            int flush = (ch == '\n' || i == wc_n);
            if (!flush && lp < 90) {
                line[lp] = ch; line[lp + 1] = 0;
                if (ftw(line, &F_UI) > w - 2 * pad - 28) flush = 1;
                else { lp++; i++; continue; }
            }
            if (flush) {
                line[lp] = 0;
                if (skip > 0) skip--;
                else if (drawn < max_lines) {
                    ftext(x + pad + 12, y0 + drawn * line_h, line, C_TXT, &F_UI);
                    drawn++;
                }
                lp = 0; line[0] = 0;
                if (ch == '\n') i++;
                else if (i < wc_n) {
                    if (ch >= 32) { line[lp++] = ch; line[lp] = 0; }
                    i++;
                } else i++;
                if (i > wc_n) break;
                continue;
            }
            i++;
        }
        if ((ticks / 50) % 2 == 0 && drawn <= max_lines)
            fill(x + pad + 12, y0 + drawn * line_h, 2, F_UI.h - 2, ACC);
    }
}

static void wordcount_mouse(int lx, int ly, int kind) {
    if (kind == 4) { if (wc_scroll > 0) wc_scroll--; return; }
    (void)lx; (void)ly;
}

static void wordcount_key(char c) {
    if (c == K_UP) { if (wc_scroll > 0) wc_scroll--; return; }
    if (c == K_DOWN) { wc_scroll++; return; }
    if (c == '\b') {
        if (wc_n) wc_text[--wc_n] = 0;
        return;
    }
    if (c == 27) { wc_n = 0; wc_text[0] = 0; wc_scroll = 0; return; }
    if ((c >= 32 && c < 127) || c == '\n') {
        if (wc_n < WC_MAX - 1) {
            wc_text[wc_n++] = c;
            wc_text[wc_n] = 0;
        }
    }
}

static void wordcount_tick(void) { }

/* ================================================================== caseconv */
#define CC_MAX 400
static char cc_in[CC_MAX];
static char cc_out[CC_MAX * 2];
static int cc_n;
static int cc_mode; /* 0 edit in, result shown in out */

static void caseconv_open(void) {
    if (!cc_n) {
        scpy(cc_in, "Hello Tenketsu World", CC_MAX);
        cc_n = (int)kstrlen(cc_in);
    }
    scpy(cc_out, cc_in, CC_MAX * 2);
}

static void caseconv_upper(void) {
    int i;
    for (i = 0; i <= cc_n; i++) {
        char c = cc_in[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        cc_out[i] = c;
    }
}

static void caseconv_lower(void) {
    int i;
    for (i = 0; i <= cc_n; i++) {
        char c = cc_in[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        cc_out[i] = c;
    }
}

static void caseconv_title(void) {
    int i, start = 1;
    for (i = 0; i <= cc_n; i++) {
        char c = cc_in[i];
        if (c == 0) { cc_out[i] = 0; break; }
        if (c == ' ' || c == '\n' || c == '\t') { start = 1; cc_out[i] = c; }
        else if (start) {
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            cc_out[i] = c; start = 0;
        } else {
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            cc_out[i] = c;
        }
    }
}

static void caseconv_swap(void) {
    int i;
    for (i = 0; i <= cc_n; i++) {
        char c = cc_in[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        else if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        cc_out[i] = c;
    }
}

static const char *caseconv_b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void caseconv_b64enc(void) {
    int i = 0, o = 0;
    while (i < cc_n) {
        int a = (unsigned char)cc_in[i++];
        int b = i < cc_n ? (unsigned char)cc_in[i++] : -1;
        int c = i < cc_n ? (unsigned char)cc_in[i++] : -1;
        int n = (a << 16) | ((b >= 0 ? b : 0) << 8) | (c >= 0 ? c : 0);
        if (o + 4 >= CC_MAX * 2 - 1) break;
        cc_out[o++] = caseconv_b64[(n >> 18) & 63];
        cc_out[o++] = caseconv_b64[(n >> 12) & 63];
        cc_out[o++] = (b >= 0) ? caseconv_b64[(n >> 6) & 63] : '=';
        cc_out[o++] = (c >= 0) ? caseconv_b64[n & 63] : '=';
    }
    cc_out[o] = 0;
}

static int caseconv_b64v(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static void caseconv_b64dec(void) {
    int i = 0, o = 0, n = cc_n;
    while (i + 3 < n) {
        int v0 = caseconv_b64v(cc_in[i]);
        int v1 = caseconv_b64v(cc_in[i + 1]);
        int v2 = cc_in[i + 2] == '=' ? -2 : caseconv_b64v(cc_in[i + 2]);
        int v3 = cc_in[i + 3] == '=' ? -2 : caseconv_b64v(cc_in[i + 3]);
        int tri;
        i += 4;
        if (v0 < 0 || v1 < 0) continue;
        tri = (v0 << 18) | (v1 << 12) | ((v2 < 0 ? 0 : v2) << 6) | (v3 < 0 ? 0 : v3);
        if (o < CC_MAX * 2 - 1) cc_out[o++] = (char)((tri >> 16) & 255);
        if (v2 >= 0 && o < CC_MAX * 2 - 1) cc_out[o++] = (char)((tri >> 8) & 255);
        if (v3 >= 0 && o < CC_MAX * 2 - 1) cc_out[o++] = (char)(tri & 255);
    }
    cc_out[o] = 0;
}

static void caseconv_draw(int x, int y, int w, int h) {
    int pad = 16, bw, i;
    static const char *const labs[6] = { "UPPER", "lower", "Title", "sWAP", "Base64", "Decode" };

    ftext(x + pad, y + 12, "Case / Base64", C_TXT, &F_TITLE);

    rrect(x + pad, y + 48, w - 2 * pad, 100, 12, 0x0B1220, 240);
    rstroke(x + pad, y + 48, w - 2 * pad, 100, 12, ACC, 120);
    ftext(x + pad + 12, y + 56, "Input", C_DIM, &F_SM);
    ftext(x + pad + 12, y + 78, cc_in, C_TXT, &F_UI);
    if ((ticks / 50) % 2 == 0)
        fill(x + pad + 12 + ftw(cc_in, &F_UI), y + 78, 2, F_UI.h - 2, ACC);

    bw = (w - 2 * pad - 5 * 6) / 6;
    for (i = 0; i < 6; i++) {
        int bx = x + pad + i * (bw + 6);
        rrect(bx, y + 162, bw, 30, 8, C_PANEL, 230);
        ftc(bx + bw / 2, y + 168, labs[i], i >= 4 ? ACC : C_TXT, &F_SM);
    }

    rrect(x + pad, y + 208, w - 2 * pad, h - 224, 12, C_PANEL, 230);
    ftext(x + pad + 12, y + 218, "Result", C_DIM, &F_SM);
    {
        /* wrap result roughly */
        int j = 0, row = 0, col = 0;
        char line[80];
        int lp = 0;
        while (cc_out[j] && row < 10) {
            char ch = cc_out[j++];
            if (ch == '\n' || lp >= 70) {
                line[lp] = 0;
                ftext(x + pad + 12, y + 244 + row * (F_UI.h + 4), line, C_TXT, &F_UI);
                row++; lp = 0;
                if (ch == '\n') continue;
            }
            if (ch != '\n') line[lp++] = ch;
            col++;
        }
        if (lp && row < 10) {
            line[lp] = 0;
            ftext(x + pad + 12, y + 244 + row * (F_UI.h + 4), line, C_TXT, &F_UI);
        }
        (void)col;
    }
    button(x + w - pad - 100, y + h - 36, 100, 28, "Copy→In", 0);
}

static void caseconv_apply(int which) {
    if (which == 0) caseconv_upper();
    else if (which == 1) caseconv_lower();
    else if (which == 2) caseconv_title();
    else if (which == 3) caseconv_swap();
    else if (which == 4) caseconv_b64enc();
    else caseconv_b64dec();
}

static void caseconv_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 520, h = 460, bw, i;
    if (kind != 1) return;
    bw = (w - 2 * pad - 5 * 6) / 6;
    for (i = 0; i < 6; i++) {
        if (inr(lx, ly, pad + i * (bw + 6), 162, bw, 30)) { caseconv_apply(i); return; }
    }
    if (inr(lx, ly, w - pad - 100, h - 36, 100, 28)) {
        scpy(cc_in, cc_out, CC_MAX);
        cc_n = (int)kstrlen(cc_in);
        if (cc_n >= CC_MAX) cc_n = CC_MAX - 1;
    }
}

static void caseconv_key(char c) {
    if (c == '\b') {
        if (cc_n) { cc_in[--cc_n] = 0; scpy(cc_out, cc_in, CC_MAX * 2); }
        return;
    }
    if (c == 27) { cc_n = 0; cc_in[0] = 0; cc_out[0] = 0; return; }
    if ((c >= 32 && c < 127) || c == '\n') {
        if (cc_n < CC_MAX - 1) {
            cc_in[cc_n++] = c;
            cc_in[cc_n] = 0;
            scpy(cc_out, cc_in, CC_MAX * 2);
        }
    }
}

static void caseconv_tick(void) { }

/* ================================================================== EXT_D registration */
static const ExtApp EXT_D[10] = {
    { "Color Picker", "colorpick", "RGB sliders, hex and swatches", 420, 490, 0, 0xF472B6, 0xA855F7, "RGB",
      colorpick_open, colorpick_draw, colorpick_mouse, colorpick_key, colorpick_tick },
    { "ASCII Banner", "banner", "Big # letter art from your text", 560, 400, 0, 0x22D3EE, 0x2563EB, "#",
      banner_open, banner_draw, banner_mouse, banner_key, banner_tick },
    { "Dice", "dice", "Roll 1-6 dice with pip faces", 440, 400, 0, 0xF87171, 0xDC2626, "5",
      dice_open, dice_draw, dice_mouse, dice_key, dice_tick },
    { "Coin Flip", "coin", "Heads or tails with animation", 360, 420, 0, 0xFBBF24, 0xD97706, "HT",
      coin_open, coin_draw, coin_mouse, coin_key, coin_tick },
    { "BMI", "bmi", "Body mass index from cm and kg", 400, 440, 0, 0x34D399, 0x059669, "BMI",
      bmi_open, bmi_draw, bmi_mouse, bmi_key, bmi_tick },
    { "Age Calc", "age", "Age from birth date via clock", 420, 400, 0, 0x60A5FA, 0x1D4ED8, "Age",
      age_open, age_draw, age_mouse, age_key, age_tick },
    { "Loan EMI", "emi", "EMI from principal, rate, months", 440, 420, 0, 0xA78BFA, 0x7C3AED, "$",
      emi_open, emi_draw, emi_mouse, emi_key, emi_tick },
    { "Tip Split", "tip", "Bill tip and split calculator", 400, 440, 0, 0xFB7185, 0xE11D48, "%",
      tip_open, tip_draw, tip_mouse, tip_key, tip_tick },
    { "Word Count", "wordcount", "Words, chars, lines, read time", 520, 440, 0, 0x2DD4BF, 0x0F766E, "W",
      wordcount_open, wordcount_draw, wordcount_mouse, wordcount_key, wordcount_tick },
    { "Case / B64", "caseconv", "Case convert and Base64 tools", 520, 460, 0, 0x818CF8, 0x4F46E5, "Aa",
      caseconv_open, caseconv_draw, caseconv_mouse, caseconv_key, caseconv_tick }
};
