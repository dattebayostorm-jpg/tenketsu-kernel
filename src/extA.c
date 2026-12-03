/* Tenketsu OS — ExtA games: Tetris, Pong, Breakout, Flappy, Invaders,
   Memory, Connect4, Hangman, Puzzle15, Reversi (included into kernel). */

/* ================================================================== tetris */
#define TET_W 10
#define TET_H 20
#define TET_CS 20

static int tetris_grid[TET_H][TET_W];
static int tetris_px, tetris_py, tetris_rot, tetris_piece;
static int tetris_next, tetris_score, tetris_lines, tetris_level, tetris_alive;
static uint32_t tetris_rng, tetris_last;

static const uint32_t tetris_cols[8] = {
    0, 0x22D3EE, 0xFACC15, 0xA78BFA, 0x4ADE80, 0xF472B6, 0xFB923C, 0x60A5FA
};

/* 7 pieces x 4 rotations x 4 cells as (dx,dy) packed: dy<<4|dx */
static const unsigned char tetris_shape[7][4][4] = {
    {{0x01,0x11,0x21,0x31},{0x10,0x11,0x12,0x13},{0x01,0x11,0x21,0x31},{0x10,0x11,0x12,0x13}}, /* I */
    {{0x00,0x01,0x10,0x11},{0x00,0x01,0x10,0x11},{0x00,0x01,0x10,0x11},{0x00,0x01,0x10,0x11}}, /* O */
    {{0x01,0x10,0x11,0x12},{0x01,0x11,0x12,0x21},{0x10,0x11,0x12,0x21},{0x01,0x10,0x11,0x21}}, /* T */
    {{0x01,0x02,0x10,0x11},{0x01,0x11,0x12,0x22},{0x01,0x02,0x10,0x11},{0x01,0x11,0x12,0x22}}, /* S */
    {{0x00,0x01,0x11,0x12},{0x02,0x11,0x12,0x21},{0x00,0x01,0x11,0x12},{0x02,0x11,0x12,0x21}}, /* Z */
    {{0x00,0x10,0x11,0x12},{0x01,0x02,0x11,0x21},{0x10,0x11,0x12,0x22},{0x01,0x11,0x20,0x21}}, /* J */
    {{0x02,0x10,0x11,0x12},{0x01,0x11,0x21,0x22},{0x10,0x11,0x12,0x20},{0x00,0x01,0x11,0x21}}  /* L */
};

static uint32_t tetris_rnd(void) {
    uint32_t x = tetris_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    tetris_rng = x ? x : 1u;
    return tetris_rng;
}

static int tetris_ok(int p, int r, int px, int py) {
    int i;
    for (i = 0; i < 4; i++) {
        int dx = tetris_shape[p][r][i] & 0xF;
        int dy = tetris_shape[p][r][i] >> 4;
        int x = px + dx, y = py + dy;
        if (x < 0 || x >= TET_W || y >= TET_H) return 0;
        if (y >= 0 && tetris_grid[y][x]) return 0;
    }
    return 1;
}

static void tetris_spawn(void) {
    tetris_piece = tetris_next;
    tetris_next = (int)(tetris_rnd() % 7u);
    tetris_rot = 0;
    tetris_px = 3;
    tetris_py = -1;
    if (!tetris_ok(tetris_piece, 0, tetris_px, tetris_py)) tetris_alive = 0;
}

static void tetris_lock(void) {
    int i, y, x, cleared = 0;
    for (i = 0; i < 4; i++) {
        int dx = tetris_shape[tetris_piece][tetris_rot][i] & 0xF;
        int dy = tetris_shape[tetris_piece][tetris_rot][i] >> 4;
        int gx = tetris_px + dx, gy = tetris_py + dy;
        if (gy >= 0 && gy < TET_H && gx >= 0 && gx < TET_W)
            tetris_grid[gy][gx] = tetris_piece + 1;
    }
    for (y = TET_H - 1; y >= 0; y--) {
        int full = 1;
        for (x = 0; x < TET_W; x++) if (!tetris_grid[y][x]) { full = 0; break; }
        if (full) {
            int yy;
            for (yy = y; yy > 0; yy--)
                for (x = 0; x < TET_W; x++) tetris_grid[yy][x] = tetris_grid[yy - 1][x];
            for (x = 0; x < TET_W; x++) tetris_grid[0][x] = 0;
            cleared++;
            y++;
        }
    }
    if (cleared) {
        static const int SC[5] = {0, 100, 300, 500, 800};
        tetris_score += SC[cleared] * (tetris_level + 1);
        tetris_lines += cleared;
        tetris_level = tetris_lines / 10;
    }
    tetris_spawn();
}

static void tetris_reset(void) {
    int y, x;
    for (y = 0; y < TET_H; y++) for (x = 0; x < TET_W; x++) tetris_grid[y][x] = 0;
    tetris_rng ^= ticks << 2; if (!tetris_rng) tetris_rng = 1u;
    tetris_score = tetris_lines = tetris_level = 0;
    tetris_alive = 1;
    tetris_next = (int)(tetris_rnd() % 7u);
    tetris_spawn();
    tetris_last = ticks;
}

static void tetris_open(void) { tetris_reset(); }

static void tetris_cell(int x, int y, int v) {
    uint32_t c = v ? tetris_cols[v] : 0x12182A;
    rrect(x, y, TET_CS - 2, TET_CS - 2, 4, c, 255);
}

static void tetris_draw(int x, int y, int w, int h) {
    int bx = x + 16, by = y + 52, i, yy, xx;
    char b[16];
    (void)h;
    rrect(x + 12, y + 10, w - 24, 34, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "Score", C_DIM, &F_SM);
    num_str((uint32_t)tetris_score, b); ftext(x + 64, y + 18, b, C_TXT, &F_UIB);
    ftext(x + 150, y + 18, "Lv", C_DIM, &F_SM);
    num_str((uint32_t)tetris_level, b); ftext(x + 172, y + 18, b, ACC, &F_UIB);
    button(x + w - 108, y + 13, 88, 28, "New game", 1);

    rrect(bx - 4, by - 4, TET_W * TET_CS + 8, TET_H * TET_CS + 8, 10, 0x0A0F1C, 255);
    for (yy = 0; yy < TET_H; yy++)
        for (xx = 0; xx < TET_W; xx++)
            tetris_cell(bx + xx * TET_CS, by + yy * TET_CS, tetris_grid[yy][xx]);
    if (tetris_alive)
        for (i = 0; i < 4; i++) {
            int dx = tetris_shape[tetris_piece][tetris_rot][i] & 0xF;
            int dy = tetris_shape[tetris_piece][tetris_rot][i] >> 4;
            int gx = tetris_px + dx, gy = tetris_py + dy;
            if (gy >= 0)
                tetris_cell(bx + gx * TET_CS, by + gy * TET_CS, tetris_piece + 1);
        }
    rrect(x + 240, y + 52, 100, 100, 12, C_PANEL, 230);
    ftc(x + 290, y + 60, "Next", C_DIM, &F_SM);
    for (i = 0; i < 4; i++) {
        int dx = tetris_shape[tetris_next][0][i] & 0xF;
        int dy = tetris_shape[tetris_next][0][i] >> 4;
        tetris_cell(x + 258 + dx * TET_CS, y + 86 + dy * TET_CS, tetris_next + 1);
    }
    ftext(x + 240, y + 170, "Arrows move", C_DIM, &F_SM);
    ftext(x + 240, y + 188, "Up rotates", C_DIM, &F_SM);
    ftext(x + 240, y + 206, "Space drop", C_DIM, &F_SM);
    if (!tetris_alive) {
        shade(bx - 4, by - 4, TET_W * TET_CS + 8, TET_H * TET_CS + 8, 0x020617, 170);
        ftc(bx + TET_W * TET_CS / 2, by + TET_H * TET_CS / 2 - 12, "Game over", C_TXT, &F_TITLE);
    }
}

