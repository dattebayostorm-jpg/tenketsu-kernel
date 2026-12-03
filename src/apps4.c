/* Tenketsu OS — To Do, Sheets, Assistant, Tips (included into kernel). */

/* ================================================================== todo */
#define TODO_LISTS 3
#define TODO_MAX 20
#define TODO_TEXT 60

static char todo_text[TODO_LISTS][TODO_MAX][TODO_TEXT];
static int todo_done[TODO_LISTS][TODO_MAX];
static int todo_star[TODO_LISTS][TODO_MAX];
static int todo_n[TODO_LISTS];
static int todo_tab;
static int todo_focus; /* 1 = input focused */
static char todo_input[TODO_TEXT];
static int todo_in_n;
static int todo_scroll;

static const char *const todo_tabs[TODO_LISTS] = { "My Day", "Important", "Planned" };

static void todo_save(void) {
    char buf[FMAX];
    int p = 0, L, i;
    buf[0] = 0;
    for (L = 0; L < TODO_LISTS; L++) {
        if (L == 0) { scpy(buf, "[My Day]\n", FMAX); }
        else if (L == 1) { scat(buf, "[Important]\n"); }
        else { scat(buf, "[Planned]\n"); }
        p = (int)kstrlen(buf);
        for (i = 0; i < todo_n[L]; i++) {
            if (p + TODO_TEXT + 8 >= FMAX) break;
            buf[p++] = '[';
            buf[p++] = todo_done[L][i] ? 'x' : ' ';
            buf[p++] = ']';
            if (todo_star[L][i]) buf[p++] = '*';
            buf[p++] = ' ';
            {
                int k = 0;
                while (todo_text[L][i][k] && p < FMAX - 2) {
                    buf[p++] = todo_text[L][i][k++];
                }
            }
            buf[p++] = '\n';
            buf[p] = 0;
        }
    }
    fs_write(fs_create("todo.txt"), buf, (int)kstrlen(buf));
}

static void todo_add_line(int list, int done, int star, const char *s) {
    int n, k = 0;
    if (list < 0 || list >= TODO_LISTS) return;
    if (todo_n[list] >= TODO_MAX) return;
    while (*s == ' ') s++;
    if (!*s) return;
    n = todo_n[list];
    todo_done[list][n] = done ? 1 : 0;
    todo_star[list][n] = star ? 1 : 0;
    while (s[k] && k < TODO_TEXT - 1) {
        todo_text[list][n][k] = s[k];
        k++;
    }
    todo_text[list][n][k] = 0;
    todo_n[list]++;
}

static void todo_load(void) {
    int fi, i, list, done, star;
    const char *d;
    char line[96];
    int lp;

    for (i = 0; i < TODO_LISTS; i++) todo_n[i] = 0;
    fi = fs_find("todo.txt");
    if (fi < 0) return;
    d = FS[fi].data;
    list = 0;
    i = 0;
    while (d[i]) {
        lp = 0;
        while (d[i] && d[i] != '\n' && lp < 94) line[lp++] = d[i++];
        line[lp] = 0;
        if (d[i] == '\n') i++;
        if (!line[0]) continue;
        if (line[0] == '[' && line[1] != ' ' && line[1] != 'x' && line[1] != 'X') {
            if (kstarts(line, "[My Day]")) list = 0;
            else if (kstarts(line, "[Important]")) list = 1;
            else if (kstarts(line, "[Planned]")) list = 2;
            continue;
        }
        done = 0;
        star = 0;
        if (line[0] == '[' && (line[1] == 'x' || line[1] == 'X' || line[1] == ' ') && line[2] == ']') {
            done = (line[1] == 'x' || line[1] == 'X');
            {
                const char *s = line + 3;
                if (*s == '*') { star = 1; s++; }
                todo_add_line(list, done, star, s);
            }
        } else if (line[0] == '-' && line[1] == ' ') {
            todo_add_line(0, 0, 0, line + 2);
        } else {
            todo_add_line(list, 0, 0, line);
        }
    }
}

static void todo_open(void) {
    todo_tab = 0;
    todo_focus = 1;
    todo_input[0] = 0;
    todo_in_n = 0;
    todo_scroll = 0;
    todo_load();
}

static void todo_counts(int *done, int *total) {
    int i, d = 0;
    for (i = 0; i < todo_n[todo_tab]; i++) if (todo_done[todo_tab][i]) d++;
    *done = d;
    *total = todo_n[todo_tab];
}

static void todo_draw_star(int cx, int cy, int on) {
    uint32_t c = on ? 0xFBBF24 : C_FAINT;
    aadisc(cx, cy, on ? 5 : 4, c, on ? 255 : 180);
    if (on) aadisc(cx, cy, 2, 0xFEF3C7, 255);
}

