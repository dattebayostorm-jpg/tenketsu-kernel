/* Tenketsu OS — Docs + Slides (Tenketsu Office; included into kernel). */

/* ================================================================== docs */
#define DOCS_MAXP 200
#define DOCS_PLEN 400
#define DOCS_STY_N   0
#define DOCS_STY_H1  1
#define DOCS_STY_H2  2
#define DOCS_STY_BUL 3
#define DOCS_STY_B   4
#define DOCS_WRAP_MAX 32

static char docs_p[DOCS_MAXP][DOCS_PLEN];
static int docs_sty[DOCS_MAXP];
static int docs_np;
static int docs_cur;
static int docs_col;
static int docs_scroll;
static char docs_name[28];
static int docs_renaming;
static char docs_rename[28];
static int docs_rename_n;
static int docs_picker;
static int docs_pick_scroll;
static int docs_dirty;
static uint32_t docs_saved_t;

static int docs_ends(const char *s, const char *suf) {
    int n = (int)kstrlen(s), m = (int)kstrlen(suf), i;
    if (n < m) return 0;
    for (i = 0; i < m; i++) if (s[n - m + i] != suf[i]) return 0;
    return 1;
}

static const Font *docs_font(int sty) {
    if (sty == DOCS_STY_H1) return &F_TITLE;
    if (sty == DOCS_STY_H2) return &F_MID;
    if (sty == DOCS_STY_B) return &F_UIB;
    return &F_UI;
}

static int docs_line_h(int sty) {
    return docs_font(sty)->h + (sty == DOCS_STY_H1 ? 10 : sty == DOCS_STY_H2 ? 8 : 4);
}

static int docs_wrap(const char *s, int max_w, const Font *f, int *starts, int max_lines) {
    int i = 0, n = 0, cx = 0;
    char ch[2];
    ch[1] = 0;
    if (max_lines < 1) return 0;
    starts[0] = 0;
    n = 1;
    while (s[i]) {
        int cw;
        ch[0] = s[i];
        cw = ftw(ch, f);
        if (cx + cw > max_w && cx > 0) {
            if (n >= max_lines) break;
            starts[n++] = i;
            cx = 0;
        }
        cx += cw;
        i++;
    }
    return n;
}

static void docs_new_doc(void) {
    int i;
    for (i = 0; i < DOCS_MAXP; i++) {
        docs_p[i][0] = 0;
        docs_sty[i] = DOCS_STY_N;
    }
    docs_np = 1;
    docs_cur = 0;
    docs_col = 0;
    docs_scroll = 0;
    scpy(docs_name, "Untitled.doc", 28);
    docs_renaming = 0;
    docs_picker = 0;
    docs_dirty = 0;
}

static void docs_open(void) {
    docs_new_doc();
    scpy(docs_p[0], "Start writing...", DOCS_PLEN);
    docs_sty[0] = DOCS_STY_H1;
    docs_np = 3;
    docs_sty[1] = DOCS_STY_N;
    scpy(docs_p[1], "Tenketsu Docs is a simple offline word processor.", DOCS_PLEN);
    docs_sty[2] = DOCS_STY_BUL;
    scpy(docs_p[2], "Use the toolbar to style paragraphs, then Save.", DOCS_PLEN);
    docs_col = (int)kstrlen(docs_p[0]);
}

static void docs_parse_line(const char *line) {
    int sty = DOCS_STY_N;
    const char *t = line;
    if (docs_np >= DOCS_MAXP) return;
    if (kstarts(line, "#1 ")) { sty = DOCS_STY_H1; t = line + 3; }
    else if (kstarts(line, "#2 ")) { sty = DOCS_STY_H2; t = line + 3; }
    else if (kstarts(line, "* ")) { sty = DOCS_STY_BUL; t = line + 2; }
    else if (kstarts(line, "B ")) { sty = DOCS_STY_B; t = line + 2; }
    docs_sty[docs_np] = sty;
    scpy(docs_p[docs_np], t, DOCS_PLEN);
    docs_np++;
}

static void docs_load_file(const char *name) {
    int fi, i, lp;
    char line[DOCS_PLEN + 8];
    const char *d;
    fi = fs_find(name);
    if (fi < 0) return;
    docs_new_doc();
    docs_np = 0;
    scpy(docs_name, name, 28);
    d = FS[fi].data;
    i = 0;
    while (d[i] && docs_np < DOCS_MAXP) {
        lp = 0;
        while (d[i] && d[i] != '\n' && lp < DOCS_PLEN + 6) line[lp++] = d[i++];
        line[lp] = 0;
        if (d[i] == '\n') i++;
        if (docs_ends(name, ".txt")) {
            docs_sty[docs_np] = DOCS_STY_N;
            scpy(docs_p[docs_np], line, DOCS_PLEN);
            docs_np++;
        } else {
            docs_parse_line(line);
        }
    }
    if (docs_np == 0) {
        docs_np = 1;
        docs_p[0][0] = 0;
        docs_sty[0] = DOCS_STY_N;
    }
    docs_cur = 0;
    docs_col = 0;
    docs_dirty = 0;
}

static void docs_save(void) {
    char buf[FMAX];
    int p = 0, i, k;
    const char *pref;
    buf[0] = 0;
    for (i = 0; i < docs_np; i++) {
        if (docs_sty[i] == DOCS_STY_H1) pref = "#1 ";
        else if (docs_sty[i] == DOCS_STY_H2) pref = "#2 ";
        else if (docs_sty[i] == DOCS_STY_BUL) pref = "* ";
        else if (docs_sty[i] == DOCS_STY_B) pref = "B ";
        else pref = "";
        k = 0;
        while (pref[k] && p < FMAX - 2) buf[p++] = pref[k++];
        k = 0;
        while (docs_p[i][k] && p < FMAX - 2) buf[p++] = docs_p[i][k++];
        if (p < FMAX - 1) buf[p++] = '\n';
        buf[p] = 0;
        if (p >= FMAX - 2) break;
    }
    {
        int fi = fs_create(docs_name);
        if (fi >= 0) {
            fs_write(fi, buf, p);
            docs_dirty = 0;
            docs_saved_t = ticks;
        }
    }
}

static void docs_counts(int *words, int *chars) {
    int i, j, w = 0, c = 0, inw;
    for (i = 0; i < docs_np; i++) {
        inw = 0;
        for (j = 0; docs_p[i][j]; j++) {
            c++;
            if (docs_p[i][j] != ' ' && docs_p[i][j] != '\t') {
                if (!inw) { w++; inw = 1; }
            } else inw = 0;
        }
    }
    *words = w;
    *chars = c;
}

static void docs_clamp_col(void) {
    int n = (int)kstrlen(docs_p[docs_cur]);
    if (docs_col < 0) docs_col = 0;
    if (docs_col > n) docs_col = n;
}

static void docs_paper_geom(int w, int h, int *px, int *py, int *pw, int *ph) {
    int top = 52, bot = 30;
    *pw = w - 48;
    if (*pw > 520) *pw = 520;
    if (*pw < 280) *pw = w - 32;
    *ph = h - top - bot - 8;
    *px = (w - *pw) / 2;
    *py = top + 4;
}