static void tetris_soft(void) {
    if (!tetris_alive) return;
    if (tetris_ok(tetris_piece, tetris_rot, tetris_px, tetris_py + 1)) tetris_py++;
    else tetris_lock();
}

static void tetris_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 360 - 108, 13, 88, 28)) tetris_reset();
}

static void tetris_key(char c) {
    if (!tetris_alive) { if (c == ' ' || c == '\n' || c == 'n') tetris_reset(); return; }
    if (c == 'n' || c == 'N') { tetris_reset(); return; }
    if (c == K_LEFT && tetris_ok(tetris_piece, tetris_rot, tetris_px - 1, tetris_py)) tetris_px--;
    else if (c == K_RIGHT && tetris_ok(tetris_piece, tetris_rot, tetris_px + 1, tetris_py)) tetris_px++;
    else if (c == K_DOWN) tetris_soft();
    else if (c == K_UP) {
        int nr = (tetris_rot + 1) & 3;
        if (tetris_ok(tetris_piece, nr, tetris_px, tetris_py)) tetris_rot = nr;
        else if (tetris_ok(tetris_piece, nr, tetris_px - 1, tetris_py)) { tetris_px--; tetris_rot = nr; }
        else if (tetris_ok(tetris_piece, nr, tetris_px + 1, tetris_py)) { tetris_px++; tetris_rot = nr; }
    } else if (c == ' ') {
        while (tetris_ok(tetris_piece, tetris_rot, tetris_px, tetris_py + 1)) {
            tetris_py++;
            tetris_score += 2;
        }
        tetris_lock();
    }
}

static void tetris_tick(void) {
    uint32_t spd;
    if (!tetris_alive) return;
    spd = 40u - (uint32_t)tetris_level * 3u;
    if (spd < 8u) spd = 8u;
    if (ticks - tetris_last >= spd) { tetris_last = ticks; tetris_soft(); }
}

/* ================================================================== pong */
static int pong_py, pong_aiy, pong_bx, pong_by, pong_vx, pong_vy;
static int pong_you, pong_ai;
static uint32_t pong_last;
#define PONG_W 440
#define PONG_H 280
#define PONG_PW 10
#define PONG_PH 56

static void pong_serve(int to_ai) {
    pong_bx = PONG_W / 2; pong_by = PONG_H / 2;
    pong_vx = to_ai ? 4 : -4;
    pong_vy = (int)((ticks & 1u) ? 3 : -3);
}

static void pong_reset(void) {
    pong_py = pong_aiy = (PONG_H - PONG_PH) / 2;
    pong_you = pong_ai = 0;
    pong_serve(1);
    pong_last = ticks;
}

static void pong_open(void) { pong_reset(); }

static void pong_draw(int x, int y, int w, int h) {
    int fx = x + 20, fy = y + 56, mid, i;
    char b[8];
    (void)h; (void)w;
    rrect(x + 12, y + 10, 456, 34, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "You", C_DIM, &F_SM);
    num_str((uint32_t)pong_you, b); ftext(x + 54, y + 18, b, C_TXT, &F_UIB);
    ftext(x + 120, y + 18, "AI", C_DIM, &F_SM);
    num_str((uint32_t)pong_ai, b); ftext(x + 144, y + 18, b, ACC, &F_UIB);
    ftr(x + 456, y + 18, "W/S or arrows", C_DIM, &F_SM);
    button(x + 300, y + 13, 88, 28, "New game", 1);

    rrect(fx, fy, PONG_W, PONG_H, 10, 0x0A0F1C, 255);
    mid = fx + PONG_W / 2;
    for (i = 0; i < PONG_H; i += 16) fill(mid - 1, fy + i, 2, 10, 0x1E293B);
    rrect(fx + 8, fy + pong_py, PONG_PW, PONG_PH, 4, ACC, 255);
    rrect(fx + PONG_W - 18, fy + pong_aiy, PONG_PW, PONG_PH, 4, 0xF472B6, 255);
    aadisc(fx + pong_bx, fy + pong_by, 7, C_TXT, 255);
    if (pong_you >= 7 || pong_ai >= 7) {
        shade(fx, fy, PONG_W, PONG_H, 0x020617, 160);
        ftc(fx + PONG_W / 2, fy + PONG_H / 2 - 12,
            pong_you >= 7 ? "You win!" : "AI wins", C_TXT, &F_TITLE);
    }
}

static void pong_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 300, 13, 88, 28)) pong_reset();
}

static void pong_key(char c) {
    if (c == 'n' || c == 'N') { pong_reset(); return; }
    if (c == 'w' || c == 'W' || c == K_UP) { pong_py -= 18; if (pong_py < 0) pong_py = 0; }
    if (c == 's' || c == 'S' || c == K_DOWN) {
        pong_py += 18;
        if (pong_py > PONG_H - PONG_PH) pong_py = PONG_H - PONG_PH;
    }
}

static void pong_tick(void) {
    int target;
    if (pong_you >= 7 || pong_ai >= 7) return;
    if (ticks - pong_last < 2u) return;
    pong_last = ticks;
    /* AI tracks ball with lag */
    target = pong_by - PONG_PH / 2;
    if (pong_aiy + 4 < target) pong_aiy += 4;
    else if (pong_aiy - 4 > target) pong_aiy -= 4;
    if (pong_aiy < 0) pong_aiy = 0;
    if (pong_aiy > PONG_H - PONG_PH) pong_aiy = PONG_H - PONG_PH;

    pong_bx += pong_vx; pong_by += pong_vy;
    if (pong_by < 7) { pong_by = 7; pong_vy = -pong_vy; }
    if (pong_by > PONG_H - 7) { pong_by = PONG_H - 7; pong_vy = -pong_vy; }
    if (pong_bx < 18 + 7 && pong_bx > 8 && pong_by >= pong_py && pong_by <= pong_py + PONG_PH) {
        pong_bx = 18 + 7; pong_vx = 4 + (pong_you + pong_ai) / 3;
        if (pong_vx > 8) pong_vx = 8;
        pong_vy = (pong_by - (pong_py + PONG_PH / 2)) / 6;
        if (!pong_vy) pong_vy = 1;
    }
    if (pong_bx > PONG_W - 18 - 7 && pong_bx < PONG_W - 8 &&
        pong_by >= pong_aiy && pong_by <= pong_aiy + PONG_PH) {
        pong_bx = PONG_W - 18 - 7; pong_vx = -(4 + (pong_you + pong_ai) / 3);
        if (pong_vx < -8) pong_vx = -8;
        pong_vy = (pong_by - (pong_aiy + PONG_PH / 2)) / 6;
        if (!pong_vy) pong_vy = -1;
    }
    if (pong_bx < 0) { pong_ai++; pong_serve(1); }
    if (pong_bx > PONG_W) { pong_you++; pong_serve(0); }
}

/* ================================================================== breakout */
#define BRK_COLS 10
#define BRK_ROWS 5
#define BRK_BW 40
#define BRK_BH 14
#define BRK_FW 420
#define BRK_FH 340

static int brk_brick[BRK_ROWS][BRK_COLS];
static int brk_px, brk_bx, brk_by, brk_vx, brk_vy, brk_alive, brk_score, brk_left;
static int brk_launch;
static uint32_t brk_last;
#define BRK_PW 64

static void brk_reset(void) {
    int r, c;
    for (r = 0; r < BRK_ROWS; r++)
        for (c = 0; c < BRK_COLS; c++) brk_brick[r][c] = 1;
    brk_left = BRK_ROWS * BRK_COLS;
    brk_px = (BRK_FW - BRK_PW) / 2;
    brk_bx = BRK_FW / 2; brk_by = BRK_FH - 40;
    brk_vx = 3; brk_vy = -4;
    brk_alive = 1; brk_score = 0; brk_launch = 0;
    brk_last = ticks;
}

