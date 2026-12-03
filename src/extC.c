/* Tenketsu OS — Education pack C: tables, periodic, typing, mathquiz, solar,
 * geometry, binary, morse, spelling, fractions. Included into the kernel. */

/* ================================================================== tables */
static int tables_n;          /* 1..20 selected table */
static int tables_mode;       /* 0 browse, 1 quiz */
static int tables_a, tables_b, tables_ans;
static int tables_score, tables_q;
static char tables_in[8];
static int tables_inn;
static uint32_t tables_rng;

static uint32_t tables_rand(void) {
    uint32_t x = tables_rng ? tables_rng : (ticks | 1u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    tables_rng = x;
    return x;
}

static void tables_newq(void) {
    tables_a = (int)(tables_rand() % 20u) + 1;
    tables_b = (int)(tables_rand() % 12u) + 1;
    tables_ans = tables_a * tables_b;
    tables_inn = 0;
    tables_in[0] = 0;
}

static void tables_open(void) {
    tables_n = 1;
    tables_mode = 0;
    tables_score = 0;
    tables_q = 0;
    tables_rng = ticks | 1u;
    tables_newq();
}

static void tables_draw(int x, int y, int w, int h) {
    int i;
    char buf[48], n1[12], n2[12];
    rrect(x + 14, y + 12, w - 28, 40, 12, C_PANEL, 230);
    ftext(x + 28, y + 22, "Multiplication Tables", C_TXT, &F_UIB);
    button(x + w - 108, y + 18, 80, 28, tables_mode ? "Tables" : "Quiz", 1);

    if (!tables_mode) {
        rrect(x + 14, y + 64, 72, h - 80, 12, C_PANEL, 230);
        for (i = 1; i <= 20; i++) {
            int by = y + 72 + (i - 1) * 16;
            char lab[4];
            num_str((uint32_t)i, lab);
            if (i == tables_n) rrect(x + 20, by - 1, 60, 16, 6, ACC, 80);
            ftc(x + 50, by, lab, i == tables_n ? ACC : C_TXT, &F_SM);
        }
        rrect(x + 98, y + 64, w - 112, h - 80, 12, C_PANEL, 230);
        num_str((uint32_t)tables_n, n1);
        scpy(buf, "Table of ", 48); scat(buf, n1);
        ftext(x + 116, y + 76, buf, C_TXT, &F_TITLE);
        for (i = 1; i <= 12; i++) {
            num_str((uint32_t)tables_n, n1);
            num_str((uint32_t)i, n2);
            scpy(buf, n1, 48); scat(buf, "  x  "); scat(buf, n2); scat(buf, "  =  ");
            num_str((uint32_t)(tables_n * i), n1); scat(buf, n1);
            ftext(x + 116, y + 110 + (i - 1) * 22, buf, C_TXT, &F_UI);
        }
    } else {
        rrect(x + 14, y + 64, w - 28, h - 80, 12, C_PANEL, 230);
        num_str((uint32_t)tables_score, n1);
        num_str((uint32_t)tables_q, n2);
        scpy(buf, "Score ", 48); scat(buf, n1); scat(buf, " / "); scat(buf, n2);
        ftext(x + 32, y + 80, buf, C_DIM, &F_SM);
        num_str((uint32_t)tables_a, n1);
        num_str((uint32_t)tables_b, n2);
        scpy(buf, n1, 48); scat(buf, "  x  "); scat(buf, n2); scat(buf, "  =  ?");
        ftc(x + w / 2, y + 130, buf, C_TXT, &F_TITLE);
        rrect(x + w / 2 - 80, y + 190, 160, 40, 10, 0x0E1424, 200);
        rstroke(x + w / 2 - 80, y + 190, 160, 40, 10, ACC, 180);
        ftc(x + w / 2, y + 200, tables_inn ? tables_in : "type answer", tables_inn ? C_TXT : C_FAINT, &F_UI);
        ftc(x + w / 2, y + 250, "Enter to check", C_DIM, &F_SM);
    }
}

static void tables_mouse(int lx, int ly, int kind) {
    int i;
    if (kind != 1) return;
    if (inr(lx, ly, 480 - 108, 18, 80, 28)) {
        tables_mode = !tables_mode;
        if (tables_mode) { tables_score = 0; tables_q = 0; tables_newq(); }
        return;
    }
    if (!tables_mode && inr(lx, ly, 14, 64, 72, 420 - 80)) {
        i = (ly - 72) / 16 + 1;
        if (i >= 1 && i <= 20) tables_n = i;
    }
}

static void tables_key(char c) {
    int v, i;
    if (!tables_mode) {
        if (c == K_UP && tables_n > 1) tables_n--;
        if (c == K_DOWN && tables_n < 20) tables_n++;
        return;
    }
    if (c == '\n') {
        v = 0;
        for (i = 0; i < tables_inn; i++) v = v * 10 + (tables_in[i] - '0');
        tables_q++;
        if (v == tables_ans) tables_score++;
        tables_newq();
        return;
    }
    if (c == '\b') { if (tables_inn) tables_in[--tables_inn] = 0; return; }
    if (c >= '0' && c <= '9' && tables_inn < 6) {
        tables_in[tables_inn++] = c;
        tables_in[tables_inn] = 0;
    }
}

static void tables_tick(void) { }

/* ================================================================== periodic */
static const char *const peri_sym[118] = {
    "H","He","Li","Be","B","C","N","O","F","Ne","Na","Mg","Al","Si","P","S","Cl","Ar",
    "K","Ca","Sc","Ti","V","Cr","Mn","Fe","Co","Ni","Cu","Zn","Ga","Ge","As","Se","Br","Kr",
    "Rb","Sr","Y","Zr","Nb","Mo","Tc","Ru","Rh","Pd","Ag","Cd","In","Sn","Sb","Te","I","Xe",
    "Cs","Ba","La","Ce","Pr","Nd","Pm","Sm","Eu","Gd","Tb","Dy","Ho","Er","Tm","Yb","Lu",
    "Hf","Ta","W","Re","Os","Ir","Pt","Au","Hg","Tl","Pb","Bi","Po","At","Rn",
    "Fr","Ra","Ac","Th","Pa","U","Np","Pu","Am","Cm","Bk","Cf","Es","Fm","Md","No","Lr",
    "Rf","Db","Sg","Bh","Hs","Mt","Ds","Rg","Cn","Nh","Fl","Mc","Lv","Ts","Og"
};
static const char *const peri_name[118] = {
    "Hydrogen","Helium","Lithium","Beryllium","Boron","Carbon","Nitrogen","Oxygen","Fluorine","Neon",
    "Sodium","Magnesium","Aluminium","Silicon","Phosphorus","Sulfur","Chlorine","Argon",
    "Potassium","Calcium","Scandium","Titanium","Vanadium","Chromium","Manganese","Iron","Cobalt","Nickel",
    "Copper","Zinc","Gallium","Germanium","Arsenic","Selenium","Bromine","Krypton",
    "Rubidium","Strontium","Yttrium","Zirconium","Niobium","Molybdenum","Technetium","Ruthenium","Rhodium",
    "Palladium","Silver","Cadmium","Indium","Tin","Antimony","Tellurium","Iodine","Xenon",
    "Caesium","Barium","Lanthanum","Cerium","Praseodymium","Neodymium","Promethium","Samarium","Europium",
    "Gadolinium","Terbium","Dysprosium","Holmium","Erbium","Thulium","Ytterbium","Lutetium",
    "Hafnium","Tantalum","Tungsten","Rhenium","Osmium","Iridium","Platinum","Gold","Mercury",
    "Thallium","Lead","Bismuth","Polonium","Astatine","Radon",
    "Francium","Radium","Actinium","Thorium","Protactinium","Uranium","Neptunium","Plutonium","Americium",
    "Curium","Berkelium","Californium","Einsteinium","Fermium","Mendelevium","Nobelium","Lawrencium",
    "Rutherfordium","Dubnium","Seaborgium","Bohrium","Hassium","Meitnerium","Darmstadtium","Roentgenium",
    "Copernicium","Nihonium","Flerovium","Moscovium","Livermorium","Tennessine","Oganesson"
};
static const int peri_mass[118] = {
    1,4,7,9,11,12,14,16,19,20,23,24,27,28,31,32,35,40,
    39,40,45,48,51,52,55,56,59,59,64,65,70,73,75,79,80,84,
    85,88,89,91,93,96,98,101,103,106,108,112,115,119,122,128,127,131,
    133,137,139,140,141,144,145,150,152,157,159,163,165,167,169,173,175,
    178,181,184,186,190,192,195,197,201,204,207,209,209,210,222,
    223,226,227,232,231,238,237,244,243,247,247,251,252,257,258,259,262,
    267,268,271,272,270,276,281,280,285,284,289,288,293,294,294
};
static int peri_sel;   /* 0..117 */
static int peri_scroll;

static uint32_t peri_col(int z) {
    if (z == 1) return 0xF472B6;
    if (z == 2 || (z >= 10 && z <= 18 && (z == 10 || z == 18)) || z == 36 || z == 54 || z == 86 || z == 118) return 0xA78BFA;
    if (z == 9 || z == 17 || z == 35 || z == 53 || z == 85 || z == 117) return 0xFBBF24;
    if ((z >= 3 && z <= 4) || (z >= 11 && z <= 12) || (z >= 19 && z <= 20) || (z >= 37 && z <= 38) ||
        (z >= 55 && z <= 56) || (z >= 87 && z <= 88)) return 0xF97316;
    if ((z >= 21 && z <= 30) || (z >= 39 && z <= 48) || (z >= 72 && z <= 80) || (z >= 104 && z <= 112)) return 0x38BDF8;
    if (z >= 57 && z <= 71) return 0x34D399;
    if (z >= 89 && z <= 103) return 0x4ADE80;
    return 0x94A3B8;
}

static void peri_open(void) { peri_sel = 0; peri_scroll = 0; }

static void peri_draw(int x, int y, int w, int h) {
    int cols = 12, cw = (w - 28) / cols, ch = 34;
    int rows = (h - 110) / ch;
    int i, r, c, z;
    char num[8], line[64], m[12];
    rrect(x + 12, y + 10, w - 24, h - 90, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "Periodic Table", C_TXT, &F_UIB);
    for (i = 0; i < rows * cols; i++) {
        z = peri_scroll * cols + i;
        if (z >= 118) break;
        r = i / cols; c = i % cols;
        {
            int cx = x + 16 + c * cw, cy = y + 44 + r * ch;
            uint32_t col = peri_col(z + 1);
            rrect(cx, cy, cw - 4, ch - 4, 6, z == peri_sel ? ACC : col, z == peri_sel ? 120 : 70);
            num_str((uint32_t)(z + 1), num);
            ftext(cx + 4, cy + 2, num, C_DIM, &F_SM);
            ftc(cx + (cw - 4) / 2, cy + 14, peri_sym[z], C_TXT, &F_UIB);
        }
    }
    rrect(x + 12, y + h - 72, w - 24, 56, 12, C_PANEL, 230);
    num_str((uint32_t)(peri_sel + 1), num);
    num_str((uint32_t)peri_mass[peri_sel], m);
    scpy(line, peri_sym[peri_sel], 64); scat(line, "  #"); scat(line, num);
    scat(line, "  "); scat(line, peri_name[peri_sel]);
    ftext(x + 28, y + h - 58, line, C_TXT, &F_UIB);
    scpy(line, "Atomic mass ~ ", 64); scat(line, m); scat(line, " u");
    ftext(x + 28, y + h - 34, line, C_DIM, &F_SM);
    ftr(x + w - 28, y + h - 46, "scroll: wheel keys", C_FAINT, &F_SM);
}

static void peri_mouse(int lx, int ly, int kind) {
    int cols = 12, cw = (720 - 28) / cols, ch = 34;
    int rows = (520 - 110) / ch;
    int c, r, z;
    if (kind != 1) return;
    if (!inr(lx, ly, 16, 44, cols * cw, rows * ch)) return;
    c = (lx - 16) / cw;
    r = (ly - 44) / ch;
    if (c < 0 || c >= cols || r < 0 || r >= rows) return;
    z = peri_scroll * cols + r * cols + c;
    if (z >= 0 && z < 118) peri_sel = z;
}

static void peri_key(char c) {
    int cols = 12, maxsc = (118 + cols - 1) / cols - ((520 - 110) / 34);
    if (maxsc < 0) maxsc = 0;
    if (c == K_UP) { if (peri_sel >= cols) peri_sel -= cols; }
    else if (c == K_DOWN) { if (peri_sel + cols < 118) peri_sel += cols; }
    else if (c == K_LEFT) { if (peri_sel > 0) peri_sel--; }
    else if (c == K_RIGHT) { if (peri_sel < 117) peri_sel++; }
    while (peri_sel < peri_scroll * cols) peri_scroll--;
    while (peri_sel >= (peri_scroll + (520 - 110) / 34) * cols) peri_scroll++;
    if (peri_scroll < 0) peri_scroll = 0;
    if (peri_scroll > maxsc) peri_scroll = maxsc;
}

static void peri_tick(void) { }

/* ================================================================== typing */
static const char *const type_sents[6] = {
    "the quick brown fox jumps over the lazy dog",
    "practice makes progress every single day",
    "tenketsu runs fully offline on this machine",
    "type each letter carefully and keep rhythm",
    "integer maths only no floating point here",
    "coding from scratch builds real understanding"
};
static int type_si, type_pos, type_done, type_errs;
static uint32_t type_t0;
static int type_live;

static void type_reset(void) {
    type_pos = 0;
    type_done = 0;
    type_errs = 0;
    type_live = 0;
    type_t0 = ticks;
}

static void type_open(void) { type_si = 0; type_reset(); }

static void type_draw(int x, int y, int w, int h) {
    const char *s = type_sents[type_si];
    int i, cx, cy, wpm = 0;
    char buf[48], n[12];
    uint32_t col;
    char ch[2];
    rrect(x + 14, y + 12, w - 28, 48, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Typing Tutor", C_TXT, &F_UIB);
    if (type_live && ticks > type_t0) {
        /* WPM = chars * 1200 / ticks  (chars/5 per minute; ticks=10ms) */
        wpm = (int)((type_pos * 1200u) / (ticks - type_t0 + 1u));
    }
    num_str((uint32_t)wpm, n);
    scpy(buf, "WPM ", 48); scat(buf, n);
    ftr(x + w - 120, y + 24, buf, ACC, &F_UIB);
    num_str((uint32_t)type_errs, n);
    scpy(buf, "errors ", 48); scat(buf, n);
    ftr(x + w - 28, y + 24, buf, C_DIM, &F_SM);

    rrect(x + 14, y + 74, w - 28, h - 140, 12, C_PANEL, 230);
    cx = x + 28; cy = y + 100;
    ch[1] = 0;
    for (i = 0; s[i]; i++) {
        ch[0] = s[i];
        if (cx + ftw(ch, &F_UI) > x + w - 28) { cx = x + 28; cy += F_UI.h + 8; }
        if (i < type_pos) col = 0x4ADE80;
        else if (i == type_pos) col = ACC;
        else col = C_DIM;
        ftext(cx, cy, ch, col, &F_UI);
        if (i == type_pos) fill(cx, cy + F_UI.h, ftw(ch, &F_UI), 2, ACC);
        cx += ftw(ch, &F_UI);
    }
    if (type_done)
        ftc(x + w / 2, y + h - 56, "Done! Press Enter for next sentence", ACC, &F_UIB);
    else
        ftc(x + w / 2, y + h - 56, "Type the highlighted characters", C_DIM, &F_SM);
    button(x + 14, y + h - 40, 90, 28, "Reset", 0);
}

static void type_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 14, 300 - 40, 90, 28)) type_reset();
}

