/*
 * tsh 2 - the Tenketsu shell, written from scratch.
 *   pipes        ls | grep txt | wc
 *   redirection  ls > list.txt   echo hi >> log.txt
 *   variables    set name=Udith   echo hello $name   env
 *   history      history, Up/Down arrows
 *   scripts      run file.tsh   (one command per line, # comments)   repeat 3 echo hi   sleep 2
 *   commands     grep wc sort head tail upper lower find ps kill cp mv uname help2
 */
static char *tcap; static int tcapn, tcapmax;
static void tcap_putc(char c) { if (tcapn < tcapmax - 1) tcap[tcapn++] = c; tcap[tcapn] = 0; }
static char tvar[16][2][64]; static int ntvar;
static char thist[32][128]; static int thn, thpos;
static int tsh_depth;

static const char *tvar_get(const char *n) { for (int i = 0; i < ntvar; i++) if (kstreq(tvar[i][0], n)) return tvar[i][1]; return 0; }
static void tvar_set(const char *n, const char *v) {
    for (int i = 0; i < ntvar; i++) if (kstreq(tvar[i][0], n)) { scpy(tvar[i][1], v, 64); return; }
    if (ntvar < 16) { scpy(tvar[ntvar][0], n, 64); scpy(tvar[ntvar][1], v, 64); ntvar++; }
}
static void tsh_expand(const char *in, char *out, int max) {
    int o = 0;
    while (*in && o < max - 1) {
        if (*in == '$' && ((in[1] >= 'a' && in[1] <= 'z') || (in[1] >= 'A' && in[1] <= 'Z') || in[1] == '_')) {
            char n[64]; int k = 0; in++;
            while (((*in >= 'a' && *in <= 'z') || (*in >= 'A' && *in <= 'Z') || (*in >= '0' && *in <= '9') || *in == '_') && k < 63) n[k++] = *in++;
            n[k] = 0; const char *v = tvar_get(n);
            if (!v && kstreq(n, "USER")) v = "tenketsu"; if (!v && kstreq(n, "OS")) v = "Tenketsu OS";
            if (v) while (*v && o < max - 1) out[o++] = *v++;
        } else out[o++] = *in++;
    }
    out[o] = 0;
}
static int lc_eq(char a, char b) { if (a >= 'A' && a <= 'Z') a = (char)(a + 32); if (b >= 'A' && b <= 'Z') b = (char)(b + 32); return a == b; }
static int has_sub(const char *s, int n, const char *p) {        /* case-insensitive substring in the first n chars */
    int pl = (int)kstrlen(p); if (!pl) return 1;
    for (int i = 0; i + pl <= n; i++) { int k = 0; while (k < pl && lc_eq(s[i + k], p[k])) k++; if (k == pl) return 1; }
    return 0;
}
static const char *arg1(const char *cmd) { while (*cmd && *cmd != ' ') cmd++; while (*cmd == ' ') cmd++; return cmd; }
static int tnum(const char *s, int def) { int v = 0, n = 0; while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); n++; } return n ? v : def; }

/* lines of text helpers */
static int nlines(const char *t) { int n = 0; for (; *t; t++) if (*t == '\n') n++; return n; }
static void put_line(const char *s, int len) { for (int i = 0; i < len; i++) putc(s[i]); putc('\n'); }

static int tsh_builtin(char *cmd, const char *in);
static void tsh_line(char *line);