static void brk_open(void) { brk_reset(); }

static void brk_draw(int x, int y, int w, int h) {
    static const uint32_t RC[5] = {0xF472B6, 0xFB923C, 0xFACC15, 0x4ADE80, 0x22D3EE};
    int fx = x + 20, fy = y + 52, r, c;
    char b[12];
    (void)h; (void)w;
    rrect(x + 12, y + 10, 456, 34, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "Score", C_DIM, &F_SM);
    num_str((uint32_t)brk_score, b); ftext(x + 64, y + 18, b, C_TXT, &F_UIB);
    button(x + 360, y + 13, 88, 28, "New game", 1);
    ftr(x + 340, y + 18, "mouse / arrows", C_DIM, &F_SM);

    rrect(fx, fy, BRK_FW, BRK_FH, 10, 0x0A0F1C, 255);
    for (r = 0; r < BRK_ROWS; r++)
        for (c = 0; c < BRK_COLS; c++) if (brk_brick[r][c])
            rrect(fx + 10 + c * (BRK_BW + 2), fy + 16 + r * (BRK_BH + 4),
                  BRK_BW, BRK_BH, 3, RC[r], 255);
    rrect(fx + brk_px, fy + BRK_FH - 18, BRK_PW, 10, 4, ACC, 255);
    aadisc(fx + brk_bx, fy + brk_by, 6, C_TXT, 255);
    if (!brk_launch) ftc(fx + BRK_FW / 2, fy + BRK_FH / 2, "Click or Space", C_DIM, &F_UI);
    if (!brk_alive || !brk_left) {
        shade(fx, fy, BRK_FW, BRK_FH, 0x020617, 160);
        ftc(fx + BRK_FW / 2, fy + BRK_FH / 2 - 10,
            !brk_left ? "You win!" : "Game over", C_TXT, &F_TITLE);
    }
}

static void brk_mouse(int lx, int ly, int kind) {
    if (kind == 1 && inr(lx, ly, 360, 13, 88, 28)) { brk_reset(); return; }
    if (!brk_alive) return;
    if (kind == 1 || kind == 2) {
        int nx = lx - 20 - BRK_PW / 2;
        if (nx < 0) nx = 0;
        if (nx > BRK_FW - BRK_PW) nx = BRK_FW - BRK_PW;
        brk_px = nx;
        if (kind == 1 && !brk_launch) brk_launch = 1;
    }
}

static void brk_key(char c) {
    if (c == 'n' || c == 'N') { brk_reset(); return; }
    if (!brk_alive) return;
    if (c == K_LEFT) { brk_px -= 20; if (brk_px < 0) brk_px = 0; }
    if (c == K_RIGHT) { brk_px += 20; if (brk_px > BRK_FW - BRK_PW) brk_px = BRK_FW - BRK_PW; }
    if (c == ' ' && !brk_launch) brk_launch = 1;
}

static void brk_tick(void) {
    int r, c, hit;
    if (!brk_alive || !brk_left || !brk_launch) return;
    if (ticks - brk_last < 2u) return;
    brk_last = ticks;
    brk_bx += brk_vx; brk_by += brk_vy;
    if (brk_bx < 8) { brk_bx = 8; brk_vx = -brk_vx; }
    if (brk_bx > BRK_FW - 8) { brk_bx = BRK_FW - 8; brk_vx = -brk_vx; }
    if (brk_by < 8) { brk_by = 8; brk_vy = -brk_vy; }
    if (brk_by >= BRK_FH - 24 && brk_by <= BRK_FH - 8 &&
        brk_bx >= brk_px && brk_bx <= brk_px + BRK_PW) {
        brk_by = BRK_FH - 24; brk_vy = -brk_vy;
        brk_vx = (brk_bx - (brk_px + BRK_PW / 2)) / 8;
        if (brk_vx > 5) brk_vx = 5;
        if (brk_vx < -5) brk_vx = -5;
        if (!brk_vx) brk_vx = 1;
    }
    if (brk_by > BRK_FH) { brk_alive = 0; return; }
    hit = 0;
    for (r = 0; r < BRK_ROWS && !hit; r++)
        for (c = 0; c < BRK_COLS && !hit; c++) if (brk_brick[r][c]) {
            int bx = 10 + c * (BRK_BW + 2), by = 16 + r * (BRK_BH + 4);
            if (brk_bx >= bx && brk_bx <= bx + BRK_BW &&
                brk_by >= by && brk_by <= by + BRK_BH) {
                brk_brick[r][c] = 0; brk_left--; brk_score += 10;
                brk_vy = -brk_vy; hit = 1;
            }
        }
}

/* ================================================================== flappy */
#define FLAP_W 320
#define FLAP_H 420
#define FLAP_GAP 90
#define FLAP_PW 46

static int flappy_y, flappy_vy, flappy_alive, flappy_score, flappy_best;
static int flappy_px[3], flappy_py[3];
static uint32_t flappy_last, flappy_rng;

static uint32_t flappy_rnd(void) {
    uint32_t x = flappy_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    flappy_rng = x ? x : 1u;
    return flappy_rng;
}

static void flappy_pipe_y(int i) {
    flappy_py[i] = 40 + (int)(flappy_rnd() % (uint32_t)(FLAP_H - FLAP_GAP - 100));
}

static void flappy_reset(void) {
    int i;
    flappy_rng ^= ticks << 1; if (!flappy_rng) flappy_rng = 1u;
    flappy_y = FLAP_H / 2; flappy_vy = 0;
    flappy_alive = 1; flappy_score = 0;
    for (i = 0; i < 3; i++) {
        flappy_px[i] = FLAP_W + i * 140;
        flappy_pipe_y(i);
    }
    flappy_last = ticks;
}

static void flappy_open(void) { flappy_reset(); }

static void flappy_draw(int x, int y, int w, int h) {
    int fx = x + 20, fy = y + 52, i;
    char b[12];
    (void)h; (void)w;
    rrect(x + 12, y + 10, 336, 34, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "Score", C_DIM, &F_SM);
    num_str((uint32_t)flappy_score, b); ftext(x + 64, y + 18, b, C_TXT, &F_UIB);
    ftext(x + 130, y + 18, "Best", C_DIM, &F_SM);
    num_str((uint32_t)flappy_best, b); ftext(x + 164, y + 18, b, ACC, &F_UIB);
    button(x + 248, y + 13, 88, 28, "New game", 1);

    rrect(fx, fy, FLAP_W, FLAP_H, 10, 0x0B1220, 255);
    for (i = 0; i < 3; i++) {
        rrect(fx + flappy_px[i], fy, FLAP_PW, flappy_py[i], 6, 0x22C55E, 255);
        rrect(fx + flappy_px[i], fy + flappy_py[i] + FLAP_GAP,
              FLAP_PW, FLAP_H - flappy_py[i] - FLAP_GAP, 6, 0x22C55E, 255);
    }
    aadisc(fx + 70, fy + flappy_y, 12, 0xFACC15, 255);
    aadisc(fx + 74, fy + flappy_y - 3, 3, 0x0F172A, 255);
    if (!flappy_alive) {
        shade(fx, fy, FLAP_W, FLAP_H, 0x020617, 160);
        ftc(fx + FLAP_W / 2, fy + FLAP_H / 2 - 14, "Game over", C_TXT, &F_TITLE);
        ftc(fx + FLAP_W / 2, fy + FLAP_H / 2 + 16, "Space to retry", C_DIM, &F_SM);
    } else
        ftc(fx + FLAP_W / 2, fy + FLAP_H - 28, "Space to flap", C_DIM, &F_SM);
}