static int docs_text_w(int pw) {
    return pw - 48;
}

static int docs_para_h(int i, int tw) {
    int starts[DOCS_WRAP_MAX], nl;
    const Font *f = docs_font(docs_sty[i]);
    int indent = (docs_sty[i] == DOCS_STY_BUL) ? 18 : 0;
    nl = docs_wrap(docs_p[i], tw - indent, f, starts, DOCS_WRAP_MAX);
    if (nl < 1) nl = 1;
    return nl * docs_line_h(docs_sty[i]) + 6;
}

static int docs_total_h(int tw) {
    int i, h = 0;
    for (i = 0; i < docs_np; i++) h += docs_para_h(i, tw);
    return h + 24;
}

static void docs_ensure_visible(int ph, int tw) {
    int i, y = 16, caret_y, caret_h, view;
    for (i = 0; i < docs_cur; i++) y += docs_para_h(i, tw);
    {
        int starts[DOCS_WRAP_MAX], nl, li, indent;
        const Font *f = docs_font(docs_sty[docs_cur]);
        indent = (docs_sty[docs_cur] == DOCS_STY_BUL) ? 18 : 0;
        nl = docs_wrap(docs_p[docs_cur], tw - indent, f, starts, DOCS_WRAP_MAX);
        if (nl < 1) { starts[0] = 0; nl = 1; }
        li = 0;
        for (i = 0; i < nl; i++) if (starts[i] <= docs_col) li = i;
        caret_y = y + li * docs_line_h(docs_sty[docs_cur]);
        caret_h = docs_line_h(docs_sty[docs_cur]);
    }
    view = ph - 20;
    if (caret_y < docs_scroll) docs_scroll = caret_y;
    if (caret_y + caret_h > docs_scroll + view)
        docs_scroll = caret_y + caret_h - view;
    if (docs_scroll < 0) docs_scroll = 0;
}

static void docs_insert(char ch) {
    int n, i;
    if (docs_renaming) {
        if (docs_rename_n >= 23) return;
        if (ch == ' ') ch = '_';
        docs_rename[docs_rename_n++] = ch;
        docs_rename[docs_rename_n] = 0;
        return;
    }
    n = (int)kstrlen(docs_p[docs_cur]);
    if (n >= DOCS_PLEN - 1) return;
    for (i = n; i >= docs_col; i--) docs_p[docs_cur][i + 1] = docs_p[docs_cur][i];
    docs_p[docs_cur][docs_col] = ch;
    docs_col++;
    docs_dirty = 1;
}

static void docs_backspace(void) {
    int n, i;
    if (docs_renaming) {
        if (docs_rename_n > 0) {
            docs_rename[--docs_rename_n] = 0;
        }
        return;
    }
    if (docs_col > 0) {
        n = (int)kstrlen(docs_p[docs_cur]);
        for (i = docs_col - 1; i < n; i++) docs_p[docs_cur][i] = docs_p[docs_cur][i + 1];
        docs_col--;
        docs_dirty = 1;
        return;
    }
    if (docs_cur == 0) return;
    /* merge with previous */
    {
        int prev = docs_cur - 1;
        int pn = (int)kstrlen(docs_p[prev]);
        int cn = (int)kstrlen(docs_p[docs_cur]);
        int room = DOCS_PLEN - 1 - pn;
        if (room < 0) room = 0;
        if (cn > room) cn = room;
        for (i = 0; i < cn; i++) docs_p[prev][pn + i] = docs_p[docs_cur][i];
        docs_p[prev][pn + cn] = 0;
        docs_col = pn;
        for (i = docs_cur; i < docs_np - 1; i++) {
            scpy(docs_p[i], docs_p[i + 1], DOCS_PLEN);
            docs_sty[i] = docs_sty[i + 1];
        }
        docs_np--;
        docs_cur = prev;
        docs_dirty = 1;
    }
}

static void docs_enter(void) {
    int n, i, rest_n;
    char rest[DOCS_PLEN];
    if (docs_renaming) {
        /* commit rename */
        char nm[28];
        int k = 0;
        if (!docs_rename_n) { docs_renaming = 0; return; }
        while (docs_rename[k] && k < 20) {
            nm[k] = docs_rename[k];
            k++;
        }
        nm[k] = 0;
        if (!docs_ends(nm, ".doc") && !docs_ends(nm, ".txt")) scat(nm, ".doc");
        scpy(docs_name, nm, 28);
        docs_renaming = 0;
        docs_dirty = 1;
        return;
    }
    if (docs_np >= DOCS_MAXP) return;
    n = (int)kstrlen(docs_p[docs_cur]);
    rest_n = 0;
    while (docs_col + rest_n < n && rest_n < DOCS_PLEN - 1) {
        rest[rest_n] = docs_p[docs_cur][docs_col + rest_n];
        rest_n++;
    }
    rest[rest_n] = 0;
    docs_p[docs_cur][docs_col] = 0;
    for (i = docs_np; i > docs_cur + 1; i--) {
        scpy(docs_p[i], docs_p[i - 1], DOCS_PLEN);
        docs_sty[i] = docs_sty[i - 1];
    }
    docs_np++;
    docs_cur++;
    scpy(docs_p[docs_cur], rest, DOCS_PLEN);
    docs_sty[docs_cur] = (docs_sty[docs_cur - 1] == DOCS_STY_BUL) ? DOCS_STY_BUL : DOCS_STY_N;
    docs_col = 0;
    docs_dirty = 1;
}

static void docs_move_lr(int dir) {
    if (dir < 0) {
        if (docs_col > 0) docs_col--;
        else if (docs_cur > 0) {
            docs_cur--;
            docs_col = (int)kstrlen(docs_p[docs_cur]);
        }
    } else {
        int n = (int)kstrlen(docs_p[docs_cur]);
        if (docs_col < n) docs_col++;
        else if (docs_cur < docs_np - 1) {
            docs_cur++;
            docs_col = 0;
        }
    }
}