static void type_key(char c) {
    const char *s = type_sents[type_si];
    if (type_done) {
        if (c == '\n') {
            type_si = (type_si + 1) % 6;
            type_reset();
        }
        return;
    }
    if (c < 32 && c != ' ') return;
    if (!type_live) { type_live = 1; type_t0 = ticks; }
    if (c == s[type_pos]) {
        type_pos++;
        if (!s[type_pos]) type_done = 1;
    } else type_errs++;
}

static void type_tick(void) { }

/* ================================================================== mathquiz */
static int mq_a, mq_b, mq_op, mq_ans, mq_q, mq_score, mq_over;
static char mq_in[12];
static int mq_inn;
static uint32_t mq_t0, mq_rng;

static uint32_t mq_rand(void) {
    uint32_t x = mq_rng ? mq_rng : (ticks | 1u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    mq_rng = x;
    return x;
}

static void mq_newq(void) {
    mq_op = (int)(mq_rand() % 3u); /* 0+ 1- 2x */
    mq_a = (int)(mq_rand() % 20u) + 1;
    mq_b = (int)(mq_rand() % 20u) + 1;
    if (mq_op == 1 && mq_b > mq_a) { int t = mq_a; mq_a = mq_b; mq_b = t; }
    if (mq_op == 0) mq_ans = mq_a + mq_b;
    else if (mq_op == 1) mq_ans = mq_a - mq_b;
    else { mq_a = (int)(mq_rand() % 12u) + 1; mq_b = (int)(mq_rand() % 12u) + 1; mq_ans = mq_a * mq_b; }
    mq_inn = 0; mq_in[0] = 0;
}

static void mq_open(void) {
    mq_rng = ticks | 1u;
    mq_q = 0; mq_score = 0; mq_over = 0;
    mq_t0 = ticks;
    mq_newq();
}

static void mq_draw(int x, int y, int w, int h) {
    char buf[48], n1[12], n2[12];
    int sec;
    const char *ops = "+-x";
    rrect(x + 14, y + 12, w - 28, h - 28, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Math Quiz", C_TXT, &F_TITLE);
    sec = (int)((ticks - mq_t0) / 100u);
    num_str((uint32_t)sec, n1);
    scpy(buf, "Time ", 48); scat(buf, n1); scat(buf, "s");
    ftr(x + w - 28, y + 28, buf, C_DIM, &F_SM);

    if (mq_over) {
        num_str((uint32_t)mq_score, n1);
        scpy(buf, "Score: ", 48); scat(buf, n1); scat(buf, " / 10");
        ftc(x + w / 2, y + 140, buf, ACC, &F_TITLE);
        ftc(x + w / 2, y + 190, "Press Enter to play again", C_DIM, &F_UI);
        button(x + w / 2 - 50, y + 240, 100, 30, "Again", 1);
        return;
    }
    num_str((uint32_t)(mq_q + 1), n1);
    scpy(buf, "Question ", 48); scat(buf, n1); scat(buf, " of 10");
    ftc(x + w / 2, y + 80, buf, C_DIM, &F_SM);
    num_str((uint32_t)mq_a, n1);
    num_str((uint32_t)mq_b, n2);
    scpy(buf, n1, 48);
    { char o[4] = { ' ', ops[mq_op], ' ', 0 }; scat(buf, o); }
    scat(buf, n2); scat(buf, " = ?");
    ftc(x + w / 2, y + 130, buf, C_TXT, &F_TITLE);
    rrect(x + w / 2 - 90, y + 190, 180, 42, 10, 0x0E1424, 200);
    rstroke(x + w / 2 - 90, y + 190, 180, 42, 10, ACC, 180);
    ftc(x + w / 2, y + 200, mq_inn ? mq_in : "answer", mq_inn ? C_TXT : C_FAINT, &F_UI);
    num_str((uint32_t)mq_score, n1);
    scpy(buf, "Score ", 48); scat(buf, n1);
    ftc(x + w / 2, y + 260, buf, C_DIM, &F_SM);
}

static void mq_submit(void) {
    int v = 0, i;
    for (i = 0; i < mq_inn; i++) {
        if (mq_in[i] == '-') continue;
        v = v * 10 + (mq_in[i] - '0');
    }
    if (mq_inn && mq_in[0] == '-') v = -v;
    if (v == mq_ans) mq_score++;
    mq_q++;
    if (mq_q >= 10) mq_over = 1;
    else mq_newq();
}

static void mq_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (mq_over && inr(lx, ly, 440 / 2 - 50, 240, 100, 30)) mq_open();
}

static void mq_key(char c) {
    if (mq_over) { if (c == '\n') mq_open(); return; }
    if (c == '\n') { mq_submit(); return; }
    if (c == '\b') { if (mq_inn) mq_in[--mq_inn] = 0; return; }
    if (c == '-' && mq_inn == 0) { mq_in[mq_inn++] = '-'; mq_in[mq_inn] = 0; return; }
    if (c >= '0' && c <= '9' && mq_inn < 10) { mq_in[mq_inn++] = c; mq_in[mq_inn] = 0; }
}

static void mq_tick(void) { }

/* ================================================================== solar */
static const int solar_sin[60] = {
    0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,
    1024,1018,1002,974,935,887,828,761,685,602,512,416,316,213,107,
    0,-107,-213,-316,-416,-512,-602,-685,-761,-828,-887,-935,-974,-1002,-1018,
    -1024,-1018,-1002,-974,-935,-887,-828,-761,-685,-602,-512,-416,-316,-213,-107
};
static int solar_cos(int i) { return solar_sin[(i + 15) % 60]; }

static const char *const solar_name[8] = {
    "Mercury","Venus","Earth","Mars","Jupiter","Saturn","Uranus","Neptune"
};
static const char *const solar_fact[8] = {
    "Closest planet · rocky · no moons",
    "Hottest surface · thick CO2 clouds",
    "Our home · 1 moon · liquid water",
    "Red planet · Olympus Mons · 2 moons",
    "Largest · gas giant · dozens of moons",
    "Ringed giant · low density",
    "Ice giant · tilted axis · faint rings",
    "Farthest · strong winds · 14 moons"
};
static const int solar_dist[8] = { 36, 52, 70, 88, 110, 132, 154, 176 };
static const int solar_rad[8] = { 4, 6, 7, 5, 14, 12, 9, 9 };
static const uint32_t solar_col[8] = {
    0xA8A29E, 0xFBBF24, 0x38BDF8, 0xEF4444, 0xF59E0B, 0xEAB308, 0x22D3EE, 0x6366F1
};
static const int solar_period[8] = { 20, 36, 50, 70, 120, 160, 220, 280 }; /* ticks per step */
static int solar_sel; /* -1 none, 0..7 */

static void solar_open(void) { solar_sel = -1; }

static void solar_draw(int x, int y, int w, int h) {
    int cx = x + w / 2, cy = y + h / 2 - 20;
    int i, ang, px, py;
    rrect(x + 12, y + 10, w - 24, h - 20, 12, 0x070A12, 200);
    ftext(x + 28, y + 20, "Solar System", C_TXT, &F_UIB);
    aadisc(cx, cy, 18, 0xFACC15, 255);
    aadisc(cx - 4, cy - 4, 6, 0xFEF08A, 180);
    for (i = 0; i < 8; i++) {
        rstroke(cx - solar_dist[i], cy - solar_dist[i], solar_dist[i] * 2, solar_dist[i] * 2,
                solar_dist[i], 0x334155, 80);
        ang = (int)((ticks / (uint32_t)solar_period[i]) % 60u);
        px = cx + (solar_sin[ang] * solar_dist[i]) / 1024;
        py = cy - (solar_cos(ang) * solar_dist[i]) / 1024;
        aadisc(px, py, solar_rad[i], solar_col[i], 255);
        if (i == 5) { /* Saturn ring hint */
            rstroke(px - solar_rad[i] - 3, py - 2, (solar_rad[i] + 3) * 2, 4, 2, 0xD6D3D1, 160);
        }
        if (i == solar_sel) rstroke(px - solar_rad[i] - 3, py - solar_rad[i] - 3,
                                    (solar_rad[i] + 3) * 2, (solar_rad[i] + 3) * 2, 4, ACC, 220);
    }
    if (solar_sel >= 0) {
        rrect(x + 20, y + h - 78, w - 40, 54, 10, C_PANEL, 230);
        ftext(x + 36, y + h - 68, solar_name[solar_sel], ACC, &F_UIB);
        ftext(x + 36, y + h - 44, solar_fact[solar_sel], C_DIM, &F_SM);
    } else {
        ftc(x + w / 2, y + h - 48, "Click a planet for facts", C_DIM, &F_SM);
    }
}

static void solar_mouse(int lx, int ly, int kind) {
    int cx = 560 / 2, cy = 480 / 2 - 20;
    int i, ang, px, py, dx, dy;
    if (kind != 1) return;
    for (i = 7; i >= 0; i--) {
        ang = (int)((ticks / (uint32_t)solar_period[i]) % 60u);
        px = cx + (solar_sin[ang] * solar_dist[i]) / 1024;
        py = cy - (solar_cos(ang) * solar_dist[i]) / 1024;
        dx = lx - px; dy = ly - py;
        if (dx * dx + dy * dy <= (solar_rad[i] + 6) * (solar_rad[i] + 6)) {
            solar_sel = i;
            return;
        }
    }
    solar_sel = -1;
}

static void solar_key(char c) {
    if (c == K_LEFT) { if (solar_sel < 0) solar_sel = 0; else if (solar_sel > 0) solar_sel--; }
    if (c == K_RIGHT) { if (solar_sel < 0) solar_sel = 0; else if (solar_sel < 7) solar_sel++; }
}

static void solar_tick(void) { }

/* ================================================================== geometry */
static int geo_shape; /* 0 sq 1 rect 2 circ 3 tri */
static int geo_mode;  /* 0 area 1 peri */
static int geo_a, geo_b; /* inputs */
static int geo_field; /* 0 a, 1 b */
static char geo_in[2][12];
static int geo_inn[2];

static void geo_open(void) {
    geo_shape = 0; geo_mode = 0; geo_a = 10; geo_b = 5; geo_field = 0;
    scpy(geo_in[0], "10", 12); scpy(geo_in[1], "5", 12);
    geo_inn[0] = 2; geo_inn[1] = 1;
}

static int geo_parse(int f) {
    int v = 0, i;
    for (i = 0; i < geo_inn[f]; i++)
        if (geo_in[f][i] >= '0' && geo_in[f][i] <= '9') v = v * 10 + (geo_in[f][i] - '0');
    return v;
}

static void geo_sync(void) {
    geo_a = geo_parse(0);
    geo_b = geo_parse(1);
    if (geo_a > 999) geo_a = 999;
    if (geo_b > 999) geo_b = 999;
}

static void geo_result(int *out, char *label) {
    int a = geo_a, b = geo_b;
    geo_sync();
    a = geo_a; b = geo_b;
    if (geo_shape == 0) {
        if (geo_mode == 0) { *out = a * a; scpy(label, "Area = side x side", 40); }
        else { *out = 4 * a; scpy(label, "Perimeter = 4 x side", 40); }
    } else if (geo_shape == 1) {
        if (geo_mode == 0) { *out = a * b; scpy(label, "Area = w x h", 40); }
        else { *out = 2 * (a + b); scpy(label, "Perimeter = 2(w+h)", 40); }
    } else if (geo_shape == 2) {
        /* pi = 355/113 */
        if (geo_mode == 0) { *out = (355 * a * a) / 113; scpy(label, "Area = pi r^2 (355/113)", 40); }
        else { *out = (2 * 355 * a) / 113; scpy(label, "Circumference = 2 pi r", 40); }
    } else {
        if (geo_mode == 0) { *out = (a * b) / 2; scpy(label, "Area = base x height / 2", 40); }
        else { *out = 2 * a + b; scpy(label, "Perimeter = 2*leg + base", 40); }
    }
}

static void geo_draw(int x, int y, int w, int h) {
    static const char *const SH[4] = { "Square", "Rectangle", "Circle", "Triangle" };
    static const char *const MD[2] = { "Area", "Perimeter" };
    int i, res = 0;
    char lab[40], n[16], buf[48];
    rrect(x + 14, y + 12, w - 28, h - 24, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Geometry", C_TXT, &F_TITLE);
    for (i = 0; i < 4; i++) {
        int bx = x + 28 + i * 100;
        rrect(bx, y + 60, 92, 28, 8, geo_shape == i ? ACC : 0x0E1424, geo_shape == i ? 100 : 180);
        ftc(bx + 46, y + 66, SH[i], C_TXT, &F_SM);
    }
    for (i = 0; i < 2; i++) {
        int bx = x + 28 + i * 120;
        button(bx, y + 100, 110, 28, MD[i], geo_mode == i ? 1 : 0);
    }
    ftext(x + 28, y + 150, geo_shape == 2 ? "Radius" : (geo_shape == 0 ? "Side" : "A / Width / Base"), C_DIM, &F_SM);
    rrect(x + 28, y + 170, 160, 34, 8, geo_field == 0 ? ACC : 0x0E1424, geo_field == 0 ? 40 : 180);
    if (geo_field == 0) rstroke(x + 28, y + 170, 160, 34, 8, ACC, 200);
    ftext(x + 40, y + 178, geo_in[0], C_TXT, &F_UI);

    if (geo_shape != 0 && geo_shape != 2) {
        ftext(x + 28, y + 220, geo_shape == 3 ? "Height" : "B / Height", C_DIM, &F_SM);
        rrect(x + 28, y + 240, 160, 34, 8, geo_field == 1 ? ACC : 0x0E1424, geo_field == 1 ? 40 : 180);
        if (geo_field == 1) rstroke(x + 28, y + 240, 160, 34, 8, ACC, 200);
        ftext(x + 40, y + 248, geo_in[1], C_TXT, &F_UI);
    }

    geo_result(&res, lab);
    num_str((uint32_t)(res < 0 ? 0 : res), n);
    scpy(buf, lab, 48);
    ftext(x + 28, y + 300, buf, C_DIM, &F_SM);
    scpy(buf, "Result: ", 48); scat(buf, n);
    ftext(x + 28, y + 330, buf, ACC, &F_TITLE);
    /* shape preview */
    {
        int px = x + w - 140, py = y + 200;
        if (geo_shape == 0) rrect(px, py, 80, 80, 4, ACC, 100);
        else if (geo_shape == 1) rrect(px - 10, py + 10, 100, 60, 4, ACC, 100);
        else if (geo_shape == 2) aadisc(px + 40, py + 40, 36, ACC, 120);
        else {
            tline(px + 40, py, px, py + 80, 2, ACC);
            tline(px + 40, py, px + 80, py + 80, 2, ACC);
            tline(px, py + 80, px + 80, py + 80, 2, ACC);
        }
    }
}

static void geo_mouse(int lx, int ly, int kind) {
    int i;
    if (kind != 1) return;
    for (i = 0; i < 4; i++)
        if (inr(lx, ly, 28 + i * 100, 60, 92, 28)) { geo_shape = i; return; }
    for (i = 0; i < 2; i++)
        if (inr(lx, ly, 28 + i * 120, 100, 110, 28)) { geo_mode = i; return; }
    if (inr(lx, ly, 28, 170, 160, 34)) geo_field = 0;
    if (geo_shape != 0 && geo_shape != 2 && inr(lx, ly, 28, 240, 160, 34)) geo_field = 1;
}

static void geo_key(char c) {
    int f = geo_field;
    if (geo_shape == 0 || geo_shape == 2) f = 0;
    if (c == '\t' || c == K_DOWN || c == K_UP) {
        if (geo_shape != 0 && geo_shape != 2) geo_field = 1 - geo_field;
        return;
    }
    if (c == '\b') {
        if (geo_inn[f]) geo_in[f][--geo_inn[f]] = 0;
        return;
    }
    if (c >= '0' && c <= '9' && geo_inn[f] < 6) {
        geo_in[f][geo_inn[f]++] = c;
        geo_in[f][geo_inn[f]] = 0;
    }
}

static void geo_tick(void) { }

/* ================================================================== binary */
static uint32_t bin_val;
static int bin_bits; /* 8 or 16 */
static char bin_dec[16], bin_hex[16];

static void bin_fmt(void) {
    uint32_t v = bin_val;
    int i, n;
    char tmp[16];
    num_str(v, bin_dec);
    n = 0;
    if (!v) { bin_hex[0] = '0'; bin_hex[1] = 0; return; }
    while (v && n < 8) {
        uint32_t d = v & 15u;
        tmp[n++] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        v >>= 4;
    }
    for (i = 0; i < n; i++) bin_hex[i] = tmp[n - 1 - i];
    bin_hex[n] = 0;
}

static void bin_open(void) { bin_val = 42; bin_bits = 8; bin_fmt(); }

static void bin_draw(int x, int y, int w, int h) {
    int i, n = bin_bits, bw;
    char lab[4], buf[48];
    rrect(x + 14, y + 12, w - 28, h - 24, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Base Converter", C_TXT, &F_TITLE);
    button(x + w - 160, y + 20, 60, 26, "8-bit", bin_bits == 8 ? 1 : 0);
    button(x + w - 90, y + 20, 68, 26, "16-bit", bin_bits == 16 ? 1 : 0);

    ftext(x + 28, y + 70, "Decimal", C_DIM, &F_SM);
    rrect(x + 28, y + 90, 200, 36, 8, 0x0E1424, 200);
    ftext(x + 40, y + 98, bin_dec, C_TXT, &F_UI);
    ftext(x + 250, y + 70, "Hex", C_DIM, &F_SM);
    rrect(x + 250, y + 90, 160, 36, 8, 0x0E1424, 200);
    scpy(buf, "0x", 48); scat(buf, bin_hex);
    ftext(x + 262, y + 98, buf, ACC, &F_UI);

    ftext(x + 28, y + 150, "Bits (click to toggle)", C_DIM, &F_SM);
    bw = (w - 56) / n;
    if (bw > 36) bw = 36;
    for (i = n - 1; i >= 0; i--) {
        int on = (int)((bin_val >> i) & 1u);
        int bx = x + 28 + (n - 1 - i) * (bw + 4);
        rrect(bx, y + 175, bw, 40, 6, on ? ACC : 0x0E1424, on ? 200 : 180);
        ftc(bx + bw / 2, y + 185, on ? "1" : "0", on ? 0x06121A : C_TXT, &F_UIB);
        num_str((uint32_t)i, lab);
        ftc(bx + bw / 2, y + 222, lab, C_FAINT, &F_SM);
    }
    ftext(x + 28, y + 270, "Type digits for decimal, or A-F for hex (prefix)", C_DIM, &F_SM);
    button(x + 28, y + 310, 80, 28, "Clear", 0);
    button(x + 120, y + 310, 80, 28, "+1", 0);
    button(x + 212, y + 310, 80, 28, "x2", 0);
}

static void bin_clamp(void) {
    if (bin_bits == 8) bin_val &= 0xFFu;
    else bin_val &= 0xFFFFu;
    bin_fmt();
}

static void bin_mouse(int lx, int ly, int kind) {
    int n = bin_bits, bw, i;
    if (kind != 1) return;
    if (inr(lx, ly, 520 - 160, 20, 60, 26)) { bin_bits = 8; bin_clamp(); return; }
    if (inr(lx, ly, 520 - 90, 20, 68, 26)) { bin_bits = 16; bin_clamp(); return; }
    if (inr(lx, ly, 28, 310, 80, 28)) { bin_val = 0; bin_clamp(); return; }
    if (inr(lx, ly, 120, 310, 80, 28)) { bin_val++; bin_clamp(); return; }
    if (inr(lx, ly, 212, 310, 80, 28)) { bin_val <<= 1; bin_clamp(); return; }
    bw = (520 - 56) / n;
    if (bw > 36) bw = 36;
    for (i = n - 1; i >= 0; i--) {
        int bx = 28 + (n - 1 - i) * (bw + 4);
        if (inr(lx, ly, bx, 175, bw, 40)) {
            bin_val ^= (1u << i);
            bin_clamp();
            return;
        }
    }
}

static void bin_key(char c) {
    if (c >= '0' && c <= '9') {
        bin_val = bin_val * 10u + (uint32_t)(c - '0');
        bin_clamp();
    } else if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
        int d = (c >= 'a') ? c - 'a' + 10 : c - 'A' + 10;
        bin_val = (bin_val << 4) | (uint32_t)d;
        bin_clamp();
    } else if (c == '\b') {
        bin_val /= 10u;
        bin_clamp();
    }
}

static void bin_tick(void) { }

/* ================================================================== morse */
static const char *const morse_alpha[26] = {
    ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---",
    "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-",
    "..-","...-",".--","-..-","-.--","--.."
};
static const char *const morse_digit[10] = {
    "-----",".----","..---","...--","....-",".....","-....","--...","---..","----."
};
static char morse_text[64];
static int morse_tn;
static char morse_code[256];
static int morse_play;          /* playing */
static int morse_pi;            /* index into expanded beep stream */
static char morse_stream[512];  /* '1' tone '0' gap */
static int morse_slen;
static uint32_t morse_next;
static int morse_beep;

static void morse_encode(void) {
    int i, p = 0;
    const char *m;
    morse_code[0] = 0;
    for (i = 0; i < morse_tn && p < 250; i++) {
        char c = morse_text[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (c >= 'A' && c <= 'Z') m = morse_alpha[c - 'A'];
        else if (c >= '0' && c <= '9') m = morse_digit[c - '0'];
        else if (c == ' ') { if (p < 250) { morse_code[p++] = '/'; morse_code[p++] = ' '; morse_code[p] = 0; } continue; }
        else continue;
        while (*m && p < 250) morse_code[p++] = *m++;
        if (p < 250) morse_code[p++] = ' ';
        morse_code[p] = 0;
    }
}

static void morse_build_stream(void) {
    int i, p = 0;
    morse_slen = 0;
    for (i = 0; morse_code[i] && p < 500; i++) {
        char c = morse_code[i];
        if (c == '.') { morse_stream[p++] = '1'; morse_stream[p++] = '0'; }
        else if (c == '-') { morse_stream[p++] = '1'; morse_stream[p++] = '1'; morse_stream[p++] = '1'; morse_stream[p++] = '0'; }
        else if (c == ' ') { morse_stream[p++] = '0'; morse_stream[p++] = '0'; }
        else if (c == '/') { morse_stream[p++] = '0'; morse_stream[p++] = '0'; morse_stream[p++] = '0'; }
    }
    morse_slen = p;
}

static void morse_open(void) {
    scpy(morse_text, "SOS", 64);
    morse_tn = 3;
    morse_encode();
    morse_play = 0;
    morse_beep = 0;
    beep_off();
}

static void morse_draw(int x, int y, int w, int h) {
    rrect(x + 14, y + 12, w - 28, h - 24, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Morse Code", C_TXT, &F_TITLE);
    ftext(x + 28, y + 70, "Text", C_DIM, &F_SM);
    rrect(x + 28, y + 90, w - 56, 40, 10, 0x0E1424, 200);
    rstroke(x + 28, y + 90, w - 56, 40, 10, ACC, 160);
    ftext(x + 40, y + 100, morse_tn ? morse_text : "type letters...", morse_tn ? C_TXT : C_FAINT, &F_UI);
    if ((ticks / 50) % 2 == 0)
        fill(x + 40 + ftw(morse_text, &F_UI) + 2, y + 100, 2, F_UI.h - 2, ACC);

    ftext(x + 28, y + 150, "Morse", C_DIM, &F_SM);
    rrect(x + 28, y + 170, w - 56, 80, 10, 0x0E1424, 200);
    ftext(x + 40, y + 186, morse_code[0] ? morse_code : "—", ACC, &F_MONO);

    button(x + 28, y + 270, 100, 30, morse_play ? "Stop" : "Play", morse_play ? 2 : 1);
    button(x + 140, y + 270, 100, 30, "Clear", 0);
    ftext(x + 28, y + 320, ". = dit   - = dah   / = word gap", C_FAINT, &F_SM);
}

static void morse_stop(void) {
    morse_play = 0;
    if (morse_beep) { beep_off(); morse_beep = 0; }
}

static void morse_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 28, 270, 100, 30)) {
        if (morse_play) morse_stop();
        else {
            morse_encode();
            morse_build_stream();
            morse_pi = 0;
            morse_play = 1;
            morse_next = ticks;
        }
        return;
    }
    if (inr(lx, ly, 140, 270, 100, 30)) {
        morse_stop();
        morse_tn = 0; morse_text[0] = 0; morse_code[0] = 0;
    }
}

static void morse_key(char c) {
    if (c == '\b') {
        if (morse_tn) { morse_text[--morse_tn] = 0; morse_encode(); }
        return;
    }
    if (c == 27) { morse_stop(); return; }
    if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ') && morse_tn < 60) {
        morse_text[morse_tn++] = c;
        morse_text[morse_tn] = 0;
        morse_encode();
    }
}