static void flappy_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 248, 13, 88, 28)) flappy_reset();
}

static void flappy_key(char c) {
    if (c == 'n' || c == 'N') { flappy_reset(); return; }
    if (c == ' ') {
        if (!flappy_alive) { flappy_reset(); return; }
        flappy_vy = -7;
    }
}

static void flappy_tick(void) {
    int i;
    if (!flappy_alive) return;
    if (ticks - flappy_last < 2u) return;
    flappy_last = ticks;
    flappy_vy += 1;
    if (flappy_vy > 10) flappy_vy = 10;
    flappy_y += flappy_vy;
    if (flappy_y < 12 || flappy_y > FLAP_H - 12) {
        flappy_alive = 0;
        if (flappy_score > flappy_best) flappy_best = flappy_score;
        return;
    }
    for (i = 0; i < 3; i++) {
        flappy_px[i] -= 3;
        if (flappy_px[i] + FLAP_PW < 0) {
            int j, mx = flappy_px[0];
            for (j = 1; j < 3; j++) if (flappy_px[j] > mx) mx = flappy_px[j];
            flappy_px[i] = mx + 140;
            flappy_pipe_y(i);
            flappy_score++;
        }
        if (70 + 10 > flappy_px[i] && 70 - 10 < flappy_px[i] + FLAP_PW) {
            if (flappy_y - 10 < flappy_py[i] || flappy_y + 10 > flappy_py[i] + FLAP_GAP) {
                flappy_alive = 0;
                if (flappy_score > flappy_best) flappy_best = flappy_score;
            }
        }
    }
}

/* ================================================================== invaders */
#define INV_COLS 8
#define INV_ROWS 4
#define INV_FW 400
#define INV_FH 400

static int inv_alive[INV_ROWS][INV_COLS];
static int inv_left, inv_ox_pos, inv_oy_pos, inv_dir, inv_px, inv_score, inv_over;
static int inv_bx, inv_by, inv_bactive, inv_ax, inv_ay, inv_aactive;
static uint32_t inv_step, inv_rng;

static uint32_t inv_rnd(void) {
    uint32_t x = inv_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    inv_rng = x ? x : 1u;
    return inv_rng;
}

static void inv_reset(void) {
    int r, c;
    inv_rng ^= ticks; if (!inv_rng) inv_rng = 1u;
    for (r = 0; r < INV_ROWS; r++)
        for (c = 0; c < INV_COLS; c++) inv_alive[r][c] = 1;
    inv_left = INV_ROWS * INV_COLS;
    inv_ox_pos = 20; inv_oy_pos = 40; inv_dir = 2;
    inv_px = INV_FW / 2; inv_score = 0; inv_over = 0;
    inv_bactive = inv_aactive = 0;
    inv_step = ticks;
}

static void inv_open(void) { inv_reset(); }

static void inv_draw(int x, int y, int w, int h) {
    int fx = x + 20, fy = y + 52, r, c;
    char b[12];
    (void)h; (void)w;
    rrect(x + 12, y + 10, 420, 34, 12, C_PANEL, 230);
    ftext(x + 24, y + 18, "Score", C_DIM, &F_SM);
    num_str((uint32_t)inv_score, b); ftext(x + 64, y + 18, b, C_TXT, &F_UIB);
    button(x + 332, y + 13, 88, 28, "New game", 1);
    ftr(x + 310, y + 18, "arrows + space", C_DIM, &F_SM);

    rrect(fx, fy, INV_FW, INV_FH, 10, 0x0A0F1C, 255);
    for (r = 0; r < INV_ROWS; r++)
        for (c = 0; c < INV_COLS; c++) if (inv_alive[r][c]) {
            int ix = fx + inv_ox_pos + c * 42;
            int iy = fy + inv_oy_pos + r * 32;
            rrect(ix, iy, 28, 20, 4, r < 2 ? 0xA78BFA : 0x34D399, 255);
            fill(ix + 6, iy + 6, 4, 4, 0x0F172A);
            fill(ix + 18, iy + 6, 4, 4, 0x0F172A);
        }
    rrect(fx + inv_px - 18, fy + INV_FH - 28, 36, 14, 4, ACC, 255);
    fill(fx + inv_px - 3, fy + INV_FH - 36, 6, 10, ACC);
    if (inv_bactive) aadisc(fx + inv_bx, fy + inv_by, 3, 0xFACC15, 255);
    if (inv_aactive) aadisc(fx + inv_ax, fy + inv_ay, 3, 0xF472B6, 255);
    if (inv_over || !inv_left) {
        shade(fx, fy, INV_FW, INV_FH, 0x020617, 160);
        ftc(fx + INV_FW / 2, fy + INV_FH / 2 - 10,
            !inv_left ? "You win!" : "Game over", C_TXT, &F_TITLE);
    }
}

static void inv_mouse(int lx, int ly, int kind) {
    if (kind == 1 && inr(lx, ly, 332, 13, 88, 28)) inv_reset();
}

static void inv_key(char c) {
    if (c == 'n' || c == 'N') { inv_reset(); return; }
    if (inv_over || !inv_left) return;
    if (c == K_LEFT) { inv_px -= 14; if (inv_px < 20) inv_px = 20; }
    if (c == K_RIGHT) { inv_px += 14; if (inv_px > INV_FW - 20) inv_px = INV_FW - 20; }
    if (c == ' ' && !inv_bactive) {
        inv_bactive = 1; inv_bx = inv_px; inv_by = INV_FH - 40;
    }
}

static void inv_tick(void) {
    int r, c, edge = 0, shooters[32], ns = 0;
    if (inv_over || !inv_left) return;
    if (inv_bactive) {
        inv_by -= 8;
        if (inv_by < 0) inv_bactive = 0;
        else {
            for (r = 0; r < INV_ROWS; r++)
                for (c = 0; c < INV_COLS; c++) if (inv_alive[r][c]) {
                    int ix = inv_ox_pos + c * 42, iy = inv_oy_pos + r * 32;
                    if (inv_bx >= ix && inv_bx <= ix + 28 && inv_by >= iy && inv_by <= iy + 20) {
                        inv_alive[r][c] = 0; inv_left--; inv_score += 10;
                        inv_bactive = 0;
                    }
                }
        }
    }
    if (inv_aactive) {
        inv_ay += 5;
        if (inv_ay > INV_FH) inv_aactive = 0;
        else if (inv_ay > INV_FH - 36 && inv_ax >= inv_px - 18 && inv_ax <= inv_px + 18) {
            inv_over = 1; inv_aactive = 0;
        }
    }
    if (ticks - inv_step < 12u - (inv_left < 10 ? 4u : 0u)) return;
    inv_step = ticks;
    inv_ox_pos += inv_dir;
    for (r = 0; r < INV_ROWS; r++)
        for (c = 0; c < INV_COLS; c++) if (inv_alive[r][c]) {
            int ix = inv_ox_pos + c * 42;
            if (ix < 8 || ix > INV_FW - 36) edge = 1;
            if (inv_oy_pos + r * 32 > INV_FH - 60) inv_over = 1;
            shooters[ns++] = r * INV_COLS + c;
        }
    if (edge) { inv_dir = -inv_dir; inv_oy_pos += 12; }
    if (!inv_aactive && ns) {
        int pick = shooters[inv_rnd() % (uint32_t)ns];
        r = pick / INV_COLS; c = pick % INV_COLS;
        inv_aactive = 1;
        inv_ax = inv_ox_pos + c * 42 + 14;
        inv_ay = inv_oy_pos + r * 32 + 20;
    }
}

