/* Tenketsu OS — Clock, Calendar, Minesweeper, Piano, Photos (included into kernel). */

/* ================================================================== clock */
static const int clock_sin[60] = {
    0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,
    1024,1018,1002,974,935,887,828,761,685,602,512,416,316,213,107,
    0,-107,-213,-316,-416,-512,-602,-685,-761,-828,-887,-935,-974,-1002,-1018,
    -1024,-1018,-1002,-974,-935,-887,-828,-761,-685,-602,-512,-416,-316,-213,-107
};

static int clock_sw_run;
static uint32_t clock_sw_base;   /* ticks at last Start */
static uint32_t clock_sw_acc;    /* accumulated cs while stopped */
static int clock_btn_sy, clock_btn_ry; /* client-relative Y of Start/Reset */

static int clock_cos(int i) { return clock_sin[(i + 15) % 60]; }

static uint32_t clock_sw_cs(void) {
    uint32_t t = clock_sw_acc;
    if (clock_sw_run) t += ticks - clock_sw_base;
    return t;
}

static void clock_open(void) {
    clock_sw_run = 0;
    clock_sw_base = 0;
    clock_sw_acc = 0;
}

static void clock_hand(int cx, int cy, int idx, int len, int thick, uint32_t col) {
    int x1 = cx + (clock_sin[idx] * len) / 1024;
    int y1 = cy - (clock_cos(idx) * len) / 1024;
    tline(cx, cy, x1, y1, thick, col);
}

static void clock_draw(int x, int y, int w, int h) {
    int cx = x + w / 2;
    int cy = y + 118;
    int R = 96;
    int hh, mm, ss, d, mo, yr;
    char buf[16];
    uint32_t cs;
    uint32_t mm_s, ss_s, cc_s;
    int i, ty;

    (void)h;
    rtc_read(&hh, &mm, &ss, &d, &mo, &yr);
    (void)d; (void)mo; (void)yr;

    /* face */
    aadisc(cx, cy, R + 4, 0x0E1424, 255);
    aadisc(cx, cy, R, 0x1C2438, 255);
    rstroke(cx - R - 2, cy - R - 2, 2 * R + 4, 2 * R + 4, R + 2, ACC, 80);

    for (i = 0; i < 60; i++) {
        int outer = R - 4;
        int inner = (i % 5 == 0) ? R - 16 : R - 10;
        int x0 = cx + (clock_sin[i] * outer) / 1024;
        int y0 = cy - (clock_cos(i) * outer) / 1024;
        int x1 = cx + (clock_sin[i] * inner) / 1024;
        int y1 = cy - (clock_cos(i) * inner) / 1024;
        tline(x0, y0, x1, y1, (i % 5 == 0) ? 2 : 1, (i % 5 == 0) ? C_TXT : C_FAINT);
    }

    /* hands: hour / minute / second (ACC) */
    {
        int hidx = ((hh % 12) * 5 + mm / 12) % 60;
        int midx = mm % 60;
        int sidx = ss % 60;
        clock_hand(cx, cy, hidx, R * 55 / 100, 4, C_TXT);
        clock_hand(cx, cy, midx, R * 72 / 100, 3, C_DIM);
        clock_hand(cx, cy, sidx, R * 80 / 100, 2, ACC);
        aadisc(cx, cy, 5, ACC, 255);
    }

    /* digital time */
    buf[0] = (char)('0' + (hh / 10) % 10);
    buf[1] = (char)('0' + hh % 10);
    buf[2] = ':';
    buf[3] = (char)('0' + (mm / 10) % 10);
    buf[4] = (char)('0' + mm % 10);
    buf[5] = ':';
    buf[6] = (char)('0' + (ss / 10) % 10);
    buf[7] = (char)('0' + ss % 10);
    buf[8] = 0;
    ftc(cx, cy + R + 14, buf, C_TXT, &F_MID);

    /* stopwatch card */
    ty = cy + R + 14 + F_MID.h + 12;
    rrect(x + 16, ty, w - 32, 96, 12, C_PANEL, 230);
    ftext(x + 32, ty + 12, "Stopwatch", C_DIM, &F_SM);

    cs = clock_sw_cs();
    mm_s = cs / 6000u;
    ss_s = (cs / 100u) % 60u;
    cc_s = cs % 100u;
    buf[0] = (char)('0' + (mm_s / 10u) % 10u);
    buf[1] = (char)('0' + mm_s % 10u);
    buf[2] = ':';
    buf[3] = (char)('0' + (ss_s / 10u) % 10u);
    buf[4] = (char)('0' + ss_s % 10u);
    buf[5] = '.';
    buf[6] = (char)('0' + (cc_s / 10u) % 10u);
    buf[7] = (char)('0' + cc_s % 10u);
    buf[8] = 0;
    ftc(cx, ty + 28, buf, C_TXT, &F_TITLE);

    clock_btn_sy = ty + 58 - y;
    clock_btn_ry = clock_btn_sy;
    button(x + w / 2 - 100, ty + 58, 100, 28, clock_sw_run ? "Stop" : "Start", clock_sw_run ? 2 : 1);
    button(x + w / 2 + 12, ty + 58, 80, 28, "Reset", 0);
}

