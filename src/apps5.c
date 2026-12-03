/* Tenketsu OS — Solitaire, Chess, Sudoku (included into kernel). */

/* ================================================================== sol */
#define SOL_CW 64
#define SOL_CH 90
#define SOL_YO 22
#define SOL_MAX 24

static int sol_stock[52], sol_nstock;
static int sol_waste[52], sol_nwaste;
static int sol_found[4][13], sol_nfound[4];
static int sol_tab[7][SOL_MAX], sol_ntab[7];
static int sol_face[7][SOL_MAX];
static int sol_moves;
static int sol_won;
static uint32_t sol_rng;

static int sol_drag;            /* 1 dragging */
static int sol_dsrc;            /* -1 waste, 0..6 tableau, 10..13 foundation */
static int sol_dfrom;           /* start index in tableau */
static int sol_dcards[13], sol_dn;
static int sol_dox, sol_doy;    /* grab offset inside top card */
static int sol_dmx, sol_dmy;    /* card top-left while dragging (client) */
static uint32_t sol_last_press;
static int sol_last_card;       /* card id last pressed for double-click */
static int sol_last_src, sol_last_idx;

static uint32_t sol_rnd(void) {
    uint32_t x = sol_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    sol_rng = x ? x : 1u;
    return sol_rng;
}

static int sol_suit(int c) { return c / 13; }
static int sol_rank(int c) { return c % 13; }
static int sol_red(int c) { int s = sol_suit(c); return s == 0 || s == 1; }

static void sol_draw_heart(int cx, int cy, int s, uint32_t col) {
    aadisc(cx - s / 2, cy - s / 4, s / 2, col, 255);
    aadisc(cx + s / 2, cy - s / 4, s / 2, col, 255);
    {
        int i, w = s + s / 2;
        for (i = 0; i < s + 2; i++) {
            int hw = w - (w * i) / (s + 1);
            if (hw < 1) hw = 1;
            fill(cx - hw / 2, cy + i, hw, 1, col);
        }
    }
}

static void sol_draw_diamond(int cx, int cy, int s, uint32_t col) {
    int i, h = s + 2, w;
    for (i = 0; i <= h; i++) {
        w = (i <= h / 2) ? (1 + (i * s) / (h / 2 + 1)) : (1 + ((h - i) * s) / (h / 2 + 1));
        fill(cx - w / 2, cy - h / 2 + i, w, 1, col);
    }
}

static void sol_draw_spade(int cx, int cy, int s, uint32_t col) {
    aadisc(cx - s / 2, cy + s / 6, s / 2, col, 255);
    aadisc(cx + s / 2, cy + s / 6, s / 2, col, 255);
    {
        int i, w = s + s / 2;
        for (i = 0; i < s + 2; i++) {
            int hw = w - (w * i) / (s + 1);
            if (hw < 1) hw = 1;
            fill(cx - hw / 2, cy - i, hw, 1, col);
        }
    }
    fill(cx - 1, cy + s / 2, 3, s / 2 + 2, col);
    fill(cx - s / 3, cy + s, (2 * s) / 3 + 1, 2, col);
}

static void sol_draw_club(int cx, int cy, int s, uint32_t col) {
    int r = s / 2;
    aadisc(cx, cy - r, r, col, 255);
    aadisc(cx - r, cy + r / 3, r, col, 255);
    aadisc(cx + r, cy + r / 3, r, col, 255);
    fill(cx - 1, cy + r / 2, 3, s / 2 + 3, col);
    fill(cx - s / 3, cy + s, (2 * s) / 3 + 1, 2, col);
}

static void sol_draw_suit(int cx, int cy, int suit, int s) {
    uint32_t col = (suit == 0 || suit == 1) ? 0xDC2626u : 0x0F172Au;
    if (suit == 0) sol_draw_heart(cx, cy, s, col);
    else if (suit == 1) sol_draw_diamond(cx, cy, s, col);
    else if (suit == 2) sol_draw_club(cx, cy, s, col);
    else sol_draw_spade(cx, cy, s, col);
}

static const char *sol_rank_str(int r) {
    static const char *R[13] = {
        "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"
    };
    return R[r];
}

static void sol_draw_back(int x, int y) {
    int i;
    rrect(x, y, SOL_CW, SOL_CH, 6, ACC, 255);
    rstroke(x, y, SOL_CW, SOL_CH, 6, 0x0F172A, 180);
    for (i = 0; i < 6; i++) {
        uint32_t a = (uint32_t)(40 + i * 20);
        if (a > 200) a = 200;
        rrect(x + 6 + i, y + 6 + i, SOL_CW - 12 - 2 * i, SOL_CH - 12 - 2 * i, 4,
              blend(ACC, 0xFFFFFF, a), 120);
    }
}

static void sol_draw_card(int x, int y, int card, int face) {
    uint32_t col;
    const char *rs;
    if (!face) { sol_draw_back(x, y); return; }
    rrect(x, y, SOL_CW, SOL_CH, 6, 0xF8FAFC, 255);
    rstroke(x, y, SOL_CW, SOL_CH, 6, 0xCBD5E1, 255);
    col = sol_red(card) ? 0xDC2626u : 0x0F172Au;
    rs = sol_rank_str(sol_rank(card));
    ftext(x + 6, y + 4, rs, col, &F_UIB);
    sol_draw_suit(x + SOL_CW / 2, y + SOL_CH / 2 + 4, sol_suit(card), 8);
    sol_draw_suit(x + SOL_CW - 14, y + SOL_CH - 18, sol_suit(card), 5);
}

static void sol_draw_empty(int x, int y) {
    rrect(x, y, SOL_CW, SOL_CH, 6, 0x0E1424, 180);
    rstroke(x, y, SOL_CW, SOL_CH, 6, 0x334155, 160);
}