static void docs_move_ud(int dir, int tw) {
    int starts[DOCS_WRAP_MAX], nl, li, i, indent, target_x, cx;
    const Font *f = docs_font(docs_sty[docs_cur]);
    char ch[2];
    ch[1] = 0;
    indent = (docs_sty[docs_cur] == DOCS_STY_BUL) ? 18 : 0;
    nl = docs_wrap(docs_p[docs_cur], tw - indent, f, starts, DOCS_WRAP_MAX);
    if (nl < 1) { starts[0] = 0; nl = 1; }
    li = 0;
    for (i = 0; i < nl; i++) if (starts[i] <= docs_col) li = i;
    /* x offset of caret on this line */
    target_x = 0;
    for (i = starts[li]; i < docs_col; i++) {
        ch[0] = docs_p[docs_cur][i];
        target_x += ftw(ch, f);
    }
    if (dir < 0) {
        if (li > 0) {
            int a = starts[li - 1], b = starts[li];
            cx = 0;
            docs_col = a;
            for (i = a; i < b; i++) {
                ch[0] = docs_p[docs_cur][i];
                if (cx + ftw(ch, f) / 2 >= target_x) break;
                cx += ftw(ch, f);
                docs_col = i + 1;
            }
        } else if (docs_cur > 0) {
            docs_cur--;
            f = docs_font(docs_sty[docs_cur]);
            indent = (docs_sty[docs_cur] == DOCS_STY_BUL) ? 18 : 0;
            nl = docs_wrap(docs_p[docs_cur], tw - indent, f, starts, DOCS_WRAP_MAX);
            if (nl < 1) { starts[0] = 0; nl = 1; }
            {
                int a = starts[nl - 1], b = (int)kstrlen(docs_p[docs_cur]);
                cx = 0;
                docs_col = a;
                for (i = a; i < b; i++) {
                    ch[0] = docs_p[docs_cur][i];
                    if (cx + ftw(ch, f) / 2 >= target_x) break;
                    cx += ftw(ch, f);
                    docs_col = i + 1;
                }
            }
        }
    } else {
        if (li + 1 < nl) {
            int a = starts[li + 1], b = (li + 2 < nl) ? starts[li + 2] : (int)kstrlen(docs_p[docs_cur]);
            cx = 0;
            docs_col = a;
            for (i = a; i < b; i++) {
                ch[0] = docs_p[docs_cur][i];
                if (cx + ftw(ch, f) / 2 >= target_x) break;
                cx += ftw(ch, f);
                docs_col = i + 1;
            }
        } else if (docs_cur < docs_np - 1) {
            docs_cur++;
            f = docs_font(docs_sty[docs_cur]);
            indent = (docs_sty[docs_cur] == DOCS_STY_BUL) ? 18 : 0;
            nl = docs_wrap(docs_p[docs_cur], tw - indent, f, starts, DOCS_WRAP_MAX);
            if (nl < 1) { starts[0] = 0; nl = 1; }
            {
                int a = starts[0], b = (nl > 1) ? starts[1] : (int)kstrlen(docs_p[docs_cur]);
                cx = 0;
                docs_col = a;
                for (i = a; i < b; i++) {
                    ch[0] = docs_p[docs_cur][i];
                    if (cx + ftw(ch, f) / 2 >= target_x) break;
                    cx += ftw(ch, f);
                    docs_col = i + 1;
                }
            }
        }
    }
}

static void docs_draw_toolbar(int x, int y, int w) {
    int by = y + 10;
    char label[36];

    rrect(x + 8, y + 6, w - 16, 40, 12, C_PANEL, 230);

    if (docs_renaming) {
        rrect(x + 12, by, 118, 28, 8, 0x0F172A, 220);
        rstroke(x + 12, by, 118, 28, 8, ACC, 220);
        ftext(x + 20, by + 6, docs_rename, C_TXT, &F_UI);
        if ((ticks / 40) & 1)
            fill(x + 20 + ftw(docs_rename, &F_UI) + 1, by + 6, 2, F_UI.h, ACC);
    } else {
        scpy(label, docs_name, 36);
        while (ftw(label, &F_UIB) > 108 && label[0]) {
            int n = (int)kstrlen(label);
            if (n < 2) break;
            label[n - 1] = 0;
        }
        ftext(x + 16, by + 6, label, C_TXT, &F_UIB);
        button(x + 132, by, 64, 28, "Rename", 0);
    }

    button(x + 204, by, 34, 28, "H1", docs_sty[docs_cur] == DOCS_STY_H1 ? 1 : 0);
    button(x + 242, by, 34, 28, "H2", docs_sty[docs_cur] == DOCS_STY_H2 ? 1 : 0);
    button(x + 280, by, 58, 28, "Normal", docs_sty[docs_cur] == DOCS_STY_N ? 1 : 0);
    button(x + 342, by, 28, 28, "B", docs_sty[docs_cur] == DOCS_STY_B ? 1 : 0);
    button(x + 374, by, 28, 28, "*", docs_sty[docs_cur] == DOCS_STY_BUL ? 1 : 0);
    button(x + 414, by, 52, 28, "Save", 1);
    button(x + 470, by, 52, 28, "Open", 0);
    button(x + 526, by, 44, 28, "New", 0);

    if (docs_saved_t && ticks - docs_saved_t < 180)
        ftr(x + w - 16, by + 6, "Saved", 0x4ADE80, &F_SM);
}

static void docs_draw_picker(int x, int y, int w, int h) {
    int i, row = 0, py, shown = 0;
    rrect(x + 40, y + 60, w - 80, h - 120, 14, C_PANEL, 245);
    rstroke(x + 40, y + 60, w - 80, h - 120, 14, ACC, 180);
    ftext(x + 56, y + 72, "Open document", C_TXT, &F_UIB);
    ftr(x + w - 56, y + 74, "Esc", C_DIM, &F_SM);
    py = y + 110;
    for (i = 0; i < NFILE; i++) {
        if (!FS[i].used) continue;
        if (!docs_ends(FS[i].name, ".doc") && !docs_ends(FS[i].name, ".txt")) continue;
        if (shown < docs_pick_scroll) { shown++; continue; }
        if (py + 30 > y + h - 70) break;
        rrect(x + 56, py, w - 112, 28, 8, 0x12182A, 220);
        ftext(x + 68, py + 6, FS[i].name, C_TXT, &F_UI);
        py += 34;
        row++;
        shown++;
        if (row >= 8) break;
    }
    if (row == 0)
        ftc(x + w / 2, y + h / 2, "No .doc or .txt files", C_DIM, &F_UI);
}

static void docs_draw_para(int ax, int ay, int tw, int i, int draw_caret) {
    int starts[DOCS_WRAP_MAX], nl, li, indent, tx, ty, j, k;
    const Font *f = docs_font(docs_sty[i]);
    uint32_t col = 0x111827;
    char ch[2];
    ch[1] = 0;
    indent = (docs_sty[i] == DOCS_STY_BUL) ? 18 : 0;
    nl = docs_wrap(docs_p[i], tw - indent, f, starts, DOCS_WRAP_MAX);
    if (nl < 1) { starts[0] = 0; nl = 1; }

    if (docs_sty[i] == DOCS_STY_BUL)
        aadisc(ax + 6, ay + f->h / 2, 3, col, 255);

    for (li = 0; li < nl; li++) {
        int a = starts[li];
        int b = (li + 1 < nl) ? starts[li + 1] : (int)kstrlen(docs_p[i]);
        tx = ax + indent;
        ty = ay + li * docs_line_h(docs_sty[i]);
        for (k = a; k < b; k++) {
            ch[0] = docs_p[i][k];
            ftext(tx, ty, ch, col, f);
            tx += ftw(ch, f);
        }
    }

    if (draw_caret && ((ticks / 35) & 1)) {
        li = 0;
        for (j = 0; j < nl; j++) if (starts[j] <= docs_col) li = j;
        tx = ax + indent;
        for (k = starts[li]; k < docs_col; k++) {
            ch[0] = docs_p[i][k];
            tx += ftw(ch, f);
        }
        ty = ay + li * docs_line_h(docs_sty[i]);
        fill(tx, ty, 2, f->h, ACC);
    }
}