static void todo_draw(int x, int y, int w, int h) {
    int pad = 16;
    int i, tw, tx, row_y, done_n, tot;
    char cnt[40], a[8], b[8];
    int list_top, row_h = 36;
    int max_vis;

    /* header */
    ftext(x + pad, y + 12, "To Do", C_TXT, &F_TITLE);

    todo_counts(&done_n, &tot);
    num_str((uint32_t)done_n, a);
    num_str((uint32_t)tot, b);
    scpy(cnt, a, 40);
    scat(cnt, " of ");
    scat(cnt, b);
    scat(cnt, " done");
    ftr(x + w - pad, y + 18, cnt, C_DIM, &F_SM);

    /* tabs */
    tx = x + pad;
    for (i = 0; i < TODO_LISTS; i++) {
        tw = ftw(todo_tabs[i], &F_UIB) + 24;
        if (i == todo_tab) {
            rrect(tx, y + 48, tw, 28, 10, ACC, 230);
            ftc(tx + tw / 2, y + 54, todo_tabs[i], C_TXT, &F_UIB);
        } else {
            rrect(tx, y + 48, tw, 28, 10, C_PANEL, 200);
            ftc(tx + tw / 2, y + 54, todo_tabs[i], C_DIM, &F_UI);
        }
        tx += tw + 8;
    }

    /* input */
    rrect(x + pad, y + 88, w - 2 * pad, 34, 10, C_PANEL, 230);
    if (todo_focus) rstroke(x + pad, y + 88, w - 2 * pad, 34, 10, ACC, 200);
    if (todo_in_n)
        ftext(x + pad + 12, y + 96, todo_input, C_TXT, &F_UI);
    else
        ftext(x + pad + 12, y + 96, "Add a task", C_FAINT, &F_UI);

    /* tasks */
    list_top = 134;
    max_vis = (h - list_top - 12) / row_h;
    if (todo_scroll > todo_n[todo_tab] - max_vis) {
        todo_scroll = todo_n[todo_tab] - max_vis;
        if (todo_scroll < 0) todo_scroll = 0;
    }
    row_y = y + list_top;
    for (i = todo_scroll; i < todo_n[todo_tab] && i < todo_scroll + max_vis; i++) {
        int ry = row_y + (i - todo_scroll) * row_h;
        uint32_t tc = todo_done[todo_tab][i] ? C_DIM : C_TXT;
        rrect(x + pad, ry, w - 2 * pad, row_h - 6, 10, C_PANEL, 220);
        /* checkbox */
        rstroke(x + pad + 12, ry + 8, 16, 16, 8, todo_done[todo_tab][i] ? ACC : C_FAINT, 255);
        if (todo_done[todo_tab][i])
            aadisc(x + pad + 20, ry + 16, 5, ACC, 255);
        ftext(x + pad + 40, ry + 8, todo_text[todo_tab][i], tc, &F_UI);
        if (todo_done[todo_tab][i]) {
            int tw2 = ftw(todo_text[todo_tab][i], &F_UI);
            tline(x + pad + 40, ry + 16, x + pad + 40 + tw2, ry + 16, 1, C_DIM);
        }
        todo_draw_star(x + w - pad - 40, ry + 14, todo_star[todo_tab][i]);
        ftext(x + w - pad - 18, ry + 8, "x", C_FAINT, &F_UI);
    }

    if (todo_n[todo_tab] == 0)
        ftc(x + w / 2, y + h / 2, "No tasks yet", C_DIM, &F_UI);
}

static void todo_add(void) {
    if (!todo_in_n) return;
    if (todo_n[todo_tab] >= TODO_MAX) return;
    {
        int n = todo_n[todo_tab];
        scpy(todo_text[todo_tab][n], todo_input, TODO_TEXT);
        todo_done[todo_tab][n] = 0;
        todo_star[todo_tab][n] = (todo_tab == 1) ? 1 : 0;
        todo_n[todo_tab]++;
    }
    todo_input[0] = 0;
    todo_in_n = 0;
    todo_save();
}

static void todo_delete(int idx) {
    int i, L = todo_tab;
    if (idx < 0 || idx >= todo_n[L]) return;
    for (i = idx; i < todo_n[L] - 1; i++) {
        scpy(todo_text[L][i], todo_text[L][i + 1], TODO_TEXT);
        todo_done[L][i] = todo_done[L][i + 1];
        todo_star[L][i] = todo_star[L][i + 1];
    }
    todo_n[L]--;
    todo_save();
}

static void todo_mouse(int lx, int ly, int kind) {
    int pad = 16, i, tx, tw;
    int list_top = 134, row_h = 36, max_vis;
    if (kind != 1) return;

    /* tabs */
    tx = pad;
    for (i = 0; i < TODO_LISTS; i++) {
        tw = ftw(todo_tabs[i], &F_UIB) + 24;
        if (inr(lx, ly, tx, 48, tw, 28)) {
            todo_tab = i;
            todo_scroll = 0;
            return;
        }
        tx += tw + 8;
    }

    if (inr(lx, ly, pad, 88, 460 - 2 * pad, 34)) {
        todo_focus = 1;
        return;
    }
    todo_focus = 0;

    max_vis = (440 - list_top - 12) / row_h;
    for (i = todo_scroll; i < todo_n[todo_tab] && i < todo_scroll + max_vis; i++) {
        int ry = list_top + (i - todo_scroll) * row_h;
        int row_w = 460 - 2 * pad;
        if (!inr(lx, ly, pad, ry, row_w, row_h - 6)) continue;
        if (inr(lx, ly, pad + 8, ry + 4, 24, 24)) {
            todo_done[todo_tab][i] = !todo_done[todo_tab][i];
            todo_save();
            return;
        }
        if (inr(lx, ly, 460 - pad - 52, ry + 2, 24, 24)) {
            todo_star[todo_tab][i] = !todo_star[todo_tab][i];
            todo_save();
            return;
        }
        if (inr(lx, ly, 460 - pad - 24, ry + 2, 20, 24)) {
            todo_delete(i);
            return;
        }
    }
}

static void todo_key(char c) {
    if (c == K_UP) {
        if (todo_scroll > 0) todo_scroll--;
        return;
    }
    if (c == K_DOWN) {
        todo_scroll++;
        return;
    }
    if (!todo_focus) {
        if (c >= 32 && c < 127) {
            todo_focus = 1;
        } else return;
    }
    if (c == '\n') { todo_add(); return; }
    if (c == '\b') {
        if (todo_in_n > 0) {
            todo_in_n--;
            todo_input[todo_in_n] = 0;
        }
        return;
    }
    if (c >= 32 && c < 127 && todo_in_n < TODO_TEXT - 1) {
        todo_input[todo_in_n++] = c;
        todo_input[todo_in_n] = 0;
    }
}

static void todo_tick(void) { }

/* ================================================================== sheets */
#define SH_COLS 8
#define SH_ROWS 16
#define SH_CW 76
#define SH_RH 22
#define SH_CELL 72