static void clock_mouse(int lx, int ly, int kind) {
    int cx = 380 / 2;
    if (kind != 1) return;
    if (inr(lx, ly, cx - 100, clock_btn_sy, 100, 28)) {
        if (clock_sw_run) {
            clock_sw_acc += ticks - clock_sw_base;
            clock_sw_run = 0;
        } else {
            clock_sw_base = ticks;
            clock_sw_run = 1;
        }
    } else if (inr(lx, ly, cx + 12, clock_btn_ry, 80, 28)) {
        clock_sw_run = 0;
        clock_sw_acc = 0;
        clock_sw_base = 0;
    }
}

static void clock_key(char c) { (void)c; }

static void clock_tick(void) { }

/* ================================================================== cal */
static int cal_year, cal_month; /* 1..12 */
static int cal_today_d, cal_today_m, cal_today_y;
static int cal_prev_x, cal_prev_y, cal_prev_w, cal_prev_h;
static int cal_next_x, cal_next_y, cal_next_w, cal_next_h;

static const char *const cal_mon_name[12] = {
    "January","February","March","April","May","June",
    "July","August","September","October","November","December"
};
static const char *const cal_wd[7] = { "Mo","Tu","We","Th","Fr","Sa","Su" };

static int cal_leap(int y) {
    return ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
}

static int cal_mdays(int m, int y) {
    static const int md[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m == 2 && cal_leap(y)) return 29;
    return md[m - 1];
}

/* Sakamoto: returns 0=Sunday .. 6=Saturday */
static int cal_dow(int d, int m, int y) {
    static const int t[12] = { 0,3,2,5,0,3,5,1,4,6,2,4 };
    int yy = y;
    if (m < 3) yy--;
    return (yy + yy / 4 - yy / 100 + yy / 400 + t[m - 1] + d) % 7;
}

/* Monday-first index 0..6 for day-of-month */
static int cal_monday_index(int d, int m, int y) {
    int s = cal_dow(d, m, y); /* 0=Sun */
    return s == 0 ? 6 : s - 1;
}

static void cal_shift(int delta) {
    cal_month += delta;
    while (cal_month < 1) { cal_month += 12; cal_year--; }
    while (cal_month > 12) { cal_month -= 12; cal_year++; }
    if (cal_year < 1) cal_year = 1;
    if (cal_year > 9999) cal_year = 9999;
}

static void cal_open(void) {
    int h, m, s;
    rtc_read(&h, &m, &s, &cal_today_d, &cal_today_m, &cal_today_y);
    cal_year = cal_today_y;
    cal_month = cal_today_m;
}

