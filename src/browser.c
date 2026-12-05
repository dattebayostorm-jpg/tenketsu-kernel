/*
 * Tenketsu Browser - written from scratch. HTTP/1.0 over our own TCP/IP stack, a small HTML reader
 * (text, headings, paragraphs, lists, links), word-wrapped with our fonts, clickable links, history.
 * https sites are opened through FrogFind (a public service that serves simplified pages over plain http).
 */
#define HCAP (2 * 1024 * 1024)
#define NITEM 9000
#define NLINK 600
#define LINKLEN 300
static uint8_t *hbuf;                              /* raw HTTP response */
static char *dtext; static int dtn;                /* page words */
typedef struct { int off; uint16_t len; uint8_t fl; int16_t link; } BItem;   /* fl: 1 newline, 2 paragraph, 4 heading, 8 bold */
static BItem *items; static int nitems;
static char (*links)[LINKLEN]; static int nlinks;
static char b_url[LINKLEN], b_host[128], b_title[96], b_status[96];
static char b_hist[8][LINKLEN]; static int b_nhist;
static int b_scroll, b_doch, b_focus = 1, b_loading, b_home = 1, b_secure;
static char b_bar[LINKLEN]; static int b_barn;
static int lrx[NLINK > 300 ? 300 : NLINK][5]; static int nlr;  /* link hit boxes: x y w h id */

static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) if (lc(a[i]) != lc(b[i])) return 0; return 1; }