static char sheets_cell[SH_ROWS][SH_COLS][SH_CELL];
static int sheets_sel_r, sheets_sel_c;
static char sheets_edit[SH_CELL];
static int sheets_edit_n;
static int sheets_editing;
static int sheets_err;      /* 1 #ERR, 2 #DIV/0 */
static int sheets_depth;
static int sheets_vis[SH_ROWS][SH_COLS];
static const char *sheets_p;
static int sheets_cache_ok[SH_ROWS][SH_COLS];
static int sheets_cache_val[SH_ROWS][SH_COLS];
static int sheets_cache_err[SH_ROWS][SH_COLS];

static void sheets_open(void) {
    int r, c;
    for (r = 0; r < SH_ROWS; r++)
        for (c = 0; c < SH_COLS; c++)
            sheets_cell[r][c][0] = 0;
    sheets_sel_r = 0;
    sheets_sel_c = 0;
    sheets_edit[0] = 0;
    sheets_edit_n = 0;
    sheets_editing = 0;
}

static void sheets_skip(void) {
    while (*sheets_p == ' ') sheets_p++;
}

static int sheets_eval_cell(int r, int c);

static int sheets_parse_expr(void);

static int sheets_parse_cellref(int *rr, int *cc) {
    int col, row = 0;
    sheets_skip();
    if (*sheets_p >= 'A' && *sheets_p <= 'H') col = *sheets_p - 'A';
    else if (*sheets_p >= 'a' && *sheets_p <= 'h') col = *sheets_p - 'a';
    else return 0;
    sheets_p++;
    if (*sheets_p < '1' || *sheets_p > '9') return 0;
    while (*sheets_p >= '0' && *sheets_p <= '9') {
        row = row * 10 + (*sheets_p - '0');
        sheets_p++;
    }
    if (row < 1 || row > SH_ROWS) return 0;
    *rr = row - 1;
    *cc = col;
    return 1;
}

static int sheets_parse_number(void) {
    int neg = 0, v = 0, any = 0;
    sheets_skip();
    if (*sheets_p == '-') { neg = 1; sheets_p++; }
    while (*sheets_p >= '0' && *sheets_p <= '9') {
        any = 1;
        v = v * 10 + (*sheets_p - '0');
        sheets_p++;
    }
    if (!any) { sheets_err = 1; return 0; }
    return neg ? -v : v;
}

