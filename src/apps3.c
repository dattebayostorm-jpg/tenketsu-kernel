/* Tenketsu OS — 2048, Tic-Tac-Toe, Music, Notes, Privacy (included into kernel). */

/* ================================================================== g2048 */
static int g2048_board[4][4];
static uint32_t g2048_score, g2048_best;
static int g2048_won;      /* 1 = reached 2048 (still playable), 2 = dismissed? keep 1 */
static int g2048_over;
static uint32_t g2048_rng;

static uint32_t g2048_rnd(void) {
    uint32_t x = g2048_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g2048_rng = x ? x : 1u;
    return g2048_rng;
}

static void g2048_spawn(void) {
    int empties[16];
    int n = 0, i, j, pick, v;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            if (!g2048_board[i][j]) empties[n++] = i * 4 + j;
    if (!n) return;
    pick = (int)(g2048_rnd() % (uint32_t)n);
    v = (g2048_rnd() % 10u) ? 2 : 4;
    g2048_board[empties[pick] / 4][empties[pick] % 4] = v;
}

static void g2048_reset(void) {
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            g2048_board[i][j] = 0;
    g2048_score = 0;
    g2048_won = 0;
    g2048_over = 0;
    g2048_rng ^= ticks << 3;
    if (!g2048_rng) g2048_rng = 1;
    g2048_spawn();
    g2048_spawn();
}

static void g2048_open(void) {
    if (!g2048_rng) g2048_rng = ticks ? ticks : 1u;
    g2048_reset();
}

static int g2048_slide_line(int *line) {
            int tmp[4], out[4];
    int i, n = 0, changed = 0;
    for (i = 0; i < 4; i++) tmp[i] = 0;
    for (i = 0; i < 4; i++)
        if (line[i]) tmp[n++] = line[i];
    for (i = 0; i < 4; i++) out[i] = 0;
    i = 0;
    n = 0;
    while (i < 4) {
        if (!tmp[i]) break;
        if (i + 1 < 4 && tmp[i] == tmp[i + 1]) {
            out[n] = tmp[i] * 2;
            g2048_score += (uint32_t)out[n];
            if (g2048_score > g2048_best) g2048_best = g2048_score;
            if (out[n] == 2048 && !g2048_won) g2048_won = 1;
            i += 2;
            n++;
        } else {
            out[n++] = tmp[i++];
        }
    }
    for (i = 0; i < 4; i++) {
        if (line[i] != out[i]) changed = 1;
        line[i] = out[i];
    }
    return changed;
}

static int g2048_move(int dir) {
    /* 0 left, 1 right, 2 up, 3 down */
    int i, j, changed = 0;
    int line[4];
    if (dir == 0) {
        for (i = 0; i < 4; i++) {
            for (j = 0; j < 4; j++) line[j] = g2048_board[i][j];
            if (g2048_slide_line(line)) changed = 1;
            for (j = 0; j < 4; j++) g2048_board[i][j] = line[j];
        }
    } else if (dir == 1) {
        for (i = 0; i < 4; i++) {
            for (j = 0; j < 4; j++) line[j] = g2048_board[i][3 - j];
            if (g2048_slide_line(line)) changed = 1;
            for (j = 0; j < 4; j++) g2048_board[i][3 - j] = line[j];
        }
    } else if (dir == 2) {
        for (j = 0; j < 4; j++) {
            for (i = 0; i < 4; i++) line[i] = g2048_board[i][j];
            if (g2048_slide_line(line)) changed = 1;
            for (i = 0; i < 4; i++) g2048_board[i][j] = line[i];
        }
    } else {
        for (j = 0; j < 4; j++) {
            for (i = 0; i < 4; i++) line[i] = g2048_board[3 - i][j];
            if (g2048_slide_line(line)) changed = 1;
            for (i = 0; i < 4; i++) g2048_board[3 - i][j] = line[i];
        }
    }
    return changed;
}

static int g2048_can_move(void) {
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            if (!g2048_board[i][j]) return 1;
            if (j < 3 && g2048_board[i][j] == g2048_board[i][j + 1]) return 1;
            if (i < 3 && g2048_board[i][j] == g2048_board[i + 1][j]) return 1;
        }
    return 0;
}