/* ================================================================== memory */
#define MEM_N 16
static int mem_cards[MEM_N], mem_flip[MEM_N], mem_matched[MEM_N];
static int mem_first, mem_second, mem_lock, mem_moves, mem_done;
static uint32_t mem_rng, mem_lock_until;
static const char *mem_sym[8] = {"*", "+", "o", "#", "X", "=", "^", "~"};

static uint32_t mem_rnd(void) {
    uint32_t x = mem_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    mem_rng = x ? x : 1u;
    return mem_rng;
}

static void mem_reset(void) {
    int i, j, t;
    mem_rng ^= ticks << 3; if (!mem_rng) mem_rng = 1u;
    for (i = 0; i < MEM_N; i++) {
        mem_cards[i] = i / 2;
        mem_flip[i] = mem_matched[i] = 0;
    }
    for (i = MEM_N - 1; i > 0; i--) {
        j = (int)(mem_rnd() % (uint32_t)(i + 1));
        t = mem_cards[i]; mem_cards[i] = mem_cards[j]; mem_cards[j] = t;
    }
    mem_first = mem_second = -1;
    mem_lock = mem_done = mem_moves = 0;
    mem_lock_until = 0;
}

static void mem_open(void) { mem_reset(); }

static void mem_draw(int x, int y, int w, int h) {
    int pad = 16, cell = 78, gap = 10, i;
    int bx = x + (w - (4 * cell + 3 * gap)) / 2;
    int by = y + 60;
    char b[12];
    (void)h;
    rrect(x + pad, y + 10, w - 2 * pad, 36, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 18, "Moves", C_DIM, &F_SM);
    num_str((uint32_t)mem_moves, b); ftext(x + pad + 64, y + 18, b, C_TXT, &F_UIB);
    button(x + w - pad - 100, y + 14, 88, 28, "New game", 1);

    for (i = 0; i < MEM_N; i++) {
        int cx = bx + (i % 4) * (cell + gap);
        int cy = by + (i / 4) * (cell + gap);
        if (mem_matched[i] || mem_flip[i]) {
            rrect(cx, cy, cell, cell, 10, C_PANEL, 240);
            ftc(cx + cell / 2, cy + (cell - F_TITLE.h) / 2, mem_sym[mem_cards[i]], ACC, &F_TITLE);
        } else {
            rrect(cx, cy, cell, cell, 10, 0x1E293B, 255);
            rstroke(cx, cy, cell, cell, 10, 0x334155, 200);
            ftc(cx + cell / 2, cy + (cell - F_UIB.h) / 2, "?", C_DIM, &F_UIB);
        }
    }
    if (mem_done) {
        shade(bx, by, 4 * cell + 3 * gap, 4 * cell + 3 * gap, 0x020617, 150);
        ftc(x + w / 2, by + 140, "Matched!", C_TXT, &F_TITLE);
    }
}

static void mem_check_done(void) {
    int i;
    for (i = 0; i < MEM_N; i++) if (!mem_matched[i]) return;
    mem_done = 1;
}

static void mem_mouse(int lx, int ly, int kind) {
    int cell = 78, gap = 10, bx, by, i, col, row, idx;
    if (kind != 1) return;
    if (inr(lx, ly, 420 - 16 - 100, 14, 88, 28)) { mem_reset(); return; }
    if (mem_done || mem_lock) return;
    bx = (420 - (4 * cell + 3 * gap)) / 2;
    by = 60;
    for (i = 0; i < MEM_N; i++) {
        col = i % 4; row = i / 4;
        if (!inr(lx, ly, bx + col * (cell + gap), by + row * (cell + gap), cell, cell)) continue;
        idx = i;
        if (mem_matched[idx] || mem_flip[idx]) return;
        mem_flip[idx] = 1;
        if (mem_first < 0) { mem_first = idx; return; }
        if (mem_second < 0 && idx != mem_first) {
            mem_second = idx;
            mem_moves++;
            if (mem_cards[mem_first] == mem_cards[mem_second]) {
                mem_matched[mem_first] = mem_matched[mem_second] = 1;
                mem_first = mem_second = -1;
                mem_check_done();
            } else {
                mem_lock = 1;
                mem_lock_until = ticks + 60;
            }
        }
        return;
    }
}

static void mem_key(char c) {
    if (c == 'n' || c == 'N') mem_reset();
}

static void mem_tick(void) {
    if (mem_lock && ticks >= mem_lock_until) {
        if (mem_first >= 0) mem_flip[mem_first] = 0;
        if (mem_second >= 0) mem_flip[mem_second] = 0;
        mem_first = mem_second = -1;
        mem_lock = 0;
    }
}

/* ================================================================== connect4 */
#define C4_W 7
#define C4_H 6
static int c4_board[C4_H][C4_W]; /* 1 you, 2 AI */
static int c4_turn, c4_winner, c4_think;
static int c4_you_w, c4_ai_w;

static int c4_count(int r, int c, int dr, int dc, int who) {
    int n = 0;
    while (r >= 0 && r < C4_H && c >= 0 && c < C4_W && c4_board[r][c] == who) {
        n++; r += dr; c += dc;
    }
    return n;
}

static int c4_won(int who) {
    int r, c;
    for (r = 0; r < C4_H; r++)
        for (c = 0; c < C4_W; c++) if (c4_board[r][c] == who) {
            if (c4_count(r, c, 0, 1, who) >= 4) return 1;
            if (c4_count(r, c, 1, 0, who) >= 4) return 1;
            if (c4_count(r, c, 1, 1, who) >= 4) return 1;
            if (c4_count(r, c, 1, -1, who) >= 4) return 1;
        }
    return 0;
}

static int c4_full(void) {
    int c;
    for (c = 0; c < C4_W; c++) if (!c4_board[0][c]) return 0;
    return 1;
}

static int c4_drop_row(int col) {
    int r;
    if (col < 0 || col >= C4_W || c4_board[0][col]) return -1;
    for (r = C4_H - 1; r >= 0; r--) if (!c4_board[r][col]) return r;
    return -1;
}

static void c4_place(int col, int who) {
    int r = c4_drop_row(col);
    if (r < 0) return;
    c4_board[r][col] = who;
}

static int c4_would_win(int col, int who) {
    int r = c4_drop_row(col), win;
    if (r < 0) return 0;
    c4_board[r][col] = who;
    win = c4_won(who);
    c4_board[r][col] = 0;
    return win;
}

static int c4_ai_pick(void) {
    int c, mid = C4_W / 2;
    for (c = 0; c < C4_W; c++) if (c4_would_win(c, 2)) return c;
    for (c = 0; c < C4_W; c++) if (c4_would_win(c, 1)) return c;
    if (c4_drop_row(mid) >= 0) return mid;
    for (c = 0; c < C4_W; c++) {
        int d = (c <= mid) ? mid - c : c - mid;
        int col = mid + ((c & 1) ? d : -d);
        if (col >= 0 && col < C4_W && c4_drop_row(col) >= 0) return col;
    }
    for (c = 0; c < C4_W; c++) if (c4_drop_row(c) >= 0) return c;
    return -1;
}

static void c4_reset(void) {
    int r, c;
    for (r = 0; r < C4_H; r++) for (c = 0; c < C4_W; c++) c4_board[r][c] = 0;
    c4_turn = 1; c4_winner = 0; c4_think = 0;
}

static void c4_open(void) { c4_reset(); }

