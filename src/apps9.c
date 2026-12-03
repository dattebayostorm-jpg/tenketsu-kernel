/* Tenketsu OS — Wikipedia, Search, News, Dictionary, Network (online apps).
 * Included into the kernel; freestanding, no libc. */

/* ================================================================== shared helpers */
static const char *a9_find(const char *hay, const char *needle) {
    int i, j;
    if (!hay || !needle || !needle[0]) return hay;
    for (i = 0; hay[i]; i++) {
        for (j = 0; needle[j] && hay[i + j] == needle[j]; j++) { }
        if (!needle[j]) return hay + i;
    }
    return 0;
}

static int a9_icontains(const char *s, const char *sub) {
    int i, j;
    for (i = 0; s[i]; i++) {
        for (j = 0; sub[j]; j++) {
            char a = s[i + j], b = sub[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (!a || a != b) break;
        }
        if (!sub[j]) return 1;
    }
    return 0;
}

static void a9_spaces_to_us(const char *in, char *out, int max) {
    int i = 0, o = 0;
    while (in[i] == ' ') i++;
    while (in[i] && o < max - 1) {
        out[o++] = (in[i] == ' ') ? '_' : in[i];
        i++;
    }
    while (o > 0 && out[o - 1] == '_') o--;
    out[o] = 0;
}

static void a9_draw_footer(int x, int y, int w, int h, const char *site) {
    char s[96];
    scpy(s, "Live from ", 96);
    scat(s, site);
    scat(s, " via Tenketsu's own network stack");
    ftc(x + w / 2, y + h - 22, s, C_FAINT, &F_SM);
}

static void a9_draw_input(int x, int y, int w, int h, const char *text, int n, int focus, const char *ph) {
    rrect(x, y, w, h, 12, focus ? 0x0B1220 : C_PANEL, 240);
    rstroke(x, y, w, h, 12, focus ? ACC : 0xFFFFFF, focus ? 220 : 40);
    if (n) {
        ftext(x + 12, y + (h - F_UI.h) / 2, text, C_TXT, &F_UI);
        if (focus && (ticks / 50) % 2 == 0)
            fill(x + 12 + ftw(text, &F_UI) + 1, y + (h - F_UI.h) / 2, 2, F_UI.h - 2, ACC);
    } else {
        ftext(x + 12, y + (h - F_UI.h) / 2, ph, C_FAINT, &F_UI);
        if (focus && (ticks / 50) % 2 == 0)
            fill(x + 12, y + (h - F_UI.h) / 2, 2, F_UI.h - 2, ACC);
    }
}

static int a9_wrap_draw(int x, int y, int max_w, int max_h, const char *s, int scroll,
                        uint32_t col, const Font *f, int *out_lines) {
    int cx = x, cy = y, i = 0, line = 0, drawn = 0;
    int lh = f->h + 4;
    char ch[2];
    ch[1] = 0;
    while (s[i]) {
        if (s[i] == '\n') {
            if (line >= scroll) {
                cy += lh;
                drawn++;
                if (cy + lh > y + max_h) break;
            }
            line++;
            cx = x;
            i++;
            continue;
        }
        ch[0] = s[i];
        if (cx + ftw(ch, f) > x + max_w && cx > x) {
            if (line >= scroll) {
                cy += lh;
                drawn++;
                if (cy + lh > y + max_h) break;
            }
            line++;
            cx = x;
        }
        if (line >= scroll && cy + lh <= y + max_h)
            ftext(cx, cy, ch, col, f);
        cx += ftw(ch, f);
        i++;
    }
    if (out_lines) {
        /* recount total wrapped lines */
        int total = 1, cx2 = 0;
        i = 0;
        while (s[i]) {
            if (s[i] == '\n') { total++; cx2 = 0; i++; continue; }
            ch[0] = s[i];
            if (cx2 + ftw(ch, f) > max_w && cx2 > 0) { total++; cx2 = 0; }
            cx2 += ftw(ch, f);
            i++;
        }
        *out_lines = total;
    }
    return drawn;
}

static void a9_resolve(const char *base, const char *href, char *out, int max) {
    if (kstarts(href, "http://") || kstarts(href, "https://")) {
        scpy(out, href, max);
        return;
    }
    if (href[0] == '/') {
        scpy(out, base, max);
        scat(out, href);
        return;
    }
    scpy(out, base, max);
    if (out[0] && out[(int)kstrlen(out) - 1] != '/') scat(out, "/");
    scat(out, href);
}

/* ================================================================== wiki */
#define WIKI_BCAP 200000
#define WIKI_QMAX 64

static char *wiki_buf;
static char *wiki_text;
static char wiki_title[96];
static char wiki_err[80];
static char wiki_q[WIKI_QMAX];
static int wiki_qn, wiki_focus, wiki_scroll, wiki_ok, wiki_total_lines;

static void wiki_filter(const char *src) {
    int i = 0, o = 0, first = 1;
    wiki_title[0] = 0;
    wiki_text[0] = 0;
    while (src[i]) {
        char line[240];
        int lp = 0, junk;
        while (src[i] && src[i] != '\n' && lp < 238) line[lp++] = src[i++];
        line[lp] = 0;
        if (src[i] == '\n') i++;
        while (lp > 0 && (line[lp - 1] == ' ' || line[lp - 1] == '\r')) line[--lp] = 0;
        {
            int s = 0;
            while (line[s] == ' ') s++;
            if (s) {
                int k = 0;
                while (line[s + k]) { line[k] = line[s + k]; k++; }
                line[k] = 0;
                lp = k;
            }
        }
        if (!line[0]) {
            if (o && wiki_text[o - 1] != '\n' && o < WIKI_BCAP / 2 - 2)
                wiki_text[o++] = '\n';
            continue;
        }
        junk = 0;
        if (lp < 4 || line[0] == '[') junk = 1;
        if (kstarts(line, "Jump to") || kstarts(line, "From Wikipedia") ||
            kstarts(line, "Coordinates") || kstarts(line, "This article"))
            junk = 1;
        if (junk) continue;
        if (first) {
            scpy(wiki_title, line, 96);
            first = 0;
            continue;
        }
        {
            int k = 0;
            while (line[k] && o < WIKI_BCAP / 2 - 3) wiki_text[o++] = line[k++];
            wiki_text[o++] = '\n';
            wiki_text[o] = 0;
        }
    }
    if (!wiki_title[0]) scpy(wiki_title, wiki_q, 96);
}

static void wiki_fetch(const char *term) {
    char path[80], url[160];
    int n, tn;
    wiki_err[0] = 0;
    wiki_ok = 0;
    wiki_scroll = 0;
    if (!wiki_buf) {
        wiki_buf = kmalloc(WIKI_BCAP);
        wiki_text = wiki_buf + WIKI_BCAP / 2;
    }
    if (!term || !term[0]) {
        scpy(wiki_err, "Type a topic to search", 80);
        return;
    }
    a9_spaces_to_us(term, path, 80);
    scpy(url, "https://en.wikipedia.org/wiki/", 160);
    scat(url, path);
    n = web_get(url, wiki_buf, WIKI_BCAP / 2 - 1);
    if (n < 0) {
        scpy(wiki_err, "No internet connection", 80);
        return;
    }
    tn = html_to_text(wiki_buf, n, wiki_text, WIKI_BCAP / 2 - 1);
    if (tn <= 0) {
        scpy(wiki_err, "Could not read that article", 80);
        return;
    }
    /* filter into the front half temporarily via copy */
    {
        char *tmp = wiki_buf;
        int k = 0;
        while (wiki_text[k] && k < WIKI_BCAP / 2 - 1) {
            tmp[k] = wiki_text[k];
            k++;
        }
        tmp[k] = 0;
        wiki_filter(tmp);
    }
    wiki_ok = 1;
    wiki_total_lines = 0;
}

static void wiki_open(void) {
    wiki_focus = 0;
    wiki_qn = 0;
    wiki_q[0] = 0;
    wiki_scroll = 0;
    wiki_err[0] = 0;
    scpy(wiki_q, "India", WIKI_QMAX);
    wiki_qn = 5;
    wiki_fetch("India");
}

static void wiki_draw(int x, int y, int w, int h) {
    int pad = 16;
    int box_y = 48, box_h = 34;
    int paper_y = 96, paper_h = h - paper_y - 48;
    int btn_w = 70;

    ftext(x + pad, y + 12, "Wikipedia", C_TXT, &F_TITLE);

    a9_draw_input(x + pad, y + box_y, w - 2 * pad - btn_w - 76, box_h,
                  wiki_q, wiki_qn, wiki_focus, "Search Wikipedia...");
    button(x + w - pad - btn_w - 72, y + box_y + 3, 32, 28, "Up", 0);
    button(x + w - pad - btn_w - 36, y + box_y + 3, 32, 28, "Dn", 0);
    button(x + w - pad - btn_w, y + box_y + 3, btn_w, 28, "Go", 1);

    rrect(x + pad, y + paper_y, w - 2 * pad, paper_h, 14, 0xF8FAFC, 250);
    rstroke(x + pad, y + paper_y, w - 2 * pad, paper_h, 14, 0xFFFFFF, 60);

    if (wiki_err[0] && !wiki_ok) {
        ftc(x + w / 2, y + paper_y + paper_h / 2 - 8, wiki_err, 0x64748B, &F_UI);
    } else if (wiki_ok) {
        ftext(x + pad + 18, y + paper_y + 14, wiki_title, 0x0F172A, &F_TITLE);
        a9_wrap_draw(x + pad + 18, y + paper_y + 48, w - 2 * pad - 44, paper_h - 64,
                     wiki_text, wiki_scroll, 0x1E293B, &F_UI, &wiki_total_lines);
        if (wiki_total_lines > 12) {
            int track = paper_h - 70;
            int th = track * 8 / (wiki_total_lines > 8 ? wiki_total_lines : 8);
            int max_s = wiki_total_lines - 8;
            int ty;
            if (th < 24) th = 24;
            if (max_s < 1) max_s = 1;
            ty = y + paper_y + 48 + (track - th) * wiki_scroll / max_s;
            rrect(x + w - pad - 14, ty, 5, th, 2, 0x94A3B8, 180);
        }
    }

    a9_draw_footer(x, y, w, h, "en.wikipedia.org");
}

static void wiki_go(void) {
    if (wiki_qn) {
        wiki_q[wiki_qn] = 0;
        wiki_fetch(wiki_q);
    }
}

static void wiki_mouse(int lx, int ly, int kind) {
    int pad = 16;
    int box_y = 48, box_h = 34;
    int btn_w = 70;
    int page = 14;
    if (kind == 4) {
        wiki_scroll -= page;
        if (wiki_scroll < 0) wiki_scroll = 0;
        return;
    }
    if (kind != 1) return;
    if (inr(lx, ly, pad, box_y, 640 - 2 * pad - btn_w - 76, box_h)) {
        wiki_focus = 1;
        return;
    }
    wiki_focus = 0;
    if (inr(lx, ly, 640 - pad - btn_w - 72, box_y + 3, 32, 28)) {
        wiki_scroll -= page;
        if (wiki_scroll < 0) wiki_scroll = 0;
        return;
    }
    if (inr(lx, ly, 640 - pad - btn_w - 36, box_y + 3, 32, 28)) {
        wiki_scroll += page;
        return;
    }
    if (inr(lx, ly, 640 - pad - btn_w, box_y + 3, btn_w, 28)) wiki_go();
}

static void wiki_key(char c) {
    int page = 14;
    if (!wiki_focus) {
        if (c == K_UP) {
            wiki_scroll -= 3;
            if (wiki_scroll < 0) wiki_scroll = 0;
            return;
        }
        if (c == K_DOWN) { wiki_scroll += 3; return; }
        if (c == K_LEFT) {
            wiki_scroll -= page;
            if (wiki_scroll < 0) wiki_scroll = 0;
            return;
        }
        if (c == K_RIGHT) { wiki_scroll += page; return; }
        if (c >= ' ' && c < 127) {
            wiki_focus = 1;
            wiki_qn = 0;
            wiki_q[0] = 0;
        } else
            return;
    }
    if (c == '\n') { wiki_focus = 0; wiki_go(); return; }
    if (c == 27) { wiki_focus = 0; return; }
    if (c == '\b') {
        if (wiki_qn) {
            wiki_qn--;
            wiki_q[wiki_qn] = 0;
        }
        return;
    }
    if (c == K_UP || c == K_DOWN || c == K_LEFT || c == K_RIGHT) {
        wiki_focus = 0;
        wiki_key(c);
        return;
    }
    if (c >= ' ' && c < 127 && wiki_qn < WIKI_QMAX - 1) {
        wiki_q[wiki_qn++] = c;
        wiki_q[wiki_qn] = 0;
    }
}

static void wiki_tick(void) { }

/* ================================================================== search */
#define SEARCH_BCAP 200000
#define SEARCH_QMAX 80
#define SEARCH_MAX 10

static char *search_buf;
static char search_q[SEARCH_QMAX];
static int search_qn, search_focus, search_n, search_ok;
static char search_err[80];
static char search_title[SEARCH_MAX][80];
static char search_url[SEARCH_MAX][220];
static char search_snip[SEARCH_MAX][140];
static int search_scroll;

static void search_parse(const char *html) {
    const char *p = html;
    search_n = 0;
    while (p && *p && search_n < SEARCH_MAX) {
        const char *a = a9_find(p, "<a href=\"/read.php?a=");
        int ui, ti, si;
        const char *t;
        if (!a) {
            a = a9_find(p, "<a href='/read.php?a=");
            if (!a) break;
            a += 21;
        } else
            a += 21;
        ui = 0;
        while (a[ui] && a[ui] != '"' && a[ui] != '\'' && ui < 218) {
            search_url[search_n][ui] = a[ui];
            ui++;
        }
        search_url[search_n][ui] = 0;
        t = a + ui;
        while (*t && *t != '>') t++;
        if (*t) t++;
        ti = 0;
        while (*t && *t != '<' && ti < 78) {
            if ((unsigned char)*t >= 32) search_title[search_n][ti++] = *t;
            t++;
        }
        search_title[search_n][ti] = 0;
        /* skip </a> */
        if (kstarts(t, "</a>") || kstarts(t, "</A>")) t += 4;
        si = 0;
        search_snip[search_n][0] = 0;
        while (*t && si < 138) {
            if (*t == '<') {
                if (kstarts(t, "<a ") || kstarts(t, "<A ") || kstarts(t, "<a\t")) break;
                while (*t && *t != '>') t++;
                if (*t) t++;
                continue;
            }
            if (*t == '\n' || *t == '\r') { t++; continue; }
            if (*t == '&') {
                if (kstarts(t, "&amp;")) { search_snip[search_n][si++] = '&'; t += 5; continue; }
                if (kstarts(t, "&lt;")) { search_snip[search_n][si++] = '<'; t += 4; continue; }
                if (kstarts(t, "&gt;")) { search_snip[search_n][si++] = '>'; t += 4; continue; }
                if (kstarts(t, "&quot;")) { search_snip[search_n][si++] = '"'; t += 6; continue; }
                while (*t && *t != ';') t++;
                if (*t) t++;
                continue;
            }
            if ((unsigned char)*t >= 32) search_snip[search_n][si++] = *t;
            t++;
        }
        search_snip[search_n][si] = 0;
        while (si > 0 && search_snip[search_n][si - 1] == ' ')
            search_snip[search_n][--si] = 0;
        if (ti > 0 && search_url[search_n][0]) search_n++;
        p = t;
    }
}

static void search_fetch(void) {
    char enc[160], url[220];
    int n;
    search_err[0] = 0;
    search_ok = 0;
    search_n = 0;
    search_scroll = 0;
    if (!search_buf) search_buf = kmalloc(SEARCH_BCAP);
    if (!search_qn) {
        scpy(search_err, "Type something to search", 80);
        return;
    }
    search_q[search_qn] = 0;
    urlenc(search_q, enc, 160);
    scpy(url, "http://frogfind.com/?q=", 220);
    scat(url, enc);
    n = web_get(url, search_buf, SEARCH_BCAP - 1);
    if (n < 0) {
        scpy(search_err, "No internet connection", 80);
        return;
    }
    search_parse(search_buf);
    if (!search_n) scpy(search_err, "No results found", 80);
    else search_ok = 1;
}

static void search_open(void) {
    search_focus = 1;
    search_qn = 0;
    search_q[0] = 0;
    search_n = 0;
    search_ok = 0;
    search_scroll = 0;
    search_err[0] = 0;
}

static void search_open_result(int i) {
    char enc[240], nav[320];
    if (i < 0 || i >= search_n) return;
    urlenc(search_url[i], enc, 240);
    scpy(nav, "http://frogfind.com/read.php?a=", 320);
    scat(nav, enc);
    b_navigate(nav, 1);
    want_open = A_BROWSER;
}

static void search_draw(int x, int y, int w, int h) {
    int pad = 16;
    int box_y = 48, box_h = 34;
    int list_y = 96;
    int row_h = 72;
    int i, max_vis, yy;

    ftext(x + pad, y + 12, "Tenketsu Search", C_TXT, &F_TITLE);
    a9_draw_input(x + pad, y + box_y, w - 2 * pad - 88, box_h,
                  search_q, search_qn, search_focus, "Search the web...");
    button(x + w - pad - 80, y + box_y + 3, 80, 28, "Search", 1);

    if (search_err[0] && !search_ok)
        ftc(x + w / 2, y + h / 2, search_err, C_DIM, &F_UI);
    else if (search_ok) {
        max_vis = (h - list_y - 36) / row_h;
        if (search_scroll > search_n - max_vis) {
            search_scroll = search_n - max_vis;
            if (search_scroll < 0) search_scroll = 0;
        }
        yy = y + list_y;
        for (i = search_scroll; i < search_n && i < search_scroll + max_vis; i++) {
            int ry = yy + (i - search_scroll) * row_h;
            int hov = inr(mx, my, x + pad, ry, w - 2 * pad, row_h - 8);
            rrect(x + pad, ry, w - 2 * pad, row_h - 8, 12, hov ? 0x243049 : C_PANEL, 230);
            ftext(x + pad + 14, ry + 8, search_title[i], ACC, &F_UIB);
            ftext(x + pad + 14, ry + 28, search_url[i], C_FAINT, &F_SM);
            ftext(x + pad + 14, ry + 46, search_snip[i], C_DIM, &F_SM);
        }
    } else {
        ftc(x + w / 2, y + h / 2 - 10, "Search with FrogFind", C_DIM, &F_UI);
        ftc(x + w / 2, y + h / 2 + 14, "Results open in the Browser", C_FAINT, &F_SM);
    }

    a9_draw_footer(x, y, w, h, "frogfind.com");
}

static void search_mouse(int lx, int ly, int kind) {
    int pad = 16;
    int box_y = 48, box_h = 34;
    int list_y = 96;
    int row_h = 72;
    int i, max_vis;
    if (kind == 4) {
        if (search_scroll > 0) search_scroll--;
        return;
    }
    if (kind != 1) return;
    if (inr(lx, ly, pad, box_y, 640 - 2 * pad - 88, box_h)) {
        search_focus = 1;
        return;
    }
    search_focus = 0;
    if (inr(lx, ly, 640 - pad - 80, box_y + 3, 80, 28)) {
        search_fetch();
        return;
    }
    max_vis = (480 - list_y - 36) / row_h;
    for (i = search_scroll; i < search_n && i < search_scroll + max_vis; i++) {
        int ry = list_y + (i - search_scroll) * row_h;
        if (inr(lx, ly, pad, ry, 640 - 2 * pad, row_h - 8)) {
            search_open_result(i);
            return;
        }
    }
}

static void search_key(char c) {
    if (!search_focus) {
        if (c == K_UP) {
            if (search_scroll > 0) search_scroll--;
            return;
        }
        if (c == K_DOWN) {
            search_scroll++;
            return;
        }
        if (c >= ' ' && c < 127) {
            search_focus = 1;
            search_qn = 0;
            search_q[0] = 0;
        } else
            return;
    }
    if (c == '\n') { search_focus = 0; search_fetch(); return; }
    if (c == 27) { search_focus = 0; return; }
    if (c == '\b') {
        if (search_qn) {
            search_qn--;
            search_q[search_qn] = 0;
        }
        return;
    }
    if (c == K_UP || c == K_DOWN) {
        search_focus = 0;
        search_key(c);
        return;
    }
    if (c >= ' ' && c < 127 && search_qn < SEARCH_QMAX - 1) {
        search_q[search_qn++] = c;
        search_q[search_qn] = 0;
    }
}

static void search_tick(void) { }

/* ================================================================== headlines */
#define HEADLINES_BCAP 200000
#define HEADLINES_MAX 24

static char *headlines_buf;
static char headlines_err[80];
static int headlines_n, headlines_ok, headlines_scroll;
static char headlines_title[HEADLINES_MAX][120];
static char headlines_href[HEADLINES_MAX][220];

static void headlines_parse(const char *html) {
    const char *p = html;
    headlines_n = 0;
    while (p && *p && headlines_n < HEADLINES_MAX) {
        const char *a = a9_find(p, "<a ");
        const char *h, *t;
        char href[220];
        int hi = 0, ti = 0, dup, i;
        if (!a) {
            a = a9_find(p, "<A ");
            if (!a) break;
        }
        h = a9_find(a, "href=\"");
        if (!h) {
            h = a9_find(a, "href='");
            if (!h) { p = a + 2; continue; }
            h += 6;
        } else
            h += 6;
        while (h[hi] && h[hi] != '"' && h[hi] != '\'' && hi < 218) {
            href[hi] = h[hi];
            hi++;
        }
        href[hi] = 0;
        t = h + hi;
        while (*t && *t != '>') t++;
        if (*t) t++;
        ti = 0;
        while (*t && *t != '<' && ti < 118) {
            if (*t == '&') {
                if (kstarts(t, "&amp;")) { headlines_title[headlines_n][ti++] = '&'; t += 5; continue; }
                while (*t && *t != ';') t++;
                if (*t) t++;
                continue;
            }
            if (*t == '\n' || *t == '\r') { t++; continue; }
            if ((unsigned char)*t >= 32) headlines_title[headlines_n][ti++] = *t;
            t++;
        }
        headlines_title[headlines_n][ti] = 0;
        /* trim */
        while (ti > 0 && headlines_title[headlines_n][ti - 1] == ' ')
            headlines_title[headlines_n][--ti] = 0;
        p = t;
        if (ti <= 25) continue;
        if (!href[0] || href[0] == '#' || kstarts(href, "javascript:")) continue;
        dup = 0;
        for (i = 0; i < headlines_n; i++) {
            if (kstreq(headlines_title[i], headlines_title[headlines_n])) { dup = 1; break; }
        }
        if (dup) continue;
        a9_resolve("http://68k.news", href, headlines_href[headlines_n], 220);
        headlines_n++;
    }
}

static void headlines_fetch(void) {
    int n;
    headlines_err[0] = 0;
    headlines_ok = 0;
    headlines_n = 0;
    headlines_scroll = 0;
    if (!headlines_buf) headlines_buf = kmalloc(HEADLINES_BCAP);
    n = web_get("http://68k.news/", headlines_buf, HEADLINES_BCAP - 1);
    if (n < 0) {
        scpy(headlines_err, "No internet connection", 80);
        return;
    }
    headlines_parse(headlines_buf);
    if (!headlines_n) scpy(headlines_err, "No headlines found", 80);
    else headlines_ok = 1;
}

static void headlines_open(void) {
    headlines_scroll = 0;
    headlines_fetch();
}

static void headlines_draw(int x, int y, int w, int h) {
    int pad = 16;
    int list_y = 56;
    int row_h = 52;
    int i, max_vis, yy;
    static const uint32_t bars[6] = { 0xF43F5E, 0xF59E0B, 0x22C55E, 0x3B82F6, 0xA855F7, 0x06B6D4 };

    ftext(x + pad, y + 12, "News Reader", C_TXT, &F_TITLE);
    button(x + w - pad - 90, y + 10, 90, 28, "Refresh", 1);

    if (headlines_err[0] && !headlines_ok) {
        ftc(x + w / 2, y + h / 2, headlines_err, C_DIM, &F_UI);
    } else {
        max_vis = (h - list_y - 36) / row_h;
        if (headlines_scroll > headlines_n - max_vis) {
            headlines_scroll = headlines_n - max_vis;
            if (headlines_scroll < 0) headlines_scroll = 0;
        }
        yy = y + list_y;
        for (i = headlines_scroll; i < headlines_n && i < headlines_scroll + max_vis; i++) {
            int ry = yy + (i - headlines_scroll) * row_h;
            int hov = inr(mx, my, x + pad, ry, w - 2 * pad, row_h - 8);
            rrect(x + pad, ry, w - 2 * pad, row_h - 8, 12, hov ? 0x243049 : C_PANEL, 230);
            fill(x + pad + 10, ry + 10, 4, row_h - 28, bars[i % 6]);
            ftext(x + pad + 24, ry + 14, headlines_title[i], C_TXT, &F_UI);
        }
    }

    a9_draw_footer(x, y, w, h, "68k.news");
}

static void headlines_open_one(int i) {
    if (i < 0 || i >= headlines_n) return;
    b_navigate(headlines_href[i], 1);
    want_open = A_BROWSER;
}

static void headlines_mouse(int lx, int ly, int kind) {
    int pad = 16;
    int list_y = 56;
    int row_h = 52;
    int i, max_vis;
    if (kind == 4) {
        if (headlines_scroll > 0) headlines_scroll--;
        return;
    }
    if (kind != 1) return;
    if (inr(lx, ly, 560 - pad - 90, 10, 90, 28)) {
        headlines_fetch();
        return;
    }
    max_vis = (480 - list_y - 36) / row_h;
    for (i = headlines_scroll; i < headlines_n && i < headlines_scroll + max_vis; i++) {
        int ry = list_y + (i - headlines_scroll) * row_h;
        if (inr(lx, ly, pad, ry, 560 - 2 * pad, row_h - 8)) {
            headlines_open_one(i);
            return;
        }
    }
}

static void headlines_key(char c) {
    if (c == K_UP) {
        if (headlines_scroll > 0) headlines_scroll--;
    } else if (c == K_DOWN) {
        headlines_scroll++;
    } else if (c == '\n' && headlines_n) {
        headlines_open_one(headlines_scroll);
    }
}

static void headlines_tick(void) { }

/* ================================================================== dict */
#define DICT_BCAP 200000
#define DICT_QMAX 48

static char *dict_buf;
static char *dict_text;
static char dict_q[DICT_QMAX];
static int dict_qn, dict_focus, dict_ok, dict_scroll;
static char dict_err[80];
static char dict_pos[32];
static char dict_word[DICT_QMAX];

static void dict_build_body(const char *src) {
    int i = 0, o = 0, lines = 0, mode = 0;
    dict_text[0] = 0;
    dict_pos[0] = 0;
    while (src[i] && lines < 25) {
        char line[200];
        int lp = 0, s;
        while (src[i] && src[i] != '\n' && lp < 198) line[lp++] = src[i++];
        line[lp] = 0;
        if (src[i] == '\n') i++;
        s = 0;
        while (line[s] == ' ') s++;
        if (!line[s]) continue;
        if (!mode) {
            if (a9_icontains(line + s, "Noun") || a9_icontains(line + s, "Verb") ||
                a9_icontains(line + s, "Adjective")) {
                mode = 1;
                if (a9_icontains(line + s, "Noun")) scpy(dict_pos, "Noun", 32);
                else if (a9_icontains(line + s, "Verb")) scpy(dict_pos, "Verb", 32);
                else scpy(dict_pos, "Adjective", 32);
                continue;
            }
            continue;
        }
        if (line[s] == '[' && lp < 8) continue;
        {
            int k = s;
            while (line[k] && o < DICT_BCAP / 2 - 3) dict_text[o++] = line[k++];
            dict_text[o++] = '\n';
            dict_text[o] = 0;
            lines++;
        }
    }
    if (!mode) {
        /* fallback: first 25 non-empty lines */
        i = 0;
        o = 0;
        lines = 0;
        dict_pos[0] = 0;
        while (src[i] && lines < 25) {
            char line[200];
            int lp = 0, s;
            while (src[i] && src[i] != '\n' && lp < 198) line[lp++] = src[i++];
            line[lp] = 0;
            if (src[i] == '\n') i++;
            s = 0;
            while (line[s] == ' ') s++;
            if (!line[s] || lp < 3 || line[s] == '[') continue;
            {
                int k = s;
                while (line[k] && o < DICT_BCAP / 2 - 3) dict_text[o++] = line[k++];
                dict_text[o++] = '\n';
                dict_text[o] = 0;
                lines++;
            }
        }
    }
}

static void dict_fetch(void) {
    char path[64], url[160];
    int n, tn;
    dict_err[0] = 0;
    dict_ok = 0;
    dict_scroll = 0;
    if (!dict_buf) {
        dict_buf = kmalloc(DICT_BCAP);
        dict_text = dict_buf + DICT_BCAP / 2;
    }
    if (!dict_qn) {
        scpy(dict_err, "Type a word to look up", 80);
        return;
    }
    dict_q[dict_qn] = 0;
    scpy(dict_word, dict_q, DICT_QMAX);
    a9_spaces_to_us(dict_q, path, 64);
    scpy(url, "https://en.wiktionary.org/wiki/", 160);
    scat(url, path);
    n = web_get(url, dict_buf, DICT_BCAP / 2 - 1);
    if (n < 0) {
        scpy(dict_err, "No internet connection", 80);
        return;
    }
    tn = html_to_text(dict_buf, n, dict_text, DICT_BCAP / 2 - 1);
    if (tn <= 0) {
        scpy(dict_err, "No definition found", 80);
        return;
    }
    {
        char *tmp = dict_buf;
        int k = 0;
        while (dict_text[k] && k < DICT_BCAP / 2 - 1) {
            tmp[k] = dict_text[k];
            k++;
        }
        tmp[k] = 0;
        dict_build_body(tmp);
    }
    if (!dict_text[0]) {
        scpy(dict_err, "No definition found", 80);
        return;
    }
    dict_ok = 1;
}

static void dict_open(void) {
    dict_focus = 1;
    dict_qn = 0;
    dict_q[0] = 0;
    dict_ok = 0;
    dict_scroll = 0;
    dict_err[0] = 0;
    dict_word[0] = 0;
    dict_pos[0] = 0;
}

static void dict_draw(int x, int y, int w, int h) {
    int pad = 16;
    int box_y = 48, box_h = 34;
    int card_y = 96, card_h = h - card_y - 40;
    int total = 0;

    ftext(x + pad, y + 12, "Dictionary", C_TXT, &F_TITLE);
    a9_draw_input(x + pad, y + box_y, w - 2 * pad - 88, box_h,
                  dict_q, dict_qn, dict_focus, "Look up a word...");
    button(x + w - pad - 80, y + box_y + 3, 80, 28, "Define", 1);

    rrect(x + pad, y + card_y, w - 2 * pad, card_h, 14, C_PANEL, 230);

    if (dict_err[0] && !dict_ok) {
        ftc(x + w / 2, y + card_y + card_h / 2, dict_err, C_DIM, &F_UI);
    } else if (dict_ok) {
        ftext(x + pad + 18, y + card_y + 14, dict_word, C_TXT, &F_TITLE);
        if (dict_pos[0]) {
            int pw = ftw(dict_pos, &F_SM) + 20;
            rrect(x + pad + 18, y + card_y + 48, pw, 22, 10, ACC, 200);
            ftc(x + pad + 18 + pw / 2, y + card_y + 52, dict_pos, C_TXT, &F_SM);
            a9_wrap_draw(x + pad + 18, y + card_y + 80, w - 2 * pad - 40, card_h - 96,
                         dict_text, dict_scroll, C_TXT, &F_UI, &total);
        } else {
            a9_wrap_draw(x + pad + 18, y + card_y + 52, w - 2 * pad - 40, card_h - 68,
                         dict_text, dict_scroll, C_TXT, &F_UI, &total);
        }
    } else {
        ftc(x + w / 2, y + card_y + card_h / 2 - 8, "Definitions from Wiktionary", C_DIM, &F_UI);
    }

    a9_draw_footer(x, y, w, h, "en.wiktionary.org");
}

static void dict_mouse(int lx, int ly, int kind) {
    int pad = 16;
    int box_y = 48, box_h = 34;
    if (kind == 4) {
        dict_scroll -= 8;
        if (dict_scroll < 0) dict_scroll = 0;
        return;
    }
    if (kind != 1) return;
    if (inr(lx, ly, pad, box_y, 520 - 2 * pad - 88, box_h)) {
        dict_focus = 1;
        return;
    }
    dict_focus = 0;
    if (inr(lx, ly, 520 - pad - 80, box_y + 3, 80, 28)) dict_fetch();
}

static void dict_key(char c) {
    if (!dict_focus) {
        if (c == K_UP) {
            dict_scroll -= 2;
            if (dict_scroll < 0) dict_scroll = 0;
            return;
        }
        if (c == K_DOWN) { dict_scroll += 2; return; }
        if (c >= ' ' && c < 127) {
            dict_focus = 1;
            dict_qn = 0;
            dict_q[0] = 0;
        } else
            return;
    }
    if (c == '\n') { dict_focus = 0; dict_fetch(); return; }
    if (c == 27) { dict_focus = 0; return; }
    if (c == '\b') {
        if (dict_qn) {
            dict_qn--;
            dict_q[dict_qn] = 0;
        }
        return;
    }
    if (c == K_UP || c == K_DOWN) {
        dict_focus = 0;
        dict_key(c);
        return;
    }
    if (c >= ' ' && c < 127 && dict_qn < DICT_QMAX - 1) {
        dict_q[dict_qn++] = c;
        dict_q[dict_qn] = 0;
    }
}

static void dict_tick(void) { }

/* ================================================================== netinfo */
#define NETINFO_BCAP 200000
#define NETINFO_HMAX 64

static char *netinfo_buf;
static char netinfo_host[NETINFO_HMAX];
static int netinfo_hn, netinfo_focus; /* 1 = DNS host input */
static char netinfo_pub[40];
static char netinfo_dns[40];
static char netinfo_speed[48];
static char netinfo_err[80];
static int netinfo_pub_ok, netinfo_dns_ok, netinfo_spd_ok;

static void netinfo_open(void) {
    netinfo_hn = 0;
    netinfo_host[0] = 0;
    netinfo_focus = 0;
    netinfo_pub[0] = 0;
    netinfo_dns[0] = 0;
    netinfo_speed[0] = 0;
    netinfo_err[0] = 0;
    netinfo_pub_ok = netinfo_dns_ok = netinfo_spd_ok = 0;
    if (!net_up) net_init();
}

static void netinfo_check_pub(void) {
    int n, i, o;
    netinfo_err[0] = 0;
    netinfo_pub_ok = 0;
    if (!netinfo_buf) netinfo_buf = kmalloc(NETINFO_BCAP);
    n = web_get("http://ifconfig.me/ip", netinfo_buf, 256);
    if (n < 0) {
        scpy(netinfo_err, "No internet connection", 80);
        scpy(netinfo_pub, "unavailable", 40);
        return;
    }
    o = 0;
    for (i = 0; i < n && o < 38; i++) {
        char c = netinfo_buf[i];
        if ((c >= '0' && c <= '9') || c == '.') netinfo_pub[o++] = c;
        else if (c == '\n' || c == '\r') break;
    }
    netinfo_pub[o] = 0;
    if (!o) scpy(netinfo_pub, "unknown", 40);
    netinfo_pub_ok = 1;
}

static void netinfo_lookup(void) {
    uint32_t ip;
    netinfo_err[0] = 0;
    netinfo_dns_ok = 0;
    if (!netinfo_hn) {
        scpy(netinfo_dns, "enter a host name", 40);
        return;
    }
    netinfo_host[netinfo_hn] = 0;
    if (!net_up) net_init();
    ip = dns_resolve(netinfo_host);
    if (!ip) {
        scpy(netinfo_dns, "not found", 40);
        return;
    }
    ip_str(ip, netinfo_dns);
    netinfo_dns_ok = 1;
}

static void netinfo_run_speed(void) {
    uint32_t t0, dt;
    int n, kb, kbs;
    char a[12], b[12];
    netinfo_err[0] = 0;
    netinfo_spd_ok = 0;
    if (!netinfo_buf) netinfo_buf = kmalloc(NETINFO_BCAP);
    t0 = ticks;
    n = web_get("http://speedtest.tele2.net/100KB.zip", netinfo_buf, NETINFO_BCAP - 1);
    dt = ticks - t0;
    if (n < 0) {
        scpy(netinfo_err, "No internet connection", 80);
        scpy(netinfo_speed, "failed", 48);
        return;
    }
    if (dt == 0) dt = 1;
    kb = n / 1024;
    if (kb < 1) kb = 1;
    /* 100 ticks = 1 second */
    kbs = (kb * 100) / (int)dt;
    num_str((uint32_t)kbs, a);
    num_str((uint32_t)kb, b);
    scpy(netinfo_speed, a, 48);
    scat(netinfo_speed, " KB/s  (");
    scat(netinfo_speed, b);
    scat(netinfo_speed, " KB)");
    netinfo_spd_ok = 1;
}

static void netinfo_draw(int x, int y, int w, int h) {
    int pad = 16;
    int card_w = w - 2 * pad;
    int cy = y + 48;
    char ip[24];
    uint32_t on_col = net_up ? 0x22C55E : 0xF43F5E;

    ftext(x + pad, y + 12, "Network", C_TXT, &F_TITLE);

    /* Connection */
    rrect(x + pad, cy, card_w, 70, 14, C_PANEL, 230);
    aadisc(x + pad + 22, cy + 35, 8, on_col, 255);
    ftext(x + pad + 42, cy + 14, "Connection", C_TXT, &F_UIB);
    if (!net_found)
        ftext(x + pad + 42, cy + 38, "No network card detected", C_DIM, &F_SM);
    else if (net_up) {
        ip_str(myip, ip);
        {
            char s[64];
            scpy(s, "Online  -  local IP ", 64);
            scat(s, ip);
            ftext(x + pad + 42, cy + 38, s, C_DIM, &F_SM);
        }
    } else
        ftext(x + pad + 42, cy + 38, "Offline", C_DIM, &F_SM);

    cy += 82;
    /* Public IP */
    rrect(x + pad, cy, card_w, 70, 14, C_PANEL, 230);
    ftext(x + pad + 16, cy + 14, "Public IP", C_TXT, &F_UIB);
    ftext(x + pad + 16, cy + 38, netinfo_pub_ok ? netinfo_pub : (netinfo_pub[0] ? netinfo_pub : "Not checked yet"),
          netinfo_pub_ok ? C_TXT : C_DIM, &F_UI);
    button(x + w - pad - 90, cy + 20, 80, 28, "Check", 1);

    cy += 82;
    /* DNS */
    rrect(x + pad, cy, card_w, 96, 14, C_PANEL, 230);
    ftext(x + pad + 16, cy + 12, "DNS lookup", C_TXT, &F_UIB);
    a9_draw_input(x + pad + 16, cy + 40, card_w - 120, 30,
                  netinfo_host, netinfo_hn, netinfo_focus == 1, "Host name (e.g. example.com)");
    button(x + w - pad - 90, cy + 40, 80, 28, "Resolve", 0);
    ftext(x + pad + 16, cy + 76,
          netinfo_dns[0] ? netinfo_dns : "IP will appear here",
          netinfo_dns_ok ? 0x4ADE80 : C_FAINT, &F_SM);

    cy += 108;
    /* Speed test */
    rrect(x + pad, cy, card_w, 70, 14, C_PANEL, 230);
    ftext(x + pad + 16, cy + 14, "Speed test", C_TXT, &F_UIB);
    ftext(x + pad + 16, cy + 38,
          netinfo_speed[0] ? netinfo_speed : "Downloads 100 KB and times it",
          netinfo_spd_ok ? C_TXT : C_DIM, &F_SM);
    button(x + w - pad - 110, cy + 20, 100, 28, "Speed test", 1);

    if (netinfo_err[0])
        ftc(x + w / 2, y + h - 40, netinfo_err, 0xF87171, &F_SM);
    else
        a9_draw_footer(x, y, w, h, "ifconfig.me / tele2");
}

static void netinfo_mouse(int lx, int ly, int kind) {
    int pad = 16;
    int card_w = 520 - 2 * pad;
    int cy;
    if (kind != 1) return;

    cy = 48;
    /* public check */
    cy += 82;
    if (inr(lx, ly, 520 - pad - 90, cy + 20, 80, 28)) {
        netinfo_check_pub();
        return;
    }

    cy += 82;
    if (inr(lx, ly, pad + 16, cy + 40, card_w - 120, 30)) {
        netinfo_focus = 1;
        return;
    }
    if (inr(lx, ly, 520 - pad - 90, cy + 40, 80, 28)) {
        netinfo_focus = 0;
        netinfo_lookup();
        return;
    }

    cy += 108;
    if (inr(lx, ly, 520 - pad - 110, cy + 20, 100, 28)) {
        netinfo_focus = 0;
        netinfo_run_speed();
        return;
    }

    netinfo_focus = 0;
}

static void netinfo_key(char c) {
    if (netinfo_focus != 1) {
        if (c >= ' ' && c < 127) {
            netinfo_focus = 1;
            netinfo_hn = 0;
            netinfo_host[0] = 0;
        } else
            return;
    }
    if (c == '\n') {
        netinfo_focus = 0;
        netinfo_lookup();
        return;
    }
    if (c == 27) { netinfo_focus = 0; return; }
    if (c == '\b') {
        if (netinfo_hn) {
            netinfo_hn--;
            netinfo_host[netinfo_hn] = 0;
        }
        return;
    }
    if (c >= ' ' && c < 127 && netinfo_hn < NETINFO_HMAX - 1) {
        netinfo_host[netinfo_hn++] = c;
        netinfo_host[netinfo_hn] = 0;
    }
}

static void netinfo_tick(void) { }