static int tsh_builtin(char *cmd, const char *in) {
    while (*cmd == ' ') cmd++;
    const char *a = arg1(cmd);
    /* commands that read text: from the pipe, or from a file argument */
    const char *src = in;
    if (!src && (kstarts(cmd, "wc ") || kstarts(cmd, "sort ") || kstarts(cmd, "upper ") || kstarts(cmd, "lower "))) { int f = fs_find(a); if (f >= 0) src = FS[f].data; }
    if (kstarts(cmd, "grep ")) {
        char pat[64]; int k = 0; const char *p = a; while (*p && *p != ' ' && k < 63) pat[k++] = *p++; pat[k] = 0; while (*p == ' ') p++;
        const char *t = src; if (!t) { int f = fs_find(p); if (f < 0) { puts("  grep: give a pipe or a file\n"); return 1; } t = FS[f].data; }
        int hits = 0;
        while (*t) { const char *e = t; while (*e && *e != '\n') e++; if (has_sub(t, (int)(e - t), pat)) { put_line(t, (int)(e - t)); hits++; } t = *e ? e + 1 : e; }
        if (!hits && !in) puts("  (no matches)\n");
        return 1;
    }
    if (kstreq(cmd, "wc") || kstarts(cmd, "wc ")) {
        if (!src) { puts("  wc: give a pipe or a file\n"); return 1; }
        int w = 0, ch = 0, inw = 0; for (const char *t = src; *t; t++) { ch++; if (*t == ' ' || *t == '\n' || *t == '\t') inw = 0; else if (!inw) { inw = 1; w++; } }
        puts("  lines "); putu((uint32_t)nlines(src)); puts("  words "); putu((uint32_t)w); puts("  chars "); putu((uint32_t)ch); putc('\n');
        return 1;
    }
    if (kstreq(cmd, "sort") || kstarts(cmd, "sort ")) {
        if (!src) { puts("  sort: give a pipe or a file\n"); return 1; }
        static const char *ls[256]; static int ll[256]; int n = 0;
        for (const char *t = src; *t && n < 256; ) { const char *e = t; while (*e && *e != '\n') e++; ls[n] = t; ll[n] = (int)(e - t); n++; t = *e ? e + 1 : e; }
        for (int i = 1; i < n; i++) for (int j = i; j > 0; j--) {      /* insertion sort, case-insensitive */
            const char *x = ls[j - 1], *y = ls[j]; int lx = ll[j - 1], ly = ll[j], k = 0, gt = 0;
            while (k < lx && k < ly) { char c1 = x[k], c2 = y[k]; if (c1 >= 'A' && c1 <= 'Z') c1 = (char)(c1 + 32); if (c2 >= 'A' && c2 <= 'Z') c2 = (char)(c2 + 32); if (c1 != c2) { gt = c1 > c2; break; } k++; }
            if (k == lx || k == ly) gt = lx > ly && k == ly;
            if (!gt) break; ls[j - 1] = y; ls[j] = x; ll[j - 1] = ly; ll[j] = lx;
        }
        for (int i = 0; i < n; i++) put_line(ls[i], ll[i]);
        return 1;
    }
    if (kstarts(cmd, "head") || kstarts(cmd, "tail")) {
        int head = cmd[0] == 'h'; const char *p = a; int n = 10;
        if (*p >= '0' && *p <= '9') { n = tnum(p, 10); while (*p && *p != ' ') p++; while (*p == ' ') p++; }
        const char *t = in; if (!t) { int f = fs_find(p); if (f < 0) { puts("  give a pipe or a file\n"); return 1; } t = FS[f].data; }
        int total = nlines(t) + 1, skip = head ? 0 : (total > n ? total - n : 0), i = 0, shown = 0;
        while (*t && shown < n) { const char *e = t; while (*e && *e != '\n') e++; if (i >= skip && (e > t || *e)) { put_line(t, (int)(e - t)); shown++; } i++; t = *e ? e + 1 : e; }
        return 1;
    }
    if (kstreq(cmd, "upper") || kstreq(cmd, "lower") || kstarts(cmd, "upper ") || kstarts(cmd, "lower ")) {
        if (!src) { puts("  give a pipe or a file\n"); return 1; }
        int up = cmd[0] == 'u'; for (const char *t = src; *t; t++) { char c = *t; if (up && c >= 'a' && c <= 'z') c = (char)(c - 32); if (!up && c >= 'A' && c <= 'Z') c = (char)(c + 32); putc(c); }
        if (src[0] && src[kstrlen(src) - 1] != '\n') putc('\n');
        return 1;
    }
    if (kstarts(cmd, "find ")) {
        int hits = 0;
        for (int i = 0; i < NFILE; i++) if (FS[i].used) {
            int inname = has_sub(FS[i].name, (int)kstrlen(FS[i].name), a), inbody = has_sub(FS[i].data, FS[i].len, a);
            if (inname || inbody) { puts("  "); puts(FS[i].name); puts(inname ? "   (name)" : "   (contents)"); putc('\n'); hits++; }
        }
        if (!hits) puts("  nothing found\n");
        return 1;
    }
    if (kstreq(cmd, "ps")) {
        puts("  ID  STATE      APP\n");
        for (int x = 0; x < NAPP; x++) if (W[x].open) { puts("  "); if (x < 10) putc(' '); putu((uint32_t)x); puts("  "); puts(W[x].min ? "minimised  " : (top_app() == x ? "focused    " : "running    ")); puts(AI[x].name); putc('\n'); }
        return 1;
    }
    if (kstarts(cmd, "kill ")) {
        int id = -1; if (*a >= '0' && *a <= '9') id = tnum(a, -1); else for (int x = 0; x < NAPP; x++) if (W[x].open && (kstreq(a, AI[x].cmd) || kstreq(a, AI[x].name))) id = x;
        if (id >= 0 && id < NAPP && W[id].open) { close_app(id); puts("  closed "); puts(AI[id].name); putc('\n'); } else puts("  no such running app (see ps)\n");
        return 1;
    }
    if (kstarts(cmd, "set ")) {
        char n[64]; int k = 0; const char *p = a; while (*p && *p != '=' && k < 63) n[k++] = *p++; n[k] = 0;
        if (*p != '=') { puts("  usage: set name=value\n"); return 1; }
        tvar_set(n, p + 1); return 1;
    }
    if (kstreq(cmd, "env")) { puts("  USER=tenketsu\n  OS=Tenketsu OS\n"); for (int i = 0; i < ntvar; i++) { puts("  "); puts(tvar[i][0]); putc('='); puts(tvar[i][1]); putc('\n'); } return 1; }
    if (kstreq(cmd, "history")) { for (int i = 0; i < thn; i++) { puts("  "); putu((uint32_t)(i + 1)); puts("  "); puts(thist[i]); putc('\n'); } return 1; }
    if (kstreq(cmd, "uname") || kstreq(cmd, "uname -a")) { puts("  Tenketsu OS 0.3 Aurora  i686  tsh 2  (kernel, drivers and shell written from scratch)\n"); return 1; }
    if (kstarts(cmd, "cp ") || kstarts(cmd, "mv ")) {
        char s1[28]; int k = 0; const char *p = a; while (*p && *p != ' ' && k < 27) s1[k++] = *p++; s1[k] = 0; while (*p == ' ') p++;
        int f = fs_find(s1); if (f < 0 || !*p) { puts("  usage: cp|mv from to\n"); return 1; }
        if (cmd[0] == 'm') { scpy(FS[f].name, p, 28); puts("  renamed\n"); }
        else { int g = fs_create(p); if (g >= 0) { fs_write(g, FS[f].data, FS[f].len); puts("  copied\n"); } }
        return 1;
    }
    if (kstarts(cmd, "sleep ")) { uint32_t t0 = ticks, n = (uint32_t)tnum(a, 1) * 100; while (ticks - t0 < n) __asm__ volatile("hlt"); return 1; }
    if (kstarts(cmd, "repeat ")) {
        int n = tnum(a, 1); const char *p = a; while (*p && *p != ' ') p++; while (*p == ' ') p++;
        if (n > 50) n = 50;
        for (int i = 0; i < n; i++) { char l[128]; scpy(l, p, 128); tsh_line(l); }
        return 1;
    }
    if (kstarts(cmd, "run ")) {
        int f = fs_find(a); if (f < 0) { puts("  no such script\n"); return 1; }
        static char sbuf[FMAX]; kmemcpy(sbuf, FS[f].data, (uint32_t)FS[f].len + 1);
        for (char *t = sbuf; *t; ) { char *e = t; while (*e && *e != '\n') e++; char sv = *e; *e = 0; char *l = t; while (*l == ' ') l++; if (*l && *l != '#') { char cp[128]; scpy(cp, l, 128); tsh_line(cp); } if (!sv) break; t = e + 1; }
        return 1;
    }
    if (kstreq(cmd, "help2") || kstreq(cmd, "tsh")) {
        puts("  tsh 2:  pipes  ls | grep txt | wc     redirect  ls > out.txt  >> append\n");
        puts("  set x=1 / echo $x / env    history (Up/Down keys)    run file.tsh    repeat 3 cmd    sleep 2\n");
        puts("  grep wc sort head tail upper lower find ps kill cp mv uname\n");
        return 1;
    }
    return 0;
}