static uint32_t g2048_tile_col(int v) {
    switch (v) {
    case 2: return 0xEEE4DA;
    case 4: return 0xEDE0C8;
    case 8: return 0xF2B179;
    case 16: return 0xF59563;
    case 32: return 0xF67C5F;
    case 64: return 0xF65E3B;
    case 128: return 0xEDCF72;
    case 256: return 0xEDCC61;
    case 512: return 0xEDC850;
    case 1024: return 0xEDC53F;
    case 2048: return 0xEDC22E;
    default: return v > 2048 ? 0x3C3A32 : 0xCDC1B4;
    }
}

static uint32_t g2048_tile_txt(int v) {
    return v <= 4 ? 0x776E65 : 0xF9F6F2;
}

static void g2048_draw(int x, int y, int w, int h) {
    int pad = 16;
    int hdr_h = 72;
    int cell = 78;
    int gap = 8;
    int board_w = 4 * cell + 5 * gap;
    int board_h = board_w;
    int bx = x + (w - board_w) / 2;
    int by = y + hdr_h + 8;
    int i, j;
    char buf[16], nbuf[12];

    (void)h;
    /* header */
    rrect(x + pad, y + 12, w - 2 * pad, 56, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 20, "Score", C_DIM, &F_SM);
    num_str(g2048_score, nbuf);
    ftext(x + pad + 14, y + 36, nbuf, C_TXT, &F_UIB);
    ftext(x + pad + 120, y + 20, "Best", C_DIM, &F_SM);
    num_str(g2048_best, nbuf);
    ftext(x + pad + 120, y + 36, nbuf, ACC, &F_UIB);
    button(x + w - pad - 100, y + 26, 88, 28, "New game", 1);

    /* board card */
    rrect(bx, by, board_w, board_h, 12, 0x0E1424, 255);
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            int tx = bx + gap + j * (cell + gap);
            int ty = by + gap + i * (cell + gap);
            int v = g2048_board[i][j];
            uint32_t bg = v ? g2048_tile_col(v) : 0x1A2035;
            rrect(tx, ty, cell, cell, 8, bg, 255);
            if (v) {
                num_str((uint32_t)v, buf);
                ftc(tx + cell / 2, ty + (cell - (v >= 1000 ? F_UIB.h : F_TITLE.h)) / 2,
                    buf, g2048_tile_txt(v), v >= 1000 ? &F_UIB : &F_TITLE);
            }
        }
    }

    if (g2048_over || g2048_won == 1) {
        shade(bx, by, board_w, board_h, 0x020617, 170);
        ftc(bx + board_w / 2, by + board_h / 2 - 14,
            g2048_over ? "Game over" : "You win!", C_TXT, &F_TITLE);
        if (g2048_won == 1 && !g2048_over)
            ftc(bx + board_w / 2, by + board_h / 2 + 18, "Keep going!", C_DIM, &F_SM);
    }
}

static void g2048_do_move(int dir) {
    int had_win = g2048_won;
    if (g2048_over) return;
    if (!g2048_move(dir)) return;
    if (had_win == 1) g2048_won = 2; /* dismiss prior win overlay; keep playing */
    g2048_spawn();
    if (!g2048_can_move()) g2048_over = 1;
}

static void g2048_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 400 - 16 - 100, 26, 88, 28))
        g2048_reset();
}

static void g2048_key(char c) {
    if (c == 'n' || c == 'N') { g2048_reset(); return; }
    if (c == K_LEFT) g2048_do_move(0);
    else if (c == K_RIGHT) g2048_do_move(1);
    else if (c == K_UP) g2048_do_move(2);
    else if (c == K_DOWN) g2048_do_move(3);
}

static void g2048_tick(void) { }

/* ================================================================== ttt */
static int ttt_board[9]; /* 0 empty, 1 X (you), 2 O (AI) */
static int ttt_turn;     /* 1 you, 2 AI */
static int ttt_winner;   /* 0 none, 1 you, 2 AI, 3 draw */
static int ttt_think;    /* ticks remaining before AI moves */
static int ttt_you_w, ttt_ai_w, ttt_draws;