static void docs_draw(int x, int y, int w, int h) {
    int px, py, pw, ph, tw, i, yy, words, chars;
    char st[48], a[12], b[12];

    docs_draw_toolbar(x, y, w);

    docs_paper_geom(w, h, &px, &py, &pw, &ph);
    tw = docs_text_w(pw);
    docs_ensure_visible(ph, tw);

    /* paper shadow + card */
    rrect(x + px + 3, y + py + 4, pw, ph, 4, 0x000000, 60);
    rrect(x + px, y + py, pw, ph, 4, 0xFFFFFF, 255);
    rstroke(x + px, y + py, pw, ph, 4, 0xE2E8F0, 255);

    yy = 16 - docs_scroll;
    for (i = 0; i < docs_np; i++) {
        int phh = docs_para_h(i, tw);
        if (yy + phh > 0 && yy < ph - 8)
            docs_draw_para(x + px + 24, y + py + yy, tw, i, i == docs_cur && !docs_picker && !docs_renaming);
        yy += phh;
    }

    /* status */
    docs_counts(&words, &chars);
    num_str((uint32_t)words, a);
    num_str((uint32_t)chars, b);
    scpy(st, a, 48);
    scat(st, " words  ·  ");
    scat(st, b);
    scat(st, " characters");
    rrect(x + 8, y + h - 28, w - 16, 24, 8, C_PANEL, 210);
    ftext(x + 18, y + h - 24, st, C_DIM, &F_SM);
    if (docs_dirty) ftr(x + w - 18, y + h - 24, "Edited", C_FAINT, &F_SM);

    if (docs_picker) docs_draw_picker(x, y, w, h);
}

static int docs_toolbar_hit(int lx, int ly, int w) {
    int by = 10;
    if (!inr(lx, ly, 8, 6, w - 16, 40)) return -1;
    if (docs_renaming) return -2;
    if (inr(lx, ly, 132, by, 64, 28)) return 1; /* Rename */
    if (inr(lx, ly, 204, by, 34, 28)) return 2; /* H1 */
    if (inr(lx, ly, 242, by, 34, 28)) return 3; /* H2 */
    if (inr(lx, ly, 280, by, 58, 28)) return 4; /* Normal */
    if (inr(lx, ly, 342, by, 28, 28)) return 5; /* B */
    if (inr(lx, ly, 374, by, 28, 28)) return 6; /* * */
    if (inr(lx, ly, 414, by, 52, 28)) return 7; /* Save */
    if (inr(lx, ly, 470, by, 52, 28)) return 8; /* Open */
    if (inr(lx, ly, 526, by, 44, 28)) return 9; /* New */
    return 0;
}

static void docs_click_paper(int lx, int ly, int w, int h) {
    int px, py, pw, ph, tw, i, yy, local_y;
    docs_paper_geom(w, h, &px, &py, &pw, &ph);
    if (!inr(lx, ly, px, py, pw, ph)) return;
    tw = docs_text_w(pw);
    local_y = (ly - py) + docs_scroll;
    yy = 16;
    for (i = 0; i < docs_np; i++) {
        int phh = docs_para_h(i, tw);
        if (local_y >= yy && local_y < yy + phh) {
            int starts[DOCS_WRAP_MAX], nl, li, indent, rel, a, b, k, cx;
            const Font *f;
            char ch[2];
            ch[1] = 0;
            docs_cur = i;
            rel = local_y - yy;
            f = docs_font(docs_sty[i]);
            indent = (docs_sty[i] == DOCS_STY_BUL) ? 18 : 0;
            nl = docs_wrap(docs_p[i], tw - indent, f, starts, DOCS_WRAP_MAX);
            if (nl < 1) { starts[0] = 0; nl = 1; }
            li = rel / docs_line_h(docs_sty[i]);
            if (li >= nl) li = nl - 1;
            if (li < 0) li = 0;
            a = starts[li];
            b = (li + 1 < nl) ? starts[li + 1] : (int)kstrlen(docs_p[i]);
            cx = 0;
            docs_col = a;
            {
                int click_x = lx - px - 24 - indent;
                for (k = a; k < b; k++) {
                    ch[0] = docs_p[i][k];
                    if (cx + ftw(ch, f) / 2 >= click_x) break;
                    cx += ftw(ch, f);
                    docs_col = k + 1;
                }
            }
            return;
        }
        yy += phh;
    }
}

static void docs_picker_click(int lx, int ly, int w, int h) {
    int i, py, shown = 0, row = 0;
    if (!inr(lx, ly, 40, 60, w - 80, h - 120)) {
        docs_picker = 0;
        return;
    }
    py = 110;
    for (i = 0; i < NFILE; i++) {
        if (!FS[i].used) continue;
        if (!docs_ends(FS[i].name, ".doc") && !docs_ends(FS[i].name, ".txt")) continue;
        if (shown < docs_pick_scroll) { shown++; continue; }
        if (py + 30 > h - 70) break;
        if (inr(lx, ly, 56, py, w - 112, 28)) {
            docs_load_file(FS[i].name);
            docs_picker = 0;
            return;
        }
        py += 34;
        row++;
        shown++;
        if (row >= 8) break;
    }
}

static void docs_mouse(int lx, int ly, int kind) {
    int hit;
    if (kind != 1) return;
    if (docs_picker) {
        docs_picker_click(lx, ly, 700, 500);
        return;
    }
    hit = docs_toolbar_hit(lx, ly, 700);
    if (hit == 1) {
        docs_renaming = 1;
        scpy(docs_rename, docs_name, 28);
        /* strip extension for editing comfort */
        {
            int n = (int)kstrlen(docs_rename);
            if (n > 4 && docs_rename[n - 4] == '.') docs_rename[n - 4] = 0;
        }
        docs_rename_n = (int)kstrlen(docs_rename);
        return;
    }
    if (hit == 2) { docs_sty[docs_cur] = DOCS_STY_H1; docs_dirty = 1; return; }
    if (hit == 3) { docs_sty[docs_cur] = DOCS_STY_H2; docs_dirty = 1; return; }
    if (hit == 4) { docs_sty[docs_cur] = DOCS_STY_N; docs_dirty = 1; return; }
    if (hit == 5) { docs_sty[docs_cur] = DOCS_STY_B; docs_dirty = 1; return; }
    if (hit == 6) { docs_sty[docs_cur] = DOCS_STY_BUL; docs_dirty = 1; return; }
    if (hit == 7) { docs_save(); return; }
    if (hit == 8) { docs_picker = 1; docs_pick_scroll = 0; return; }
    if (hit == 9) { docs_new_doc(); return; }
    if (hit == -2) return;
    docs_renaming = 0;
    docs_click_paper(lx, ly, 700, 500);
}