static void sol_layout(int *sx, int *sy, int *wx, int *fx0, int *tx0, int *ty) {
    *sx = 16;
    *sy = 56;
    *wx = 16 + SOL_CW + 12;
    *fx0 = 640 - 16 - 4 * SOL_CW - 3 * 10;
    *tx0 = 16;
    *ty = 56 + SOL_CH + 18;
}

static void sol_reset(void) {
    int deck[52], i, j, t, p, n;
    sol_rng ^= ticks << 2;
    if (!sol_rng) sol_rng = 1u;
    for (i = 0; i < 52; i++) deck[i] = i;
    for (i = 51; i > 0; i--) {
        j = (int)(sol_rnd() % (uint32_t)(i + 1));
        t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
    sol_nstock = sol_nwaste = 0;
    for (i = 0; i < 4; i++) sol_nfound[i] = 0;
    for (i = 0; i < 7; i++) sol_ntab[i] = 0;
    n = 0;
    for (p = 0; p < 7; p++) {
        for (i = 0; i <= p; i++) {
            sol_tab[p][i] = deck[n++];
            sol_face[p][i] = (i == p) ? 1 : 0;
        }
        sol_ntab[p] = p + 1;
    }
    sol_nstock = 0;
    for (i = n; i < 52; i++) sol_stock[sol_nstock++] = deck[i];
    sol_moves = 0;
    sol_won = 0;
    sol_drag = 0;
    sol_dn = 0;
    sol_last_press = 0;
    sol_last_card = -1;
}

static void sol_open(void) {
    if (!sol_rng) sol_rng = ticks ? ticks : 1u;
    sol_reset();
}

static void sol_check_win(void) {
    int i, n = 0;
    for (i = 0; i < 4; i++) n += sol_nfound[i];
    if (n == 52) sol_won = 1;
}

static int sol_can_found(int card, int f) {
    int n = sol_nfound[f];
    if (sol_suit(card) != f) return 0;
    if (n == 0) return sol_rank(card) == 0;
    return sol_rank(card) == sol_rank(sol_found[f][n - 1]) + 1;
}

static int sol_can_tab(int card, int pile) {
    int n = sol_ntab[pile];
    if (n == 0) return sol_rank(card) == 12;
    {
        int top = sol_tab[pile][n - 1];
        if (!sol_face[pile][n - 1]) return 0;
        if (sol_red(card) == sol_red(top)) return 0;
        return sol_rank(card) + 1 == sol_rank(top);
    }
}

static int sol_run_ok(int pile, int from) {
    int i, n = sol_ntab[pile];
    if (from < 0 || from >= n) return 0;
    if (!sol_face[pile][from]) return 0;
    for (i = from; i < n - 1; i++) {
        int a = sol_tab[pile][i], b = sol_tab[pile][i + 1];
        if (!sol_face[pile][i + 1]) return 0;
        if (sol_red(a) == sol_red(b)) return 0;
        if (sol_rank(a) != sol_rank(b) + 1) return 0;
    }
    return 1;
}

static void sol_flip_top(int pile) {
    int n = sol_ntab[pile];
    if (n > 0 && !sol_face[pile][n - 1]) sol_face[pile][n - 1] = 1;
}

static void sol_to_found(int card, int f) {
    sol_found[f][sol_nfound[f]++] = card;
    sol_moves++;
    sol_check_win();
}

static int sol_try_auto_found(int card) {
    int f = sol_suit(card);
    if (sol_can_found(card, f)) { sol_to_found(card, f); return 1; }
    return 0;
}

static void sol_draw_one(void) {
    if (sol_nstock > 0) {
        sol_waste[sol_nwaste++] = sol_stock[--sol_nstock];
        sol_moves++;
    } else if (sol_nwaste > 0) {
        while (sol_nwaste > 0)
            sol_stock[sol_nstock++] = sol_waste[--sol_nwaste];
        sol_moves++;
    }
}

static void sol_clear_drag(void) { sol_drag = 0; sol_dn = 0; }

static void sol_pickup_waste(int lx, int ly, int cx, int cy) {
    if (sol_nwaste <= 0) return;
    sol_drag = 1;
    sol_dsrc = -1;
    sol_dfrom = sol_nwaste - 1;
    sol_dcards[0] = sol_waste[sol_nwaste - 1];
    sol_dn = 1;
    sol_dox = lx - cx;
    sol_doy = ly - cy;
    sol_dmx = lx - sol_dox;
    sol_dmy = ly - sol_doy;
}

static void sol_pickup_tab(int pile, int idx, int lx, int ly, int cx, int cy) {
    int i, n;
    if (!sol_run_ok(pile, idx)) return;
    n = sol_ntab[pile] - idx;
    if (n <= 0 || n > 13) return;
    sol_drag = 1;
    sol_dsrc = pile;
    sol_dfrom = idx;
    sol_dn = n;
    for (i = 0; i < n; i++) sol_dcards[i] = sol_tab[pile][idx + i];
    sol_dox = lx - cx;
    sol_doy = ly - cy;
    sol_dmx = lx - sol_dox;
    sol_dmy = ly - sol_doy;
}

static void sol_commit_remove(void) {
    int i;
    if (sol_dsrc == -1) {
        if (sol_nwaste > 0) sol_nwaste--;
    } else if (sol_dsrc >= 0 && sol_dsrc < 7) {
        sol_ntab[sol_dsrc] = sol_dfrom;
        sol_flip_top(sol_dsrc);
    } else if (sol_dsrc >= 10 && sol_dsrc < 14) {
        int f = sol_dsrc - 10;
        if (sol_nfound[f] > 0) sol_nfound[f]--;
    }
    (void)i;
}

static int sol_drop_on_found(int f) {
    if (sol_dn != 1) return 0;
    if (!sol_can_found(sol_dcards[0], f)) return 0;
    sol_commit_remove();
    sol_to_found(sol_dcards[0], f);
    sol_clear_drag();
    return 1;
}

static int sol_drop_on_tab(int pile) {
    int i, n;
    if (sol_dn <= 0) return 0;
    if (!sol_can_tab(sol_dcards[0], pile)) return 0;
    if (sol_dsrc == pile) { sol_clear_drag(); return 1; }
    sol_commit_remove();
    n = sol_ntab[pile];
    for (i = 0; i < sol_dn; i++) {
        sol_tab[pile][n + i] = sol_dcards[i];
        sol_face[pile][n + i] = 1;
    }
    sol_ntab[pile] = n + sol_dn;
    sol_moves++;
    sol_clear_drag();
    sol_check_win();
    return 1;
}

static void sol_return_drag(void) { sol_clear_drag(); }

static int sol_hit_card_rect(int lx, int ly, int cx, int cy) {
    return inr(lx, ly, cx, cy, SOL_CW, SOL_CH);
}

static void sol_draw(int x, int y, int w, int h) {
    int sx, sy, wx, fx0, tx0, ty;
    int i, p, f;
    char buf[24], nbuf[12];

    (void)h;
    sol_layout(&sx, &sy, &wx, &fx0, &tx0, &ty);

    rrect(x + 16, y + 10, w - 32, 36, 12, C_PANEL, 230);
    ftext(x + 28, y + 18, "Klondike", C_TXT, &F_UIB);
    scpy(buf, "Moves ", 24);
    num_str((uint32_t)sol_moves, nbuf);
    scat(buf, nbuf);
    ftext(x + 130, y + 20, buf, C_DIM, &F_SM);
    button(x + w - 16 - 100, y + 14, 88, 28, "New game", 1);

    /* stock */
    if (sol_nstock > 0) sol_draw_back(x + sx, y + sy);
    else sol_draw_empty(x + sx, y + sy);

    /* waste */
    if (sol_nwaste > 0) {
        int hide = (sol_drag && sol_dsrc == -1);
        if (!hide) sol_draw_card(x + wx, y + sy, sol_waste[sol_nwaste - 1], 1);
        else sol_draw_empty(x + wx, y + sy);
    } else sol_draw_empty(x + wx, y + sy);

    /* foundations */
    for (f = 0; f < 4; f++) {
        int fx = x + fx0 + f * (SOL_CW + 10);
        int n = sol_nfound[f];
        int hide = (sol_drag && sol_dsrc == 10 + f);
        if (n > 0 && !hide) sol_draw_card(fx, y + sy, sol_found[f][n - 1], 1);
        else {
            sol_draw_empty(fx, y + sy);
            sol_draw_suit(fx + SOL_CW / 2, y + sy + SOL_CH / 2, f, 10);
        }
    }

    /* tableau */
    for (p = 0; p < 7; p++) {
        int cx = x + tx0 + p * (SOL_CW + 8);
        int n = sol_ntab[p];
        int start = 0;
        if (n == 0) sol_draw_empty(cx, y + ty);
        if (sol_drag && sol_dsrc == p) n = sol_dfrom;
        for (i = start; i < n; i++) {
            int cy = y + ty + i * SOL_YO;
            sol_draw_card(cx, cy, sol_tab[p][i], sol_face[p][i]);
        }
    }

    /* dragging stack */
    if (sol_drag) {
        for (i = 0; i < sol_dn; i++)
            sol_draw_card(x + sol_dmx, y + sol_dmy + i * SOL_YO, sol_dcards[i], 1);
    }

    if (sol_won) {
        shade(x + 40, y + 120, w - 80, 120, 0x020617, 200);
        rrect(x + 40, y + 120, w - 80, 120, 16, C_PANEL, 240);
        ftc(x + w / 2, y + 155, "You win!", C_TXT, &F_TITLE);
        ftc(x + w / 2, y + 195, "All foundations complete", C_DIM, &F_SM);
    }
}

static int sol_try_double(int card, int src, int idx) {
    int f;
    if (sol_last_card == card && sol_last_src == src && sol_last_idx == idx &&
        ticks - sol_last_press <= 40u) {
        sol_last_card = -1;
        if (src == -1) {
            if (sol_nwaste > 0 && sol_waste[sol_nwaste - 1] == card) {
                if (sol_try_auto_found(card)) { sol_nwaste--; return 1; }
            }
        } else if (src >= 0 && src < 7) {
            if (idx == sol_ntab[src] - 1 && sol_tab[src][idx] == card) {
                f = sol_suit(card);
                if (sol_can_found(card, f)) {
                    sol_ntab[src]--;
                    sol_flip_top(src);
                    sol_to_found(card, f);
                    return 1;
                }
            }
        }
        return 0;
    }
    sol_last_card = card;
    sol_last_src = src;
    sol_last_idx = idx;
    sol_last_press = ticks;
    return 0;
}

static void sol_mouse(int lx, int ly, int kind) {
    int sx, sy, wx, fx0, tx0, ty;
    int p, i, f;

    sol_layout(&sx, &sy, &wx, &fx0, &tx0, &ty);

    if (kind == 1) {
        if (sol_won) {
            if (inr(lx, ly, 640 - 16 - 100, 14, 88, 28)) sol_reset();
            return;
        }
        if (inr(lx, ly, 640 - 16 - 100, 14, 88, 28)) { sol_reset(); return; }

        /* stock */
        if (sol_hit_card_rect(lx, ly, sx, sy)) {
            sol_draw_one();
            return;
        }
        /* waste */
        if (sol_nwaste > 0 && sol_hit_card_rect(lx, ly, wx, sy)) {
            int card = sol_waste[sol_nwaste - 1];
            if (sol_try_double(card, -1, sol_nwaste - 1)) return;
            sol_pickup_waste(lx, ly, wx, sy);
            return;
        }
        /* foundations top */
        for (f = 0; f < 4; f++) {
            int fx = fx0 + f * (SOL_CW + 10);
            if (sol_nfound[f] > 0 && sol_hit_card_rect(lx, ly, fx, sy)) {
                int card = sol_found[f][sol_nfound[f] - 1];
                sol_drag = 1;
                sol_dsrc = 10 + f;
                sol_dfrom = sol_nfound[f] - 1;
                sol_dcards[0] = card;
                sol_dn = 1;
                sol_dox = lx - fx;
                sol_doy = ly - sy;
                sol_dmx = lx - sol_dox;
                sol_dmy = ly - sol_doy;
                return;
            }
        }
        /* tableau: topmost hit wins */
        for (p = 0; p < 7; p++) {
            int cx = tx0 + p * (SOL_CW + 8);
            int n = sol_ntab[p];
            for (i = n - 1; i >= 0; i--) {
                int cy = ty + i * SOL_YO;
                int ch = (i == n - 1) ? SOL_CH : SOL_YO;
                if (inr(lx, ly, cx, cy, SOL_CW, ch) && sol_face[p][i]) {
                    if (sol_try_double(sol_tab[p][i], p, i)) return;
                    sol_pickup_tab(p, i, lx, ly, cx, cy);
                    return;
                }
            }
        }
        return;
    }

    if (kind == 2 && sol_drag) {
        sol_dmx = lx - sol_dox;
        sol_dmy = ly - sol_doy;
        return;
    }

    if (kind == 3 && sol_drag) {
        /* try foundations */
        for (f = 0; f < 4; f++) {
            int fx = fx0 + f * (SOL_CW + 10);
            if (inr(lx, ly, fx, sy, SOL_CW, SOL_CH) ||
                inr(sol_dmx + SOL_CW / 2, sol_dmy + SOL_CH / 2, fx, sy, SOL_CW, SOL_CH)) {
                if (sol_drop_on_found(f)) return;
            }
        }
        /* try tableau */
        for (p = 0; p < 7; p++) {
            int cx = tx0 + p * (SOL_CW + 8);
            int n = (sol_drag && sol_dsrc == p) ? sol_dfrom : sol_ntab[p];
            int top_y = ty + (n > 0 ? (n - 1) * SOL_YO : 0);
            int hh = SOL_CH + (n > 1 ? (n - 1) * SOL_YO : 0);
            if (n == 0) { top_y = ty; hh = SOL_CH; }
            if (inr(lx, ly, cx, ty, SOL_CW, hh) ||
                inr(sol_dmx + SOL_CW / 2, sol_dmy + 10, cx, top_y, SOL_CW, SOL_CH)) {
                if (sol_drop_on_tab(p)) return;
            }
        }
        sol_return_drag();
    }
}

static void sol_key(char c) {
    if (c == 'n' || c == 'N') sol_reset();
}

static void sol_tick(void) { }

/* ================================================================== chess */
#define CH_SQ 54
#define CH_MAXMOVES 256

static int chess_board[8][8];
static int chess_sel_r, chess_sel_c;
static int chess_marks[8][8]; /* 1 legal move target */
static int chess_turn;        /* 1 white, 2 black */
static int chess_think;
static int chess_status;      /* 0 play, 1 check, 2 mate_win, 3 mate_lose, 4 stalemate */
static int chess_ai_from_r, chess_ai_from_c, chess_ai_to_r, chess_ai_to_c;

static int chess_val(int p) {
    int a = p < 0 ? -p : p;
    if (a == 1) return 1;
    if (a == 2) return 3;
    if (a == 3) return 3;
    if (a == 4) return 5;
    if (a == 5) return 9;
    if (a == 6) return 100;
    return 0;
}

static void chess_clear_marks(void) {
    int r, c;
    for (r = 0; r < 8; r++) for (c = 0; c < 8; c++) chess_marks[r][c] = 0;
}

static void chess_setup(void) {
    static const int back[8] = { 4, 2, 3, 5, 6, 3, 2, 4 };
    int r, c;
    for (r = 0; r < 8; r++) for (c = 0; c < 8; c++) chess_board[r][c] = 0;
    for (c = 0; c < 8; c++) {
        chess_board[0][c] = -back[c];
        chess_board[1][c] = -1;
        chess_board[6][c] = 1;
        chess_board[7][c] = back[c];
    }
    chess_sel_r = chess_sel_c = -1;
    chess_clear_marks();
    chess_turn = 1;
    chess_think = 0;
    chess_status = 0;
}

static void chess_open(void) { chess_setup(); }

static int chess_on(int r, int c) { return r >= 0 && r < 8 && c >= 0 && c < 8; }

static int chess_color(int p) {
    if (p > 0) return 1;
    if (p < 0) return 2;
    return 0;
}

static void chess_find_king(int side, int *kr, int *kc) {
    int r, c, want = (side == 1) ? 6 : -6;
    *kr = *kc = -1;
    for (r = 0; r < 8; r++)
        for (c = 0; c < 8; c++)
            if (chess_board[r][c] == want) { *kr = r; *kc = c; return; }
}

/* is square attacked by side `by` (1 white / 2 black)? */
static int chess_attacked(int tr, int tc, int by) {
    int r, c, p, k, dr, dc;
    int sign = (by == 1) ? 1 : -1;

    /* pawns */
    dr = (by == 1) ? 1 : -1; /* white pawns attack toward decreasing r visually? white at bottom r=7, moves to smaller r, attacks r-1 */
    /* white moves -1 in r, attacks (r-1,c-1)/(r-1,c+1). So attacker pawn is at tr+1 for white. */
    if (by == 1) {
        if (chess_on(tr + 1, tc - 1) && chess_board[tr + 1][tc - 1] == 1) return 1;
        if (chess_on(tr + 1, tc + 1) && chess_board[tr + 1][tc + 1] == 1) return 1;
    } else {
        if (chess_on(tr - 1, tc - 1) && chess_board[tr - 1][tc - 1] == -1) return 1;
        if (chess_on(tr - 1, tc + 1) && chess_board[tr - 1][tc + 1] == -1) return 1;
    }
    (void)dr; (void)sign;

    /* knights */
    {
        static const int Kdr[8] = { -2,-2,-1,-1,1,1,2,2 };
        static const int Kdc[8] = { -1,1,-2,2,-2,2,-1,1 };
        for (k = 0; k < 8; k++) {
            r = tr + Kdr[k]; c = tc + Kdc[k];
            if (!chess_on(r, c)) continue;
            p = chess_board[r][c];
            if (p == 2 * sign) return 1;
        }
    }

    /* king */
    for (dr = -1; dr <= 1; dr++)
        for (dc = -1; dc <= 1; dc++) if (dr || dc) {
            r = tr + dr; c = tc + dc;
            if (!chess_on(r, c)) continue;
            if (chess_board[r][c] == 6 * sign) return 1;
        }

    /* bishops / queens diagonals */
    {
        static const int Bdr[4] = { -1,-1,1,1 };
        static const int Bdc[4] = { -1,1,-1,1 };
        for (k = 0; k < 4; k++) {
            r = tr + Bdr[k]; c = tc + Bdc[k];
            while (chess_on(r, c)) {
                p = chess_board[r][c];
                if (p) {
                    if (p == 3 * sign || p == 5 * sign) return 1;
                    break;
                }
                r += Bdr[k]; c += Bdc[k];
            }
        }
    }

    /* rooks / queens ranks */
    {
        static const int Rdr[4] = { -1,1,0,0 };
        static const int Rdc[4] = { 0,0,-1,1 };
        for (k = 0; k < 4; k++) {
            r = tr + Rdr[k]; c = tc + Rdc[k];
            while (chess_on(r, c)) {
                p = chess_board[r][c];
                if (p) {
                    if (p == 4 * sign || p == 5 * sign) return 1;
                    break;
                }
                r += Rdr[k]; c += Rdc[k];
            }
        }
    }
    return 0;
}

static int chess_in_check(int side) {
    int kr, kc;
    chess_find_king(side, &kr, &kc);
    if (kr < 0) return 1;
    return chess_attacked(kr, kc, side == 1 ? 2 : 1);
}

typedef struct { int r0, c0, r1, c1, promo; } ChessMove;

static int chess_gen_raw(int side, ChessMove *out, int maxn) {
    int r, c, n = 0, p, t, k, nr, nc, steps, dr, dc;
    int sign = (side == 1) ? 1 : -1;
    static const int Kdr[8] = { -2,-2,-1,-1,1,1,2,2 };
    static const int Kdc[8] = { -1,1,-2,2,-2,2,-1,1 };
    static const int Bdr[4] = { -1,-1,1,1 };
    static const int Bdc[4] = { -1,1,-1,1 };
    static const int Rdr[4] = { -1,1,0,0 };
    static const int Rdc[4] = { 0,0,-1,1 };

    for (r = 0; r < 8; r++) for (c = 0; c < 8; c++) {
        p = chess_board[r][c];
        if (chess_color(p) != side) continue;
        t = p < 0 ? -p : p;

        if (t == 1) { /* pawn */
            int dir = (side == 1) ? -1 : 1;
            int start = (side == 1) ? 6 : 1;
            int last = (side == 1) ? 0 : 7;
            nr = r + dir;
            if (chess_on(nr, c) && !chess_board[nr][c]) {
                if (n < maxn) {
                    out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr; out[n].c1 = c;
                    out[n].promo = (nr == last) ? 1 : 0; n++;
                }
                if (r == start) {
                    int nr2 = r + 2 * dir;
                    if (chess_on(nr2, c) && !chess_board[nr2][c]) {
                        if (n < maxn) {
                            out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr2; out[n].c1 = c;
                            out[n].promo = 0; n++;
                        }
                    }
                }
            }
            for (dc = -1; dc <= 1; dc += 2) {
                nc = c + dc;
                if (!chess_on(nr, nc)) continue;
                if (chess_board[nr][nc] && chess_color(chess_board[nr][nc]) != side) {
                    if (n < maxn) {
                        out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr; out[n].c1 = nc;
                        out[n].promo = (nr == last) ? 1 : 0; n++;
                    }
                }
            }
        } else if (t == 2) {
            for (k = 0; k < 8; k++) {
                nr = r + Kdr[k]; nc = c + Kdc[k];
                if (!chess_on(nr, nc)) continue;
                if (chess_color(chess_board[nr][nc]) == side) continue;
                if (n < maxn) {
                    out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr; out[n].c1 = nc;
                    out[n].promo = 0; n++;
                }
            }
        } else if (t == 3 || t == 5) {
            for (k = 0; k < 4; k++) {
                for (steps = 1; steps < 8; steps++) {
                    nr = r + Bdr[k] * steps; nc = c + Bdc[k] * steps;
                    if (!chess_on(nr, nc)) break;
                    if (chess_color(chess_board[nr][nc]) == side) break;
                    if (n < maxn) {
                        out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr; out[n].c1 = nc;
                        out[n].promo = 0; n++;
                    }
                    if (chess_board[nr][nc]) break;
                }
            }
            if (t == 3) continue;
        }
        if (t == 4 || t == 5) {
            for (k = 0; k < 4; k++) {
                for (steps = 1; steps < 8; steps++) {
                    nr = r + Rdr[k] * steps; nc = c + Rdc[k] * steps;
                    if (!chess_on(nr, nc)) break;
                    if (chess_color(chess_board[nr][nc]) == side) break;
                    if (n < maxn) {
                        out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr; out[n].c1 = nc;
                        out[n].promo = 0; n++;
                    }
                    if (chess_board[nr][nc]) break;
                }
            }
        } else if (t == 6) {
            for (dr = -1; dr <= 1; dr++)
                for (dc = -1; dc <= 1; dc++) if (dr || dc) {
                    nr = r + dr; nc = c + dc;
                    if (!chess_on(nr, nc)) continue;
                    if (chess_color(chess_board[nr][nc]) == side) continue;
                    if (n < maxn) {
                        out[n].r0 = r; out[n].c0 = c; out[n].r1 = nr; out[n].c1 = nc;
                        out[n].promo = 0; n++;
                    }
                }
        }
        (void)sign;
    }
    return n;
}

static void chess_apply(ChessMove m, int *cap, int *old) {
    *cap = chess_board[m.r1][m.c1];
    *old = chess_board[m.r0][m.c0];
    chess_board[m.r1][m.c1] = *old;
    chess_board[m.r0][m.c0] = 0;
    if (m.promo) {
        int s = (*old > 0) ? 1 : -1;
        chess_board[m.r1][m.c1] = 5 * s;
    }
}

static void chess_undo(ChessMove m, int cap, int old) {
    chess_board[m.r0][m.c0] = old;
    chess_board[m.r1][m.c1] = cap;
}

static int chess_gen_legal(int side, ChessMove *out, int maxn) {
    ChessMove raw[CH_MAXMOVES];
    int nraw = chess_gen_raw(side, raw, CH_MAXMOVES);
    int i, n = 0, cap, old;
    for (i = 0; i < nraw; i++) {
        chess_apply(raw[i], &cap, &old);
        if (!chess_in_check(side)) {
            if (n < maxn) out[n++] = raw[i];
        }
        chess_undo(raw[i], cap, old);
    }
    return n;
}

static int chess_eval(void) {
    int r, c, s = 0, p;
    for (r = 0; r < 8; r++) for (c = 0; c < 8; c++) {
        p = chess_board[r][c];
        if (p > 0) s -= chess_val(p);
        else if (p < 0) s += chess_val(p);
    }
    /* small positional nudge: prefer centre for knights/bishops — skipped for simplicity */
    if (chess_in_check(1)) s += 2;
    if (chess_in_check(2)) s -= 2;
    return s;
}

static int chess_alphabeta(int depth, int alpha, int beta, int side) {
    ChessMove moves[CH_MAXMOVES];
    int n, i, best, cap, old, v;
    if (depth == 0) return chess_eval();
    n = chess_gen_legal(side, moves, CH_MAXMOVES);
    if (n == 0) {
        if (chess_in_check(side))
            return (side == 2) ? -10000 + (2 - depth) : 10000 - (2 - depth);
        return 0;
    }
    if (side == 2) { /* black maximises */
        best = -100000;
        for (i = 0; i < n; i++) {
            chess_apply(moves[i], &cap, &old);
            v = chess_alphabeta(depth - 1, alpha, beta, 1);
            chess_undo(moves[i], cap, old);
            if (v > best) best = v;
            if (v > alpha) alpha = v;
            if (beta <= alpha) break;
        }
        return best;
    } else {
        best = 100000;
        for (i = 0; i < n; i++) {
            chess_apply(moves[i], &cap, &old);
            v = chess_alphabeta(depth - 1, alpha, beta, 2);
            chess_undo(moves[i], cap, old);
            if (v < best) best = v;
            if (v < beta) beta = v;
            if (beta <= alpha) break;
        }
        return best;
    }
}

static int chess_pick_ai(ChessMove *bestm) {
    ChessMove moves[CH_MAXMOVES];
    int n = chess_gen_legal(2, moves, CH_MAXMOVES);
    int i, best = -100000, v, cap, old, found = 0;
    if (!n) return 0;
    for (i = 0; i < n; i++) {
        chess_apply(moves[i], &cap, &old);
        v = chess_alphabeta(1, -100000, 100000, 1); /* 2-ply: this move + reply */
        chess_undo(moves[i], cap, old);
        if (!found || v > best) { best = v; *bestm = moves[i]; found = 1; }
    }
    return found;
}

static void chess_update_status(void) {
    ChessMove tmp[CH_MAXMOVES];
    int side = chess_turn;
    int n = chess_gen_legal(side, tmp, CH_MAXMOVES);
    int chk = chess_in_check(side);
    if (n == 0) {
        if (chk) chess_status = (side == 1) ? 3 : 2; /* white to move & mate => lose */
        else chess_status = 4;
        return;
    }
    chess_status = chk ? 1 : 0;
}

static void chess_do_move(ChessMove m) {
    int cap, old;
    chess_apply(m, &cap, &old);
    chess_sel_r = chess_sel_c = -1;
    chess_clear_marks();
    chess_turn = (chess_turn == 1) ? 2 : 1;
    chess_update_status();
}

static void chess_fill_marks(int r, int c) {
    ChessMove moves[CH_MAXMOVES];
    int n, i;
    chess_clear_marks();
    if (r < 0) return;
    n = chess_gen_legal(1, moves, CH_MAXMOVES);
    for (i = 0; i < n; i++)
        if (moves[i].r0 == r && moves[i].c0 == c)
            chess_marks[moves[i].r1][moves[i].c1] = 1;
}

static char chess_letter(int p) {
    int a = p < 0 ? -p : p;
    if (a == 1) return 'P';
    if (a == 2) return 'N';
    if (a == 3) return 'B';
    if (a == 4) return 'R';
    if (a == 5) return 'Q';
    if (a == 6) return 'K';
    return '?';
}

static void chess_draw_piece(int cx, int cy, int p) {
    char s[2];
    int white = p > 0;
    uint32_t disc = white ? 0xF8FAFCu : 0x1E293Bu;
    uint32_t let = white ? 0x0F172Au : 0xF1F5F9u;
    aadisc(cx, cy, 18, disc, 255);
    rstroke(cx - 18, cy - 18, 36, 36, 18, white ? 0x94A3B8u : 0x64748Bu, 200);
    s[0] = chess_letter(p); s[1] = 0;
    ftc(cx, cy - F_UIB.h / 2, s, let, &F_UIB);
}

static void chess_board_origin(int *ox, int *oy) {
    *ox = (520 - 8 * CH_SQ) / 2;
    *oy = 58;
}

static void chess_draw(int x, int y, int w, int h) {
    int ox, oy, r, c;
    const char *status;

    (void)h;
    chess_board_origin(&ox, &oy);

    rrect(x + 16, y + 10, w - 32, 36, 12, C_PANEL, 230);
    ftext(x + 28, y + 18, "Chess", C_TXT, &F_UIB);
    button(x + w - 16 - 100, y + 14, 88, 28, "New game", 1);

    for (r = 0; r < 8; r++) {
        for (c = 0; c < 8; c++) {
            int sx = x + ox + c * CH_SQ;
            int sy = y + oy + r * CH_SQ;
            uint32_t bg = ((r + c) & 1) ? 0xA47C55u : 0xE7D7B8u;
            fill(sx, sy, CH_SQ, CH_SQ, bg);
            if (chess_sel_r == r && chess_sel_c == c)
                shade(sx, sy, CH_SQ, CH_SQ, ACC, 90);
            if (chess_marks[r][c]) {
                if (chess_board[r][c])
                    rstroke(sx + 4, sy + 4, CH_SQ - 8, CH_SQ - 8, 6, ACC, 220);
                else
                    aadisc(sx + CH_SQ / 2, sy + CH_SQ / 2, 7, ACC, 200);
            }
            if (chess_board[r][c])
                chess_draw_piece(sx + CH_SQ / 2, sy + CH_SQ / 2, chess_board[r][c]);
        }
    }
    rstroke(x + ox - 1, y + oy - 1, 8 * CH_SQ + 2, 8 * CH_SQ + 2, 4, 0x334155, 200);

    if (chess_status == 2) status = "Checkmate - you win!";
    else if (chess_status == 3) status = "Checkmate - you lose";
    else if (chess_status == 4) status = "Stalemate";
    else if (chess_think > 0) status = "AI thinking...";
    else if (chess_status == 1) status = "Check!";
    else status = "Your move";
    ftc(x + w / 2, y + oy + 8 * CH_SQ + 14, status, C_TXT, &F_UI);
}

static void chess_play_ai(void) {
    ChessMove m;
    if (chess_status >= 2) return;
    if (!chess_pick_ai(&m)) {
        chess_update_status();
        return;
    }
    chess_ai_from_r = m.r0; chess_ai_from_c = m.c0;
    chess_ai_to_r = m.r1; chess_ai_to_c = m.c1;
    chess_do_move(m);
}

static void chess_mouse(int lx, int ly, int kind) {
    int ox, oy, r, c, p;
    ChessMove moves[CH_MAXMOVES];
    int n, i;

    if (kind != 1) return;
    if (inr(lx, ly, 520 - 16 - 100, 14, 88, 28)) { chess_setup(); return; }
    if (chess_status >= 2 || chess_think > 0 || chess_turn != 1) return;

    chess_board_origin(&ox, &oy);
    if (!inr(lx, ly, ox, oy, 8 * CH_SQ, 8 * CH_SQ)) return;
    c = (lx - ox) / CH_SQ;
    r = (ly - oy) / CH_SQ;
    if (!chess_on(r, c)) return;

    if (chess_sel_r >= 0 && chess_marks[r][c]) {
        n = chess_gen_legal(1, moves, CH_MAXMOVES);
        for (i = 0; i < n; i++) {
            if (moves[i].r0 == chess_sel_r && moves[i].c0 == chess_sel_c &&
                moves[i].r1 == r && moves[i].c1 == c) {
                chess_do_move(moves[i]);
                if (chess_status < 2) chess_think = 30;
                return;
            }
        }
    }

    p = chess_board[r][c];
    if (chess_color(p) == 1) {
        chess_sel_r = r;
        chess_sel_c = c;
        chess_fill_marks(r, c);
    } else {
        chess_sel_r = chess_sel_c = -1;
        chess_clear_marks();
    }
}

static void chess_key(char c) {
    if (c == 'n' || c == 'N') chess_setup();
}

static void chess_tick(void) {
    if (chess_think > 0) {
        chess_think--;
        if (chess_think == 0) chess_play_ai();
    }
}

/* ================================================================== sudoku */
static char sudoku_grid[81];
static char sudoku_given[81];
static char sudoku_sol[81];
static int sudoku_sel; /* 0..80 or -1 */
static int sudoku_msg; /* 0 none, 1 solved, 2 wrong count stored in sudoku_wrong */
static int sudoku_wrong;
static int sudoku_level; /* 0 easy 1 med 2 hard */

static const char *sudoku_puzzles[3] = {
    /* easy */
    "530070000600195000098000060800060003400803001700020006060000280000419005000080079",
    /* medium */
    "000260701680070090190004500820100040004602900050003028009300074040050036703018000",
    /* hard */
    "800000000003600000070090200050007000000045700000100030001000068008500010090000400"
};

static const char *sudoku_sols[3] = {
    "534678912672195348198342567859761423426853791713924856961537284287419635345286179",
    "435269781682571493197834562826195347374682915951743628519326874248957136763418259",
    "812753649943682175675491283154237896369845721287169534521974368438526917796318452"
};

static void sudoku_load(int level) {
    int i;
    if (level < 0) level = 0;
    if (level > 2) level = 2;
    sudoku_level = level;
    for (i = 0; i < 81; i++) {
        sudoku_grid[i] = sudoku_puzzles[level][i];
        sudoku_given[i] = (sudoku_puzzles[level][i] != '0') ? 1 : 0;
        sudoku_sol[i] = sudoku_sols[level][i];
    }
    sudoku_sel = -1;
    sudoku_msg = 0;
    sudoku_wrong = 0;
}

static void sudoku_open(void) { sudoku_load(0); }

static int sudoku_conflict(int idx) {
    int r = idx / 9, c = idx % 9, i, j, v;
    char ch = sudoku_grid[idx];
    if (ch == '0') return 0;
    v = ch;
    for (i = 0; i < 9; i++) {
        if (i != c && sudoku_grid[r * 9 + i] == v) return 1;
        if (i != r && sudoku_grid[i * 9 + c] == v) return 1;
    }
    {
        int br = (r / 3) * 3, bc = (c / 3) * 3;
        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++) {
                int t = (br + i) * 9 + (bc + j);
                if (t != idx && sudoku_grid[t] == v) return 1;
            }
    }
    return 0;
}