static int ttt_line_win(const int *b) {
    static const int W[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},
        {0,3,6},{1,4,7},{2,5,8},
        {0,4,8},{2,4,6}
    };
    int i;
    for (i = 0; i < 8; i++) {
        int a = b[W[i][0]], c = b[W[i][1]], d = b[W[i][2]];
        if (a && a == c && a == d) return a;
    }
    return 0;
}

static int ttt_full(const int *b) {
    int i;
    for (i = 0; i < 9; i++) if (!b[i]) return 0;
    return 1;
}

/* returns score from O's perspective: +10 win, -10 loss, 0 draw */
static int ttt_minimax(int *b, int maximising) {
    int w = ttt_line_win(b);
    int i, best, v;
    if (w == 2) return 10;
    if (w == 1) return -10;
    if (ttt_full(b)) return 0;

    if (maximising) {
        best = -1000;
        for (i = 0; i < 9; i++) if (!b[i]) {
            b[i] = 2;
            v = ttt_minimax(b, 0);
            b[i] = 0;
            if (v > best) best = v;
        }
        return best;
    } else {
        best = 1000;
        for (i = 0; i < 9; i++) if (!b[i]) {
            b[i] = 1;
            v = ttt_minimax(b, 1);
            b[i] = 0;
            if (v < best) best = v;
        }
        return best;
    }
}

static int ttt_best_move(void) {
    int i, best = -1000, move = -1, v;
    int b[9];
    for (i = 0; i < 9; i++) b[i] = ttt_board[i];
    for (i = 0; i < 9; i++) if (!b[i]) {
        b[i] = 2;
        v = ttt_minimax(b, 0);
        b[i] = 0;
        if (v > best) { best = v; move = i; }
    }
    return move;
}

static void ttt_finish_if_done(void) {
    int w = ttt_line_win(ttt_board);
    if (w) {
        ttt_winner = w;
        ttt_turn = 0;
        if (w == 1) ttt_you_w++;
        else ttt_ai_w++;
    } else if (ttt_full(ttt_board)) {
        ttt_winner = 3;
        ttt_turn = 0;
        ttt_draws++;
    }
}

static void ttt_reset(void) {
    int i;
    for (i = 0; i < 9; i++) ttt_board[i] = 0;
    ttt_turn = 1;
    ttt_winner = 0;
    ttt_think = 0;
}

static void ttt_open(void) {
    ttt_reset();
}

static void ttt_draw_mark(int cx, int cy, int sz, int who) {
    if (who == 1) {
        int m = sz * 28 / 100;
        tline(cx - m, cy - m, cx + m, cy + m, 4, ACC);
        tline(cx + m, cy - m, cx - m, cy + m, 4, ACC);
    } else if (who == 2) {
        int r = sz * 28 / 100;
        rstroke(cx - r, cy - r, 2 * r, 2 * r, r, 0xF472B6, 255);
        rstroke(cx - r + 1, cy - r + 1, 2 * r - 2, 2 * r - 2, r - 1, 0xF472B6, 180);
    }
}

static void ttt_draw(int x, int y, int w, int h) {
    int pad = 16;
    int grid = 260;
    int gx = x + (w - grid) / 2;
    int gy = y + 78;
    int cell = grid / 3;
    int i;
    const char *status;
    char nbuf[8];

    (void)h;
    rrect(x + pad, y + 12, w - 2 * pad, 52, 12, C_PANEL, 230);

    /* scores */
    ftext(x + pad + 14, y + 20, "You", C_DIM, &F_SM);
    num_str((uint32_t)ttt_you_w, nbuf);
    ftext(x + pad + 14, y + 36, nbuf, ACC, &F_UIB);
    ftc(x + w / 2, y + 20, "Draws", C_DIM, &F_SM);
    num_str((uint32_t)ttt_draws, nbuf);
    ftc(x + w / 2, y + 36, nbuf, C_TXT, &F_UIB);
    ftr(x + w - pad - 14, y + 20, "AI", C_DIM, &F_SM);
    num_str((uint32_t)ttt_ai_w, nbuf);
    ftr(x + w - pad - 14, y + 36, nbuf, 0xF472B6, &F_UIB);

    /* board */
    rrect(gx - 8, gy - 8, grid + 16, grid + 16, 12, C_PANEL, 230);
    for (i = 1; i < 3; i++) {
        fill(gx + i * cell - 1, gy + 6, 2, grid - 12, 0x2A3548);
        fill(gx + 6, gy + i * cell - 1, grid - 12, 2, 0x2A3548);
    }
    for (i = 0; i < 9; i++) {
        int r = i / 3, c = i % 3;
        int cx = gx + c * cell + cell / 2;
        int cy = gy + r * cell + cell / 2;
        ttt_draw_mark(cx, cy, cell, ttt_board[i]);
    }

    if (ttt_winner == 1) status = "You win!";
    else if (ttt_winner == 2) status = "AI wins";
    else if (ttt_winner == 3) status = "Draw";
    else if (ttt_think > 0) status = "AI is thinking...";
    else status = "Your turn";

    ftc(x + w / 2, gy + grid + 20, status, C_TXT, &F_UI);
    button(x + w / 2 - 50, gy + grid + 48, 100, 28, "New game", 1);
}