static void docs_key(char c) {
    int px, py, pw, ph, tw;
    docs_paper_geom(700, 500, &px, &py, &pw, &ph);
    tw = docs_text_w(pw);

    if (docs_picker) {
        if (c == 27) docs_picker = 0;
        if (c == K_DOWN) docs_pick_scroll++;
        if (c == K_UP && docs_pick_scroll > 0) docs_pick_scroll--;
        return;
    }
    if (c == 27) {
        docs_renaming = 0;
        return;
    }
    if (c == '\n') { docs_enter(); docs_ensure_visible(ph, tw); return; }
    if (c == '\b') { docs_backspace(); docs_ensure_visible(ph, tw); return; }
    if (c == K_LEFT) { docs_move_lr(-1); docs_ensure_visible(ph, tw); return; }
    if (c == K_RIGHT) { docs_move_lr(1); docs_ensure_visible(ph, tw); return; }
    if (c == K_UP) { docs_move_ud(-1, tw); docs_ensure_visible(ph, tw); return; }
    if (c == K_DOWN) { docs_move_ud(1, tw); docs_ensure_visible(ph, tw); return; }
    if (c >= 32 && c < 127) {
        docs_insert(c);
        docs_ensure_visible(ph, tw);
    }
}

static void docs_tick(void) { }

/* ================================================================== slides */
#define SL_MAX 20
#define SL_BUL 6
#define SL_TLEN 80
#define SL_BLEN 100

static char slides_title[SL_MAX][SL_TLEN];
static char slides_body[SL_MAX][SL_BUL][SL_BLEN];
static int slides_nb[SL_MAX];
static int slides_n;
static int slides_sel;
static int slides_theme;
static int slides_focus;      /* 0 title, 1 body */
static int slides_bline;
static int slides_col;
static int slides_present;
static char slides_name[28];
static int slides_picker;
static int slides_dirty;
static uint32_t slides_saved_t;
static int slides_renaming;
static char slides_rename[28];
static int slides_rename_n;
static int slides_list_scroll;

static int slides_ends(const char *s, const char *suf) {
    int n = (int)kstrlen(s), m = (int)kstrlen(suf), i;
    if (n < m) return 0;
    for (i = 0; i < m; i++) if (s[n - m + i] != suf[i]) return 0;
    return 1;
}

static void slides_clear_one(int i) {
    int j;
    slides_title[i][0] = 0;
    slides_nb[i] = 0;
    for (j = 0; j < SL_BUL; j++) slides_body[i][j][0] = 0;
}

static void slides_sample(void) {
    int i;
    for (i = 0; i < SL_MAX; i++) slides_clear_one(i);
    slides_n = 3;
    slides_theme = 0;
    scpy(slides_name, "Tenketsu OS.slides", 28);

    scpy(slides_title[0], "Tenketsu OS", SL_TLEN);
    slides_nb[0] = 2;
    scpy(slides_body[0][0], "Built from scratch in C", SL_BLEN);
    scpy(slides_body[0][1], "Offline · Private · Fast", SL_BLEN);

    scpy(slides_title[1], "Written from scratch", SL_TLEN);
    slides_nb[1] = 4;
    scpy(slides_body[1][0], "No libc, no floating point", SL_BLEN);
    scpy(slides_body[1][1], "Custom compositor and fonts", SL_BLEN);
    scpy(slides_body[1][2], "In-memory file system", SL_BLEN);
    scpy(slides_body[1][3], "Apps share one clean API", SL_BLEN);

    scpy(slides_title[2], "What's next", SL_TLEN);
    slides_nb[2] = 3;
    scpy(slides_body[2][0], "Polish Tenketsu Office", SL_BLEN);
    scpy(slides_body[2][1], "More creative tools", SL_BLEN);
    scpy(slides_body[2][2], "Keep shipping from scratch", SL_BLEN);

    slides_sel = 0;
    slides_focus = 0;
    slides_bline = 0;
    slides_col = (int)kstrlen(slides_title[0]);
    slides_present = 0;
    slides_picker = 0;
    slides_dirty = 0;
    slides_renaming = 0;
    slides_list_scroll = 0;
}

static void slides_open(void) {
    slides_sample();
}

static void slides_save(void) {
    char buf[FMAX];
    int p = 0, i, j, k;
    buf[p++] = 'T';
    buf[p++] = (char)('0' + (slides_theme & 3));
    buf[p++] = '\n';
    buf[p++] = 'N';
    k = 0;
    while (slides_name[k] && p < FMAX - 2) buf[p++] = slides_name[k++];
    buf[p++] = '\n';
    for (i = 0; i < slides_n; i++) {
        if (p >= FMAX - 8) break;
        buf[p++] = 'S';
        buf[p++] = '\n';
        buf[p++] = '=';
        k = 0;
        while (slides_title[i][k] && p < FMAX - 2) buf[p++] = slides_title[i][k++];
        buf[p++] = '\n';
        for (j = 0; j < slides_nb[i]; j++) {
            buf[p++] = '*';
            k = 0;
            while (slides_body[i][j][k] && p < FMAX - 2) buf[p++] = slides_body[i][j][k++];
            buf[p++] = '\n';
        }
    }
    buf[p] = 0;
    {
        int fi = fs_create(slides_name);
        if (fi >= 0) {
            fs_write(fi, buf, p);
            slides_dirty = 0;
            slides_saved_t = ticks;
        }
    }
}

static void slides_load_file(const char *name) {
    int fi, i, lp, cur = -1;
    char line[SL_BLEN + 4];
    const char *d;
    fi = fs_find(name);
    if (fi < 0) return;
    for (i = 0; i < SL_MAX; i++) slides_clear_one(i);
    slides_n = 0;
    slides_theme = 0;
    scpy(slides_name, name, 28);
    d = FS[fi].data;
    i = 0;
    while (d[i]) {
        lp = 0;
        while (d[i] && d[i] != '\n' && lp < SL_BLEN + 2) line[lp++] = d[i++];
        line[lp] = 0;
        if (d[i] == '\n') i++;
        if (!line[0]) continue;
        if (line[0] == 'T' && line[1] >= '0' && line[1] <= '3') {
            slides_theme = line[1] - '0';
            continue;
        }
        if (line[0] == 'N') {
            scpy(slides_name, line + 1, 28);
            continue;
        }
        if (line[0] == 'S') {
            if (slides_n >= SL_MAX) break;
            cur = slides_n++;
            continue;
        }
        if (cur < 0) continue;
        if (line[0] == '=') {
            scpy(slides_title[cur], line + 1, SL_TLEN);
            continue;
        }
        if (line[0] == '*' && slides_nb[cur] < SL_BUL) {
            scpy(slides_body[cur][slides_nb[cur]], line + 1, SL_BLEN);
            slides_nb[cur]++;
        }
    }
    if (slides_n < 1) slides_sample();
    slides_sel = 0;
    slides_focus = 0;
    slides_bline = 0;
    slides_col = (int)kstrlen(slides_title[0]);
    slides_picker = 0;
    slides_dirty = 0;
}