static void c4_draw(int x, int y, int w, int h) {
    int cell = 48, gap = 6, bw = C4_W * cell + (C4_W + 1) * gap;
    int bh = C4_H * cell + (C4_H + 1) * gap;
    int bx = x + (w - bw) / 2, by = y + 70, r, c;
    char b[8];
    (void)h;
    rrect(x + 16, y + 10, w - 32, 44, 12, C_PANEL, 230);
    ftext(x + 28, y + 16, "You", C_DIM, &F_SM);
    num_str((uint32_t)c4_you_w, b); ftext(x + 28, y + 32, b, C_TXT, &F_UIB);
    ftext(x + 90, y + 16, "AI", C_DIM, &F_SM);
    num_str((uint32_t)c4_ai_w, b); ftext(x + 90, y + 32, b, ACC, &F_UIB);
    if (c4_winner == 1) ftc(x + w / 2, y + 22, "You win!", C_TXT, &F_UIB);
    else if (c4_winner == 2) ftc(x + w / 2, y + 22, "AI wins", C_TXT, &F_UIB);
    else if (c4_winner == 3) ftc(x + w / 2, y + 22, "Draw", C_TXT, &F_UIB);
    else if (c4_think) ftc(x + w / 2, y + 22, "AI thinking...", C_DIM, &F_SM);
    else ftc(x + w / 2, y + 22, "Your turn", C_DIM, &F_SM);
    button(x + w - 116, y + 18, 88, 28, "New game", 1);

    rrect(bx, by, bw, bh, 12, 0x1D4ED8, 255);
    for (r = 0; r < C4_H; r++)
        for (c = 0; c < C4_W; c++) {
            int cx = bx + gap + c * (cell + gap) + cell / 2;
            int cy = by + gap + r * (cell + gap) + cell / 2;
            uint32_t col = 0x0F172A;
            if (c4_board[r][c] == 1) col = 0xFACC15;
            else if (c4_board[r][c] == 2) col = 0xF43F5E;
            aadisc(cx, cy, cell / 2 - 3, col, 255);
        }
}

static void c4_after(void) {
    if (c4_won(1)) { c4_winner = 1; c4_you_w++; c4_turn = 0; }
    else if (c4_won(2)) { c4_winner = 2; c4_ai_w++; c4_turn = 0; }
    else if (c4_full()) { c4_winner = 3; c4_turn = 0; }
}

static void c4_mouse(int lx, int ly, int kind) {
    int cell = 48, gap = 6, bw = C4_W * cell + (C4_W + 1) * gap;
    int bx = (420 - bw) / 2, by = 70, c;
    if (kind != 1) return;
    if (inr(lx, ly, 420 - 116, 18, 88, 28)) { c4_reset(); return; }
    if (c4_winner || c4_turn != 1 || c4_think) return;
    for (c = 0; c < C4_W; c++) {
        int cx = bx + gap + c * (cell + gap);
        if (inr(lx, ly, cx, by, cell, C4_H * cell + (C4_H + 1) * gap) && c4_drop_row(c) >= 0) {
            c4_place(c, 1);
            c4_after();
            if (!c4_winner) { c4_turn = 2; c4_think = 35; }
            return;
        }
    }
}

static void c4_key(char c) {
    if (c == 'n' || c == 'N') c4_reset();
}

static void c4_tick(void) {
    int col;
    if (c4_turn != 2 || c4_winner) return;
    if (c4_think > 0) { c4_think--; return; }
    col = c4_ai_pick();
    if (col >= 0) c4_place(col, 2);
    c4_after();
    if (!c4_winner) c4_turn = 1;
}

/* ================================================================== hangman */
#define HG_WORDS 40
static const char *const hg_list[HG_WORDS] = {
    "KERNEL","WINDOW","PIXEL","CURSOR","MEMORY","THREAD","SOCKET","BUFFER",
    "SHADER","VECTOR","MATRIX","BINARY","OBJECT","STRING","PARSER","COMPILER",
    "STORAGE","NETWORK","DESKTOP","LAUNCHER","PACKAGE","LIBRARY","POINTER",
    "INTEGER","BOOLEAN","PROCESS","SERVICE","CLUSTER","GATEWAY","FIREWALL",
    "CONSOLE","MONITOR","PRINTER","SPEAKER","BATTERY","CHARGER","LAPTOP",
    "TABLET","BROWSER","WIDGET"
};
static char hg_word[28], hg_shown[28];
static int hg_len, hg_wrong, hg_won, hg_lost, hg_guessed[26];
static uint32_t hg_rng;

static uint32_t hg_rnd(void) {
    uint32_t x = hg_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    hg_rng = x ? x : 1u;
    return hg_rng;
}

static void hg_reset(void) {
    int i;
    const char *w;
    hg_rng ^= ticks << 4; if (!hg_rng) hg_rng = 1u;
    w = hg_list[hg_rnd() % (uint32_t)HG_WORDS];
    for (i = 0; w[i] && i < 27; i++) { hg_word[i] = w[i]; hg_shown[i] = '_'; }
    hg_word[i] = hg_shown[i] = 0;
    hg_len = i;
    hg_wrong = hg_won = hg_lost = 0;
    for (i = 0; i < 26; i++) hg_guessed[i] = 0;
}

static void hg_open(void) { hg_reset(); }

static void hg_gallows(int x, int y) {
    tline(x, y + 180, x + 100, y + 180, 3, C_DIM);
    tline(x + 30, y + 180, x + 30, y + 20, 3, C_DIM);
    tline(x + 30, y + 20, x + 90, y + 20, 3, C_DIM);
    tline(x + 90, y + 20, x + 90, y + 40, 2, C_DIM);
    if (hg_wrong > 0) aadisc(x + 90, y + 55, 14, C_TXT, 255);
    if (hg_wrong > 1) tline(x + 90, y + 70, x + 90, y + 120, 3, C_TXT);
    if (hg_wrong > 2) tline(x + 90, y + 85, x + 70, y + 105, 3, C_TXT);
    if (hg_wrong > 3) tline(x + 90, y + 85, x + 110, y + 105, 3, C_TXT);
    if (hg_wrong > 4) tline(x + 90, y + 120, x + 72, y + 150, 3, C_TXT);
    if (hg_wrong > 5) tline(x + 90, y + 120, x + 108, y + 150, 3, C_TXT);
}

static void hg_draw(int x, int y, int w, int h) {
    int i, letters = 0, k, hit;
    char row[40], ch[2], wb[8];
    (void)h;
    rrect(x + 16, y + 10, w - 32, 36, 12, C_PANEL, 230);
    ftext(x + 28, y + 18, "Hangman", C_TXT, &F_UIB);
    button(x + w - 116, y + 14, 88, 28, "New word", 1);

    rrect(x + 16, y + 56, 200, 200, 12, C_PANEL, 230);
    hg_gallows(x + 50, y + 64);

    row[0] = 0;
    for (i = 0; i < hg_len; i++) {
        ch[0] = hg_shown[i]; ch[1] = 0;
        scat(row, ch);
        if (i + 1 < hg_len) scat(row, " ");
    }
    ftc(x + w / 2 + 60, y + 90, row, C_TXT, &F_TITLE);

    ftext(x + 240, y + 140, "Wrong:", C_DIM, &F_SM);
    num_str((uint32_t)hg_wrong, wb);
    scat(wb, " / 6");
    ftext(x + 290, y + 140, wb, hg_wrong >= 5 ? 0xF43F5E : C_TXT, &F_UIB);

    ftext(x + 240, y + 180, "Type letters A-Z", C_DIM, &F_SM);
    for (i = 0; i < 26; i++) if (hg_guessed[i]) {
        ch[0] = (char)('A' + i); ch[1] = 0;
        hit = 0;
        for (k = 0; k < hg_len; k++) if (hg_word[k] == ch[0]) hit = 1;
        ftext(x + 240 + (letters % 8) * 22, y + 210 + (letters / 8) * 22, ch,
              hit ? ACC : 0xF43F5E, &F_SM);
        letters++;
    }
    if (hg_won) {
        shade(x + 16, y + 56, w - 32, 280, 0x020617, 140);
        ftc(x + w / 2, y + 180, "You got it!", C_TXT, &F_TITLE);
    } else if (hg_lost) {
        shade(x + 16, y + 56, w - 32, 280, 0x020617, 140);
        ftc(x + w / 2, y + 170, "Hanged!", C_TXT, &F_TITLE);
        ftc(x + w / 2, y + 210, hg_word, ACC, &F_UIB);
    }
}