static void morse_tick(void) {
    if (!morse_play) return;
    if (ticks < morse_next) return;
    if (morse_pi >= morse_slen) { morse_stop(); return; }
    if (morse_stream[morse_pi] == '1') {
        if (!morse_beep) { beep_on(700); morse_beep = 1; }
    } else {
        if (morse_beep) { beep_off(); morse_beep = 0; }
    }
    morse_pi++;
    morse_next = ticks + 8; /* ~80ms unit */
}

/* ================================================================== spelling */
static const char *const spell_words[30] = {
    "apple","bridge","castle","dragon","engine","forest","galaxy","hammer","island","jungle",
    "kitten","ladder","magnet","number","orange","planet","quartz","rocket","silver","tunnel",
    "umbrella","violet","window","yellow","zebra","binary","kernel","pixel","socket","vector"
};
static int spell_qi, spell_score, spell_n, spell_over;
static char spell_scr[16];
static char spell_in[16];
static int spell_inn;
static int spell_order[30];
static uint32_t spell_rng;

static uint32_t spell_rand(void) {
    uint32_t x = spell_rng ? spell_rng : (ticks | 1u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    spell_rng = x;
    return x;
}

static void spell_scramble(const char *w) {
    int len = (int)kstrlen(w), i, j;
    char t;
    for (i = 0; i < len; i++) spell_scr[i] = w[i];
    spell_scr[len] = 0;
    for (i = len - 1; i > 0; i--) {
        j = (int)(spell_rand() % (uint32_t)(i + 1));
        t = spell_scr[i]; spell_scr[i] = spell_scr[j]; spell_scr[j] = t;
    }
    /* avoid identical scramble */
    if (kstreq(spell_scr, w) && len > 1) {
        t = spell_scr[0]; spell_scr[0] = spell_scr[len - 1]; spell_scr[len - 1] = t;
    }
}

static void spell_next(void) {
    if (spell_qi >= spell_n) { spell_over = 1; return; }
    spell_scramble(spell_words[spell_order[spell_qi]]);
    spell_inn = 0; spell_in[0] = 0;
}

static void spell_open(void) {
    int i, j, t;
    spell_rng = ticks | 1u;
    spell_n = 10; spell_qi = 0; spell_score = 0; spell_over = 0;
    for (i = 0; i < 30; i++) spell_order[i] = i;
    for (i = 29; i > 0; i--) {
        j = (int)(spell_rand() % (uint32_t)(i + 1));
        t = spell_order[i]; spell_order[i] = spell_order[j]; spell_order[j] = t;
    }
    spell_next();
}

static void spell_draw(int x, int y, int w, int h) {
    char buf[48], n1[12], n2[12];
    rrect(x + 14, y + 12, w - 28, h - 24, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Spelling Quiz", C_TXT, &F_TITLE);
    if (spell_over) {
        num_str((uint32_t)spell_score, n1);
        num_str((uint32_t)spell_n, n2);
        scpy(buf, "You got ", 48); scat(buf, n1); scat(buf, " of "); scat(buf, n2);
        ftc(x + w / 2, y + 140, buf, ACC, &F_TITLE);
        button(x + w / 2 - 50, y + 220, 100, 30, "Again", 1);
        return;
    }
    num_str((uint32_t)(spell_qi + 1), n1);
    num_str((uint32_t)spell_n, n2);
    scpy(buf, "Word ", 48); scat(buf, n1); scat(buf, " / "); scat(buf, n2);
    ftext(x + 28, y + 70, buf, C_DIM, &F_SM);
    num_str((uint32_t)spell_score, n1);
    scpy(buf, "Score ", 48); scat(buf, n1);
    ftr(x + w - 28, y + 70, buf, C_DIM, &F_SM);

    ftc(x + w / 2, y + 120, "Unscramble", C_DIM, &F_SM);
    ftc(x + w / 2, y + 150, spell_scr, ACC, &F_TITLE);
    rrect(x + w / 2 - 110, y + 210, 220, 40, 10, 0x0E1424, 200);
    rstroke(x + w / 2 - 110, y + 210, 220, 40, 10, ACC, 180);
    ftc(x + w / 2, y + 220, spell_inn ? spell_in : "type the word", spell_inn ? C_TXT : C_FAINT, &F_UI);
    ftc(x + w / 2, y + 280, "Enter to check", C_FAINT, &F_SM);
}

static void spell_check(void) {
    const char *w = spell_words[spell_order[spell_qi]];
    int i;
    char low[16];
    for (i = 0; i <= spell_inn; i++) {
        char c = spell_in[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        low[i] = c;
    }
    if (kstreq(low, w)) spell_score++;
    spell_qi++;
    spell_next();
}

static void spell_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (spell_over && inr(lx, ly, 480 / 2 - 50, 220, 100, 30)) spell_open();
}

static void spell_key(char c) {
    if (spell_over) { if (c == '\n') spell_open(); return; }
    if (c == '\n') { spell_check(); return; }
    if (c == '\b') { if (spell_inn) spell_in[--spell_inn] = 0; return; }
    if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) && spell_inn < 14) {
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        spell_in[spell_inn++] = c;
        spell_in[spell_inn] = 0;
    }
}