static void ttt_play_ai(void) {
    int m;
    if (ttt_winner) return;
    m = ttt_best_move();
    if (m >= 0) ttt_board[m] = 2;
    ttt_finish_if_done();
    if (!ttt_winner) ttt_turn = 1;
}

static void ttt_mouse(int lx, int ly, int kind) {
    int grid = 260;
    int gx = (360 - grid) / 2;
    int gy = 78;
    int cell = grid / 3;
    int r, c, idx;

    if (kind != 1) return;
    if (inr(lx, ly, 360 / 2 - 50, gy + grid + 48, 100, 28)) {
        ttt_reset();
        return;
    }
    if (ttt_winner || ttt_turn != 1 || ttt_think > 0) return;
    if (!inr(lx, ly, gx, gy, grid, grid)) return;
    c = (lx - gx) / cell;
    r = (ly - gy) / cell;
    if (c < 0 || c > 2 || r < 0 || r > 2) return;
    idx = r * 3 + c;
    if (ttt_board[idx]) return;
    ttt_board[idx] = 1;
    ttt_finish_if_done();
    if (!ttt_winner) {
        ttt_turn = 2;
        ttt_think = 30;
    }
}

static void ttt_key(char c) {
    if (c == 'n' || c == 'N') ttt_reset();
}

static void ttt_tick(void) {
    if (ttt_think > 0) {
        ttt_think--;
        if (ttt_think == 0) ttt_play_ai();
    }
}

/* ================================================================== music */
typedef struct { int hz; int dur; } MusicNote;

static const MusicNote music_twinkle[] = {
    {262,24},{262,24},{392,24},{392,24},{440,24},{440,24},{392,36},
    {349,24},{349,24},{330,24},{330,24},{294,24},{294,24},{262,36},
    {392,24},{392,24},{349,24},{349,24},{330,24},{330,24},{294,36},
    {392,24},{392,24},{349,24},{349,24},{330,24},{330,24},{294,36},
    {262,24},{262,24},{392,24},{392,24},{440,24},{440,24},{392,36},
    {349,24},{349,24},{330,24},{330,24},{294,24},{294,24},{262,48},
    {0,0}
};
static const MusicNote music_ode[] = {
    {330,24},{330,24},{349,24},{392,24},{392,24},{349,24},{330,24},{294,24},
    {262,24},{262,24},{294,24},{330,24},{330,36},{294,12},{294,36},
    {330,24},{330,24},{349,24},{392,24},{392,24},{349,24},{330,24},{294,24},
    {262,24},{262,24},{294,24},{330,24},{294,36},{262,12},{262,48},
    {294,24},{294,24},{330,24},{262,24},{294,24},{330,12},{349,12},{330,24},{262,24},
    {294,24},{330,12},{349,12},{330,24},{294,24},{262,24},{294,24},{196,36},
    {330,24},{330,24},{349,24},{392,24},{392,24},{349,24},{330,24},{294,24},
    {262,24},{262,24},{294,24},{330,24},{294,36},{262,12},{262,48},
    {0,0}
};
static const MusicNote music_bday[] = {
    {262,18},{262,12},{294,30},{262,30},{349,30},{330,48},
    {262,18},{262,12},{294,30},{262,30},{392,30},{349,48},
    {262,18},{262,12},{523,30},{440,30},{349,30},{330,30},{294,48},
    {466,18},{466,12},{440,30},{349,30},{392,30},{349,48},
    {0,0}
};
static const MusicNote music_theme[] = {
    {392,16},{440,16},{494,16},{523,28},{494,12},{440,20},{392,28},
    {330,16},{349,16},{392,28},{349,12},{330,20},{294,36},
    {262,16},{294,16},{330,16},{349,28},{392,20},{440,36},
    {523,20},{494,12},{440,16},{392,16},{349,16},{330,40},
    {392,12},{440,12},{494,12},{523,40},{0,0}
};