static void cal_draw(int x, int y, int w, int h) {
    char title[40], num[8];
    int i, day, col, row;
    int grid_x, grid_y, cell_w, cell_h;
    int days, start;
    int hdr_y;

    rrect(x + 16, y + 14, w - 32, h - 28, 12, C_PANEL, 230);

    /* nav buttons */
    cal_prev_w = cal_next_w = 32;
    cal_prev_h = cal_next_h = 28;
    cal_prev_x = x + 28;
    cal_prev_y = y + 28;
    cal_next_x = x + w - 60;
    cal_next_y = y + 28;
    button(cal_prev_x, cal_prev_y, cal_prev_w, cal_prev_h, "<", 0);
    button(cal_next_x, cal_next_y, cal_next_w, cal_next_h, ">", 0);

    /* "December 2026" */
    {
        const char *mn = cal_mon_name[cal_month - 1];
        int ti = 0, j;
        for (j = 0; mn[j]; j++) title[ti++] = mn[j];
        title[ti++] = ' ';
        num_str((uint32_t)cal_year, num);
        for (j = 0; num[j]; j++) title[ti++] = num[j];
        title[ti] = 0;
        ftc(x + w / 2, y + 30, title, C_TXT, &F_TITLE);
    }

    hdr_y = y + 72;
    grid_x = x + 28;
    grid_y = hdr_y + 28;
    cell_w = (w - 56) / 7;
    cell_h = 32;

    for (i = 0; i < 7; i++)
        ftc(grid_x + i * cell_w + cell_w / 2, hdr_y, cal_wd[i], C_DIM, &F_SM);

    days = cal_mdays(cal_month, cal_year);
    start = cal_monday_index(1, cal_month, cal_year);

    for (day = 1; day <= days; day++) {
        int idx = start + day - 1;
        int cx, cy;
        col = idx % 7;
        row = idx / 7;
        cx = grid_x + col * cell_w + cell_w / 2;
        cy = grid_y + row * cell_h;
        num_str((uint32_t)day, num);
        if (day == cal_today_d && cal_month == cal_today_m && cal_year == cal_today_y) {
            aadisc(cx, cy + F_UI.h / 2, 14, ACC, 220);
            ftc(cx, cy, num, C_TXT, &F_UIB);
        } else {
            ftc(cx, cy, num, C_TXT, &F_UI);
        }
    }
}

static void cal_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    /* client-relative hit: buttons at (28,28) and (w-60,28) with w=420 */
    if (inr(lx, ly, 28, 28, 32, 28)) cal_shift(-1);
    else if (inr(lx, ly, 420 - 60, 28, 32, 28)) cal_shift(1);
}

static void cal_key(char c) {
    if (c == K_LEFT) cal_shift(-1);
    else if (c == K_RIGHT) cal_shift(1);
}

static void cal_tick(void) { }

/* ================================================================== mines */
#define MINES_N 12
#define MINES_M 20
#define MINES_CELL 26

static uint8_t mines_mine[MINES_N][MINES_N];
static uint8_t mines_rev[MINES_N][MINES_N];
static uint8_t mines_flag[MINES_N][MINES_N];
static uint8_t mines_cnt[MINES_N][MINES_N];
static int mines_placed;
static int mines_alive;   /* 1 playing, 0 lost, 2 won */
static int mines_left;
static uint32_t mines_t0;
static int mines_timing;
static uint32_t mines_rng;
static int mines_face; /* 0 normal 1 ooh 2 dead 3 win */

static uint32_t mines_rnd(void) {
    mines_rng ^= mines_rng << 13;
    mines_rng ^= mines_rng >> 17;
    mines_rng ^= mines_rng << 5;
    return mines_rng;
}

static void mines_clear_board(void) {
    int i, j;
    for (i = 0; i < MINES_N; i++)
        for (j = 0; j < MINES_N; j++) {
            mines_mine[i][j] = 0;
            mines_rev[i][j] = 0;
            mines_flag[i][j] = 0;
            mines_cnt[i][j] = 0;
        }
    mines_placed = 0;
    mines_alive = 1;
    mines_left = MINES_M;
    mines_timing = 0;
    mines_t0 = 0;
    mines_face = 0;
}

static void mines_open(void) {
    mines_rng = ticks ? ticks : 1u;
    mines_clear_board();
}

static void mines_place(int safe_r, int safe_c) {
    int placed = 0;
    while (placed < MINES_M) {
        uint32_t r = mines_rnd() % (uint32_t)MINES_N;
        uint32_t c = mines_rnd() % (uint32_t)MINES_N;
        int ir = (int)r, ic = (int)c;
        if (mines_mine[ir][ic]) continue;
        if (ir == safe_r && ic == safe_c) continue;
        mines_mine[ir][ic] = 1;
        placed++;
    }
    {
        int i, j, di, dj;
        for (i = 0; i < MINES_N; i++)
            for (j = 0; j < MINES_N; j++) {
                int n = 0;
                if (mines_mine[i][j]) { mines_cnt[i][j] = 0; continue; }
                for (di = -1; di <= 1; di++)
                    for (dj = -1; dj <= 1; dj++) {
                        int ni = i + di, nj = j + dj;
                        if (ni < 0 || nj < 0 || ni >= MINES_N || nj >= MINES_N) continue;
                        if (mines_mine[ni][nj]) n++;
                    }
                mines_cnt[i][j] = (uint8_t)n;
            }
    }
    mines_placed = 1;
}