static int sheets_is_alpha(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static int sheets_kw(const char *s) {
    int i = 0;
    sheets_skip();
    while (s[i]) {
        char a = sheets_p[i], b = s[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 32);
        if (b >= 'a' && b <= 'z') b = (char)(b - 32);
        if (a != b) return 0;
        i++;
    }
    if (sheets_is_alpha(sheets_p[i])) return 0;
    sheets_p += i;
    return 1;
}

static int sheets_range_fn(int kind) {
    /* 0 SUM 1 AVG 2 MIN 3 MAX */
    int r1, c1, r2, c2, r, c, sum = 0, cnt = 0, mn = 0, mx = 0, first = 1;
    sheets_skip();
    if (*sheets_p != '(') { sheets_err = 1; return 0; }
    sheets_p++;
    if (!sheets_parse_cellref(&r1, &c1)) { sheets_err = 1; return 0; }
    sheets_skip();
    if (*sheets_p != ':') { sheets_err = 1; return 0; }
    sheets_p++;
    if (!sheets_parse_cellref(&r2, &c2)) { sheets_err = 1; return 0; }
    sheets_skip();
    if (*sheets_p != ')') { sheets_err = 1; return 0; }
    sheets_p++;
    if (r1 > r2) { int t = r1; r1 = r2; r2 = t; }
    if (c1 > c2) { int t = c1; c1 = c2; c2 = t; }
    for (r = r1; r <= r2; r++) {
        for (c = c1; c <= c2; c++) {
            int v = sheets_eval_cell(r, c);
            if (sheets_err) return 0;
            sum += v;
            cnt++;
            if (first) { mn = mx = v; first = 0; }
            else {
                if (v < mn) mn = v;
                if (v > mx) mx = v;
            }
        }
    }
    if (kind == 0) return sum;
    if (kind == 1) {
        if (!cnt) { sheets_err = 1; return 0; }
        return sum / cnt;
    }
    if (kind == 2) return mn;
    return mx;
}

static int sheets_parse_primary(void) {
    int r, c, v;
    sheets_skip();
    if (*sheets_p == '(') {
        sheets_p++;
        v = sheets_parse_expr();
        sheets_skip();
        if (*sheets_p != ')') { sheets_err = 1; return 0; }
        sheets_p++;
        return v;
    }
    if (sheets_kw("SUM")) return sheets_range_fn(0);
    if (sheets_kw("AVG")) return sheets_range_fn(1);
    if (sheets_kw("MIN")) return sheets_range_fn(2);
    if (sheets_kw("MAX")) return sheets_range_fn(3);
    if ((*sheets_p >= 'A' && *sheets_p <= 'H') || (*sheets_p >= 'a' && *sheets_p <= 'h')) {
        const char *save = sheets_p;
        if (sheets_parse_cellref(&r, &c))
            return sheets_eval_cell(r, c);
        sheets_p = save;
    }
    if (*sheets_p == '-' || (*sheets_p >= '0' && *sheets_p <= '9'))
        return sheets_parse_number();
    sheets_err = 1;
    return 0;
}

static int sheets_parse_term(void) {
    int v = sheets_parse_primary();
    for (;;) {
        int rhs;
        sheets_skip();
        if (*sheets_p == '*') {
            sheets_p++;
            rhs = sheets_parse_primary();
            if (sheets_err) return 0;
            v *= rhs;
        } else if (*sheets_p == '/') {
            sheets_p++;
            rhs = sheets_parse_primary();
            if (sheets_err) return 0;
            if (rhs == 0) { sheets_err = 2; return 0; }
            v /= rhs;
        } else break;
    }
    return v;
}

static int sheets_parse_expr(void) {
    int v = sheets_parse_term();
    for (;;) {
        int rhs;
        sheets_skip();
        if (*sheets_p == '+') {
            sheets_p++;
            rhs = sheets_parse_term();
            if (sheets_err) return 0;
            v += rhs;
        } else if (*sheets_p == '-') {
            sheets_p++;
            rhs = sheets_parse_term();
            if (sheets_err) return 0;
            v -= rhs;
        } else break;
    }
    return v;
}

static int sheets_is_number_str(const char *s, int *out) {
    int neg = 0, v = 0, any = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { any = 1; v = v * 10 + (*s - '0'); s++; }
    while (*s == ' ') s++;
    if (!any || *s) return 0;
    *out = neg ? -v : v;
    return 1;
}

static int sheets_eval_cell(int r, int c) {
    const char *s;
    int v;
    if (r < 0 || r >= SH_ROWS || c < 0 || c >= SH_COLS) { sheets_err = 1; return 0; }
    if (sheets_cache_ok[r][c]) {
        if (sheets_cache_err[r][c]) sheets_err = sheets_cache_err[r][c];
        return sheets_cache_val[r][c];
    }
    if (sheets_vis[r][c]) { sheets_err = 1; return 0; }
    sheets_depth++;
    if (sheets_depth > 20) { sheets_err = 1; sheets_depth--; return 0; }
    sheets_vis[r][c] = 1;
    sheets_err = 0;
    s = sheets_cell[r][c];
    while (*s == ' ') s++;
    if (!*s) {
        v = 0;
    } else if (*s == '=') {
        sheets_p = s + 1;
        v = sheets_parse_expr();
        sheets_skip();
        if (!sheets_err && *sheets_p) sheets_err = 1;
    } else if (sheets_is_number_str(s, &v)) {
        /* number */
    } else {
        sheets_err = 1;
        v = 0;
    }
    sheets_cache_ok[r][c] = 1;
    sheets_cache_val[r][c] = v;
    sheets_cache_err[r][c] = sheets_err;
    sheets_vis[r][c] = 0;
    sheets_depth--;
    return v;
}

static void sheets_recalc(void) {
    int r, c;
    for (r = 0; r < SH_ROWS; r++)
        for (c = 0; c < SH_COLS; c++) {
            sheets_cache_ok[r][c] = 0;
            sheets_vis[r][c] = 0;
            sheets_cache_err[r][c] = 0;
        }
}

static void sheets_fmt_val(int r, int c, char *out, int *is_num) {
    const char *s = sheets_cell[r][c];
    int v;
    *is_num = 0;
    out[0] = 0;
    while (*s == ' ') s++;
    if (!*s) return;
    if (*s == '=') {
        sheets_depth = 0;
        sheets_err = 0;
        v = sheets_eval_cell(r, c);
        if (sheets_err == 2) { scpy(out, "#DIV/0", 16); return; }
        if (sheets_err) { scpy(out, "#ERR", 16); return; }
        *is_num = 1;
        if (v < 0) {
            out[0] = '-';
            num_str((uint32_t)(-v), out + 1);
        } else num_str((uint32_t)v, out);
        return;
    }
    if (sheets_is_number_str(s, &v)) {
        *is_num = 1;
        if (v < 0) {
            out[0] = '-';
            num_str((uint32_t)(-v), out + 1);
        } else num_str((uint32_t)v, out);
        return;
    }
    scpy(out, sheets_cell[r][c], 32);
}

static void sheets_load_edit(void) {
    scpy(sheets_edit, sheets_cell[sheets_sel_r][sheets_sel_c], SH_CELL);
    sheets_edit_n = (int)kstrlen(sheets_edit);
    sheets_editing = 0;
}

static void sheets_commit(void) {
    scpy(sheets_cell[sheets_sel_r][sheets_sel_c], sheets_edit, SH_CELL);
    sheets_editing = 0;
    sheets_recalc();
}

static void sheets_ref_str(char *out, int r, int c) {
    out[0] = (char)('A' + c);
    num_str((uint32_t)(r + 1), out + 1);
}

static void sheets_draw(int x, int y, int w, int h) {
    int pad = 12;
    int grid_x, grid_y, r, c;
    int hdr = 28;
    char ref[8], show[40];
    int is_num;
    int ox = 28; /* row header width */

    (void)h;
    /* formula bar */
    rrect(x + pad, y + 8, w - 2 * pad, 32, 10, C_PANEL, 230);
    sheets_ref_str(ref, sheets_sel_r, sheets_sel_c);
    ftext(x + pad + 10, y + 15, ref, ACC, &F_UIB);
    ftext(x + pad + 44, y + 15, sheets_editing || sheets_edit_n ? sheets_edit : sheets_cell[sheets_sel_r][sheets_sel_c], C_TXT, &F_MONO);

    grid_x = x + pad;
    grid_y = y + 48;

    /* corner */
    rrect(grid_x, grid_y, ox, hdr, 6, 0x0E1424, 255);
    /* col headers */
    for (c = 0; c < SH_COLS; c++) {
        char lab[2] = { (char)('A' + c), 0 };
        int cx = grid_x + ox + c * SH_CW;
        rrect(cx, grid_y, SH_CW - 1, hdr, 4, 0x0E1424, 255);
        ftc(cx + SH_CW / 2, grid_y + 6, lab, C_DIM, &F_SM);
    }
    /* rows */
    for (r = 0; r < SH_ROWS; r++) {
        char rn[8];
        int cy = grid_y + hdr + r * SH_RH;
        num_str((uint32_t)(r + 1), rn);
        rrect(grid_x, cy, ox, SH_RH - 1, 4, 0x0E1424, 255);
        ftc(grid_x + ox / 2, cy + 3, rn, C_DIM, &F_SM);
        for (c = 0; c < SH_COLS; c++) {
            int cx = grid_x + ox + c * SH_CW;
            uint32_t bg = ((r + c) & 1) ? 0x152036 : C_PANEL;
            rrect(cx, cy, SH_CW - 1, SH_RH - 1, 3, bg, 240);
            sheets_fmt_val(r, c, show, &is_num);
            if (show[0]) {
                if (is_num) ftr(cx + SH_CW - 6, cy + 3, show, C_TXT, &F_SM);
                else ftext(cx + 4, cy + 3, show, C_TXT, &F_SM);
            }
            if (r == sheets_sel_r && c == sheets_sel_c)
                rstroke(cx, cy, SH_CW - 1, SH_RH - 1, 3, ACC, 255);
        }
    }
}

static void sheets_move(int dr, int dc) {
    if (sheets_editing) sheets_commit();
    sheets_sel_r += dr;
    sheets_sel_c += dc;
    if (sheets_sel_r < 0) sheets_sel_r = 0;
    if (sheets_sel_r >= SH_ROWS) sheets_sel_r = SH_ROWS - 1;
    if (sheets_sel_c < 0) sheets_sel_c = 0;
    if (sheets_sel_c >= SH_COLS) sheets_sel_c = SH_COLS - 1;
    sheets_load_edit();
}

static void sheets_mouse(int lx, int ly, int kind) {
    int pad = 12, ox = 28, hdr = 28;
    int grid_x = pad, grid_y = 48;
    int c, r;
    if (kind != 1) return;
    if (inr(lx, ly, pad, 8, 660 - 2 * pad, 32)) {
        sheets_editing = 1;
        return;
    }
    c = (lx - grid_x - ox) / SH_CW;
    r = (ly - grid_y - hdr) / SH_RH;
    if (c >= 0 && c < SH_COLS && r >= 0 && r < SH_ROWS &&
        ly >= grid_y + hdr && lx >= grid_x + ox) {
        if (sheets_editing) sheets_commit();
        sheets_sel_r = r;
        sheets_sel_c = c;
        sheets_load_edit();
        sheets_editing = 1;
    }
}

static void sheets_key(char c) {
    if (c == K_LEFT) { sheets_move(0, -1); return; }
    if (c == K_RIGHT) { sheets_move(0, 1); return; }
    if (c == K_UP) { sheets_move(-1, 0); return; }
    if (c == K_DOWN) { sheets_move(1, 0); return; }
    if (c == '\n') {
        sheets_commit();
        sheets_move(1, 0);
        return;
    }
    if (c == 27) {
        sheets_load_edit();
        sheets_editing = 0;
        return;
    }
    if (!sheets_editing) {
        sheets_editing = 1;
        if (c == '\b') {
            sheets_edit[0] = 0;
            sheets_edit_n = 0;
            return;
        }
        if (c >= 32 && c < 127) {
            sheets_edit[0] = c;
            sheets_edit[1] = 0;
            sheets_edit_n = 1;
            return;
        }
    }
    if (c == '\b') {
        if (sheets_edit_n > 0) {
            sheets_edit_n--;
            sheets_edit[sheets_edit_n] = 0;
        }
        return;
    }
    if (c >= 32 && c < 127 && sheets_edit_n < SH_CELL - 1) {
        sheets_edit[sheets_edit_n++] = c;
        sheets_edit[sheets_edit_n] = 0;
    }
}

static void sheets_tick(void) { }

/* ================================================================== assist */
#define ASSIST_MAX 20
#define ASSIST_LEN 140
#define ASSIST_IN 96

static char assist_msg[ASSIST_MAX][ASSIST_LEN];
static int assist_who[ASSIST_MAX]; /* 0 bot, 1 user */
static int assist_n;
static int assist_scroll;
static char assist_in[ASSIST_IN];
static int assist_in_n;
static uint32_t assist_joke_i;

static const char *const assist_jokes[5] = {
    "Why do programmers prefer dark mode? Because light attracts bugs.",
    "A SQL query walks into a bar, walks up to two tables and asks: may I join you?",
    "There are only 10 kinds of people: those who understand binary and those who don't.",
    "I would tell you a UDP joke, but you might not get it.",
    "To understand recursion, you must first understand recursion."
};

static const char *const assist_chips[3] = {
    "Open Paint", "What's the time?", "12 * 34"
};

static void assist_push(int who, const char *s) {
    if (assist_n >= ASSIST_MAX) {
        int i;
        for (i = 1; i < ASSIST_MAX; i++) {
            scpy(assist_msg[i - 1], assist_msg[i], ASSIST_LEN);
            assist_who[i - 1] = assist_who[i];
        }
        assist_n = ASSIST_MAX - 1;
    }
    scpy(assist_msg[assist_n], s, ASSIST_LEN);
    assist_who[assist_n] = who;
    assist_n++;
    assist_scroll = 0;
}

static int assist_ici(char a, char b) {
    if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
    if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
    return a == b;
}

static int assist_ieq(const char *a, const char *b) {
    while (*a && *b) {
        if (!assist_ici(*a, *b)) return 0;
        a++; b++;
    }
    return !*a && !*b;
}

static int assist_istarts(const char *s, const char *p) {
    while (*p) {
        if (!*s || !assist_ici(*s, *p)) return 0;
        s++; p++;
    }
    return 1;
}

static int assist_has(const char *s, const char *w) {
    int i, j;
    for (i = 0; s[i]; i++) {
        for (j = 0; w[j] && s[i + j] && assist_ici(s[i + j], w[j]); j++);
        if (!w[j]) {
            int before = (i == 0) || s[i - 1] == ' ';
            int after = !s[i + j] || s[i + j] == ' ' || s[i + j] == '?' || s[i + j] == '!';
            if (before && after) return 1;
        }
    }
    return 0;
}

static void assist_skip_ws(const char **s) {
    while (**s == ' ') (*s)++;
}

/* tiny integer expression parser for the assistant */
static const char *assist_ep;
static int assist_eerr;

static int assist_parse_expr(void);

static int assist_parse_num(void) {
    int neg = 0, v = 0, any = 0;
    assist_skip_ws(&assist_ep);
    if (*assist_ep == '-') { neg = 1; assist_ep++; }
    while (*assist_ep >= '0' && *assist_ep <= '9') {
        any = 1;
        v = v * 10 + (*assist_ep - '0');
        assist_ep++;
    }
    if (!any) { assist_eerr = 1; return 0; }
    return neg ? -v : v;
}

static int assist_parse_prim(void) {
    int v;
    assist_skip_ws(&assist_ep);
    if (*assist_ep == '(') {
        assist_ep++;
        v = assist_parse_expr();
        assist_skip_ws(&assist_ep);
        if (*assist_ep != ')') { assist_eerr = 1; return 0; }
        assist_ep++;
        return v;
    }
    return assist_parse_num();
}

static int assist_parse_term(void) {
    int v = assist_parse_prim();
    for (;;) {
        int rhs;
        assist_skip_ws(&assist_ep);
        if (*assist_ep == '*') {
            assist_ep++;
            rhs = assist_parse_prim();
            if (assist_eerr) return 0;
            v *= rhs;
        } else if (*assist_ep == '/') {
            assist_ep++;
            rhs = assist_parse_prim();
            if (assist_eerr) return 0;
            if (rhs == 0) { assist_eerr = 2; return 0; }
            v /= rhs;
        } else break;
    }
    return v;
}

static int assist_parse_expr(void) {
    int v = assist_parse_term();
    for (;;) {
        int rhs;
        assist_skip_ws(&assist_ep);
        if (*assist_ep == '+') {
            assist_ep++;
            rhs = assist_parse_term();
            if (assist_eerr) return 0;
            v += rhs;
        } else if (*assist_ep == '-') {
            assist_ep++;
            rhs = assist_parse_term();
            if (assist_eerr) return 0;
            v -= rhs;
        } else break;
    }
    return v;
}

static int assist_try_math(const char *s, int *out) {
    assist_ep = s;
    assist_eerr = 0;
    *out = assist_parse_expr();
    assist_skip_ws(&assist_ep);
    if (*assist_ep && *assist_ep != '?') return 0;
    return assist_eerr == 0;
}

static int assist_find_app(const char *q) {
    int a, best = -1;
    char name[40];
    assist_skip_ws(&q);
    for (a = 0; a < NAPP; a++) {
        if (assist_ieq(q, AI[a].cmd) || assist_ieq(q, AI[a].name)) return a;
    }
    /* partial: starts-with on cmd or last word of name */
    for (a = 0; a < NAPP; a++) {
        if (assist_istarts(AI[a].cmd, q) || assist_istarts(AI[a].name, q)) {
            if (best < 0) best = a;
        }
        /* match single word like "Paint" in "Text Editor" no - match if name contains */
        scpy(name, AI[a].name, 40);
        {
            int i;
            for (i = 0; name[i]; i++) {
                if ((i == 0 || name[i - 1] == ' ') && assist_istarts(name + i, q)) {
                    int qlen = (int)kstrlen(q);
                    char next = name[i + qlen];
                    if (!next || next == ' ') return a;
                }
            }
        }
    }
    return best;
}

static void assist_month_name(int m, char *out) {
    static const char *const M[12] = {
        "January","February","March","April","May","June",
        "July","August","September","October","November","December"
    };
    if (m < 1 || m > 12) { scpy(out, "?", 16); return; }
    scpy(out, M[m - 1], 16);
}

static void assist_reply(const char *q) {
    char out[ASSIST_LEN];
    char tmp[48], nb[16];
    const char *s = q;
    int v, a, hh, mm, ss, day, month, year;

    assist_skip_ws(&s);
    if (!*s) {
        assist_push(0, "Say something - or tap a suggestion below.");
        return;
    }

    if (assist_istarts(s, "open ") || assist_istarts(s, "launch ")) {
        const char *rest = s;
        if (assist_istarts(s, "open ")) rest = s + 5;
        else rest = s + 7;
        a = assist_find_app(rest);
        if (a >= 0) {
            want_open = a;
            scpy(out, "Opening ", ASSIST_LEN);
            scat(out, AI[a].name);
            assist_push(0, out);
        } else {
            assist_push(0, "I couldn't find that app. Try 'open paint' or type help.");
        }
        return;
    }

    if (assist_has(s, "help") || assist_istarts(s, "what can you do")) {
        assist_push(0, "I can open apps, tell the time/date, do integer maths, count files, make a note, and talk about this system.");
        return;
    }
    if (assist_has(s, "who") && (assist_has(s, "made") || assist_has(s, "built") || assist_has(s, "you"))) {
        assist_push(0, "Tenketsu Systems");
        return;
    }
    if (assist_has(s, "joke")) {
        assist_push(0, assist_jokes[assist_joke_i % 5]);
        assist_joke_i++;
        return;
    }
    if (assist_has(s, "time") || assist_istarts(s, "what's the time") || assist_istarts(s, "whats the time")) {
        rtc_read(&hh, &mm, &ss, &day, &month, &year);
        scpy(out, "It's ", ASSIST_LEN);
        two(tmp, hh); scat(out, tmp); scat(out, ":");
        two(tmp, mm); scat(out, tmp); scat(out, ":");
        two(tmp, ss); scat(out, tmp);
        assist_push(0, out);
        return;
    }
    if (assist_has(s, "date") || assist_istarts(s, "what's the date") || assist_istarts(s, "whats the date")) {
        rtc_read(&hh, &mm, &ss, &day, &month, &year);
        (void)hh; (void)mm; (void)ss;
        assist_month_name(month, tmp);
        scpy(out, tmp, ASSIST_LEN);
        scat(out, " ");
        num_str((uint32_t)day, nb); scat(out, nb);
        scat(out, ", ");
        num_str((uint32_t)year, nb); scat(out, nb);
        assist_push(0, out);
        return;
    }
    if (assist_has(s, "files") || assist_istarts(s, "how many files")) {
        num_str((uint32_t)fs_count(), nb);
        scpy(out, "There are ", ASSIST_LEN);
        scat(out, nb);
        scat(out, " files in memory.");
        assist_push(0, out);
        return;
    }
    if (assist_istarts(s, "make a note ") || assist_istarts(s, "make note ")) {
        const char *note = s;
        int fi, L, m;
        if (assist_istarts(s, "make a note ")) note = s + 12;
        else note = s + 10;
        assist_skip_ws(&note);
        fi = fs_find("assistant-notes.txt");
        if (fi < 0) fi = fs_create("assistant-notes.txt");
        if (fi >= 0) {
            L = FS[fi].len;
            m = (int)kstrlen(note);
            if (L + m + 2 < FMAX) {
                if (L && FS[fi].data[L - 1] != '\n') {
                    FS[fi].data[L++] = '\n';
                }
                {
                    int k;
                    for (k = 0; k < m; k++) FS[fi].data[L + k] = note[k];
                    FS[fi].data[L + m] = '\n';
                    FS[fi].len = L + m + 1;
                    FS[fi].data[FS[fi].len] = 0;
                    FS[fi].used = 1;
                }
            }
        }
        assist_push(0, "Saved to assistant-notes.txt");
        return;
    }
    if (assist_has(s, "memory") || assist_has(s, "cpu") || assist_has(s, "system")) {
        scpy(out, "CPU: ", ASSIST_LEN);
        scat(out, cpu_name);
        scat(out, "  |  RAM: ");
        num_str(mem_total_kb / 1024, nb);
        scat(out, nb);
        scat(out, " MB");
        assist_push(0, out);
        return;
    }

    /* maths: strip leading "what is" / "calculate" / "calc" */
    {
        const char *expr = s;
        if (assist_istarts(s, "what is ")) expr = s + 8;
        else if (assist_istarts(s, "what's ")) expr = s + 7;
        else if (assist_istarts(s, "whats ")) expr = s + 6;
        else if (assist_istarts(s, "calculate ")) expr = s + 10;
        else if (assist_istarts(s, "calc ")) expr = s + 5;
        if (assist_try_math(expr, &v)) {
            scpy(out, "That equals ", ASSIST_LEN);
            if (v < 0) { scat(out, "-"); num_str((uint32_t)(-v), nb); }
            else num_str((uint32_t)v, nb);
            scat(out, nb);
            assist_push(0, out);
            return;
        }
    }

    assist_push(0, "I don't know that yet. Try: open paint, time, 12*7, help, joke, or system.");
}

static void assist_open(void) {
    assist_n = 0;
    assist_scroll = 0;
    assist_in[0] = 0;
    assist_in_n = 0;
    assist_joke_i = ticks;
    assist_push(0, "Hi - I'm the Tenketsu Assistant. I run fully on this computer. No internet, no data collection.");
    assist_push(0, "Ask me to open an app, tell the time, do maths, or type help.");
}

static int assist_wrap_h(const char *s, int max_w) {
    int cx = 0, lines = 1, i = 0;
    char ch[2];
    ch[1] = 0;
    while (s[i]) {
        if (s[i] == '\n') { lines++; cx = 0; i++; continue; }
        ch[0] = s[i];
        if (cx + ftw(ch, &F_SM) > max_w) { lines++; cx = 0; }
        cx += ftw(ch, &F_SM);
        i++;
    }
    return lines * (F_SM.h + 2) + 16;
}

static void assist_draw_wrapped(int x, int y, int max_w, const char *s, uint32_t col) {
    int cx = x, cy = y, i = 0;
    char ch[2];
    ch[1] = 0;
    while (s[i]) {
        if (s[i] == '\n') { cx = x; cy += F_SM.h + 2; i++; continue; }
        ch[0] = s[i];
        if (cx + ftw(ch, &F_SM) > x + max_w) { cx = x; cy += F_SM.h + 2; }
        ftext(cx, cy, ch, col, &F_SM);
        cx += ftw(ch, &F_SM);
        i++;
    }
}

static void assist_draw(int x, int y, int w, int h) {
    int pad = 14;
    int input_h = 36;
    int chips_y = h - input_h - 44;
    int area_top = 56;
    int area_h = chips_y - area_top - 8;
    int i, yy, bw, bh;
    int max_bubble = w - 2 * pad - 80;

    ftext(x + pad, y + 12, "Tenketsu Assistant", C_TXT, &F_TITLE);
    ftext(x + pad, y + 36, "Offline helper", C_DIM, &F_SM);

    /* messages from bottom of area upward conceptually; draw top-down with scroll from end */
    {
        int start = 0;
        int total_h = 0;
        int heights[ASSIST_MAX];
        for (i = 0; i < assist_n; i++) {
            heights[i] = assist_wrap_h(assist_msg[i], max_bubble - 20);
            total_h += heights[i] + 8;
        }
        if (total_h > area_h) {
            int skip = assist_scroll;
            int acc = 0;
            for (i = 0; i < assist_n; i++) {
                if (total_h - acc <= area_h + skip) { start = i; break; }
                acc += heights[i] + 8;
            }
        }
        yy = y + area_top;
        for (i = start; i < assist_n; i++) {
            bh = heights[i];
            if (yy + bh > y + area_top + area_h) break;
            bw = max_bubble;
            if (assist_who[i] == 1) {
                rrect(x + w - pad - bw, yy, bw, bh, 12, ACC, 220);
                assist_draw_wrapped(x + w - pad - bw + 10, yy + 8, bw - 20, assist_msg[i], C_TXT);
            } else {
                rrect(x + pad, yy, bw, bh, 12, C_PANEL, 230);
                assist_draw_wrapped(x + pad + 10, yy + 8, bw - 20, assist_msg[i], C_TXT);
            }
            yy += bh + 8;
        }
    }

    /* suggestion chips */
    {
        int cx = x + pad;
        for (i = 0; i < 3; i++) {
            int cw = ftw(assist_chips[i], &F_SM) + 20;
            rrect(cx, y + chips_y, cw, 26, 12, C_PANEL, 220);
            rstroke(cx, y + chips_y, cw, 26, 12, ACC, 120);
            ftext(cx + 10, y + chips_y + 6, assist_chips[i], C_DIM, &F_SM);
            cx += cw + 8;
        }
    }

    /* input */
    rrect(x + pad, y + h - input_h - 10, w - 2 * pad, input_h, 12, C_PANEL, 230);
    if (assist_in_n)
        ftext(x + pad + 12, y + h - input_h - 2, assist_in, C_TXT, &F_UI);
    else
        ftext(x + pad + 12, y + h - input_h - 2, "Ask anything...", C_FAINT, &F_UI);
}

static void assist_send(void) {
    if (!assist_in_n) return;
    assist_push(1, assist_in);
    assist_reply(assist_in);
    assist_in[0] = 0;
    assist_in_n = 0;
}

static void assist_mouse(int lx, int ly, int kind) {
    int pad = 14;
    int input_h = 36;
    int chips_y = 460 - input_h - 44;
    int i, cx;
    if (kind != 1) return;
    cx = pad;
    for (i = 0; i < 3; i++) {
        int cw = ftw(assist_chips[i], &F_SM) + 20;
        if (inr(lx, ly, cx, chips_y, cw, 26)) {
            scpy(assist_in, assist_chips[i], ASSIST_IN);
            assist_in_n = (int)kstrlen(assist_in);
            assist_send();
            return;
        }
        cx += cw + 8;
    }
}

static void assist_key(char c) {
    if (c == K_UP) { assist_scroll += 40; return; }
    if (c == K_DOWN) {
        assist_scroll -= 40;
        if (assist_scroll < 0) assist_scroll = 0;
        return;
    }
    if (c == '\n') { assist_send(); return; }
    if (c == '\b') {
        if (assist_in_n > 0) {
            assist_in_n--;
            assist_in[assist_in_n] = 0;
        }
        return;
    }
    if (c >= 32 && c < 127 && assist_in_n < ASSIST_IN - 1) {
        assist_in[assist_in_n++] = c;
        assist_in[assist_in_n] = 0;
    }
}

static void assist_tick(void) { }

/* ================================================================== tips */
static int tips_idx;

static const struct {
    int icon;
    const char *title;
    const char *body;
} tips_cards[8] = {
    { A_FILES, "Search anything",
      "Click Tenketsu in the top-left and type to find apps and files." },
    { A_ABOUT, "Move windows",
      "Drag windows by their title bar to arrange your workspace." },
    { A_SET, "Window controls",
      "Yellow button minimises, green centres the window on screen." },
    { A_TERM, "Terminal help",
      "Open Terminal and type help to see built-in commands." },
    { A_STORE, "App Store",
      "App Store has games and extras you can install anytime." },
    { A_SET, "Make it yours",
      "Settings: change accent colour and wallpaper to match your mood." },
    { A_PRIV, "Privacy Center",
      "Privacy Center shows what this OS can and cannot do - honestly." },
    { A_ABOUT, "From scratch",
      "Everything is written from scratch. No Linux. No Windows. No libc." }
};

static void tips_open(void) {
    tips_idx = 0;
}

static void tips_draw(int x, int y, int w, int h) {
    int pad = 20;
    int card_x = x + pad;
    int card_y = y + 52;
    int card_w = w - 2 * pad;
    int card_h = h - 120;
    int i, dx;

    ftext(x + pad, y + 14, "Tips", C_TXT, &F_TITLE);
    ftext(x + pad + 60, y + 20, "Getting around Tenketsu OS", C_DIM, &F_SM);

    rrect(card_x, card_y, card_w, card_h, 16, C_PANEL, 230);
    blit(ICON_S[tips_cards[tips_idx].icon], card_x + 28, card_y + 28, 255);
    ftext(card_x + 100, card_y + 36, tips_cards[tips_idx].title, C_TXT, &F_TITLE);
    {
        /* wrapped body */
        const char *s = tips_cards[tips_idx].body;
        int cx = card_x + 28, cy = card_y + 100;
        int max_w = card_w - 56;
        int i2 = 0;
        char ch[2];
        ch[1] = 0;
        while (s[i2]) {
            ch[0] = s[i2];
            if (cx + ftw(ch, &F_UI) > card_x + 28 + max_w) {
                cx = card_x + 28;
                cy += F_UI.h + 4;
            }
            ftext(cx, cy, ch, C_DIM, &F_UI);
            cx += ftw(ch, &F_UI);
            i2++;
        }
    }

    /* dots */
    dx = x + w / 2 - (8 * 14) / 2;
    for (i = 0; i < 8; i++) {
        aadisc(dx + i * 14 + 4, y + h - 52, i == tips_idx ? 4 : 3,
               i == tips_idx ? ACC : C_FAINT, 255);
    }

    button(x + pad, y + h - 36, 80, 28, "Prev", 0);
    button(x + w - pad - 80, y + h - 36, 80, 28, "Next", 1);

    {
        char n[16], a[8], b[8];
        num_str((uint32_t)(tips_idx + 1), a);
        num_str(8, b);
        scpy(n, a, 16);
        scat(n, " / ");
        scat(n, b);
        ftc(x + w / 2, y + h - 30, n, C_DIM, &F_SM);
    }
}

static void tips_mouse(int lx, int ly, int kind) {
    if (kind != 1) return;
    if (inr(lx, ly, 20, 400 - 36, 80, 28)) {
        tips_idx--;
        if (tips_idx < 0) tips_idx = 7;
        return;
    }
    if (inr(lx, ly, 520 - 20 - 80, 400 - 36, 80, 28)) {
        tips_idx++;
        if (tips_idx > 7) tips_idx = 0;
    }
}

static void tips_key(char c) {
    if (c == K_LEFT || c == 'p' || c == 'P') {
        tips_idx--;
        if (tips_idx < 0) tips_idx = 7;
    } else if (c == K_RIGHT || c == 'n' || c == 'N') {
        tips_idx++;
        if (tips_idx > 7) tips_idx = 0;
    }
}

static void tips_tick(void) { }