static const MusicNote *const music_songs[4] = {
    music_twinkle, music_ode, music_bday, music_theme
};
static const char *const music_names[4] = {
    "Twinkle Twinkle", "Ode to Joy", "Happy Birthday", "Tenketsu Theme"
};

static int music_sel;
static int music_playing;
static int music_idx;          /* note index */
static uint32_t music_note_end;/* ticks when current note/gap ends */
static int music_in_gap;       /* 1 = silence gap between notes */
static int music_total;        /* total notes in song */
static int music_done_notes;

static int music_count_notes(const MusicNote *s) {
    int n = 0;
    while (s[n].hz || s[n].dur) n++;
    return n;
}

static void music_stop(void) {
    music_playing = 0;
    music_in_gap = 0;
    beep_off();
}

static void music_start(void) {
    const MusicNote *s = music_songs[music_sel];
    music_stop();
    music_total = music_count_notes(s);
    music_idx = 0;
    music_done_notes = 0;
    if (music_total <= 0) return;
    music_playing = 1;
    music_in_gap = 0;
    if (s[0].hz) beep_on((uint32_t)s[0].hz);
    else beep_off();
    music_note_end = ticks + (uint32_t)s[0].dur;
}

static void music_open(void) {
    music_stop();
    music_sel = 0;
    music_idx = 0;
    music_done_notes = 0;
    music_total = music_count_notes(music_songs[0]);
}

static void music_draw(int x, int y, int w, int h) {
    int pad = 16;
    int i;
    int list_y = y + 48;
    int bar_y, bar_x, bar_w;
    int prog = 0;

    rrect(x + pad, y + 12, w - 2 * pad, h - 24, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 22, "Music Player", C_TXT, &F_UIB);

    for (i = 0; i < 4; i++) {
        int ty = list_y + i * 28;
        uint32_t col = (i == music_sel) ? ACC : C_DIM;
        if (i == music_sel)
            rrect(x + pad + 10, ty - 2, w - 2 * pad - 20, 26, 8, 0x243049, 200);
        ftext(x + pad + 20, ty + 4, music_names[i], col, &F_UI);
    }

    /* controls */
    button(x + pad + 14, y + h - 88, 80, 28, music_playing ? "Stop" : "Play", 1);
    button(x + pad + 104, y + h - 88, 80, 28, "Stop", 0);

    /* progress */
    bar_x = x + pad + 14;
    bar_y = y + h - 48;
    bar_w = w - 2 * pad - 28;
    rrect(bar_x, bar_y, bar_w, 10, 5, 0x0E1424, 255);
    if (music_total > 0)
        prog = music_done_notes * bar_w / music_total;
    if (prog > bar_w) prog = bar_w;
    if (prog > 0)
        rrect(bar_x, bar_y, prog, 10, 5, ACC, 255);

    /* equaliser */
    if (music_playing) {
        int eq_x = x + w - pad - 110;
        int eq_y = y + h - 100;
        for (i = 0; i < 8; i++) {
            int phase = (int)((ticks / 3u + (uint32_t)(i * 17)) % 40u);
            int ht = 8 + (phase < 20 ? phase : 40 - phase);
            int bx = eq_x + i * 12;
            rrect(bx, eq_y + 36 - ht, 8, ht, 3, ACC, 200);
        }
    }
}

static void music_mouse(int lx, int ly, int kind) {
    int i;
    int list_y = 48;
    if (kind != 1) return;

    for (i = 0; i < 4; i++) {
        if (inr(lx, ly, 16 + 10, list_y + i * 28 - 2, 440 - 32 - 20, 26)) {
            music_sel = i;
            if (music_playing) music_start();
            else music_total = music_count_notes(music_songs[music_sel]);
            return;
        }
    }
    if (inr(lx, ly, 16 + 14, 300 - 88, 80, 28)) {
        if (music_playing) music_stop();
        else music_start();
        return;
    }
    if (inr(lx, ly, 16 + 104, 300 - 88, 80, 28))
        music_stop();
}