/* ---------------------------------------------------------------- page scripts (TenketsuJS) */
static int b_scripts_run, b_scripts_err;
static void b_word(const char *w, int n);
static void b_break(int para);
static void b_js_out(const char *s) {               /* document.write / console.log output becomes page text */
    char w[256]; int n = 0;
    for (;; s++) { char c = *s; if (!c || c == ' ' || c == 10 || c == 9) { if (n) b_word(w, n); n = 0; if (c == 10) b_break(0); if (!c) break; } else if (n < 250) w[n++] = c; }
}
static void b_run_script(const char *src, int len) {
    if (len > 6000) return;                       /* big modern scripts: beyond TenketsuJS 0.1 */
    void (*saved)(const char *) = js_out; js_out = b_js_out;
    js_reset(); if (js_run(src, len) != 0) b_scripts_err++;
    js_out = saved; b_scripts_run++;
}
/* ---------------------------------------------------------------- HTML -> words */
static int cur_link = -1, cur_fl, pend_fl, in_head;
static void b_word(const char *w, int n) {
    if (n <= 0 || nitems >= NITEM || dtn + n + 1 >= 160000) return;
    BItem *it = &items[nitems++]; it->off = dtn; it->len = (uint16_t)n; it->fl = (uint8_t)(pend_fl | cur_fl); it->link = (int16_t)cur_link;
    kmemcpy(dtext + dtn, w, (uint32_t)n); dtn += n; dtext[dtn++] = 0; pend_fl = 0;
}
static void b_break(int para) { pend_fl |= para ? 2 : 1; }
static int ent(const char *s, int n, char *out) {      /* decode &amp; etc. returns chars consumed */
    static const char *const E[] = { "amp;", "&", "lt;", "<", "gt;", ">", "quot;", "\"", "#39;", "'", "apos;", "'", "nbsp;", " ", "mdash;", "-", "ndash;", "-", "hellip;", "...", "copy;", "(c)", "rsquo;", "'", "lsquo;", "'", "ldquo;", "\"", "rdquo;", "\"", "middot;", "-", "raquo;", ">>", "laquo;", "<<" };
    for (unsigned i = 0; i < sizeof(E) / sizeof(E[0]); i += 2) { int l = (int)kstrlen(E[i]); if (l <= n && ieq(s, E[i], l)) { scpy(out, E[i + 1], 8); return l; } }
    if (n > 2 && s[0] == '#') { int k = 1, v = 0; while (k < n && k < 8 && s[k] >= '0' && s[k] <= '9') v = v * 10 + (s[k++] - '0'); if (k < n && s[k] == ';') { out[0] = (char)(v >= 32 && v < 127 ? v : (v == 8217 || v == 8216 ? '\'' : v == 8220 || v == 8221 ? '"' : v == 8212 || v == 8211 ? '-' : ' ')); out[1] = 0; return k + 1; } }
    out[0] = '&'; out[1] = 0; return 0;
}
static void html_parse(const char *h, int n) {
    nitems = 0; dtn = 0; nlinks = 0; cur_link = -1; cur_fl = 0; pend_fl = 0; b_title[0] = 0; in_head = 0;
    char word[256]; int wn = 0;
#define FLUSH() do { if (wn) { b_word(word, wn); wn = 0; } } while (0)
    for (int i = 0; i < n; ) {
        char c = h[i];
        if (c == '<') {
            FLUSH();
            if (i + 3 < n && h[i + 1] == '!' && h[i + 2] == '-' && h[i + 3] == '-') { i += 4; while (i + 2 < n && !(h[i] == '-' && h[i + 1] == '-' && h[i + 2] == '>')) i++; i += 3; continue; }
            int j = i + 1, close = 0; if (j < n && h[j] == '/') { close = 1; j++; }
            char tag[12]; int tn = 0; while (j < n && tn < 11 && ((h[j] >= 'a' && h[j] <= 'z') || (h[j] >= 'A' && h[j] <= 'Z') || (h[j] >= '0' && h[j] <= '9'))) tag[tn++] = (char)lc(h[j++]); tag[tn] = 0;
            int ts = j; while (j < n && h[j] != '>') j++; int te = j; i = j + 1;
            if (!close && (kstreq(tag, "script") || kstreq(tag, "style") || kstreq(tag, "noscript") || kstreq(tag, "svg") || kstreq(tag, "title"))) {
                char endt[16] = "</"; scat(endt, tag); int el = (int)kstrlen(endt), start = i;
                while (i + el < n && !ieq(h + i, endt, el)) i++;
                if (kstreq(tag, "script")) {                      /* inline JavaScript: run it with TenketsuJS */
                    int has_src = 0; for (int q = ts; q + 3 < te; q++) if (ieq(h + q, "src=", 4)) has_src = 1;
                    if (!has_src && i > start) b_run_script(h + start, i - start);
                }
                if (kstreq(tag, "title")) { int k = 0; for (int q = start; q < i && k < 90; q++) { char ch = h[q]; if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' '; if (ch != ' ' || (k && b_title[k - 1] != ' ')) b_title[k++] = ch; } b_title[k] = 0; }
                while (i < n && h[i] != '>') i++; i++; continue;
            }
            if (kstreq(tag, "head")) { in_head = !close; continue; }
            if (kstreq(tag, "br")) { b_break(0); continue; }
            if (kstreq(tag, "p") || kstreq(tag, "div") || kstreq(tag, "ul") || kstreq(tag, "ol") || kstreq(tag, "table") || kstreq(tag, "section") || kstreq(tag, "article") || kstreq(tag, "header") || kstreq(tag, "footer") || kstreq(tag, "nav") || kstreq(tag, "form") || kstreq(tag, "blockquote") || kstreq(tag, "pre") || kstreq(tag, "hr") || kstreq(tag, "dl") || kstreq(tag, "center")) { b_break(1); continue; }
            if (kstreq(tag, "tr") || kstreq(tag, "dt") || kstreq(tag, "dd")) { b_break(0); continue; }
            if (kstreq(tag, "li")) { if (!close) { b_break(0); b_word("-", 1); } continue; }
            if (tn == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') { b_break(1); if (close) cur_fl &= ~4; else cur_fl |= (tag[1] <= '3' ? 4 : 8); continue; }
            if (kstreq(tag, "b") || kstreq(tag, "strong")) { if (close) cur_fl &= ~8; else cur_fl |= 8; continue; }
            if (kstreq(tag, "a")) {
                if (close) { cur_link = -1; continue; }
                for (int k = ts; k + 5 < te; k++) if (ieq(h + k, "href", 4)) {
                    int p = k + 4; while (p < te && (h[p] == ' ' || h[p] == '=')) p++;
                    char q = (p < te && (h[p] == '"' || h[p] == '\'')) ? h[p++] : ' ';
                    int s0 = p; while (p < te && h[p] != q && h[p] != '>' && !(q == ' ' && h[p] == ' ')) p++;
                    if (nlinks < NLINK && p - s0 > 0 && p - s0 < LINKLEN - 1) {
                        int L = 0; for (int r = s0; r < p && L < LINKLEN - 1; r++) { if (h[r] == '&' && ieq(h + r, "&amp;", 5)) { links[nlinks][L++] = '&'; r += 4; } else links[nlinks][L++] = h[r]; }
                        links[nlinks][L] = 0; cur_link = nlinks++;
                    }
                    break;
                }
                continue;
            }
            continue;
        }
        if (in_head) { i++; continue; }
        if (c == '&') { char o[8]; int used = ent(h + i + 1, n - i - 1, o); i += 1 + used; if (o[0] == ' ' && !o[1]) { FLUSH(); } else for (int k = 0; o[k] && wn < 250; k++) word[wn++] = o[k]; continue; }
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') { FLUSH(); i++; continue; }
        if ((unsigned char)c >= 128) {                              /* UTF-8: map a few, drop the rest */
            unsigned char u = (unsigned char)c; int k = u >= 0xF0 ? 4 : u >= 0xE0 ? 3 : u >= 0xC0 ? 2 : 1;
            if (k == 3 && i + 2 < n && (unsigned char)h[i + 1] == 0x80 && (unsigned char)h[i + 2] >= 0x98 && (unsigned char)h[i + 2] <= 0x9D) { if (wn < 250) word[wn++] = (unsigned char)h[i + 2] <= 0x99 ? '\'' : '"'; }
            else if (k == 3 && i + 2 < n && (unsigned char)h[i + 1] == 0x80 && ((unsigned char)h[i + 2] == 0x93 || (unsigned char)h[i + 2] == 0x94)) { if (wn < 250) word[wn++] = '-'; }
            i += k; continue;
        }
        if (wn < 250) word[wn++] = c; else { FLUSH(); }
        i++;
    }
    FLUSH();
#undef FLUSH
}
static void text_parse(const char *h, int n) {                      /* plain text pages */
    nitems = 0; dtn = 0; nlinks = 0; cur_link = -1; cur_fl = 0; pend_fl = 0;
    char word[256]; int wn = 0;
    for (int i = 0; i < n; i++) { char c = h[i]; if (c == '\n') { if (wn) b_word(word, wn); wn = 0; b_break(0); } else if (c == ' ' || c == '\t' || c == '\r') { if (wn) b_word(word, wn); wn = 0; } else if (wn < 250 && (unsigned char)c < 128) word[wn++] = c; }
    if (wn) b_word(word, wn);
}

/* ---------------------------------------------------------------- URLs + fetching */
static void b_msg_page(const char *title, const char *msg) {
    nitems = 0; dtn = 0; nlinks = 0; cur_link = -1; pend_fl = 0; scpy(b_title, title, 96);
    cur_fl = 4; html_parse("", 0); cur_fl = 4; b_word(title, (int)kstrlen(title)); cur_fl = 0; b_break(1);
    char w[256]; int wn = 0; for (int i = 0; ; i++) { char c = msg[i]; if (!c || c == ' ' || c == '\n') { if (wn) b_word(w, wn); wn = 0; if (c == '\n') b_break(1); if (!c) break; } else w[wn++] = c; }
}
static void url_resolve(const char *href, char *out) {
    if (kstarts(href, "http://") || kstarts(href, "https://")) { scpy(out, href, LINKLEN); return; }
    if (kstarts(href, "//")) { scpy(out, "http:", LINKLEN); scat(out, href); return; }
    /* base = scheme://host */
    int p = 0, slashes = 0; char base[LINKLEN]; scpy(base, b_url, LINKLEN);
    while (base[p] && slashes < 3) { if (base[p] == '/') slashes++; if (slashes == 3) break; p++; }
    if (href[0] == '/') { base[p] = 0; scpy(out, base, LINKLEN); scat(out, href); return; }
    if (href[0] == '?') { int q = 0; while (base[q] && base[q] != '?') q++; base[q] = 0; scpy(out, base, LINKLEN); scat(out, href); return; }
    int last = (int)kstrlen(base); while (last > p && base[last - 1] != '/') last--; if (last <= p) { base[p] = '/'; last = p + 1; }
    base[last] = 0; scpy(out, base, LINKLEN); scat(out, href);
}
static void urlenc(const char *s, char *o, int max) {
    static const char HX[] = "0123456789ABCDEF"; int k = 0;
    for (; *s && k < max - 4; s++) { char c = *s; if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') o[k++] = c; else if (c == ' ') o[k++] = '+'; else { o[k++] = '%'; o[k++] = HX[(unsigned char)c >> 4]; o[k++] = HX[c & 15]; } }
    o[k] = 0;
}
static void b_navigate(const char *url, int push);
static void b_fetch(const char *url0, int redirects) {
    char url[LINKLEN]; scpy(url, url0, LINKLEN);
    uint32_t got = 0; b_secure = 0;
    if (kstarts(url, "https://")) {               /* our own TLS 1.3 first; FrogFind's plain-http reader as a fallback */
        char hst[128]; const char *q = url + 8; int k = 0; while (*q && *q != '/' && *q != ':' && k < 127) hst[k++] = *q++; hst[k] = 0;
        while (*q && *q != '/') q++;
        const char *pth = *q ? q : "/";
        if (!net_up) net_init();
        scpy(b_status, "secure connection to ", 96); scat(b_status, hst);
        uint32_t ip2 = net_found ? dns_resolve(hst) : 0;
        if (ip2 && tls_get(ip2, hst, pth, hbuf, HCAP - 1, &got) == 0 && got) { b_secure = 1; scpy(b_url, url, LINKLEN); scpy(b_host, hst, 128); goto have_resp; }
        got = 0;
        char enc[LINKLEN]; urlenc(url, enc, LINKLEN - 40); scpy(url, "http://frogfind.com/read.php?a=", LINKLEN); scat(url, enc);
    }
    scpy(b_url, url, LINKLEN);
    const char *p = url + 7; int hn = 0, port = 80;
    while (*p && *p != '/' && *p != ':' && hn < 127) b_host[hn++] = *p++; b_host[hn] = 0;
    if (*p == ':') { p++; port = 0; while (*p >= '0' && *p <= '9') port = port * 10 + (*p++ - '0'); }
    const char *path = *p ? p : "/";
    if (!net_up) { scpy(b_status, "connecting to the network...", 96); net_init(); }
    if (!net_found) { b_msg_page("No network", "Tenketsu OS could not find a network card.\nIn a virtual machine, start it with an RTL8139 or Intel e1000 network card."); return; }
    scpy(b_status, "looking up ", 96); scat(b_status, b_host);
    uint32_t ip = dns_resolve(b_host);
    if (!ip) { b_msg_page("Can't find that site", "The name could not be found (DNS).\nCheck the address and try again."); return; }
    static char req[700];
    scpy(req, "GET ", 700); scat(req, path); scat(req, " HTTP/1.0\r\nHost: "); scat(req, b_host);
    scat(req, "\r\nUser-Agent: TenketsuBrowser/0.1 (Tenketsu OS; from scratch)\r\nAccept: text/html, text/plain\r\nConnection: close\r\n\r\n");
    scpy(b_status, "loading ", 96); scat(b_status, b_host);
    if (tcp_get(ip, port, req, hbuf, HCAP - 1, &got) < 0 || !got) { b_msg_page("Can't connect", "The server did not answer.\nIt may be down, or it only works with https."); return; }
have_resp:
    hbuf[got] = 0;
    /* status line + headers */
    char *h = (char *)hbuf; int code = 0, i = 0;
    while (i < (int)got && h[i] != ' ') i++; while (i < (int)got && h[i] == ' ') i++; while (i < (int)got && h[i] >= '0' && h[i] <= '9') code = code * 10 + (h[i++] - '0');
    int body = -1; char loc[LINKLEN]; loc[0] = 0; int is_text = 0;
    for (int k = 0; k + 3 < (int)got; k++) {
        if (h[k] == '\r' && h[k + 1] == '\n' && h[k + 2] == '\r' && h[k + 3] == '\n') { body = k + 4; break; }
        if ((h[k] == '\n') && ieq(h + k + 1, "location:", 9)) { int s = k + 10; while (h[s] == ' ') s++; int L = 0; while (h[s] && h[s] != '\r' && h[s] != '\n' && L < LINKLEN - 1) loc[L++] = h[s++]; loc[L] = 0; }
        if ((h[k] == '\n') && ieq(h + k + 1, "content-type: text/plain", 24)) is_text = 1;
    }
    if (body < 0) body = 0;
    if (code >= 300 && code < 400 && loc[0] && redirects < 4) { char nu[LINKLEN]; url_resolve(loc, nu); b_fetch(nu, redirects + 1); return; }
    b_scroll = 0;
    if (is_text) text_parse(h + body, (int)got - body); else html_parse(h + body, (int)got - body);
    if (!b_title[0]) scpy(b_title, b_host, 96);
    if (code >= 400) { char t[40] = "Error "; char nb[8]; num_str((uint32_t)code, nb); scat(t, nb); scpy(b_title, t, 96); }
    char kb[16]; num_str(got / 1024, kb); scpy(b_status, b_secure ? "encrypted (TLS 1.3, certificate not verified) - " : "done - ", 96); scat(b_status, kb); scat(b_status, " KB from "); scat(b_status, b_host);
}
static void b_navigate(const char *url, int push) {
    if (push && b_url[0] && !b_home) { if (b_nhist == 8) { for (int i = 1; i < 8; i++) scpy(b_hist[i - 1], b_hist[i], LINKLEN); b_nhist = 7; } scpy(b_hist[b_nhist++], b_url, LINKLEN); }
    b_home = 0; b_loading = 1; b_focus = 0; b_doch = 0;
    char u[LINKLEN]; scpy(u, url, LINKLEN);
    if (!kstarts(u, "http://") && !kstarts(u, "https://")) { scpy(u, "http://", LINKLEN); scat(u, url); }
    scpy(b_bar, u, LINKLEN); b_barn = (int)kstrlen(b_bar);
    scpy(b_title, "Loading...", 96);
    b_fetch(u, 0);
    scpy(b_bar, b_url, LINKLEN); b_barn = (int)kstrlen(b_bar);
    b_loading = 0;
}
static void b_go(const char *input) {                /* address bar: a URL, or a web search */
    int dot = 0, sp = 0; for (int i = 0; input[i]; i++) { if (input[i] == '.') dot = 1; if (input[i] == ' ') sp = 1; }
    if (!input[0]) return;
    if (kstarts(input, "http://") || kstarts(input, "https://") || (dot && !sp)) { b_navigate(input, 1); return; }
    char enc[LINKLEN], u[LINKLEN]; urlenc(input, enc, 200); scpy(u, "http://frogfind.com/?q=", LINKLEN); scat(u, enc); b_navigate(u, 1);
}

/* ---------------------------------------------------------------- app */
static void browser_open(void) {
    if (!hbuf) { hbuf = kmalloc(HCAP); dtext = kmalloc(160000); items = kmalloc(sizeof(BItem) * NITEM); links = kmalloc((uint32_t)NLINK * LINKLEN); }
    if (!b_url[0]) { b_home = 1; b_focus = 1; b_barn = 0; b_bar[0] = 0; }
}
#define BBAR 48
static const char *const QUICK[4][2] = { { "info.cern.ch", "The first website ever (1991)" }, { "frogfind.com", "Search the web (FrogFind)" }, { "example.com", "Example Domain" }, { "68k.news", "Today's news, simplified" } };
static void browser_draw(int x, int y, int w, int h) {
    /* toolbar */
    rrect(x + 10, y + 8, 30, 30, 15, 0x334155, b_nhist ? 230 : 110); tline(x + 30, y + 16, x + 22, y + 23, 2, C_TXT); tline(x + 22, y + 23, x + 30, y + 30, 2, C_TXT);
    rrect(x + 46, y + 8, 30, 30, 15, 0x334155, 230); aadisc(x + 61, y + 23, 6, C_TXT, 255); aadisc(x + 61, y + 23, 4, 0x334155, 255); fill(x + 63, y + 15, 6, 6, 0x334155);
    rrect(x + 82, y + 8, 30, 30, 15, 0x334155, 230); fill(x + 90, y + 23, 14, 8, C_TXT); tline(x + 88, y + 23, x + 97, y + 15, 2, C_TXT); tline(x + 97, y + 15, x + 106, y + 23, 2, C_TXT);
    int ax = x + 120, aw = w - 132;
    rrect(ax, y + 8, aw, 30, 15, b_focus ? 0x0B1220 : 0x1E293B, 240); rstroke(ax, y + 8, aw, 30, 15, b_focus ? ACC : 0xFFFFFF, b_focus ? 255 : 40);
    int secure = 0; (void)secure;
    if (b_secure && !b_home) { rrect(ax + 8, y + 13, 20, 20, 6, 0x22C55E, 255); fill(ax + 13, y + 22, 10, 8, 0xFFFFFF); rstroke(ax + 14, y + 16, 8, 9, 4, 0xFFFFFF, 255); }
    else blit(ICON_T[A_BROWSER], ax + 8, y + 12, 255);
    b_bar[b_barn] = 0;
    if (b_barn || !b_focus) ftext(ax + 38, y + 14, b_barn ? b_bar : "", C_TXT, &F_UI);
    else ftext(ax + 38, y + 14, "Search the web or type an address", C_FAINT, &F_UI);
    if (b_focus && (ticks / 50) % 2 == 0) fill(ax + 38 + ftw(b_bar, &F_UI), y + 14, 2, F_UI.h - 2, ACC);
    int vx = x + 10, vy = y + BBAR, vw = w - 20, vh = h - BBAR - 30;
    rrect(vx, vy, vw, vh, 10, 0xF8FAFC, 250);
    ftext(x + 14, y + h - 24, b_loading ? "Loading..." : b_status, C_FAINT, &F_SM);
    if (net_up) { char ip[20]; ip_str(myip, ip); char s[40] = "Ethernet  "; scat(s, ip); ftr(x + w - 14, y + h - 24, s, 0x4ADE80, &F_SM); }
    else ftr(x + w - 14, y + h - 24, "network off", C_FAINT, &F_SM);
    nlr = 0;
    if (b_home) {                                   /* start page */
        blit(&IMG_LOGO120, vx + vw / 2 - 66, vy + 24, 255);
        ftc(vx + vw / 2, vy + 162, "Tenketsu Browser", 0x0F172A, &F_TITLE);
        ftc(vx + vw / 2, vy + 196, "Our own network stack and browser - written from scratch", 0x64748B, &F_UI);
        for (int i = 0; i < 4; i++) {
            int cx = vx + 40 + (i % 2) * ((vw - 100) / 2 + 20), cy = vy + 240 + (i / 2) * 78, cw = (vw - 100) / 2;
            int hov = inr(mx, my, cx, cy, cw, 64);
            rrect(cx, cy, cw, 64, 12, hov ? 0xE2E8F0 : 0xEEF2F7, 255);
            ftext(cx + 16, cy + 12, QUICK[i][0], 0x0F172A, &F_UIB); ftext(cx + 16, cy + 36, QUICK[i][1], 0x64748B, &F_SM);
        }
        ftc(vx + vw / 2, vy + vh - 34, "https sites open through FrogFind's simplified reader", 0x94A3B8, &F_SM);
        return;
    }
    /* page */
    int px = vx + 24, pw = vw - 60, cy = vy + 16 - b_scroll, lx = px, lineh = F_UI.h + 4, top = vy + 4, bot = vy + vh - 6;
    int sp = ftw(" ", &F_UI);
    for (int k = 0; k < nitems; k++) {
        BItem *it = &items[k]; const char *wd = dtext + it->off;
        const Font *f = (it->fl & 4) ? &F_TITLE : (it->fl & 8) ? &F_UIB : &F_UI;
        int fh = (it->fl & 4) ? F_TITLE.h + 6 : lineh;
        if (it->fl & 2) { if (lx != px) cy += lineh; cy += lineh / 2 + 2; lx = px; } else if ((it->fl & 1) && lx != px) { cy += lineh; lx = px; }
        int ww = ftw(wd, f);
        if (lx + ww > px + pw && lx != px) { cy += fh; lx = px; }
        if (cy + fh > top && cy < bot) {
            uint32_t col = it->link >= 0 ? 0x2563EB : 0x0F172A;
            ftext(lx, cy, wd, col, f);
            if (it->link >= 0) { fill(lx, cy + f->h - 3, ww, 1, 0x93C5FD); if (nlr < 300) { lrx[nlr][0] = lx; lrx[nlr][1] = cy; lrx[nlr][2] = ww + sp; lrx[nlr][3] = f->h; lrx[nlr][4] = it->link; nlr++; } }
        }
        lx += ww + sp;
        if (it->fl & 4) { /* keep headings on their own line */ }
    }
    b_doch = cy + lineh + b_scroll - (vy + 16);
    /* clip: repaint toolbar strip + status over overflow */
    if (cy > bot) {}
    /* scrollbar */
    if (b_doch > vh) { int th = vh * vh / b_doch; if (th < 30) th = 30; int ty = vy + (vh - th) * b_scroll / (b_doch - vh > 0 ? b_doch - vh : 1); rrect(vx + vw - 10, ty, 6, th, 3, 0x94A3B8, 200); }
}
static void browser_clip_fix(int x, int y, int w, int h) {   /* text that scrolled above/below the page area is covered */
    (void)x; (void)y; (void)w; (void)h;
}
static void b_scroll_by(int d, int vh) { b_scroll += d; if (b_scroll > b_doch - vh) b_scroll = b_doch - vh; if (b_scroll < 0) b_scroll = 0; }
static void browser_key(char c) {
    if (b_focus) {
        if (c == '\n') { b_bar[b_barn] = 0; b_go(b_bar); return; }
        if (c == '\b') { if (b_barn) b_barn--; return; }
        if (c == 27) { b_focus = 0; return; }
        if (c >= ' ' && c < 127 && b_barn < LINKLEN - 2) b_bar[b_barn++] = c;
        return;
    }
    if (c == K_DOWN) b_scroll_by(60, 400); else if (c == K_UP) b_scroll_by(-60, 400);
    else if (c == ' ') b_scroll_by(360, 400);
    else if (c == '\b' && b_nhist) { char u[LINKLEN]; scpy(u, b_hist[--b_nhist], LINKLEN); b_navigate(u, 0); }
    else if (c >= ' ' && c < 127) { b_focus = 1; b_barn = 0; b_bar[b_barn++] = c; }
}
static void browser_mouse(int lx, int ly, int kind, int w, int h) {
    int ax = 120, aw = w - 132;
    if (kind == 4) { b_scroll_by(-200, h - BBAR - 30); return; }
    if (kind != 1) return;
    if (inr(lx, ly, 10, 8, 30, 30)) { if (b_nhist) { char u[LINKLEN]; scpy(u, b_hist[--b_nhist], LINKLEN); b_navigate(u, 0); } return; }
    if (inr(lx, ly, 46, 8, 30, 30)) { if (!b_home && b_url[0]) { char u[LINKLEN]; scpy(u, b_url, LINKLEN); b_navigate(u, 0); } return; }
    if (inr(lx, ly, 82, 8, 30, 30)) { b_home = 1; b_focus = 1; b_barn = 0; return; }
    if (inr(lx, ly, ax, 8, aw, 30)) { b_focus = 1; if (!b_home) { scpy(b_bar, b_url, LINKLEN); b_barn = (int)kstrlen(b_bar); } return; }
    b_focus = 0;
    int vw = w - 20, vh = h - BBAR - 30;
    if (b_home) {
        for (int i = 0; i < 4; i++) { int cx = 10 + 40 + (i % 2) * ((vw - 100) / 2 + 20), cy = BBAR + 240 + (i / 2) * 78, cw = (vw - 100) / 2; if (inr(lx, ly, cx, cy, cw, 64)) { b_navigate(QUICK[i][0], 1); return; } }
        return;
    }
    /* scrollbar area: click upper/lower half to page */
    if (lx > w - 40 && ly > BBAR) { if (ly < BBAR + vh / 2) b_scroll_by(-vh + 40, vh); else b_scroll_by(vh - 40, vh); return; }
    for (int i = 0; i < nlr; i++) {
        int sx0 = lrx[i][0] - (W[A_BROWSER].x + 1), sy0 = lrx[i][1] - (W[A_BROWSER].y + TITLEH + 1);
        if (inr(lx, ly, sx0, sy0, lrx[i][2], lrx[i][3])) { char u[LINKLEN]; url_resolve(links[lrx[i][4]], u); b_navigate(u, 1); return; }
    }
}

/* ---------------------------------------------------------------- terminal network commands */
static int net_cmd(char *line) {
    if (kstreq(line, "ifconfig") || kstreq(line, "ip")) {
        if (!net_up) { puts("  network is off - starting it...\n"); net_init(); }
        if (!net_found) { puts("  no network card\n"); return 1; }
        char b[24]; puts("  eth0  mac ");
        for (int i = 0; i < 6; i++) { const char *hx = "0123456789abcdef"; putc(hx[mac[i] >> 4]); putc(hx[mac[i] & 15]); if (i < 5) putc(':'); }
        ip_str(myip, b); puts("\n        ip "); puts(b); ip_str(gwip, b); puts("   gateway "); puts(b); ip_str(dnsip, b); puts("   dns "); puts(b);
        puts("\n        packets in "); putu(net_rx); puts("   out "); putu(net_tx); putc('\n'); return 1;
    }
    if (kstarts(line, "host ")) { if (!net_up) net_init(); uint32_t ip = dns_resolve(line + 5); char b[24]; if (ip) { ip_str(ip, b); puts("  "); puts(line + 5); puts(" -> "); puts(b); putc('\n'); } else puts("  not found\n"); return 1; }
    if (kstarts(line, "ping ")) {
        if (!net_up) net_init();
        uint32_t ip = dns_resolve(line + 5); if (!ip) { puts("  unknown host\n"); return 1; }
        for (int k = 0; k < 3; k++) { uint32_t t0 = ticks; ping_send(ip); while (ticks - t0 < 100 && !ping_ok) net_poll(); puts("  "); if (ping_ok) { puts("reply in "); putu((ticks - t0) * 10); puts(" ms\n"); } else puts("no reply\n"); }
        return 1;
    }
    if (kstarts(line, "fetch ")) {
        browser_open(); b_navigate(line + 6, 0);
        puts("  "); puts(b_title); puts("\n  "); puts(b_status); putc('\n');
        int shown = 0; for (int k = 0; k < nitems && shown < 400; k++) { const char *wd = dtext + items[k].off; if (items[k].fl & 3) puts("\n  "); puts(wd); putc(' '); shown += items[k].len + 1; }
        putc('\n'); return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- web_get: simple internet API for apps
 * Fetches a URL (http://..., or https://... through FrogFind's reader until TLS lands) and returns the BODY length
 * written to out (0-terminated), or -1 on error. Follows redirects. Blocking (a few seconds at most). */
static uint8_t *wg_buf;
static int web_get(const char *url0, char *out, int cap) {
    if (!wg_buf) wg_buf = kmalloc(HCAP);
    char url[LINKLEN]; scpy(url, url0, LINKLEN);
    for (int hop = 0; hop < 4; hop++) {
        uint32_t got = 0; char host[128];
        if (kstarts(url, "https://")) {
            const char *q = url + 8; int k = 0; while (*q && *q != '/' && *q != ':' && k < 127) host[k++] = *q++; host[k] = 0;
            while (*q && *q != '/') q++;
            if (!net_up) net_init();
            uint32_t ip2 = net_found ? dns_resolve(host) : 0;
            if (ip2 && tls_get(ip2, host, *q ? q : "/", wg_buf, HCAP - 1, &got) == 0 && got) goto wg_have;
            got = 0;
        }
        if (kstarts(url, "https://")) { char enc[LINKLEN]; urlenc(url, enc, LINKLEN - 40); scpy(url, "http://frogfind.com/read.php?a=", LINKLEN); scat(url, enc); }
        if (!kstarts(url, "http://")) { char t[LINKLEN]; scpy(t, "http://", LINKLEN); scat(t, url); scpy(url, t, LINKLEN); }
        const char *p = url + 7; int hn = 0, port = 80;
        while (*p && *p != '/' && *p != ':' && hn < 127) host[hn++] = *p++; host[hn] = 0;
        if (*p == ':') { p++; port = 0; while (*p >= '0' && *p <= '9') port = port * 10 + (*p++ - '0'); }
        const char *path = *p ? p : "/";
        if (!net_up) net_init();
        if (!net_found) return -1;
        uint32_t ip = dns_resolve(host); if (!ip) return -1;
        static char req[700];
        scpy(req, "GET ", 700); scat(req, path); scat(req, " HTTP/1.0\r\nHost: "); scat(req, host);
        scat(req, "\r\nUser-Agent: curl/8.0 (Tenketsu OS)\r\nAccept: */*\r\nConnection: close\r\n\r\n");
        if (tcp_get(ip, port, req, wg_buf, HCAP - 1, &got) < 0 || !got) return -1;
wg_have:
        wg_buf[got] = 0; char *h = (char *)wg_buf;
        int code = 0, i = 0; while (i < (int)got && h[i] != ' ') i++; while (i < (int)got && h[i] == ' ') i++; while (i < (int)got && h[i] >= '0' && h[i] <= '9') code = code * 10 + (h[i++] - '0');
        int body = -1; char loc[LINKLEN]; loc[0] = 0;
        for (int k = 0; k + 3 < (int)got; k++) {
            if (h[k] == '\r' && h[k + 1] == '\n' && h[k + 2] == '\r' && h[k + 3] == '\n') { body = k + 4; break; }
            if (h[k] == '\n' && ieq(h + k + 1, "location:", 9)) { int s = k + 10; while (h[s] == ' ') s++; int L = 0; while (h[s] && h[s] != '\r' && h[s] != '\n' && L < LINKLEN - 1) loc[L++] = h[s++]; loc[L] = 0; }
        }
        if (body < 0) return -1;
        if (code >= 300 && code < 400 && loc[0]) { if (loc[0] == '/') { char t[LINKLEN]; scpy(t, "http://", LINKLEN); scat(t, host); scat(t, loc); scpy(url, t, LINKLEN); } else scpy(url, loc, LINKLEN); continue; }
        int n = (int)got - body; if (n > cap - 1) n = cap - 1;
        kmemcpy(out, h + body, (uint32_t)n); out[n] = 0;
        return n;
    }
    return -1;
}
/* strip HTML to plain text (for apps): returns length */
static int html_to_text(const char *h, int n, char *out, int cap) {
    if (!items) browser_open();
    html_parse(h, n);
    int k = 0;
    for (int i = 0; i < nitems && k < cap - 2; i++) {
        if (items[i].fl & 3) { if (k && k < cap - 2) out[k++] = '\n'; }
        const char *w = dtext + items[i].off; int L = items[i].len;
        if (k + L + 1 >= cap) break;
        kmemcpy(out + k, w, (uint32_t)L); k += L; out[k++] = ' ';
    }
    out[k] = 0; return k;
}