static void mines_flood(int r, int c) {
    int stack_r[MINES_N * MINES_N];
    int stack_c[MINES_N * MINES_N];
    int sp = 0;
    if (r < 0 || c < 0 || r >= MINES_N || c >= MINES_N) return;
    if (mines_rev[r][c] || mines_flag[r][c]) return;
    stack_r[sp] = r; stack_c[sp] = c; sp++;
    while (sp) {
        int cr, cc, di, dj;
        sp--;
        cr = stack_r[sp]; cc = stack_c[sp];
        if (cr < 0 || cc < 0 || cr >= MINES_N || cc >= MINES_N) continue;
        if (mines_rev[cr][cc] || mines_flag[cr][cc]) continue;
        mines_rev[cr][cc] = 1;
        if (mines_mine[cr][cc]) continue;
        if (mines_cnt[cr][cc] != 0) continue;
        for (di = -1; di <= 1; di++)
            for (dj = -1; dj <= 1; dj++) {
                int nr = cr + di, nc = cc + dj;
                if (nr < 0 || nc < 0 || nr >= MINES_N || nc >= MINES_N) continue;
                if (!mines_rev[nr][nc] && !mines_flag[nr][nc]) {
                    stack_r[sp] = nr; stack_c[sp] = nc; sp++;
                }
            }
    }
}

static void mines_check_win(void) {
    int i, j, hidden = 0;
    for (i = 0; i < MINES_N; i++)
        for (j = 0; j < MINES_N; j++)
            if (!mines_rev[i][j] && !mines_mine[i][j]) hidden++;
    if (hidden == 0) {
        mines_alive = 2;
        mines_face = 3;
        if (mines_timing) {
            mines_t0 = (ticks - mines_t0) / 100u;
            mines_timing = 0;
        }
        for (i = 0; i < MINES_N; i++)
            for (j = 0; j < MINES_N; j++)
                if (mines_mine[i][j]) mines_flag[i][j] = 1;
        mines_left = 0;
    }
}

static uint32_t mines_num_col(int n) {
    switch (n) {
    case 1: return 0x3B82F6;
    case 2: return 0x22C55E;
    case 3: return 0xEF4444;
    case 4: return 0x1E3A8A;
    case 5: return 0x991B1B;
    case 6: return 0x0D9488;
    case 7: return 0x0F172A;
    case 8: return 0x64748B;
    default: return C_TXT;
    }
}

static int mines_elapsed(void) {
    if (!mines_timing) return mines_t0 ? (int)mines_t0 : 0;
    return (int)((ticks - mines_t0) / 100u);
}

static void mines_draw(int x, int y, int w, int h) {
    int gx = x + (w - MINES_N * MINES_CELL) / 2;
    int gy = y + 56;
    int i, j;
    char buf[16], nbuf[8];
    int sec;
    const char *face;

    (void)h;
    /* header card */
    rrect(x + 12, y + 10, w - 24, 40, 12, C_PANEL, 230);

    {
        int fl = mines_left;
        if (fl < 0) fl = 0;
        num_str((uint32_t)fl, nbuf);
        buf[0] = 'M'; buf[1] = ':'; buf[2] = ' ';
        { int k = 0; while (nbuf[k]) { buf[3 + k] = nbuf[k]; k++; } buf[3 + k] = 0; }
        ftext(x + 24, y + 20, buf, C_TXT, &F_UIB);
    }

    face = mines_face == 2 ? "X_X" : mines_face == 3 ? "^_^" : mines_face == 1 ? "O_O" : ":)";
    ftc(x + w / 2, y + 18, face, ACC, &F_UIB);

    sec = mines_elapsed();
    if (sec > 999) sec = 999;
    num_str((uint32_t)sec, nbuf);
    ftr(x + w - 116, y + 20, nbuf, C_TXT, &F_UIB);

    button(x + w - 108, y + 16, 92, 26, "New game", 1);

    /* grid */
    for (i = 0; i < MINES_N; i++) {
        for (j = 0; j < MINES_N; j++) {
            int cx = gx + j * MINES_CELL;
            int cy = gy + i * MINES_CELL;
            if (mines_rev[i][j]) {
                rrect(cx + 1, cy + 1, MINES_CELL - 2, MINES_CELL - 2, 4, 0x121826, 255);
                if (mines_mine[i][j]) {
                    aadisc(cx + MINES_CELL / 2, cy + MINES_CELL / 2, 6, 0xEF4444, 255);
                } else if (mines_cnt[i][j]) {
                    char ch[2];
                    ch[0] = (char)('0' + mines_cnt[i][j]);
                    ch[1] = 0;
                    ftc(cx + MINES_CELL / 2, cy + 5, ch, mines_num_col(mines_cnt[i][j]), &F_UIB);
                }
            } else {
                rrect(cx + 1, cy + 1, MINES_CELL - 2, MINES_CELL - 2, 4, 0x243049, 255);
                if (mines_flag[i][j])
                    ftc(cx + MINES_CELL / 2, cy + 5, "F", 0xF59E0B, &F_UIB);
            }
        }
    }

    if (mines_alive == 0 || mines_alive == 2) {
        shade(x + 16, y + 56, w - 32, MINES_N * MINES_CELL, 0x020617, 160);
        ftc(x + w / 2, y + 56 + MINES_N * MINES_CELL / 2 - 12,
            mines_alive == 2 ? "You win!" : "Game over", C_TXT, &F_TITLE);
    }
}