static void spell_tick(void) { }

/* ================================================================== fractions */
static int frac_a, frac_b, frac_c, frac_d; /* a/b  op  c/d */
static int frac_op; /* 0+ 1- 2* 3/ */
static int frac_field; /* 0..3 */
static char frac_in[4][8];
static int frac_inn[4];
static int frac_rn, frac_rd; /* result */

static int frac_gcd(int a, int b) {
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) { int t = a % b; a = b; b = t; }
    return a ? a : 1;
}

static void frac_set_field(int f, int v) {
    char tmp[12];
    if (v < 0) {
        frac_in[f][0] = '-';
        num_str((uint32_t)(-v), tmp);
        scpy(frac_in[f] + 1, tmp, 7);
    } else {
        num_str((uint32_t)v, frac_in[f]);
    }
    frac_inn[f] = (int)kstrlen(frac_in[f]);
}

static int frac_parse(int f) {
    int i = 0, sign = 1, v = 0;
    if (frac_in[f][0] == '-') { sign = -1; i = 1; }
    for (; i < frac_inn[f]; i++)
        if (frac_in[f][i] >= '0' && frac_in[f][i] <= '9') v = v * 10 + (frac_in[f][i] - '0');
    return sign * v;
}

static void frac_calc(void) {
    int a = frac_parse(0), b = frac_parse(1), c = frac_parse(2), d = frac_parse(3);
    int n = 0, den = 1, g;
    if (!b) b = 1;
    if (!d) d = 1;
    frac_a = a; frac_b = b; frac_c = c; frac_d = d;
    if (frac_op == 0) { n = a * d + c * b; den = b * d; }
    else if (frac_op == 1) { n = a * d - c * b; den = b * d; }
    else if (frac_op == 2) { n = a * c; den = b * d; }
    else {
        if (!c) { frac_rn = 0; frac_rd = 0; return; }
        n = a * d; den = b * c;
    }
    if (!den) { frac_rn = 0; frac_rd = 0; return; }
    if (den < 0) { n = -n; den = -den; }
    g = frac_gcd(n < 0 ? -n : n, den);
    frac_rn = n / g;
    frac_rd = den / g;
}