static void music_key(char c) {
    if (c == ' ') {
        if (music_playing) music_stop();
        else music_start();
    } else if (c == K_UP || c == K_LEFT) {
        if (music_sel > 0) music_sel--;
        if (music_playing) music_start();
    } else if (c == K_DOWN || c == K_RIGHT) {
        if (music_sel < 3) music_sel++;
        if (music_playing) music_start();
    }
}

static void music_tick(void) {
    const MusicNote *s;
    if (!music_playing) return;
    if ((int)(ticks - music_note_end) < 0) return;

    s = music_songs[music_sel];
    if (!music_in_gap) {
        /* finished a note — short silence so repeats are heard */
        beep_off();
        music_in_gap = 1;
        music_note_end = ticks + 2;
        music_done_notes++;
        return;
    }
    music_in_gap = 0;
    music_idx++;
    if (music_idx >= music_total || (!s[music_idx].hz && !s[music_idx].dur)) {
        music_stop();
        music_done_notes = music_total;
        return;
    }
    if (s[music_idx].hz) beep_on((uint32_t)s[music_idx].hz);
    else beep_off();
    music_note_end = ticks + (uint32_t)s[music_idx].dur;
}

/* ================================================================== notes */
#define NOTES_MAX 6
#define NOTES_TEXT 256

static char notes_text[NOTES_MAX][NOTES_TEXT];
static int notes_used[NOTES_MAX];
static int notes_count;
static int notes_sel; /* -1 none */
static int notes_dirty;

static const uint32_t notes_cols[NOTES_MAX] = {
    0xFDE68A, 0xFBCFE8, 0xBFDBFE, 0xBBF7D0, 0xFECACA, 0xDDD6FE
};

static void notes_fname(int i, char *out) {
    char b[8];
    scpy(out, "sticky", 28);
    num_str((uint32_t)(i + 1), b);
    scat(out, b);
    scat(out, ".txt");
}

static void notes_save_one(int i) {
    char name[28];
    if (i < 0 || i >= NOTES_MAX || !notes_used[i]) return;
    notes_fname(i, name);
    fs_write(fs_create(name), notes_text[i], (int)kstrlen(notes_text[i]));
}

static void notes_save_all(void) {
    int i;
    for (i = 0; i < NOTES_MAX; i++) {
        if (notes_used[i]) notes_save_one(i);
        else {
            char name[28];
            int fi;
            notes_fname(i, name);
            fi = fs_find(name);
            if (fi >= 0) FS[fi].used = 0;
        }
    }
    notes_dirty = 0;
}

static void notes_open(void) {
    int i;
    notes_count = 0;
    notes_sel = -1;
    notes_dirty = 0;
    for (i = 0; i < NOTES_MAX; i++) {
        char name[28];
        int fi;
        notes_fname(i, name);
        fi = fs_find(name);
        if (fi >= 0 && FS[fi].used) {
            scpy(notes_text[i], FS[fi].data, NOTES_TEXT);
            notes_used[i] = 1;
            notes_count++;
        } else {
            notes_text[i][0] = 0;
            notes_used[i] = 0;
        }
    }
    if (notes_count == 0) {
        notes_used[0] = 1;
        scpy(notes_text[0], "Write something...", NOTES_TEXT);
        notes_count = 1;
        notes_sel = 0;
        notes_save_one(0);
    } else {
        for (i = 0; i < NOTES_MAX; i++)
            if (notes_used[i]) { notes_sel = i; break; }
    }
}

static void notes_draw_wrapped(int x, int y, int max_w, int max_h, const char *s, uint32_t col) {
    int cx = x, cy = y;
    int i = 0;
    int line_h = F_UI.h + 2;
    char ch[2];
    ch[1] = 0;
    while (s[i] && cy + line_h <= y + max_h) {
        if (s[i] == '\n') {
            cx = x;
            cy += line_h;
            i++;
            continue;
        }
        ch[0] = s[i];
        if (cx + ftw(ch, &F_UI) > x + max_w) {
            cx = x;
            cy += line_h;
            if (cy + line_h > y + max_h) break;
        }
        ftext(cx, cy, ch, col, &F_UI);
        cx += ftw(ch, &F_UI);
        i++;
    }
}