static void slides_ensure_sel_visible(void) {
    int max_vis = (520 - 48 - 78) / 62;
    if (max_vis < 1) max_vis = 1;
    if (slides_sel < slides_list_scroll) slides_list_scroll = slides_sel;
    if (slides_sel >= slides_list_scroll + max_vis)
        slides_list_scroll = slides_sel - max_vis + 1;
    if (slides_list_scroll < 0) slides_list_scroll = 0;
}

static void slides_add(void) {
    if (slides_n >= SL_MAX) return;
    slides_clear_one(slides_n);
    scpy(slides_title[slides_n], "New slide", SL_TLEN);
    slides_nb[slides_n] = 1;
    scpy(slides_body[slides_n][0], "Bullet point", SL_BLEN);
    slides_sel = slides_n;
    slides_n++;
    slides_focus = 0;
    slides_col = (int)kstrlen(slides_title[slides_sel]);
    slides_dirty = 1;
    slides_ensure_sel_visible();
}

static void slides_delete(void) {
    int i, j;
    if (slides_n <= 1) return;
    for (i = slides_sel; i < slides_n - 1; i++) {
        scpy(slides_title[i], slides_title[i + 1], SL_TLEN);
        slides_nb[i] = slides_nb[i + 1];
        for (j = 0; j < SL_BUL; j++)
            scpy(slides_body[i][j], slides_body[i + 1][j], SL_BLEN);
    }
    slides_n--;
    if (slides_sel >= slides_n) slides_sel = slides_n - 1;
    slides_focus = 0;
    slides_bline = 0;
    slides_col = (int)kstrlen(slides_title[slides_sel]);
    slides_dirty = 1;
}

static void slides_grad(int x, int y, int w, int h, uint32_t c0, uint32_t c1) {
    int i, t;
    for (i = 0; i < h; i++) {
        t = (i * 255) / (h > 1 ? h - 1 : 1);
        fill(x, y + i, w, 1, blend(c0, c1, (uint32_t)t));
    }
}

static void slides_theme_fill(int x, int y, int w, int h, int th) {
    if (th == 0) {
        /* dark aurora */
        slides_grad(x, y, w, h, 0x0B1224, 0x1E1B4B);
        shade(x, y, w / 2, h, 0x22D3EE, 40);
        shade(x + w / 3, y + h / 4, w / 2, h / 2, 0xA78BFA, 35);
        shade(x + w / 2, y + h / 2, w / 2, h / 2, 0xF472B6, 28);
    } else if (th == 1) {
        slides_grad(x, y, w, h, 0xF8FAFC, 0xE2E8F0);
    } else if (th == 2) {
        slides_grad(x, y, w, h, blend(ACC, 0x0F172A, 40), blend(ACC, 0xFFFFFF, 30));
        shade(x, y, w, h, ACC, 50);
    } else {
        /* sunset */
        slides_grad(x, y, w, h, 0x7C2D12, 0xFBBF24);
        shade(x, y + h / 3, w, (2 * h) / 3, 0xFB7185, 50);
        shade(x + w / 4, y, w / 2, h / 2, 0xF97316, 40);
    }
}

static void slides_theme_cols(int th, uint32_t *title_c, uint32_t *body_c, uint32_t *mute_c) {
    if (th == 1) {
        *title_c = 0x0F172A;
        *body_c = 0x334155;
        *mute_c = 0x64748B;
    } else if (th == 3) {
        *title_c = 0xFFF7ED;
        *body_c = 0xFFEDD5;
        *mute_c = 0xFED7AA;
    } else {
        *title_c = 0xF8FAFC;
        *body_c = 0xE2E8F0;
        *mute_c = 0x94A3B8;
    }
}

static void slides_draw_content(int x, int y, int w, int h, int idx, int big, int show_caret) {
    uint32_t tc, bc, mc;
    int i, ty, lh, pad;
    char line[SL_BLEN + 4];
    slides_theme_cols(slides_theme, &tc, &bc, &mc);
    pad = big ? w / 10 : 28;
    ty = y + (big ? h / 5 : 28);

    if (slides_title[idx][0])
        ftext(x + pad, ty, slides_title[idx], tc, big ? &F_TITLE : &F_TITLE);
    else if (!big)
        ftext(x + pad, ty, "Title", mc, &F_TITLE);

    if (show_caret && slides_focus == 0 && ((ticks / 35) & 1)) {
        char ch[2];
        int k, cx = x + pad;
        ch[1] = 0;
        for (k = 0; k < slides_col && slides_title[idx][k]; k++) {
            ch[0] = slides_title[idx][k];
            cx += ftw(ch, &F_TITLE);
        }
        fill(cx, ty, 2, F_TITLE.h, ACC);
    }

    ty += big ? 56 : 44;
    lh = big ? (F_MID.h + 14) : (F_UI.h + 10);
    for (i = 0; i < slides_nb[idx]; i++) {
        int bx = x + pad;
        aadisc(bx + 4, ty + (big ? F_MID.h : F_UI.h) / 2, big ? 4 : 3, bc, 255);
        scpy(line, slides_body[idx][i], SL_BLEN);
        ftext(bx + 18, ty, line, bc, big ? &F_MID : &F_UI);
        if (show_caret && slides_focus == 1 && slides_bline == i && ((ticks / 35) & 1)) {
            char ch[2];
            int k, cx = bx + 18;
            ch[1] = 0;
            for (k = 0; k < slides_col && slides_body[idx][i][k]; k++) {
                ch[0] = slides_body[idx][i][k];
                cx += ftw(ch, big ? &F_MID : &F_UI);
            }
            fill(cx, ty, 2, big ? F_MID.h : F_UI.h, ACC);
        }
        ty += lh;
    }
}

static void slides_stage_geom(int w, int h, int *sx, int *sy, int *sw, int *sh) {
    /* 16:9 editor stage on the right */
    int left = 168;
    *sw = 540;
    *sh = 304;
    if (*sw > w - left - 24) *sw = w - left - 24;
    *sh = (*sw * 9) / 16;
    *sx = left + (w - left - *sw) / 2;
    *sy = 56 + (h - 56 - 48 - *sh) / 2;
}

static void slides_draw_thumb(int x, int y, int w, int h, int idx, int sel) {
    rrect(x, y, w, h, 8, C_PANEL, 230);
    slides_theme_fill(x + 2, y + 2, w - 4, h - 4, slides_theme);
    if (slides_title[idx][0])
        ftext(x + 8, y + h / 2 - 6, slides_title[idx],
              slides_theme == 1 ? 0x0F172A : 0xF8FAFC, &F_SM);
    if (sel) rstroke(x, y, w, h, 8, ACC, 255);
}

static void slides_draw_present(void) {
    char num[16], a[8], b[8];
    slides_theme_fill(0, 0, FW, FH, slides_theme);
    slides_draw_content(0, 0, FW, FH, slides_sel, 1, 0);
    num_str((uint32_t)(slides_sel + 1), a);
    num_str((uint32_t)slides_n, b);
    scpy(num, a, 16);
    scat(num, " / ");
    scat(num, b);
    {
        uint32_t tc, bc, mc;
        slides_theme_cols(slides_theme, &tc, &bc, &mc);
        ftr(FW - 28, FH - 36, num, mc, &F_UI);
    }
    ftext(28, FH - 36, "Esc to exit",
          slides_theme == 1 ? 0x64748B : 0x94A3B8, &F_SM);
}