static void mines_click_cell(int r, int c, int right) {
    if (mines_alive != 1) return;
    if (r < 0 || c < 0 || r >= MINES_N || c >= MINES_N) return;

    if (right) {
        if (mines_rev[r][c]) return;
        if (mines_flag[r][c]) { mines_flag[r][c] = 0; mines_left++; }
        else { mines_flag[r][c] = 1; mines_left--; }
        return;
    }

    if (mines_flag[r][c] || mines_rev[r][c]) return;

    if (!mines_placed) {
        mines_place(r, c);
        mines_timing = 1;
        mines_t0 = ticks;
    }

    if (mines_mine[r][c]) {
        int i, j;
        mines_rev[r][c] = 1;
        mines_alive = 0;
        mines_face = 2;
        mines_timing = 0;
        mines_t0 = (ticks - mines_t0) / 100u;
        for (i = 0; i < MINES_N; i++)
            for (j = 0; j < MINES_N; j++)
                if (mines_mine[i][j]) mines_rev[i][j] = 1;
        return;
    }

    mines_flood(r, c);
    mines_check_win();
}

static void mines_mouse(int lx, int ly, int kind) {
    int gx = (336 - MINES_N * MINES_CELL) / 2;
    int gy = 56;

    if (kind == 1) {
        if (inr(lx, ly, 336 - 108, 16, 92, 26)) {
            mines_rng ^= ticks << 3;
            if (!mines_rng) mines_rng = 1;
            mines_clear_board();
            return;
        }
        mines_face = 1;
        mines_click_cell((ly - gy) / MINES_CELL, (lx - gx) / MINES_CELL, 0);
    } else if (kind == 3) {
        if (mines_alive == 1) mines_face = 0;
    } else if (kind == 4) {
        mines_click_cell((ly - gy) / MINES_CELL, (lx - gx) / MINES_CELL, 1);
    }
}

static void mines_key(char c) {
    if (c == 'n' || c == 'N') {
        mines_rng ^= ticks << 3;
        if (!mines_rng) mines_rng = 1;
        mines_clear_board();
    }
}

static void mines_tick(void) { }

/* ================================================================== piano */
#define PIANO_WHITE 14
#define PIANO_BLACK 10

static int piano_pressed;          /* -1 none, else key id: 0..13 white, 100+ black index */
static uint32_t piano_until;
static const char *piano_note;

/* White freqs C4..B5 */
static const uint32_t piano_wfreq[PIANO_WHITE] = {
    262,294,330,349,392,440,494, 523,587,659,698,784,880,988
};
static const char *const piano_wname[PIANO_WHITE] = {
    "C4","D4","E4","F4","G4","A4","B4","C5","D5","E5","F5","G5","A5","B5"
};
/* Black: C# D# F# G# A# x2 — after white indices 0,1,3,4,5,7,8,10,11,12 */
static const int piano_b_after[PIANO_BLACK] = { 0,1,3,4,5,7,8,10,11,12 };
static const uint32_t piano_bfreq[PIANO_BLACK] = {
    277,311,370,415,466, 554,622,740,831,932
};
static const char *const piano_bname[PIANO_BLACK] = {
    "C#4","D#4","F#4","G#4","A#4","C#5","D#5","F#5","G#5","A#5"
};