static void sudoku_check(void) {
    int i, wrong = 0, empty = 0;
    for (i = 0; i < 81; i++) {
        if (sudoku_grid[i] == '0') empty++;
        else if (sudoku_grid[i] != sudoku_sol[i]) wrong++;
    }
    if (!empty && !wrong) {
        sudoku_msg = 1;
        sudoku_wrong = 0;
    } else {
        sudoku_msg = 2;
        sudoku_wrong = wrong + empty;
    }
}

static void sudoku_geom(int *gx, int *gy, int *cell) {
    *cell = 40;
    *gx = (420 - 9 * 40) / 2;
    *gy = 64;
}

static void sudoku_draw(int x, int y, int w, int h) {
    int gx, gy, cell, r, c, i;
    int sr = -1, sc = -1;
    char buf[32], nbuf[12];

    (void)h;
    sudoku_geom(&gx, &gy, &cell);

    rrect(x + 12, y + 10, w - 24, 40, 12, C_PANEL, 230);
    ftext(x + 24, y + 20, "Sudoku", C_TXT, &F_UIB);
    button(x + 110, y + 16, 64, 28, "Easy", sudoku_level == 0 ? 1 : 0);
    button(x + 180, y + 16, 72, 28, "Medium", sudoku_level == 1 ? 1 : 0);
    button(x + 258, y + 16, 64, 28, "Hard", sudoku_level == 2 ? 1 : 0);
    button(x + w - 12 - 72, y + 16, 64, 28, "Check", 1);

    if (sudoku_sel >= 0) { sr = sudoku_sel / 9; sc = sudoku_sel % 9; }

    rrect(x + gx - 8, y + gy - 8, 9 * cell + 16, 9 * cell + 16, 12, C_PANEL, 230);

    for (r = 0; r < 9; r++) {
        for (c = 0; c < 9; c++) {
            int sx = x + gx + c * cell;
            int sy = y + gy + r * cell;
            int idx = r * 9 + c;
            uint32_t bg = 0x121826;
            char s[2];
            if (sr >= 0 && (r == sr || c == sc || (r / 3 == sr / 3 && c / 3 == sc / 3)))
                bg = 0x1A2740;
            if (idx == sudoku_sel) bg = blend(bg, ACC, 70);
            fill(sx + 1, sy + 1, cell - 1, cell - 1, bg);
            if (sudoku_grid[idx] != '0') {
                uint32_t col = sudoku_given[idx] ? C_TXT : ACC;
                if (sudoku_conflict(idx)) col = 0xEF4444;
                s[0] = sudoku_grid[idx]; s[1] = 0;
                ftc(sx + cell / 2, sy + (cell - F_TITLE.h) / 2, s,
                    col, sudoku_given[idx] ? &F_UIB : &F_TITLE);
            }
        }
    }

    /* grid lines */
    for (i = 0; i <= 9; i++) {
        int thick = (i % 3 == 0) ? 2 : 1;
        uint32_t col = (i % 3 == 0) ? 0x64748Bu : 0x334155u;
        fill(x + gx, y + gy + i * cell, 9 * cell + 1, thick, col);
        fill(x + gx + i * cell, y + gy, thick, 9 * cell + 1, col);
    }

    if (sudoku_msg == 1) {
        ftc(x + w / 2, y + gy + 9 * cell + 18, "Solved!", ACC, &F_UIB);
    } else if (sudoku_msg == 2) {
        scpy(buf, "Wrong: ", 32);
        num_str((uint32_t)sudoku_wrong, nbuf);
        scat(buf, nbuf);
        ftc(x + w / 2, y + gy + 9 * cell + 18, buf, 0xF87171, &F_UI);
    } else {
        ftc(x + w / 2, y + gy + 9 * cell + 18, "Click a cell, type 1-9", C_DIM, &F_SM);
    }
}