static void slides_draw_picker(int x, int y, int w, int h) {
    int i, py, row = 0;
    rrect(x + 80, y + 70, w - 160, h - 140, 14, C_PANEL, 245);
    rstroke(x + 80, y + 70, w - 160, h - 140, 14, ACC, 180);
    ftext(x + 96, y + 82, "Open presentation", C_TXT, &F_UIB);
    ftr(x + w - 96, y + 84, "Esc", C_DIM, &F_SM);
    py = y + 120;
    for (i = 0; i < NFILE; i++) {
        if (!FS[i].used) continue;
        if (!slides_ends(FS[i].name, ".slides")) continue;
        rrect(x + 96, py, w - 192, 28, 8, 0x12182A, 220);
        ftext(x + 108, py + 6, FS[i].name, C_TXT, &F_UI);
        py += 34;
        row++;
        if (row >= 8) break;
    }
    if (row == 0)
        ftc(x + w / 2, y + h / 2, "No .slides files yet", C_DIM, &F_UI);
}

static void slides_draw(int x, int y, int w, int h) {
    int i, ty, sx, sy, sw, sh, bx;
    const char *themes[4] = { "Aurora", "Light", "Accent", "Sunset" };

    if (slides_present) {
        slides_draw_present();
        return;
    }

    /* header */
    ftext(x + 16, y + 12, "Tenketsu Slides", C_TXT, &F_UIB);
    bx = x + 180;
    button(bx, y + 8, 72, 28, "Present", 1); bx += 80;
    button(bx, y + 8, 56, 28, "Save", 0); bx += 62;
    button(bx, y + 8, 56, 28, "Open", 0); bx += 62;
    if (slides_renaming) {
        rrect(bx, y + 8, 140, 28, 8, 0x0F172A, 220);
        rstroke(bx, y + 8, 140, 28, 8, ACC, 220);
        ftext(bx + 8, y + 14, slides_rename, C_TXT, &F_UI);
    } else {
        ftext(bx, y + 14, slides_name, C_DIM, &F_SM);
    }
    if (slides_saved_t && ticks - slides_saved_t < 180)
        ftr(x + w - 16, y + 14, "Saved", 0x4ADE80, &F_SM);

    /* left thumbs (compact 16:9) */
    rrect(x + 12, y + 48, 148, h - 60, 12, C_PANEL, 210);
    {
        int max_vis = (h - 48 - 78) / 62;
        if (max_vis < 1) max_vis = 1;
        if (slides_list_scroll > slides_n - max_vis) {
            slides_list_scroll = slides_n - max_vis;
            if (slides_list_scroll < 0) slides_list_scroll = 0;
        }
        ty = y + 56;
        for (i = slides_list_scroll; i < slides_n && i < slides_list_scroll + max_vis; i++) {
            slides_draw_thumb(x + 22, ty, 128, 54, i, i == slides_sel);
            {
                char sn[8];
                num_str((uint32_t)(i + 1), sn);
                ftext(x + 28, ty + 4, sn, slides_theme == 1 ? 0x64748B : 0x94A3B8, &F_SM);
            }
            ty += 62;
        }
    }
    button(x + 22, y + h - 72, 60, 26, "+ Slide", 1);
    button(x + 88, y + h - 72, 58, 26, "Delete", 2);

    /* stage */
    slides_stage_geom(w, h, &sx, &sy, &sw, &sh);
    rrect(x + sx - 4, y + sy - 4, sw + 8, sh + 8, 10, 0x000000, 50);
    slides_theme_fill(x + sx, y + sy, sw, sh, slides_theme);
    rstroke(x + sx, y + sy, sw, sh, 6, ACC, slides_focus >= 0 ? 160 : 80);
    slides_draw_content(x + sx, y + sy, sw, sh, slides_sel, 0, !slides_picker && !slides_renaming);

    /* title/body hit hints */
    {
        int pad = 28;
        if (slides_focus == 0)
            rstroke(x + sx + pad - 4, y + sy + 24, sw - 2 * pad + 8, F_TITLE.h + 8, 6, ACC, 120);
        else if (slides_focus == 1)
            rstroke(x + sx + pad - 4, y + sy + 68, sw - 2 * pad + 8, sh - 90, 6, ACC, 90);
    }

    /* theme picker */
    bx = x + sx;
    for (i = 0; i < 4; i++) {
        int tw = 72;
        if (i == slides_theme) {
            rrect(bx, y + h - 36, tw, 26, 8, ACC, 230);
            ftc(bx + tw / 2, y + h - 30, themes[i], 0x06121A, &F_SM);
        } else {
            rrect(bx, y + h - 36, tw, 26, 8, C_PANEL, 200);
            ftc(bx + tw / 2, y + h - 30, themes[i], C_DIM, &F_SM);
        }
        bx += tw + 8;
    }

    if (slides_picker) slides_draw_picker(x, y, w, h);
}

static char *slides_cur_buf(int *max) {
    if (slides_focus == 0) {
        *max = SL_TLEN;
        return slides_title[slides_sel];
    }
    if (slides_nb[slides_sel] < 1) {
        slides_nb[slides_sel] = 1;
        slides_body[slides_sel][0][0] = 0;
        slides_bline = 0;
    }
    if (slides_bline < 0) slides_bline = 0;
    if (slides_bline >= slides_nb[slides_sel]) slides_bline = slides_nb[slides_sel] - 1;
    *max = SL_BLEN;
    return slides_body[slides_sel][slides_bline];
}

static void slides_clamp_col(void) {
    int max;
    char *s = slides_cur_buf(&max);
    int n = (int)kstrlen(s);
    if (slides_col < 0) slides_col = 0;
    if (slides_col > n) slides_col = n;
    (void)max;
}

static void slides_insert(char ch) {
    int max, n, i;
    char *s;
    if (slides_renaming) {
        if (slides_rename_n >= 20) return;
        if (ch == ' ') ch = '_';
        slides_rename[slides_rename_n++] = ch;
        slides_rename[slides_rename_n] = 0;
        return;
    }
    s = slides_cur_buf(&max);
    n = (int)kstrlen(s);
    if (n >= max - 1) return;
    for (i = n; i >= slides_col; i--) s[i + 1] = s[i];
    s[slides_col] = ch;
    slides_col++;
    slides_dirty = 1;
}