static void piano_play(uint32_t hz, const char *name, int id) {
    piano_pressed = id;
    piano_note = name;
    piano_until = ticks + 25; /* ~250 ms */
    beep_on(hz);
}

static void piano_open(void) {
    piano_pressed = -1;
    piano_until = 0;
    piano_note = "";
    beep_off();
}

static void piano_draw(int x, int y, int w, int h) {
    int pad = 16;
    int area_x = x + pad;
    int area_y = y + 44;
    int area_w = w - 2 * pad;
    int area_h = h - 60;
    int ww = area_w / PIANO_WHITE;
    int i, bh, bw;

    rrect(x + 12, y + 10, w - 24, h - 20, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "Piano", C_DIM, &F_SM);
    if (piano_note && piano_note[0])
        ftr(x + w - 24, y + 16, piano_note, ACC, &F_TITLE);
    else
        ftr(x + w - 24, y + 18, "—", C_FAINT, &F_UI);

    /* white keys */
    for (i = 0; i < PIANO_WHITE; i++) {
        int kx = area_x + i * ww;
        uint32_t col = (piano_pressed == i) ? ACC : 0xE8EEF8;
        uint32_t tc = (piano_pressed == i) ? C_TXT : 0x1A2035;
        rrect(kx + 1, area_y, ww - 2, area_h, 6, col, 255);
        ftc(kx + ww / 2, area_y + area_h - 22, piano_wname[i], tc, &F_SM);
    }

    /* black keys */
    bh = area_h * 62 / 100;
    bw = ww * 55 / 100;
    for (i = 0; i < PIANO_BLACK; i++) {
        int after = piano_b_after[i];
        int kx = area_x + after * ww + ww - bw / 2;
        uint32_t col = (piano_pressed == 100 + i) ? ACC : 0x0B1020;
        rrect(kx, area_y, bw, bh, 4, col, 255);
    }
}

static int piano_hit_black(int lx, int ly, int w, int h) {
    int pad = 16;
    int area_y = 44;
    int area_w = w - 2 * pad;
    int area_h = h - 60;
    int ww = area_w / PIANO_WHITE;
    int bh = area_h * 62 / 100;
    int bw = ww * 55 / 100;
    int i;
    for (i = 0; i < PIANO_BLACK; i++) {
        int after = piano_b_after[i];
        int kx = pad + after * ww + ww - bw / 2;
        if (inr(lx, ly, kx, area_y, bw, bh)) return i;
    }
    return -1;
}

static int piano_hit_white(int lx, int ly, int w, int h) {
    int pad = 16;
    int area_y = 44;
    int area_w = w - 2 * pad;
    int area_h = h - 60;
    int ww = area_w / PIANO_WHITE;
    int i;
    if (ly < area_y || ly >= area_y + area_h) return -1;
    i = (lx - pad) / ww;
    if (i < 0 || i >= PIANO_WHITE) return -1;
    return i;
}

static void piano_mouse(int lx, int ly, int kind) {
    int bi, wi;
    if (kind != 1) return;
    bi = piano_hit_black(lx, ly, 560, 220);
    if (bi >= 0) {
        piano_play(piano_bfreq[bi], piano_bname[bi], 100 + bi);
        return;
    }
    wi = piano_hit_white(lx, ly, 560, 220);
    if (wi >= 0)
        piano_play(piano_wfreq[wi], piano_wname[wi], wi);
}

static void piano_key(char c) {
    /* white: a s d f g h j k l ; (+ ' ] \ for remaining whites); black: w e t y u o p */
    static const char wk[] = "asdfghjkl;']\\";
    int i;
    if (c == 'w') { piano_play(piano_bfreq[0], piano_bname[0], 100); return; }
    if (c == 'e') { piano_play(piano_bfreq[1], piano_bname[1], 101); return; }
    if (c == 't') { piano_play(piano_bfreq[2], piano_bname[2], 102); return; }
    if (c == 'y') { piano_play(piano_bfreq[3], piano_bname[3], 103); return; }
    if (c == 'u') { piano_play(piano_bfreq[4], piano_bname[4], 104); return; }
    if (c == 'o') { piano_play(piano_bfreq[5], piano_bname[5], 105); return; }
    if (c == 'p') { piano_play(piano_bfreq[6], piano_bname[6], 106); return; }

    for (i = 0; wk[i] && i < PIANO_WHITE; i++) {
        if (c == wk[i]) {
            piano_play(piano_wfreq[i], piano_wname[i], i);
            return;
        }
    }
}