static void hg_guess(char L) {
    int i, hit = 0, done = 1;
    if (L < 'A' || L > 'Z') return;
    if (hg_guessed[L - 'A'] || hg_won || hg_lost) return;
    hg_guessed[L - 'A'] = 1;
    for (i = 0; i < hg_len; i++) if (hg_word[i] == L) { hg_shown[i] = L; hit = 1; }
    if (!hit) {
        hg_wrong++;
        if (hg_wrong >= 6) hg_lost = 1;
    } else {
        for (i = 0; i < hg_len; i++) if (hg_shown[i] == '_') done = 0;
        if (done) hg_won = 1;
    }
}

static void hg_mouse(int lx, int ly, int kind) {
    if (kind == 1 && inr(lx, ly, 480 - 116, 14, 88, 28)) hg_reset();
}

static void hg_key(char c) {
    if (c == 'n' || c == 'N') { hg_reset(); return; }
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    hg_guess(c);
}

static void hg_tick(void) { }

/* ================================================================== puzzle15 */
static int p15_board[16], p15_moves, p15_won;
static uint32_t p15_rng;

static uint32_t p15_rnd(void) {
    uint32_t x = p15_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    p15_rng = x ? x : 1u;
    return p15_rng;
}

static int p15_blank(void) {
    int i;
    for (i = 0; i < 16; i++) if (!p15_board[i]) return i;
    return 0;
}

static void p15_swap(int a, int b) {
    int t = p15_board[a]; p15_board[a] = p15_board[b]; p15_board[b] = t;
}

static void p15_reset(void) {
    int i, blank, dir, n, nx, ny, x, y;
    p15_rng ^= ticks << 5; if (!p15_rng) p15_rng = 1u;
    for (i = 0; i < 15; i++) p15_board[i] = i + 1;
    p15_board[15] = 0;
    blank = 15;
    for (n = 0; n < 200; n++) {
        x = blank % 4; y = blank / 4;
        dir = (int)(p15_rnd() % 4u);
        nx = x; ny = y;
        if (dir == 0) nx--; else if (dir == 1) nx++;
        else if (dir == 2) ny--; else ny++;
        if (nx < 0 || nx > 3 || ny < 0 || ny > 3) continue;
        p15_swap(blank, ny * 4 + nx);
        blank = ny * 4 + nx;
    }
    p15_moves = 0; p15_won = 0;
}

static void p15_open(void) { p15_reset(); }

static int p15_check(void) {
    int i;
    for (i = 0; i < 15; i++) if (p15_board[i] != i + 1) return 0;
    return p15_board[15] == 0;
}

static void p15_draw(int x, int y, int w, int h) {
    int cell = 78, gap = 8, bw = 4 * cell + 5 * gap;
    int bx = x + (w - bw) / 2, by = y + 58, i;
    char b[8], nb[8];
    (void)h;
    rrect(x + 16, y + 10, w - 32, 36, 12, C_PANEL, 230);
    ftext(x + 28, y + 18, "Moves", C_DIM, &F_SM);
    num_str((uint32_t)p15_moves, b); ftext(x + 76, y + 18, b, C_TXT, &F_UIB);
    button(x + w - 116, y + 14, 88, 28, "Shuffle", 1);

    rrect(bx, by, bw, bw, 12, 0x0A0F1C, 255);
    for (i = 0; i < 16; i++) {
        int cx = bx + gap + (i % 4) * (cell + gap);
        int cy = by + gap + (i / 4) * (cell + gap);
        if (!p15_board[i]) {
            rrect(cx, cy, cell, cell, 10, 0x12182A, 200);
            continue;
        }
        rrect(cx, cy, cell, cell, 10, blend(C_PANEL, ACC, 40), 255);
        rstroke(cx, cy, cell, cell, 10, ACC, 120);
        num_str((uint32_t)p15_board[i], nb);
        ftc(cx + cell / 2, cy + (cell - F_TITLE.h) / 2, nb, C_TXT, &F_TITLE);
    }
    if (p15_won) {
        shade(bx, by, bw, bw, 0x020617, 150);
        ftc(x + w / 2, by + bw / 2 - 12, "Solved!", C_TXT, &F_TITLE);
    }
}

static void p15_try(int idx) {
    int blank = p15_blank();
    int bx = blank % 4, by = blank / 4, x = idx % 4, y = idx / 4;
    int dx = x - bx, dy = y - by;
    if (p15_won) return;
    if ((dx == 0 && (dy == 1 || dy == -1)) || (dy == 0 && (dx == 1 || dx == -1))) {
        p15_swap(blank, idx);
        p15_moves++;
        if (p15_check()) p15_won = 1;
    }
}

static void p15_mouse(int lx, int ly, int kind) {
    int cell = 78, gap = 8, bw = 4 * cell + 5 * gap;
    int bx = (400 - bw) / 2, by = 58, i;
    if (kind != 1) return;
    if (inr(lx, ly, 400 - 116, 14, 88, 28)) { p15_reset(); return; }
    for (i = 0; i < 16; i++) {
        int cx = bx + gap + (i % 4) * (cell + gap);
        int cy = by + gap + (i / 4) * (cell + gap);
        if (inr(lx, ly, cx, cy, cell, cell)) { p15_try(i); return; }
    }
}

static void p15_key(char c) {
    int blank = p15_blank(), x = blank % 4, y = blank / 4;
    if (c == 'n' || c == 'N') { p15_reset(); return; }
    if (c == K_LEFT && x < 3) p15_try(y * 4 + x + 1);
    else if (c == K_RIGHT && x > 0) p15_try(y * 4 + x - 1);
    else if (c == K_UP && y < 3) p15_try((y + 1) * 4 + x);
    else if (c == K_DOWN && y > 0) p15_try((y - 1) * 4 + x);
}

static void p15_tick(void) { }

/* ================================================================== reversi */
#define RV_N 8
static int rv_board[RV_N][RV_N]; /* 1 you (black), 2 AI (white) */
static int rv_turn, rv_winner, rv_think, rv_you, rv_ai;

static int rv_on(int r, int c) { return r >= 0 && r < RV_N && c >= 0 && c < RV_N; }

static int rv_dir_flips(int r, int c, int dr, int dc, int who, int apply) {
    int or0 = r + dr, oc = c + dc, n = 0, opp = 3 - who;
    if (!rv_on(or0, oc) || rv_board[or0][oc] != opp) return 0;
    while (rv_on(or0, oc) && rv_board[or0][oc] == opp) {
        n++; or0 += dr; oc += dc;
    }
    if (!rv_on(or0, oc) || rv_board[or0][oc] != who) return 0;
    if (apply) {
        or0 = r + dr; oc = c + dc;
        while (rv_board[or0][oc] == opp) {
            rv_board[or0][oc] = who;
            or0 += dr; oc += dc;
        }
    }
    return n;
}

static int rv_flips(int r, int c, int who, int apply) {
    static const int D[8][2] = {{-1,-1},{-1,0},{-1,1},{0,-1},{0,1},{1,-1},{1,0},{1,1}};
    int i, total = 0;
    if (!rv_on(r, c) || rv_board[r][c]) return 0;
    for (i = 0; i < 8; i++) total += rv_dir_flips(r, c, D[i][0], D[i][1], who, apply);
    if (total && apply) rv_board[r][c] = who;
    return total;
}