/* run one command line: variables, pipes and redirection */
static void tsh_line(char *line0) {
    if (tsh_depth > 6) return;
    tsh_depth++;
    static char ex[512]; char line[512]; tsh_expand(line0, ex, 512); scpy(line, ex, 512);
    /* redirection */
    char *red = 0; int append = 0;
    for (char *p = line; *p; p++) if (*p == '>') { red = p; if (p[1] == '>') append = 1; break; }
    char target[28] = ""; if (red) { char *t = red + 1 + append; while (*t == ' ') t++; scpy(target, t, 28); for (int i = 0; target[i]; i++) if (target[i] == ' ') { target[i] = 0; break; } *red = 0; }
    /* split into pipe segments */
    char *seg[8]; int ns = 0; seg[ns++] = line;
    for (char *p = line; *p && ns < 8; p++) if (*p == '|') { *p = 0; seg[ns++] = p + 1; }
    if (!tcap) { tcapmax = 16384; tcap = kmalloc((uint32_t)tcapmax * 2); }
    char *inbuf = tcap + tcapmax; int have_in = 0;
    void (*real)(char) = outc;
    for (int i = 0; i < ns; i++) {
        int last = i == ns - 1;
        char s[256]; scpy(s, seg[i], 256); char *c = s; while (*c == ' ') c++; int L = (int)kstrlen(c); while (L && c[L - 1] == ' ') c[--L] = 0;
        int capture = !last || red;
        if (capture) { tcapn = 0; tcap[0] = 0; outc = tcap_putc; }
        if (!tsh_builtin(c, have_in ? inbuf : 0)) run_cmd(c);
        outc = real;
        if (capture) {                                     /* strip the 2-space indent our commands print */
            int o = 0; for (int k = 0; k < tcapn; k++) { if ((k == 0 || tcap[k - 1] == '\n') && tcap[k] == ' ' && tcap[k + 1] == ' ') { k++; continue; } inbuf[o++] = tcap[k]; }
            inbuf[o] = 0; have_in = 1;
        }
    }
    if (red && target[0]) {
        int f = fs_create(target);
        if (f >= 0) {
            int L = (int)kstrlen(inbuf);
            if (append) { int cur = FS[f].len; if (cur + L >= FMAX) L = FMAX - 1 - cur; if (L > 0) { kmemcpy(FS[f].data + cur, inbuf, (uint32_t)L); FS[f].len = cur + L; FS[f].data[FS[f].len] = 0; } }
            else fs_write(f, inbuf, L);
            puts("  -> "); puts(target); putc('\n');
        }
    }
    tsh_depth--;
}
/* hooks used by the Terminal */
static int tsh_extra(char *line) {
    if (tsh_depth) return tsh_builtin(line, 0);           /* inside a pipeline segment */
    for (char *p = line; *p; p++) if (*p == '|' || *p == '>' || *p == '$') { tsh_line(line); return 1; }
    return tsh_builtin(line, 0);
}
static int tsh_key(char c) {                               /* history on Up/Down; records lines on Enter */
    if (c == '\n') { tlin[tlen] = 0; if (tlen && !term_line_has_secret(tlin)) { if (thn == 32) { for (int i = 1; i < 32; i++) scpy(thist[i - 1], thist[i], 128); thn = 31; } scpy(thist[thn++], tlin, 128); } thpos = thn; return 0; }
    if (c != K_UP && c != K_DOWN) return 0;
    if (!thn) return 1;
    if (c == K_UP) { if (thpos > 0) thpos--; } else { if (thpos < thn) thpos++; }
    while (tlen) { tlen--; term_putc('\b'); }
    if (thpos < thn) { const char *h = thist[thpos]; while (*h && tlen < 120) { tlin[tlen++] = *h; term_putc(*h++); } }
    return 1;
}