static void slides_backspace(void) {
    int max, n, i;
    char *s;
    if (slides_renaming) {
        if (slides_rename_n > 0) slides_rename[--slides_rename_n] = 0;
        return;
    }
    s = slides_cur_buf(&max);
    (void)max;
    if (slides_col > 0) {
        n = (int)kstrlen(s);
        for (i = slides_col - 1; i < n; i++) s[i] = s[i + 1];
        slides_col--;
        slides_dirty = 1;
        return;
    }
    if (slides_focus == 1 && slides_bline > 0) {
        /* merge into previous bullet */
        int prev = slides_bline - 1;
        int pn = (int)kstrlen(slides_body[slides_sel][prev]);
        int cn = (int)kstrlen(slides_body[slides_sel][slides_bline]);
        int room = SL_BLEN - 1 - pn;
        if (cn > room) cn = room;
        for (i = 0; i < cn; i++)
            slides_body[slides_sel][prev][pn + i] = slides_body[slides_sel][slides_bline][i];
        slides_body[slides_sel][prev][pn + cn] = 0;
        for (i = slides_bline; i < slides_nb[slides_sel] - 1; i++)
            scpy(slides_body[slides_sel][i], slides_body[slides_sel][i + 1], SL_BLEN);
        slides_nb[slides_sel]--;
        slides_bline = prev;
        slides_col = pn;
        slides_dirty = 1;
    }
}

static void slides_enter(void) {
    int max, n, i, rest_n;
    char *s, rest[SL_BLEN];
    if (slides_renaming) {
        char nm[28];
        int k = 0;
        if (!slides_rename_n) { slides_renaming = 0; return; }
        while (slides_rename[k] && k < 18) { nm[k] = slides_rename[k]; k++; }
        nm[k] = 0;
        if (!slides_ends(nm, ".slides")) scat(nm, ".slides");
        scpy(slides_name, nm, 28);
        slides_renaming = 0;
        slides_dirty = 1;
        return;
    }
    if (slides_focus == 0) {
        slides_focus = 1;
        if (slides_nb[slides_sel] < 1) {
            slides_nb[slides_sel] = 1;
            slides_body[slides_sel][0][0] = 0;
        }
        slides_bline = 0;
        slides_col = (int)kstrlen(slides_body[slides_sel][0]);
        return;
    }
    if (slides_nb[slides_sel] >= SL_BUL) return;
    s = slides_cur_buf(&max);
    (void)max;
    n = (int)kstrlen(s);
    rest_n = 0;
    while (slides_col + rest_n < n && rest_n < SL_BLEN - 1) {
        rest[rest_n] = s[slides_col + rest_n];
        rest_n++;
    }
    rest[rest_n] = 0;
    s[slides_col] = 0;
    for (i = slides_nb[slides_sel]; i > slides_bline + 1; i--)
        scpy(slides_body[slides_sel][i], slides_body[slides_sel][i - 1], SL_BLEN);
    slides_nb[slides_sel]++;
    slides_bline++;
    scpy(slides_body[slides_sel][slides_bline], rest, SL_BLEN);
    slides_col = 0;
    slides_dirty = 1;
}

static void slides_mouse(int lx, int ly, int kind) {
    int i, ty, sx, sy, sw, sh;
    if (kind != 1) return;

    if (slides_present) {
        if (slides_sel + 1 < slides_n) slides_sel++;
        else slides_present = 0;
        return;
    }

    if (slides_picker) {
        int py = 120, row = 0;
        if (!inr(lx, ly, 80, 70, 760 - 160, 520 - 140)) {
            slides_picker = 0;
            return;
        }
        for (i = 0; i < NFILE; i++) {
            if (!FS[i].used) continue;
            if (!slides_ends(FS[i].name, ".slides")) continue;
            if (inr(lx, ly, 96, py, 760 - 192, 28)) {
                slides_load_file(FS[i].name);
                return;
            }
            py += 34;
            row++;
            if (row >= 8) break;
        }
        return;
    }

    if (inr(lx, ly, 180, 8, 72, 28)) { slides_present = 1; return; }
    if (inr(lx, ly, 260, 8, 56, 28)) { slides_save(); return; }
    if (inr(lx, ly, 322, 8, 56, 28)) { slides_picker = 1; return; }

    /* click name to rename */
    if (inr(lx, ly, 384, 8, 200, 28)) {
        slides_renaming = 1;
        scpy(slides_rename, slides_name, 28);
        {
            int n = (int)kstrlen(slides_rename);
            if (n > 7 && slides_ends(slides_rename, ".slides"))
                slides_rename[n - 7] = 0;
        }
        slides_rename_n = (int)kstrlen(slides_rename);
        return;
    }
    slides_renaming = 0;

    /* thumbs */
    {
        int max_vis = (520 - 48 - 78) / 62;
        if (max_vis < 1) max_vis = 1;
        ty = 56;
        for (i = slides_list_scroll; i < slides_n && i < slides_list_scroll + max_vis; i++) {
            if (inr(lx, ly, 22, ty, 128, 54)) {
                slides_sel = i;
                slides_focus = 0;
                slides_col = (int)kstrlen(slides_title[i]);
                return;
            }
            ty += 62;
        }
    }
    if (inr(lx, ly, 22, 520 - 72, 60, 26)) { slides_add(); return; }
    if (inr(lx, ly, 88, 520 - 72, 58, 26)) { slides_delete(); return; }

    /* themes */
    {
        int bx = 0;
        slides_stage_geom(760, 520, &sx, &sy, &sw, &sh);
        bx = sx;
        for (i = 0; i < 4; i++) {
            if (inr(lx, ly, bx, 520 - 36, 72, 26)) {
                slides_theme = i;
                slides_dirty = 1;
                return;
            }
            bx += 80;
        }
    }

    /* stage focus */
    slides_stage_geom(760, 520, &sx, &sy, &sw, &sh);
    if (inr(lx, ly, sx, sy, sw, sh)) {
        if (ly < sy + 60) {
            slides_focus = 0;
            slides_col = (int)kstrlen(slides_title[slides_sel]);
        } else {
            int line, pad = 28, lh = F_UI.h + 10;
            slides_focus = 1;
            if (slides_nb[slides_sel] < 1) {
                slides_nb[slides_sel] = 1;
                slides_body[slides_sel][0][0] = 0;
            }
            line = (ly - (sy + 68)) / lh;
            if (line < 0) line = 0;
            if (line >= slides_nb[slides_sel]) line = slides_nb[slides_sel] - 1;
            slides_bline = line;
            slides_col = (int)kstrlen(slides_body[slides_sel][slides_bline]);
            (void)pad;
        }
    }
}

static void slides_key(char c) {
    if (slides_present) {
        if (c == 27) { slides_present = 0; return; }
        if (c == K_LEFT || c == K_RIGHT || c == K_UP || c == K_DOWN || c == ' ' || c == '\n') {
            if (slides_sel + 1 < slides_n) slides_sel++;
            else slides_present = 0;
        }
        return;
    }
    if (slides_picker) {
        if (c == 27) slides_picker = 0;
        return;
    }
    if (c == 27) { slides_renaming = 0; return; }
    if (c == '\n') { slides_enter(); return; }
    if (c == '\b') { slides_backspace(); return; }
    if (c == K_LEFT) {
        if (slides_col > 0) slides_col--;
        return;
    }
    if (c == K_RIGHT) {
        int max;
        char *s = slides_cur_buf(&max);
        (void)max;
        if (slides_col < (int)kstrlen(s)) slides_col++;
        return;
    }
    if (c >= 32 && c < 127) slides_insert(c);
}

static void slides_tick(void) { }