static void notes_card_geom(int idx, int *ox, int *oy, int *ow, int *oh) {
    /* 2x3 grid inside 520x400 */
    int pad = 16;
    int gap = 10;
    int cw = (520 - 2 * pad - gap) / 2;
    int ch = 100;
    int col = idx % 2;
    int row = idx / 2;
    *ox = pad + col * (cw + gap);
    *oy = 48 + row * (ch + gap);
    *ow = cw;
    *oh = ch;
}

static void notes_draw(int x, int y, int w, int h) {
    int i, shown;

    (void)h;
    ftext(x + 16, y + 14, "Sticky Notes", C_TXT, &F_UIB);
    button(x + w - 16 - 100, y + 10, 100, 28, "+ New note", 1);
    if (notes_sel >= 0)
        button(x + w - 16 - 100 - 88, y + 10, 80, 28, "Delete", 2);

    shown = 0;
    for (i = 0; i < NOTES_MAX; i++) {
        int ox, oy, ow, oh;
        if (!notes_used[i]) continue;
        notes_card_geom(shown, &ox, &oy, &ow, &oh);
        rrect(x + ox, y + oy, ow, oh, 12, notes_cols[i % NOTES_MAX], 255);
        if (i == notes_sel)
            rstroke(x + ox, y + oy, ow, oh, 12, ACC, 255);
        notes_draw_wrapped(x + ox + 12, y + oy + 12, ow - 24, oh - 24,
                           notes_text[i], 0x1F2937);
        shown++;
    }

    if (notes_count == 0)
        ftc(x + w / 2, y + h / 2 - 8, "No notes yet", C_DIM, &F_UI);
}

static int notes_hit(int lx, int ly) {
    int i, shown = 0;
    for (i = 0; i < NOTES_MAX; i++) {
        int ox, oy, ow, oh;
        if (!notes_used[i]) continue;
        notes_card_geom(shown, &ox, &oy, &ow, &oh);
        if (inr(lx, ly, ox, oy, ow, oh)) return i;
        shown++;
    }
    return -1;
}

static void notes_new(void) {
    int i;
    if (notes_count >= NOTES_MAX) return;
    for (i = 0; i < NOTES_MAX; i++) if (!notes_used[i]) {
        notes_used[i] = 1;
        notes_text[i][0] = 0;
        notes_sel = i;
        notes_count++;
        notes_save_one(i);
        return;
    }
}

static void notes_delete(void) {
    if (notes_sel < 0 || !notes_used[notes_sel]) return;
    notes_used[notes_sel] = 0;
    notes_text[notes_sel][0] = 0;
    notes_count--;
    notes_save_all();
    notes_sel = -1;
    {
        int i;
        for (i = 0; i < NOTES_MAX; i++)
            if (notes_used[i]) { notes_sel = i; break; }
    }
}

static void notes_mouse(int lx, int ly, int kind) {
    int hit;
    if (kind != 1) return;
    if (inr(lx, ly, 520 - 16 - 100, 10, 100, 28)) {
        notes_new();
        return;
    }
    if (notes_sel >= 0 && inr(lx, ly, 520 - 16 - 100 - 88, 10, 80, 28)) {
        notes_delete();
        return;
    }
    hit = notes_hit(lx, ly);
    if (hit >= 0) notes_sel = hit;
}

static void notes_key(char c) {
    int len;
    if (notes_sel < 0 || !notes_used[notes_sel]) return;
    len = (int)kstrlen(notes_text[notes_sel]);
    if (c == '\b') {
        if (len > 0) {
            notes_text[notes_sel][len - 1] = 0;
            notes_dirty = 1;
            notes_save_one(notes_sel);
        }
        return;
    }
    if (c == '\n' || (c >= 32 && c < 127)) {
        if (len < NOTES_TEXT - 1) {
            notes_text[notes_sel][len] = c;
            notes_text[notes_sel][len + 1] = 0;
            notes_dirty = 1;
            notes_save_one(notes_sel);
        }
    }
}

static void notes_tick(void) { (void)notes_dirty; }

/* ================================================================== privacy */
static int privacy_confirm;
static uint32_t privacy_confirm_until;