static void frac_open(void) {
    frac_op = 0; frac_field = 0;
    frac_set_field(0, 1); frac_set_field(1, 2);
    frac_set_field(2, 1); frac_set_field(3, 3);
    frac_calc();
}

static void frac_draw(int x, int y, int w, int h) {
    static const char *const OPS[4] = { "+", "-", "x", "/" };
    int i;
    char buf[48], n1[12], n2[12];
    rrect(x + 14, y + 12, w - 28, h - 24, 12, C_PANEL, 230);
    ftext(x + 28, y + 24, "Fraction Calculator", C_TXT, &F_TITLE);

    for (i = 0; i < 4; i++) {
        int bx = x + 28 + i * 70;
        rrect(bx, y + 70, 60, 28, 8, frac_op == i ? ACC : 0x0E1424, frac_op == i ? 120 : 180);
        ftc(bx + 30, y + 76, OPS[i], C_TXT, &F_UIB);
    }

    /* a/b */
    rrect(x + 40, y + 130, 80, 34, 8, frac_field == 0 ? ACC : 0x0E1424, frac_field == 0 ? 50 : 180);
    ftc(x + 80, y + 138, frac_in[0], C_TXT, &F_UI);
    fill(x + 50, y + 172, 60, 2, C_TXT);
    rrect(x + 40, y + 184, 80, 34, 8, frac_field == 1 ? ACC : 0x0E1424, frac_field == 1 ? 50 : 180);
    ftc(x + 80, y + 192, frac_in[1], C_TXT, &F_UI);

    ftc(x + 160, y + 168, OPS[frac_op], ACC, &F_TITLE);

    rrect(x + 200, y + 130, 80, 34, 8, frac_field == 2 ? ACC : 0x0E1424, frac_field == 2 ? 50 : 180);
    ftc(x + 240, y + 138, frac_in[2], C_TXT, &F_UI);
    fill(x + 210, y + 172, 60, 2, C_TXT);
    rrect(x + 200, y + 184, 80, 34, 8, frac_field == 3 ? ACC : 0x0E1424, frac_field == 3 ? 50 : 180);
    ftc(x + 240, y + 192, frac_in[3], C_TXT, &F_UI);

    ftc(x + 310, y + 168, "=", C_DIM, &F_TITLE);

    frac_calc();
    if (!frac_rd && !frac_rn) {
        ftext(x + 340, y + 160, "#DIV/0", 0xF87171, &F_UIB);
    } else {
        if (frac_rn < 0) { scpy(n1, "-", 12); num_str((uint32_t)(-frac_rn), n2); scat(n1, n2); }
        else num_str((uint32_t)frac_rn, n1);
        num_str((uint32_t)frac_rd, n2);
        ftc(x + 380, y + 138, n1, ACC, &F_TITLE);
        fill(x + 350, y + 172, 60, 2, ACC);
        ftc(x + 380, y + 184, n2, ACC, &F_TITLE);
    }
    ftext(x + 28, y + 250, "Click a part, type digits. Tab cycles fields.", C_DIM, &F_SM);
    ftext(x + 28, y + 280, "Result auto-simplifies with GCD.", C_FAINT, &F_SM);
    button(x + 28, y + 320, 100, 28, "Swap", 0);
}