static void sudoku_mouse(int lx, int ly, int kind) {
    int gx, gy, cell, r, c;
    if (kind != 1) return;

    if (inr(lx, ly, 110, 16, 64, 28)) { sudoku_load(0); return; }
    if (inr(lx, ly, 180, 16, 72, 28)) { sudoku_load(1); return; }
    if (inr(lx, ly, 258, 16, 64, 28)) { sudoku_load(2); return; }
    if (inr(lx, ly, 420 - 12 - 72, 16, 64, 28)) { sudoku_check(); return; }

    sudoku_geom(&gx, &gy, &cell);
    if (!inr(lx, ly, gx, gy, 9 * cell, 9 * cell)) return;
    c = (lx - gx) / cell;
    r = (ly - gy) / cell;
    if (r < 0 || r > 8 || c < 0 || c > 8) return;
    sudoku_sel = r * 9 + c;
    sudoku_msg = 0;
}

static void sudoku_key(char c) {
    int r, col;
    if (sudoku_sel < 0) return;
    if (sudoku_given[sudoku_sel]) {
        /* still allow arrows */
    } else {
        if (c >= '1' && c <= '9') {
            sudoku_grid[sudoku_sel] = c;
            sudoku_msg = 0;
        } else if (c == '0' || c == '\b') {
            sudoku_grid[sudoku_sel] = '0';
            sudoku_msg = 0;
        }
    }
    r = sudoku_sel / 9;
    col = sudoku_sel % 9;
    if (c == K_LEFT && col > 0) sudoku_sel--;
    else if (c == K_RIGHT && col < 8) sudoku_sel++;
    else if (c == K_UP && r > 0) sudoku_sel -= 9;
    else if (c == K_DOWN && r < 8) sudoku_sel += 9;
}

static void sudoku_tick(void) { }