static void privacy_open(void) {
    privacy_confirm = 0;
    privacy_confirm_until = 0;
}

static void privacy_shield(int cx, int cy, int s, uint32_t col) {
    /* simple shield: rounded body + disc top */
    rrect(cx - s / 2, cy - s / 2, s, s * 70 / 100, 8, col, 255);
    aadisc(cx, cy - s / 5, s * 38 / 100, col, 255);
    /* tip */
    tline(cx - s / 3, cy + s / 5, cx, cy + s / 2, 3, col);
    tline(cx + s / 3, cy + s / 5, cx, cy + s / 2, 3, col);
}

static void privacy_pill(int x, int y, const char *lab) {
    int tw = ftw(lab, &F_SM);
    rrect(x, y, tw + 16, 18, 9, 0x14532D, 230);
    ftext(x + 8, y + 2, lab, 0x86EFAC, &F_SM);
}

static void privacy_card(int x, int y, int w, int h, const char *title, const char *body) {
    rrect(x, y, w, h, 12, C_PANEL, 230);
    privacy_shield(x + 26, y + h / 2, 24, 0x22C55E);
    ftext(x + 48, y + 8, title, C_TXT, &F_UIB);
    ftext(x + 48, y + 28, body, C_DIM, &F_SM);
    privacy_pill(x + w - 90, y + 10, "Protected");
}

static void privacy_draw(int x, int y, int w, int h) {
    int pad = 16;
    int card_h = 48;
    int gap = 6;
    int cy = y + 70;
    int cw = w - 2 * pad;
    char stor[72], nbuf[12];
    const char *btn;

    (void)h;
    /* header */
    rrect(x + pad, y + 10, cw, 52, 12, C_PANEL, 230);
    privacy_shield(x + pad + 34, y + 36, 32, ACC);
    ftext(x + pad + 60, y + 16, "Privacy Center", C_TXT, &F_TITLE);
    ftext(x + pad + 60, y + 42, "Private by design", C_DIM, &F_SM);

    privacy_card(x + pad, cy, cw, card_h, "Network",
                 "Off until you open the Browser. No background traffic.");
    cy += card_h + gap;
    privacy_card(x + pad, cy, cw, card_h, "Tracking & telemetry",
                 "None. There is no code that collects data.");
    cy += card_h + gap;
    privacy_card(x + pad, cy, cw, card_h, "Accounts",
                 "No accounts, no sign-in");
    cy += card_h + gap;

    num_str((uint32_t)fs_count(), nbuf);
    scpy(stor, "Files are saved only on this computer's own disk", 72);
    scat(stor, nbuf);
    scat(stor, " files now");
    privacy_card(x + pad, cy, cw, card_h, "Storage", stor);
    cy += card_h + gap;
    privacy_card(x + pad, cy, cw, card_h, "Devices",
                 "Only keyboard, mouse and screen drivers exist");
    cy += card_h + gap + 2;

    if (privacy_confirm && (int)(ticks - privacy_confirm_until) >= 0)
        privacy_confirm = 0;
    btn = privacy_confirm ? "Click again to confirm" : "Clear all files";
    button(x + pad, cy, privacy_confirm ? 180 : 130, 28, btn, privacy_confirm ? 2 : 0);
}

static void privacy_mouse(int lx, int ly, int kind) {
    int pad = 16;
    int card_h = 48, gap = 6;
    int cy = 70 + 5 * (card_h + gap) + 2;
    int bw;

    if (kind != 1) return;
    if (privacy_confirm && (int)(ticks - privacy_confirm_until) >= 0)
        privacy_confirm = 0;
    bw = privacy_confirm ? 180 : 130;
    if (inr(lx, ly, pad, cy, bw, 28)) {
        if (!privacy_confirm) {
            privacy_confirm = 1;
            privacy_confirm_until = ticks + 300; /* 3 seconds */
        } else {
            int i;
            for (i = 0; i < NFILE; i++) FS[i].used = 0;
            privacy_confirm = 0;
        }
    }
}

static void privacy_key(char c) { (void)c; }

static void privacy_tick(void) {
    if (privacy_confirm && (int)(ticks - privacy_confirm_until) >= 0)
        privacy_confirm = 0;
}