static void frac_mouse(int lx, int ly, int kind) {
    int i;
    if (kind != 1) return;
    for (i = 0; i < 4; i++)
        if (inr(lx, ly, 28 + i * 70, 70, 60, 28)) { frac_op = i; return; }
    if (inr(lx, ly, 40, 130, 80, 34)) frac_field = 0;
    else if (inr(lx, ly, 40, 184, 80, 34)) frac_field = 1;
    else if (inr(lx, ly, 200, 130, 80, 34)) frac_field = 2;
    else if (inr(lx, ly, 200, 184, 80, 34)) frac_field = 3;
    if (inr(lx, ly, 28, 320, 100, 28)) {
        int t0 = frac_parse(0), t1 = frac_parse(1);
        frac_set_field(0, frac_parse(2));
        frac_set_field(1, frac_parse(3));
        frac_set_field(2, t0);
        frac_set_field(3, t1);
    }
}

static void frac_key(char c) {
    int f = frac_field;
    if (c == '\t' || c == K_RIGHT) { frac_field = (frac_field + 1) & 3; return; }
    if (c == K_LEFT) { frac_field = (frac_field + 3) & 3; return; }
    if (c == '\b') {
        if (frac_inn[f]) frac_in[f][--frac_inn[f]] = 0;
        if (!frac_inn[f]) { frac_in[f][0] = '0'; frac_in[f][1] = 0; frac_inn[f] = 1; }
        return;
    }
    if (c == '-' && frac_inn[f] == 0) {
        frac_in[f][0] = '-'; frac_inn[f] = 1; frac_in[f][1] = 0;
        return;
    }
    if (c >= '0' && c <= '9' && frac_inn[f] < 6) {
        if (frac_inn[f] == 1 && frac_in[f][0] == '0') {
            frac_in[f][0] = c; frac_in[f][1] = 0; frac_inn[f] = 1;
        } else {
            frac_in[f][frac_inn[f]++] = c;
            frac_in[f][frac_inn[f]] = 0;
        }
    }
}