static int rv_any_move(int who) {
    int r, c;
    for (r = 0; r < RV_N; r++)
        for (c = 0; c < RV_N; c++) if (rv_flips(r, c, who, 0)) return 1;
    return 0;
}

static void rv_count(void) {
    int r, c;
    rv_you = rv_ai = 0;
    for (r = 0; r < RV_N; r++)
        for (c = 0; c < RV_N; c++) {
            if (rv_board[r][c] == 1) rv_you++;
            else if (rv_board[r][c] == 2) rv_ai++;
        }
}

static void rv_end_check(void) {
    rv_count();
    if (!rv_any_move(1) && !rv_any_move(2)) {
        if (rv_you > rv_ai) rv_winner = 1;
        else if (rv_ai > rv_you) rv_winner = 2;
        else rv_winner = 3;
        rv_turn = 0;
    }
}

static void rv_reset(void) {
    int r, c;
    for (r = 0; r < RV_N; r++) for (c = 0; c < RV_N; c++) rv_board[r][c] = 0;
    rv_board[3][3] = rv_board[4][4] = 2;
    rv_board[3][4] = rv_board[4][3] = 1;
    rv_turn = 1; rv_winner = 0; rv_think = 0;
    rv_count();
}

static void rv_open(void) { rv_reset(); }

static void rv_ai_move(void) {
    int r, c, best = -1, br = -1, bc = -1, n;
    for (r = 0; r < RV_N; r++)
        for (c = 0; c < RV_N; c++) {
            n = rv_flips(r, c, 2, 0);
            if (n > best) { best = n; br = r; bc = c; }
            else if (n == best && n > 0) {
                /* prefer corners */
                if ((r == 0 || r == 7) && (c == 0 || c == 7)) { br = r; bc = c; }
            }
        }
    if (best > 0) rv_flips(br, bc, 2, 1);
}

static void rv_draw(int x, int y, int w, int h) {
    int cell = 48, gap = 4, bw = RV_N * cell + (RV_N + 1) * gap;
    int bx = x + (w - bw) / 2, by = y + 64, r, c;
    char b[8];
    (void)h;
    rrect(x + 16, y + 10, w - 32, 42, 12, C_PANEL, 230);
    ftext(x + 28, y + 16, "You", C_DIM, &F_SM);
    num_str((uint32_t)rv_you, b); ftext(x + 28, y + 30, b, C_TXT, &F_UIB);
    ftext(x + 90, y + 16, "AI", C_DIM, &F_SM);
    num_str((uint32_t)rv_ai, b); ftext(x + 90, y + 30, b, ACC, &F_UIB);
    if (rv_winner == 1) ftc(x + w / 2, y + 22, "You win!", C_TXT, &F_UIB);
    else if (rv_winner == 2) ftc(x + w / 2, y + 22, "AI wins", C_TXT, &F_UIB);
    else if (rv_winner == 3) ftc(x + w / 2, y + 22, "Draw", C_TXT, &F_UIB);
    else if (rv_think) ftc(x + w / 2, y + 22, "AI thinking...", C_DIM, &F_SM);
    else ftc(x + w / 2, y + 22, "Your turn", C_DIM, &F_SM);
    button(x + w - 116, y + 17, 88, 28, "New game", 1);

    rrect(bx, by, bw, bw, 12, 0x166534, 255);
    for (r = 0; r < RV_N; r++)
        for (c = 0; c < RV_N; c++) {
            int cx = bx + gap + c * (cell + gap);
            int cy = by + gap + r * (cell + gap);
            rrect(cx, cy, cell, cell, 4, 0x15803D, 255);
            if (rv_board[r][c] == 1) aadisc(cx + cell / 2, cy + cell / 2, cell / 2 - 6, 0x0F172A, 255);
            else if (rv_board[r][c] == 2) aadisc(cx + cell / 2, cy + cell / 2, cell / 2 - 6, 0xF8FAFC, 255);
            else if (rv_turn == 1 && !rv_winner && rv_flips(r, c, 1, 0))
                rstroke(cx + 8, cy + 8, cell - 16, cell - 16, (cell - 16) / 2, ACC, 120);
        }
}

static void rv_mouse(int lx, int ly, int kind) {
    int cell = 48, gap = 4, bw = RV_N * cell + (RV_N + 1) * gap;
    int bx = (460 - bw) / 2, by = 64, r, c;
    if (kind != 1) return;
    if (inr(lx, ly, 460 - 116, 17, 88, 28)) { rv_reset(); return; }
    if (rv_winner || rv_turn != 1 || rv_think) return;
    for (r = 0; r < RV_N; r++)
        for (c = 0; c < RV_N; c++) {
            int cx = bx + gap + c * (cell + gap);
            int cy = by + gap + r * (cell + gap);
            if (inr(lx, ly, cx, cy, cell, cell) && rv_flips(r, c, 1, 0)) {
                rv_flips(r, c, 1, 1);
                rv_count();
                if (rv_any_move(2)) { rv_turn = 2; rv_think = 30; }
                else if (!rv_any_move(1)) rv_end_check();
                else rv_end_check();
                return;
            }
        }
}

static void rv_key(char c) {
    if (c == 'n' || c == 'N') rv_reset();
}

static void rv_tick(void) {
    if (rv_turn != 2 || rv_winner) return;
    if (rv_think > 0) { rv_think--; return; }
    rv_ai_move();
    rv_count();
    if (rv_any_move(1)) rv_turn = 1;
    else if (rv_any_move(2)) { rv_think = 20; }
    else rv_end_check();
}

/* ================================================================== EXT_A */
static const ExtApp EXT_A[10] = {
    { "Tetris", "tetris", "Stack the falling blocks", 360, 500, 1, 0x22D3EE, 0x7C3AED, "T",
      tetris_open, tetris_draw, tetris_mouse, tetris_key, tetris_tick },
    { "Pong", "pong", "Classic paddle duel vs AI", 480, 360, 1, 0xF472B6, 0x7C3AED, "P",
      pong_open, pong_draw, pong_mouse, pong_key, pong_tick },
    { "Breakout", "breakout", "Break bricks with the ball", 480, 420, 1, 0xFB923C, 0xEF4444, "Br",
      brk_open, brk_draw, brk_mouse, brk_key, brk_tick },
    { "Flappy", "flappy", "Flap through the pipes", 360, 500, 1, 0xFACC15, 0xF59E0B, "Fl",
      flappy_open, flappy_draw, flappy_mouse, flappy_key, flappy_tick },
    { "Invaders", "invaders", "Space invaders lite", 440, 480, 1, 0xA78BFA, 0x34D399, "Inv",
      inv_open, inv_draw, inv_mouse, inv_key, inv_tick },
    { "Memory", "memory", "Match pairs of symbols", 420, 460, 1, 0x60A5FA, 0x6366F1, "Me",
      mem_open, mem_draw, mem_mouse, mem_key, mem_tick },
    { "Connect 4", "connect4", "Drop discs and beat the AI", 420, 440, 1, 0xFACC15, 0xF43F5E, "C4",
      c4_open, c4_draw, c4_mouse, c4_key, c4_tick },
    { "Hangman", "hangman", "Guess the hidden word", 480, 400, 1, 0x94A3B8, 0x475569, "Hg",
      hg_open, hg_draw, hg_mouse, hg_key, hg_tick },
    { "Puzzle 15", "puzzle15", "Slide tiles into order", 400, 460, 1, 0x2DD4BF, 0x0EA5E9, "15",
      p15_open, p15_draw, p15_mouse, p15_key, p15_tick },
    { "Reversi", "reversi", "Flip discs against greedy AI", 460, 500, 1, 0x22C55E, 0x14532D, "Rv",
      rv_open, rv_draw, rv_mouse, rv_key, rv_tick }
};