static void piano_tick(void) {
    if (piano_pressed >= 0 && (int)(ticks - piano_until) >= 0) {
        beep_off();
        piano_pressed = -1;
        piano_note = "";
    }
}

/* ================================================================== photos */
static int photos_sel;

static void photos_open(void) {
    photos_sel = wall_idx;
    if (photos_sel < 0 || photos_sel >= NWALL) photos_sel = 0;
}

static void photos_draw_preview(int x, int y, int pw, int ph, int idx) {
    int i, j;
    const uint32_t *src = WALLS[idx];
    /* rounded card backdrop */
    rrect(x, y, pw, ph, 12, C_PANEL, 255);
    /* nearest-neighbour sample inset by 2 px */
    for (j = 2; j < ph - 2; j++) {
        int sy = (j - 2) * 768 / (ph - 4);
        if (sy < 0) sy = 0;
        if (sy > 767) sy = 767;
        for (i = 2; i < pw - 2; i++) {
            int sx = (i - 2) * 1024 / (pw - 4);
            int dx, dy;
            if (sx < 0) sx = 0;
            if (sx > 1023) sx = 1023;
            dx = x + i;
            dy = y + j;
            if (dx >= 0 && dy >= 0 && dx < FW && dy < FH)
                tgt[dy * FW + dx] = src[sy * 1024 + sx];
        }
    }
    rstroke(x, y, pw, ph, 12, ACC, 100);
}

static void photos_draw(int x, int y, int w, int h) {
    int i;
    int list_x = x + 16;
    int list_y = y + 16;
    int thumb_h = 126;
    int thumb_w = 168;
    int prev_x, prev_y, prev_w, prev_h;

    (void)h;
    /* left list */
    for (i = 0; i < NWALL; i++) {
        int ty = list_y + i * (thumb_h + 36);
        rrect(list_x - 4, ty - 4, thumb_w + 8, thumb_h + 28, 12, C_PANEL, 230);
        blit(WALL_THUMB[i], list_x, ty, 255);
        if (i == photos_sel)
            rstroke(list_x - 2, ty - 2, thumb_w + 4, thumb_h + 4, 8, ACC, 255);
        ftc(list_x + thumb_w / 2, ty + thumb_h + 4, WALL_NAME[i], C_TXT, &F_SM);
    }

    /* right preview ~400x300 */
    prev_w = 400;
    prev_h = 300;
    prev_x = x + w - prev_w - 20;
    prev_y = y + 24;
    if (prev_x < list_x + thumb_w + 24) prev_x = list_x + thumb_w + 24;
    photos_draw_preview(prev_x, prev_y, prev_w, prev_h, photos_sel);

    ftc(prev_x + prev_w / 2, prev_y + prev_h + 12, WALL_NAME[photos_sel], C_DIM, &F_UI);
    button(prev_x + prev_w / 2 - 80, prev_y + prev_h + 36, 160, 32, "Set as wallpaper", 1);
}

static void photos_mouse(int lx, int ly, int kind) {
    int i;
    int thumb_h = 126, thumb_w = 168;
    int list_x = 16, list_y = 16;
    int prev_w = 400, prev_h = 300;
    int prev_x, prev_y;

    if (kind != 1) return;

    for (i = 0; i < NWALL; i++) {
        int ty = list_y + i * (thumb_h + 36);
        if (inr(lx, ly, list_x - 4, ty - 4, thumb_w + 8, thumb_h + 28)) {
            photos_sel = i;
            return;
        }
    }

    prev_x = 600 - prev_w - 20;
    if (prev_x < list_x + thumb_w + 24) prev_x = list_x + thumb_w + 24;
    prev_y = 24;
    if (inr(lx, ly, prev_x + prev_w / 2 - 80, prev_y + prev_h + 36, 160, 32))
        set_wallpaper(photos_sel);
}

static void photos_key(char c) {
    if (c == K_UP || c == K_LEFT) {
        if (photos_sel > 0) photos_sel--;
    } else if (c == K_DOWN || c == K_RIGHT) {
        if (photos_sel < NWALL - 1) photos_sel++;
    } else if (c == '\n') {
        set_wallpaper(photos_sel);
    }
}

static void photos_tick(void) { }