static void frac_tick(void) { }

/* ================================================================== EXT_C registration */
static const ExtApp EXT_C[10] = {
    { "Tables", "tables", "Multiplication tables and quiz", 480, 420, 0, 0x38BDF8, 0x6366F1, "x",
      tables_open, tables_draw, tables_mouse, tables_key, tables_tick },
    { "Periodic", "periodic", "Interactive periodic table", 720, 520, 0, 0x34D399, 0x0EA5E9, "Pt",
      peri_open, peri_draw, peri_mouse, peri_key, peri_tick },
    { "Typing", "typing", "Typing tutor with WPM meter", 560, 300, 0, 0xF472B6, 0xA78BFA, "Ty",
      type_open, type_draw, type_mouse, type_key, type_tick },
    { "Math Quiz", "mathquiz", "Ten timed arithmetic questions", 440, 400, 0, 0xFBBF24, 0xF97316, "MQ",
      mq_open, mq_draw, mq_mouse, mq_key, mq_tick },
    { "Solar", "solar", "Orbiting planets with facts", 560, 480, 0, 0xFACC15, 0xF59E0B, "So",
      solar_open, solar_draw, solar_mouse, solar_key, solar_tick },
    { "Geometry", "geometry", "Area and perimeter calculator", 480, 440, 0, 0x22D3EE, 0x3B82F6, "Ge",
      geo_open, geo_draw, geo_mouse, geo_key, geo_tick },
    { "Binary", "binary", "Decimal binary hex converter", 520, 400, 0, 0x94A3B8, 0x475569, "01",
      bin_open, bin_draw, bin_mouse, bin_key, bin_tick },
    { "Morse", "morse", "Text to Morse with beeps", 520, 400, 0, 0xE879F9, 0x7C3AED, ".-",
      morse_open, morse_draw, morse_mouse, morse_key, morse_tick },
    { "Spelling", "spelling", "Unscramble thirty word quiz", 480, 400, 0, 0x4ADE80, 0x14B8A6, "Sp",
      spell_open, spell_draw, spell_mouse, spell_key, spell_tick },
    { "Fractions", "fractions", "Add sub mul div with GCD", 480, 380, 0, 0xFB7185, 0xF43F5E, "Fr",
      frac_open, frac_draw, frac_mouse, frac_key, frac_tick }
};
