/*
 * Windows compatibility ("Tenketsu Win32"), milestone 1 - written from scratch, no Wine or Microsoft code.
 * Loads real 32-bit Windows programs (.exe, PE format) and runs them in user mode (ring 3):
 *   - PE loader: sections, base relocations (moves the program if its address is taken), imports, TLS template
 *   - a Windows-style thread block (TEB/PEB) reachable through the FS segment, like on Windows
 *   - our own small kernel32.dll, user32.dll, advapi32.dll and C runtime (msvcrt.dll / ucrtbase.dll)
 * Console programs work. Programs that open windows (CreateWindow...) or need other DLLs stop with a clear message.
 * Most functions run directly in user mode; only output, time, sleep, beep, message boxes and exit enter the kernel
 * (int 0x80 with eax = 0x57000000 + n). No paging yet, so a buggy program can still damage kernel memory.
 */
uint32_t user_fs = 0x23;                         /* FS selector used by user_run (0x33 = the TEB segment for .exe files) */
extern const uint8_t _binary_hello_exe_start[], _binary_hello_exe_end[], _binary_bench_exe_start[], _binary_bench_exe_end[],
    _binary_notes_exe_start[], _binary_notes_exe_end[], _binary_msgbox_exe_start[], _binary_msgbox_exe_end[];
typedef struct { char name[32]; const uint8_t *img; uint32_t size; char desc[64]; } WProg;
static WProg WPROG[24]; static int nwprog;
enum { W_WRITE = 1, W_EXIT, W_TICKS, W_SLEEP, W_TIME, W_MSGBOX, W_MISSING, W_BEEP, W_UNIX };
static uint32_t wsys(uint32_t n, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(0x57000000u | n), "b"(a), "c"(b), "d"(c) : "memory"); return r;
}
#define WAPI __attribute__((stdcall))
typedef uint32_t U32;

/* ---------------------------------------------------------------- process state (one program at a time) */
static uint32_t wbase, wsize, wentry, wh_lo, wh_cur, wh_hi, wh_last, w_runs, w_lasterr;
static char w_cmd[256], w_exe[40], w_argbuf[256], *w_argv[17], *w_env[2], *w_acmdln; static int w_argc, w_fmode, w_commode, w_errno, w_mbmax = 1;
static uint16_t w_cmdw[256];
static uint8_t w_teb[4096] __attribute__((aligned(16))), w_peb[1024] __attribute__((aligned(16)));
static uint32_t w_tlsslots[64], w_tlsarr[4]; static int w_ntls = 1;
static uint8_t wthunk[256 * 16]; static int nthunk;
static char wmiss[200][48]; static int nmiss;
static void (*w_atexit[64])(void); static int n_atexit;
static U32 w_seed = 1;

/* ---------------------------------------------------------------- small helpers (run in user mode) */
static int wl(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void wmc(void *d, const void *s, U32 n) { uint8_t *a = d; const uint8_t *b = s; if (a < b) while (n--) *a++ = *b++; else { a += n; b += n; while (n--) *--a = *--b; } }
static void wms(void *d, int v, U32 n) { uint8_t *a = d; while (n--) *a++ = (uint8_t)v; }
static int wlow(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int wieq(const char *a, const char *b) { while (*a && wlow(*a) == wlow(*b)) { a++; b++; } return wlow(*a) == wlow(*b); }
static void wout(const char *s, int n) { if (n > 0) wsys(W_WRITE, (U32)s, (U32)n, 0); }
static void wouts(const char *s) { wout(s, wl(s)); }

/* ---------------------------------------------------------------- heap (bump allocator with size headers) */
static void *w_malloc(U32 n) {
    if (!n) n = 1; n = (n + 15) & ~15u;
    if (wh_cur + 16 + n > wh_hi) return 0;
    U32 p = wh_cur; *(U32 *)p = n; wh_last = p; wh_cur += 16 + n; return (void *)(p + 16);
}
static void w_free(void *p) { if (p && (U32)p - 16 == wh_last) { wh_cur = wh_last; wh_last = 0; } }
static U32 w_msize(void *p) { return p ? *(U32 *)((U32)p - 16) : 0; }
static void *w_realloc(void *p, U32 n) {
    if (!p) return w_malloc(n);
    U32 old = w_msize(p); if (n <= old) return p;
    U32 m = (n + 15) & ~15u;
    if ((U32)p - 16 == wh_last && (U32)p + m <= wh_hi) { *(U32 *)((U32)p - 16) = m; wh_cur = (U32)p + m; return p; }
    void *q = w_malloc(n); if (q) wmc(q, p, old); return q;
}
static void *w_calloc(U32 a, U32 b) { U32 n = a * b; void *p = w_malloc(n); if (p) wms(p, 0, n); return p; }

/* ---------------------------------------------------------------- printf engine */
typedef struct { char *o; int n, cap; } WOut;
static void wo_c(WOut *w, char c) { if (w->n < w->cap - 1) w->o[w->n] = c; w->n++; }
static void wo_pad(WOut *w, int k, char c) { while (k-- > 0) wo_c(w, c); }
static void wo_num(WOut *w, unsigned long long v, int base, int upper, int neg, int width, int prec, int left, int zero, int plus, int space, int alt) {
    char b[32]; int i = 0; const char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    while (v) { b[i++] = dg[v % (unsigned)base]; v /= (unsigned)base; }
    if (prec < 0 && !i) b[i++] = '0';
    while (i < prec) b[i++] = '0';
    char sign = neg ? '-' : plus ? '+' : space ? ' ' : 0;
    int len = i + (sign ? 1 : 0) + (alt && base == 16 ? 2 : 0);
    if (!left && !zero) wo_pad(w, width - len, ' ');
    if (sign) wo_c(w, sign);
    if (alt && base == 16) { wo_c(w, '0'); wo_c(w, upper ? 'X' : 'x'); }
    if (!left && zero) wo_pad(w, width - len, '0');
    while (i) wo_c(w, b[--i]);
    if (left) wo_pad(w, width - len, ' ');
}
static void wo_flt(WOut *w, double v, int prec, int width, int left, int zero, int plus, int gmode) {
    char b[64]; int k = 0;
    if (v != v) { b[0] = 'n'; b[1] = 'a'; b[2] = 'n'; k = 3; }
    else {
        int neg = v < 0; if (neg) v = -v;
        if (neg) b[k++] = '-'; else if (plus) b[k++] = '+';
        if (v > 1e18) { b[k++] = 'i'; b[k++] = 'n'; b[k++] = 'f'; }
        else {
            if (prec < 0) prec = 6;
            if (prec > 12) prec = 12;
            double r = 0.5; for (int i = 0; i < prec; i++) r /= 10;
            v += r;
            unsigned long long ip = (unsigned long long)v; double fr = v - (double)ip;
            char t[24]; int n = 0; if (!ip) t[n++] = '0';
            while (ip) { t[n++] = (char)('0' + ip % 10); ip /= 10; }
            while (n) b[k++] = t[--n];
            if (prec) { b[k++] = '.'; for (int i = 0; i < prec; i++) { fr *= 10; int d = (int)fr; if (d > 9) d = 9; b[k++] = (char)('0' + d); fr -= d; } }
            if (gmode && prec) { while (b[k - 1] == '0') k--; if (b[k - 1] == '.') k--; }
        }
    }
    if (!left) wo_pad(w, width - k, zero ? '0' : ' ');
    for (int i = 0; i < k; i++) wo_c(w, b[i]);
    if (left) wo_pad(w, width - k, ' ');
}
static int w_vfmt(char *out, int cap, const char *f, const uint8_t *ap) {
    WOut w = { out, 0, cap };
    for (; *f; f++) {
        if (*f != '%') { wo_c(&w, *f); continue; }
        f++; int left = 0, zero = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1, lng = 0;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+') plus = 1; else if (*f == ' ') space = 1; else if (*f == '#') alt = 1; else break; }
        if (*f == '*') { width = *(const int *)ap; ap += 4; f++; if (width < 0) { left = 1; width = -width; } }
        else while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = *(const int *)ap; ap += 4; f++; } else while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0'); }
        for (;; f++) {
            if (*f == 'l') lng++;
            else if (*f == 'j') lng = 2;
            else if (*f == 'h' || *f == 'z' || *f == 't' || *f == 'L') { }
            else if (*f == 'I' && f[1] == '6' && f[2] == '4') { lng = 2; f += 2; }
            else if (*f == 'I' && f[1] == '3' && f[2] == '2') { f += 2; }
            else break;
        }
        char c = *f; if (!c) break;
        if (c == 'd' || c == 'i') {
            long long v; if (lng >= 2) { v = *(const long long *)ap; ap += 8; } else { v = *(const int *)ap; ap += 4; }
            wo_num(&w, (unsigned long long)(v < 0 ? -v : v), 10, 0, v < 0, width, prec, left, zero && prec < 0, plus, space, 0);
        } else if (c == 'u' || c == 'x' || c == 'X' || c == 'o') {
            unsigned long long v; if (lng >= 2) { v = *(const unsigned long long *)ap; ap += 8; } else { v = *(const U32 *)ap; ap += 4; }
            wo_num(&w, v, c == 'o' ? 8 : c == 'u' ? 10 : 16, c == 'X', 0, width, prec, left, zero && prec < 0, 0, 0, alt && v);
        } else if (c == 'p') { U32 v = *(const U32 *)ap; ap += 4; wo_num(&w, v, 16, 1, 0, 8, 8, left, 0, 0, 0, 0); }
        else if (c == 'c') { char ch = (char)*(const int *)ap; ap += 4; if (!left) wo_pad(&w, width - 1, ' '); wo_c(&w, ch); if (left) wo_pad(&w, width - 1, ' '); }
        else if (c == 's' || c == 'S') {
            const char *s = *(const char *const *)ap; ap += 4; if (!s) s = "(null)";
            int L = 0;
            if (c == 'S' || lng) { const uint16_t *ws = (const uint16_t *)s; while (ws[L] && (prec < 0 || L < prec)) L++; if (!left) wo_pad(&w, width - L, ' '); for (int i = 0; i < L; i++) wo_c(&w, (char)ws[i]); }
            else { while (s[L] && (prec < 0 || L < prec)) L++; if (!left) wo_pad(&w, width - L, ' '); for (int i = 0; i < L; i++) wo_c(&w, s[i]); }
            if (left) wo_pad(&w, width - L, ' ');
        } else if (c == 'f' || c == 'F' || c == 'g' || c == 'G' || c == 'e' || c == 'E') {
            double v; wmc(&v, ap, 8); ap += 8; wo_flt(&w, v, prec, width, left, zero, plus, c == 'g' || c == 'G');
        } else if (c == 'n') { int *p = *(int *const *)ap; ap += 4; if (p) *p = w.n; }
        else wo_c(&w, c);
    }
    if (cap > 0) out[w.n < cap ? w.n : cap - 1] = 0;
    return w.n;
}

/* ---------------------------------------------------------------- FILE streams (console + Tenketsu files) */
typedef struct { char *ptr; int cnt; char *base; int flag; int file; int charbuf; int bufsiz; char *tmp; } WFILE;
static WFILE w_iob[20]; static int wf_fs[20], wf_pos[20], wf_eof[20];
static int wf_idx(WFILE *f) { int i = (int)(f - w_iob); return i >= 0 && i < 20 ? i : -1; }
static const char *w_base(const char *p) { const char *b = p; for (; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') b = p + 1; return b; }
static int wf_write(int i, const char *s, int n) {
    if (i == 1 || i == 2) { wout(s, n); return n; }
    if (i < 3 || wf_fs[i] < 0) return 0;
    File *F = &FS[wf_fs[i]]; int k = 0;
    for (; k < n && wf_pos[i] < FMAX - 1; k++) F->data[wf_pos[i]++] = s[k];
    if (wf_pos[i] > F->len) { F->len = wf_pos[i]; F->data[F->len] = 0; }
    return k;
}
static int wf_getc(int i) {
    if (i < 3 || wf_fs[i] < 0) { if (i >= 0) wf_eof[i] = 1; return -1; }
    File *F = &FS[wf_fs[i]]; if (wf_pos[i] >= F->len) { wf_eof[i] = 1; return -1; }
    return (uint8_t)F->data[wf_pos[i]++];
}
static WFILE *w_fopen(const char *name, const char *mode) {
    int s = -1; for (int i = 3; i < 20; i++) if (!w_iob[i].flag) { s = i; break; }
    if (s < 0) return 0;
    const char *b = w_base(name); int fi;
    if (mode[0] == 'r') { fi = fs_find(b); if (fi < 0) { w_errno = 2; return 0; } wf_pos[s] = 0; }
    else { fi = fs_create(b); if (fi < 0) return 0; if (mode[0] == 'w') { FS[fi].len = 0; FS[fi].data[0] = 0; } wf_pos[s] = mode[0] == 'a' ? FS[fi].len : 0; }
    wf_fs[s] = fi; wf_eof[s] = 0; w_iob[s].flag = 1; w_iob[s].file = s; return &w_iob[s];
}
static int w_fclose(WFILE *f) { int i = wf_idx(f); if (i >= 3) { w_iob[i].flag = 0; wf_fs[i] = -1; } return 0; }
static U32 w_fwrite(const void *p, U32 sz, U32 n, WFILE *f) { if (!sz) return 0; return (U32)wf_write(wf_idx(f), p, (int)(sz * n)) / sz; }
static U32 w_fread(void *p, U32 sz, U32 n, WFILE *f) { int i = wf_idx(f); U32 t = sz * n, k = 0; char *o = p; for (; k < t; k++) { int c = wf_getc(i); if (c < 0) break; o[k] = (char)c; } return sz ? k / sz : 0; }
static int w_fputc(int c, WFILE *f) { char ch = (char)c; wf_write(wf_idx(f), &ch, 1); return c & 255; }
static int w_fputs(const char *s, WFILE *f) { wf_write(wf_idx(f), s, wl(s)); return 0; }
static int w_fgetc(WFILE *f) { return wf_getc(wf_idx(f)); }
static char *w_fgets(char *s, int n, WFILE *f) { int i = wf_idx(f), k = 0; while (k < n - 1) { int c = wf_getc(i); if (c < 0) break; s[k++] = (char)c; if (c == '\n') break; } s[k] = 0; return k ? s : 0; }
static int w_feof(WFILE *f) { int i = wf_idx(f); return i >= 0 ? wf_eof[i] : 1; }
static int w_fseek(WFILE *f, long off, int wh) {
    int i = wf_idx(f); if (i < 3 || wf_fs[i] < 0) return -1;
    long b = wh == 0 ? 0 : wh == 1 ? wf_pos[i] : FS[wf_fs[i]].len, p = b + off;
    if (p < 0) p = 0;
    if (p > FMAX - 1) p = FMAX - 1;
    wf_pos[i] = (int)p; wf_eof[i] = 0; return 0;
}
static long w_ftell(WFILE *f) { int i = wf_idx(f); return i >= 3 ? wf_pos[i] : 0; }
static void w_rewind(WFILE *f) { w_fseek(f, 0, 0); }
static int w_vfprintf(WFILE *f, const char *fmt, const uint8_t *ap) { char b[1024]; int n = w_vfmt(b, 1024, fmt, ap); wf_write(wf_idx(f), b, n < 1023 ? n : 1023); return n; }
static int w_fprintf(WFILE *f, const char *fmt, ...) { __builtin_va_list a; __builtin_va_start(a, fmt); int n = w_vfprintf(f, fmt, (const uint8_t *)a); __builtin_va_end(a); return n; }
static int w_vprintf(const char *fmt, const uint8_t *ap) { return w_vfprintf(&w_iob[1], fmt, ap); }
static int w_printf(const char *fmt, ...) { __builtin_va_list a; __builtin_va_start(a, fmt); int n = w_vfprintf(&w_iob[1], fmt, (const uint8_t *)a); __builtin_va_end(a); return n; }
static int w_vsprintf(char *o, const char *fmt, const uint8_t *ap) { return w_vfmt(o, 0x7FFFFFFF, fmt, ap); }
static int w_vsnprintf(char *o, U32 n, const char *fmt, const uint8_t *ap) { return w_vfmt(o, (int)n, fmt, ap); }
static int w_sprintf(char *o, const char *fmt, ...) { __builtin_va_list a; __builtin_va_start(a, fmt); int n = w_vfmt(o, 0x7FFFFFFF, fmt, (const uint8_t *)a); __builtin_va_end(a); return n; }
static int w_snprintf(char *o, U32 c, const char *fmt, ...) { __builtin_va_list a; __builtin_va_start(a, fmt); int n = w_vfmt(o, (int)c, fmt, (const uint8_t *)a); __builtin_va_end(a); return n; }
static int w_puts(const char *s) { wouts(s); wout("\n", 1); return 0; }
static int w_putchar(int c) { char ch = (char)c; wout(&ch, 1); return c & 255; }
static int w_getchar(void) { return -1; }
static int w_fflush(WFILE *f) { (void)f; return 0; }
static int w_ret0(void) { return 0; }
static int w_retm1(void) { return -1; }
static int w_setvbuf(WFILE *f, char *b, int m, U32 s) { (void)f; (void)b; (void)m; (void)s; return 0; }
static int w_fileno(WFILE *f) { return wf_idx(f); }
static int w_isatty(int fd) { return fd >= 0 && fd < 3; }
static void *w_iob_func(void) { return w_iob; }
static void *w_acrt_iob(int i) { return &w_iob[i]; }
/* UCRT stdio entry points (programs built against ucrtbase.dll); the first argument is a 64-bit options value */
static int w_ucrt_vfprintf(U32 o1, U32 o2, WFILE *f, const char *fmt, void *loc, const uint8_t *ap) { (void)o1; (void)o2; (void)loc; return w_vfprintf(f, fmt, ap); }
static int w_ucrt_vsprintf(U32 o1, U32 o2, char *b, U32 n, const char *fmt, void *loc, const uint8_t *ap) { (void)o1; (void)o2; (void)loc; return w_vfmt(b, b ? (int)n : 0, fmt, ap); }

/* ---------------------------------------------------------------- strings, memory, conversions */
static U32 w_strlen(const char *s) { return (U32)wl(s); }
static int w_strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (uint8_t)*a - (uint8_t)*b; }
static int w_strncmp(const char *a, const char *b, U32 n) { for (; n; n--, a++, b++) { if (*a != *b) return (uint8_t)*a - (uint8_t)*b; if (!*a) return 0; } return 0; }
static int w_stricmp(const char *a, const char *b) { while (*a && wlow(*a) == wlow(*b)) { a++; b++; } return wlow((uint8_t)*a) - wlow((uint8_t)*b); }
static int w_strnicmp(const char *a, const char *b, U32 n) { for (; n; n--, a++, b++) { if (wlow(*a) != wlow(*b)) return wlow((uint8_t)*a) - wlow((uint8_t)*b); if (!*a) return 0; } return 0; }
static char *w_strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) ; return r; }
static char *w_strncpy(char *d, const char *s, U32 n) { U32 i = 0; for (; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return d; }
static char *w_strcat(char *d, const char *s) { w_strcpy(d + wl(d), s); return d; }
static char *w_strncat(char *d, const char *s, U32 n) { char *e = d + wl(d); while (n-- && *s) *e++ = *s++; *e = 0; return d; }
static char *w_strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
static char *w_strrchr(const char *s, int c) { const char *r = 0; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
static char *w_strstr(const char *h, const char *n) { int L = wl(n); if (!L) return (char *)h; for (; *h; h++) if (!w_strncmp(h, n, (U32)L)) return (char *)h; return 0; }
static char *w_strdup(const char *s) { char *p = w_malloc((U32)wl(s) + 1); if (p) w_strcpy(p, s); return p; }
static char *w_tok;
static char *w_strtok(char *s, const char *d) {
    if (s) w_tok = s;
    if (!w_tok) return 0;
    while (*w_tok && w_strchr(d, *w_tok)) w_tok++;
    if (!*w_tok) { w_tok = 0; return 0; }
    char *b = w_tok; while (*w_tok && !w_strchr(d, *w_tok)) w_tok++;
    if (*w_tok) *w_tok++ = 0; else w_tok = 0;
    return b;
}
static void *w_memcpy(void *d, const void *s, U32 n) { wmc(d, s, n); return d; }
static void *w_memset(void *d, int v, U32 n) { wms(d, v, n); return d; }
static int w_memcmp(const void *a, const void *b, U32 n) { const uint8_t *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }
static void *w_memchr(const void *s, int c, U32 n) { const uint8_t *p = s; for (; n; n--, p++) if (*p == (uint8_t)c) return (void *)p; return 0; }
static int w_isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
static int w_isdigit(int c) { return c >= '0' && c <= '9'; }
static int w_isupper(int c) { return c >= 'A' && c <= 'Z'; }
static int w_islower(int c) { return c >= 'a' && c <= 'z'; }
static int w_isalpha(int c) { return w_isupper(c) || w_islower(c); }
static int w_isalnum(int c) { return w_isalpha(c) || w_isdigit(c); }
static int w_isxdigit(int c) { return w_isdigit(c) || (wlow(c) >= 'a' && wlow(c) <= 'f'); }
static int w_isprint(int c) { return c >= 32 && c < 127; }
static int w_ispunct(int c) { return w_isprint(c) && !w_isalnum(c) && c != ' '; }
static int w_toupper(int c) { return w_islower(c) ? c - 32 : c; }
static int w_tolower(int c) { return w_isupper(c) ? c + 32 : c; }
static uint16_t w_ctab[257]; static uint16_t *w_pctype = w_ctab + 1;
static void *w_pctype_func(void) { return w_pctype; }
static int w_isctype(int c, int m) { return c >= -1 && c < 256 ? w_pctype[c] & m : 0; }
static int *w_mbmax_func(void) { return &w_mbmax; }
static long w_strtol(const char *s, char **e, int base) {
    while (w_isspace(*s)) s++;
    int neg = 0; if (*s == '-' || *s == '+') neg = *s++ == '-';
    if ((!base || base == 16) && s[0] == '0' && wlow(s[1]) == 'x') { s += 2; base = 16; } else if (!base) base = s[0] == '0' ? 8 : 10;
    unsigned long v = 0;
    for (;; s++) { int d = w_isdigit(*s) ? *s - '0' : w_isalpha(*s) ? wlow(*s) - 'a' + 10 : 99; if (d >= base) break; v = v * (unsigned)base + (unsigned)d; }
    if (e) *e = (char *)s;
    return neg ? -(long)v : (long)v;
}
static unsigned long w_strtoul(const char *s, char **e, int b) { return (unsigned long)w_strtol(s, e, b); }
static int w_atoi(const char *s) { return (int)w_strtol(s, 0, 10); }
static double w_strtod(const char *s, char **e) {
    while (w_isspace(*s)) s++;
    int neg = 0; if (*s == '-' || *s == '+') neg = *s++ == '-';
    double v = 0; while (w_isdigit(*s)) v = v * 10 + (*s++ - '0');
    if (*s == '.') { s++; double f = 0.1; while (w_isdigit(*s)) { v += (*s++ - '0') * f; f /= 10; } }
    if (wlow(*s) == 'e') { s++; int en = 0, ng = 0; if (*s == '-' || *s == '+') ng = *s++ == '-'; while (w_isdigit(*s)) en = en * 10 + (*s++ - '0'); while (en--) v = ng ? v / 10 : v * 10; }
    if (e) *e = (char *)s;
    return neg ? -v : v;
}
static double w_atof(const char *s) { return w_strtod(s, 0); }
static int w_abs(int v) { return v < 0 ? -v : v; }
static int w_rand(void) { w_seed = w_seed * 214013u + 2531011u; return (int)((w_seed >> 16) & 0x7FFF); }
static void w_srand(U32 s) { w_seed = s; }
static void w_qsort(void *b, U32 n, U32 sz, int (*cmp)(const void *, const void *)) {
    uint8_t *a = b, t;                                   /* insertion sort: simple, fine for small programs */
    for (U32 i = 1; i < n; i++)
        for (U32 j = i; j > 0 && cmp(a + (j - 1) * sz, a + j * sz) > 0; j--)
            for (U32 k = 0; k < sz; k++) { t = a[(j - 1) * sz + k]; a[(j - 1) * sz + k] = a[j * sz + k]; a[j * sz + k] = t; }
}
static int w_sscanf(const char *s, const char *f, ...) {
    __builtin_va_list ap; __builtin_va_start(ap, f); int n = 0;
    for (; *f; f++) {
        if (w_isspace(*f)) { while (w_isspace(*s)) s++; continue; }
        if (*f != '%') { if (*s != *f) break; s++; continue; }
        f++; int lng = 0; while (*f == 'l' || *f == 'h') { if (*f == 'l') lng++; f++; }
        if (*f == 'd' || *f == 'i' || *f == 'u' || *f == 'x') { while (w_isspace(*s)) s++; char *e; long v = w_strtol(s, &e, *f == 'x' ? 16 : 10); if (e == s) break; s = e; *__builtin_va_arg(ap, int *) = (int)v; n++; }
        else if (*f == 'f' || *f == 'g' || *f == 'e') { while (w_isspace(*s)) s++; char *e; double v = w_strtod(s, &e); if (e == s) break; s = e; if (lng) *__builtin_va_arg(ap, double *) = v; else *__builtin_va_arg(ap, float *) = (float)v; n++; }
        else if (*f == 's') { while (w_isspace(*s)) s++; if (!*s) break; char *o = __builtin_va_arg(ap, char *); while (*s && !w_isspace(*s)) *o++ = *s++; *o = 0; n++; }
        else if (*f == 'c') { if (!*s) break; *__builtin_va_arg(ap, char *) = *s++; n++; }
    }
    __builtin_va_end(ap);
    return n ? n : (*s ? 0 : -1);
}
static double w_sqrt(double x) { __asm__("fsqrt" : "+t"(x)); return x; }
static double w_fabs(double x) { return x < 0 ? -x : x; }
static double w_sin(double x) { __asm__("fsin" : "+t"(x)); return x; }
static double w_cos(double x) { __asm__("fcos" : "+t"(x)); return x; }
static double w_floor(double x) { long long i = (long long)x; double d = (double)i; return d > x ? d - 1 : d; }
static double w_ceil(double x) { long long i = (long long)x; double d = (double)i; return d < x ? d + 1 : d; }
static double w_pow(double x, double y) { double r = 1; long long n = (long long)y; if ((double)n != y) return 0; int neg = n < 0; if (neg) n = -n; while (n--) r *= x; return neg ? 1 / r : r; }
static void w_fpreset(void) { __asm__ volatile("fninit"); }
static int *w_errno_func(void) { return &w_errno; }
static char *w_strerror(int e) { (void)e; return (char *)"error"; }
static void w_perror(const char *s) { if (s && *s) { wouts(s); wouts(": "); } wouts("error\n"); }

/* ---------------------------------------------------------------- time */
static void w_civil(U32 t, int *o) {                    /* unix seconds -> year, month, day, hour, min, sec, weekday */
    static const int md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    U32 d = t / 86400, s = t % 86400; o[3] = (int)(s / 3600); o[4] = (int)(s / 60 % 60); o[5] = (int)(s % 60); o[6] = (int)((d + 4) % 7);
    int y = 1970; for (;;) { U32 L = (y % 4 == 0) ? 366 : 365; if (d < L) break; d -= L; y++; }
    int m = 0; for (; m < 12; m++) { U32 L = (U32)md[m] + (m == 1 && y % 4 == 0); if (d < L) break; d -= L; }
    o[0] = y; o[1] = m + 1; o[2] = (int)d + 1;
}
static U32 w_unix(void) { return wsys(W_UNIX, 0, 0, 0); }
static U32 w_time32(U32 *t) { U32 v = w_unix(); if (t) *t = v; return v; }
static long long w_time64(long long *t) { long long v = w_unix(); if (t) *t = v; return v; }
static int w_tm[9];
static int *w_localtime_t(U32 t) { int o[7]; w_civil(t + 19800, o); w_tm[0] = o[5]; w_tm[1] = o[4]; w_tm[2] = o[3]; w_tm[3] = o[2]; w_tm[4] = o[1] - 1; w_tm[5] = o[0] - 1900; w_tm[6] = o[6]; w_tm[7] = 0; w_tm[8] = 0; return w_tm; }
static int *w_localtime32(const U32 *t) { return w_localtime_t(*t); }
static int *w_localtime64(const long long *t) { return w_localtime_t((U32)*t); }
static long w_clock(void) { return (long)(wsys(W_TICKS, 0, 0, 0) * 10); }

/* ---------------------------------------------------------------- process start/exit (C runtime) */
static void w__exit(int code) { wsys(W_EXIT, (U32)code, 0, 0); for (;;) ; }
static void w_exit(int code) { while (n_atexit > 0) w_atexit[--n_atexit](); w__exit(code); }
static void w_abort(void) { wouts("\nabnormal program termination\n"); w__exit(3); }
static int w_atexit_f(void (*f)(void)) { if (n_atexit < 64) w_atexit[n_atexit++] = f; return 0; }
static void *w_onexit(void (*f)(void)) { w_atexit_f(f); return (void *)f; }
static void *w_dllonexit(void (*f)(void), void *a, void *b) { (void)a; (void)b; return w_onexit(f); }
static int w_reg_onexit(void *tab, void (*f)(void)) { (void)tab; return w_atexit_f(f); }
static void w_initterm(void (**a)(void), void (**b)(void)) { for (; a < b; a++) if (*a) (*a)(); }
static int w_initterm_e(int (**a)(void), int (**b)(void)) { for (; a < b; a++) if (*a) { int r = (*a)(); if (r) return r; } return 0; }
static int w_getmainargs(int *argc, char ***argv, char ***env, int wild, void *si) { (void)wild; (void)si; *argc = w_argc; *argv = w_argv; *env = w_env; return 0; }
static char **w_argvp, **w_envp, **w_initenv_v, **w_environ_v, **w_argv_v;
static int *w_p_argc(void) { return &w_argc; }
static char ***w_p_argv(void) { w_argvp = w_argv; return &w_argvp; }
static char ***w_p_environ(void) { w_envp = w_env; return &w_envp; }
static char **w_p_acmdln(void) { return &w_acmdln; }
static int *w_p_fmode(void) { return &w_fmode; }
static int *w_p_commode(void) { return &w_commode; }
static char **w_initial_env(void) { return w_env; }
static void w_amsg_exit(int n) { (void)n; wouts("\nruntime error\n"); w__exit(255); }
static void *w_signal(int s, void *h) { (void)s; (void)h; return 0; }
static void w_nop(void) { }
static char ***w_p_initenv(void) { return &w_initenv_v; }
static void *w_p_iob(void) { return w_iob; }
static char *w_lconv[12]; static char w_dot[2] = ".", w_empty[1];
static void *w_localeconv(void) { w_lconv[0] = w_dot; for (int i = 1; i < 10; i++) w_lconv[i] = w_empty; return w_lconv; }
static char *w_setlocale(int c, const char *l) { (void)c; (void)l; static char C[2] = "C"; return C; }
static U32 w_wcslen(const uint16_t *s) { U32 n = 0; while (s[n]) n++; return n; }

/* ---------------------------------------------------------------- kernel32 */
static WAPI void k_ExitProcess(U32 c) { wsys(W_EXIT, c, 0, 0); }
static WAPI U32 k_GetStdHandle(int n) { return n == -10 ? 0x10 : n == -11 ? 0x11 : n == -12 ? 0x12 : 0xFFFFFFFF; }
static int w_hfile(U32 h) { return h >= 0x100 && h < 0x100 + 20 ? (int)(h - 0x100) : -1; }
static WAPI U32 k_WriteFile(U32 h, const char *b, U32 n, U32 *wr, void *ov) {
    (void)ov; U32 k = 0;
    if (h == 0x11 || h == 0x12) { wout(b, (int)n); k = n; }
    else { int i = w_hfile(h); if (i < 3) { w_lasterr = 6; return 0; } k = (U32)wf_write(i, b, (int)n); }
    if (wr) *wr = k;
    return 1;
}
static WAPI U32 k_WriteConsoleA(U32 h, const char *b, U32 n, U32 *wr, void *r) { (void)h; (void)r; wout(b, (int)n); if (wr) *wr = n; return 1; }
static WAPI U32 k_WriteConsoleW(U32 h, const uint16_t *b, U32 n, U32 *wr, void *r) {
    (void)h; (void)r; char t[256]; U32 k = 0;
    while (k < n) { U32 m = 0; while (m < 255 && k < n) t[m++] = (char)b[k++]; wout(t, (int)m); }
    if (wr) *wr = n;
    return 1;
}
static WAPI U32 k_ReadFile(U32 h, char *b, U32 n, U32 *rd, void *ov) { (void)ov; U32 k = 0; int i = w_hfile(h); if (i >= 3) for (; k < n; k++) { int c = wf_getc(i); if (c < 0) break; b[k] = (char)c; } if (rd) *rd = k; return 1; }
static WAPI U32 k_CreateFileA(const char *name, U32 acc, U32 sh, void *sa, U32 disp, U32 fl, U32 t) {
    (void)acc; (void)sh; (void)sa; (void)fl; (void)t;
    WFILE *f = w_fopen(name, disp == 3 ? "r" : disp == 4 ? "a" : "w");
    if (!f) { w_lasterr = 2; return 0xFFFFFFFF; }
    if (disp == 4) wf_pos[wf_idx(f)] = 0;
    return 0x100 + (U32)wf_idx(f);
}
static WAPI U32 k_CloseHandle(U32 h) { int i = w_hfile(h); if (i >= 3) w_fclose(&w_iob[i]); return 1; }
static WAPI U32 k_GetFileSize(U32 h, U32 *hi) { int i = w_hfile(h); if (hi) *hi = 0; return i >= 3 && wf_fs[i] >= 0 ? (U32)FS[wf_fs[i]].len : 0xFFFFFFFF; }
static WAPI U32 k_GetFileType(U32 h) { return h >= 0x10 && h <= 0x12 ? 2 : 1; }
static WAPI char *k_GetCommandLineA(void) { return w_cmd; }
static WAPI uint16_t *k_GetCommandLineW(void) { return w_cmdw; }
static WAPI U32 k_GetLastError(void) { return w_lasterr; }
static WAPI void k_SetLastError(U32 e) { w_lasterr = e; }
static WAPI U32 k_GetCurrentProcessId(void) { return 4000 + w_runs * 4; }
static WAPI U32 k_GetCurrentThreadId(void) { return 4004 + w_runs * 4; }
static WAPI U32 k_GetCurrentProcess(void) { return 0xFFFFFFFF; }
static WAPI U32 k_GetCurrentThread(void) { return 0xFFFFFFFE; }
static WAPI U32 k_GetTickCount(void) { return wsys(W_TICKS, 0, 0, 0) * 10; }
static WAPI unsigned long long k_GetTickCount64(void) { return (unsigned long long)wsys(W_TICKS, 0, 0, 0) * 10; }
static WAPI U32 k_QPC(long long *c) { *c = (long long)wsys(W_TICKS, 0, 0, 0) * 10000; return 1; }
static WAPI U32 k_QPF(long long *f) { *f = 1000000; return 1; }
static WAPI void k_Sleep(U32 ms) { wsys(W_SLEEP, ms, 0, 0); }
static WAPI U32 k_Beep(U32 hz, U32 ms) { wsys(W_BEEP, hz, ms, 0); return 1; }
static void w_systime(uint16_t *st, U32 t) { int o[7]; w_civil(t, o); st[0] = (uint16_t)o[0]; st[1] = (uint16_t)o[1]; st[2] = (uint16_t)o[6]; st[3] = (uint16_t)o[2]; st[4] = (uint16_t)o[3]; st[5] = (uint16_t)o[4]; st[6] = (uint16_t)o[5]; st[7] = 0; }
static WAPI void k_GetLocalTime(uint16_t *st) { w_systime(st, w_unix() + 19800); }
static WAPI void k_GetSystemTime(uint16_t *st) { w_systime(st, w_unix()); }
static WAPI void k_GetSystemTimeAsFileTime(unsigned long long *ft) { *ft = ((unsigned long long)w_unix() + 11644473600ull) * 10000000ull + (unsigned long long)(wsys(W_TICKS, 0, 0, 0) % 100) * 100000ull; }
static WAPI U32 k_GetComputerNameA(char *b, U32 *n) { const char *s = "TENKETSU-PC"; U32 L = (U32)wl(s); if (*n <= L) { *n = L + 1; return 0; } w_strcpy(b, s); *n = L; return 1; }
static WAPI U32 a_GetUserNameA(char *b, U32 *n) { const char *s = acct_name[0] ? acct_name : "user"; U32 L = (U32)wl(s); if (*n <= L) { *n = L + 1; return 0; } w_strcpy(b, s); *n = L + 1; return 1; }
static WAPI U32 k_GetVersion(void) { return (9200u << 16) | (2 << 8) | 6; }
static WAPI U32 k_GetVersionExA(U32 *v) { v[1] = 10; v[2] = 0; v[3] = 19045; v[4] = 2; char *cs = (char *)&v[5]; wms(cs, 0, 128); w_strcpy(cs, "Tenketsu OS"); return 1; }
static WAPI void k_GetSystemInfo(U32 *si) { wms(si, 0, 36); si[1] = 4096; si[2] = 0x10000; si[3] = 0x7FFEFFFF; si[4] = 1; si[5] = 1; si[6] = 586; si[7] = 65536; ((uint16_t *)si)[16] = 6; }
static WAPI void k_GetStartupInfoA(U32 *si) { wms(si, 0, 68); si[0] = 68; }
static WAPI U32 k_GetModuleFileNameA(U32 h, char *b, U32 n) { (void)h; char t[64]; w_strcpy(t, "C:\\Programs\\"); w_strcat(t, w_exe); U32 L = (U32)wl(t); if (L >= n) L = n - 1; wmc(b, t, L); b[L] = 0; return L; }
static WAPI U32 k_VirtualQuery(U32 a, U32 *m, U32 n) { (void)n; m[0] = a & ~0xFFFu; m[1] = wbase; m[2] = 0x40; m[3] = 0x1000; m[4] = 0x1000; m[5] = 0x40; m[6] = 0x1000000; return 28; }
static WAPI U32 k_VirtualProtect(U32 a, U32 n, U32 p, U32 *old) { (void)a; (void)n; (void)p; if (old) *old = 0x40; return 1; }
static WAPI void *k_VirtualAlloc(U32 a, U32 n, U32 t, U32 p) { (void)a; (void)t; (void)p; U32 q = (U32)w_malloc(n + 4096); if (!q) return 0; q = (q + 4095) & ~4095u; wms((void *)q, 0, n); return (void *)q; }
static WAPI U32 k_VirtualFree(void *a, U32 n, U32 t) { (void)a; (void)n; (void)t; return 1; }
static WAPI U32 k_GetProcessHeap(void) { return 0x00150000; }
static WAPI U32 k_HeapCreate(U32 a, U32 b, U32 c) { (void)a; (void)b; (void)c; return 0x00150000; }
static WAPI void *k_HeapAlloc(U32 h, U32 fl, U32 n) { (void)h; return fl & 8 ? w_calloc(n, 1) : w_malloc(n); }
static WAPI U32 k_HeapFree(U32 h, U32 fl, void *p) { (void)h; (void)fl; w_free(p); return 1; }
static WAPI void *k_HeapReAlloc(U32 h, U32 fl, void *p, U32 n) { (void)h; (void)fl; return w_realloc(p, n); }
static WAPI U32 k_HeapSize(U32 h, U32 fl, void *p) { (void)h; (void)fl; return w_msize(p); }
static WAPI U32 k_one1(U32 a) { (void)a; return 1; }
static WAPI U32 k_one2(U32 a, U32 b) { (void)a; (void)b; return 1; }
static WAPI U32 k_zero0(void) { return 0; }
static WAPI U32 k_zero1(U32 a) { (void)a; return 0; }
static WAPI U32 k_zero2(U32 a, U32 b) { (void)a; (void)b; return 0; }
static WAPI U32 k_zero4(U32 a, U32 b, U32 c, U32 d) { (void)a; (void)b; (void)c; (void)d; return 0; }
static WAPI void k_void1(U32 a) { (void)a; }
static WAPI U32 k_ident1(U32 a) { return a; }
static WAPI U32 k_TlsAlloc(void) { return w_ntls < 64 ? (U32)w_ntls++ : 0xFFFFFFFF; }
static WAPI U32 k_TlsGetValue(U32 i) { w_lasterr = 0; return i < 64 ? w_tlsslots[i] : 0; }
static WAPI U32 k_TlsSetValue(U32 i, U32 v) { if (i < 64) w_tlsslots[i] = v; return 1; }
static WAPI U32 k_GetModuleHandleA(const char *n);
static WAPI U32 k_GetModuleHandleW(const uint16_t *n) { if (!n) return wbase; char t[64]; int i = 0; while (n[i] && i < 63) { t[i] = (char)n[i]; i++; } t[i] = 0; return k_GetModuleHandleA(t); }
static WAPI void *k_GetProcAddress(U32 h, const char *n);
static WAPI U32 k_LoadLibraryA(const char *n) { return k_GetModuleHandleA(n); }
static WAPI U32 k_GetEnvironmentVariableA(const char *n, char *b, U32 s) { (void)n; (void)b; (void)s; w_lasterr = 203; return 0; }
static char w_envblk[4];
static WAPI char *k_GetEnvStrings(void) { return w_envblk; }
static WAPI U32 k_GetACP(void) { return 65001; }
static WAPI U32 k_MultiByteToWideChar(U32 cp, U32 fl, const char *s, int n, uint16_t *d, int dn) { (void)cp; (void)fl; if (n < 0) n = wl(s) + 1; if (!dn) return (U32)n; int k = 0; for (; k < n && k < dn; k++) d[k] = (uint8_t)s[k]; return (U32)k; }
static WAPI U32 k_WideCharToMultiByte(U32 cp, U32 fl, const uint16_t *s, int n, char *d, int dn, void *df, void *u) {
    (void)cp; (void)fl; (void)df; (void)u;
    if (n < 0) { n = 0; while (s[n]) n++; n++; }
    if (!dn) return (U32)n;
    int k = 0; for (; k < n && k < dn; k++) d[k] = s[k] < 128 ? (char)s[k] : '?';
    return (U32)k;
}
static WAPI U32 k_lstrlenA(const char *s) { return s ? (U32)wl(s) : 0; }
static WAPI U32 k_GetConsoleMode(U32 h, U32 *m) { (void)h; if (m) *m = 3; return 1; }
static WAPI U32 k_GetConsoleSBI(U32 h, uint16_t *i) { (void)h; wms(i, 0, 22); i[0] = 100; i[1] = 30; i[4] = 7; i[7] = 99; i[8] = 29; i[9] = 100; i[10] = 30; return 1; }
static WAPI U32 k_GetConsoleCP(void) { return 65001; }
static WAPI U32 k_IsProcessorFeaturePresent(U32 f) { (void)f; return 0; }
static WAPI U32 k_InterlockedIncrement(volatile long *p) { return (U32)++*p; }
static WAPI U32 k_InterlockedDecrement(volatile long *p) { return (U32)--*p; }
static WAPI U32 k_InterlockedExchange(volatile long *p, long v) { long o = *p; *p = v; return (U32)o; }
static WAPI U32 k_InterlockedCompareExchange(volatile long *p, long x, long c) { long o = *p; if (o == c) *p = x; return (U32)o; }
static WAPI void k_RaiseException(U32 c, U32 f, U32 n, U32 *a) { (void)f; (void)n; (void)a; char b[64]; w_sprintf(b, "\nunhandled exception 0x%08X\n", c); wouts(b); w__exit(255); }
static WAPI U32 k_TerminateProcess(U32 h, U32 c) { if (h == 0xFFFFFFFF) w__exit((int)c); return 0; }
static WAPI U32 k_FormatMessageA(U32 a, U32 b, U32 c, U32 d, char *o, U32 n, void *x) { (void)a; (void)b; (void)c; (void)d; (void)x; if (o && n > 6) w_strcpy(o, "error"); return 5; }
static WAPI U32 k_GetTimeZoneInformation(int32_t *z) { wms(z, 0, 172); z[0] = -330; return 0; }
/* user32 */
static WAPI U32 u_MessageBoxA(U32 hw, const char *text, const char *cap, U32 type) { (void)hw; (void)type; return wsys(W_MSGBOX, (U32)(text ? text : ""), (U32)(cap ? cap : "Message"), 0); }
static WAPI U32 u_MessageBoxW(U32 hw, const uint16_t *t, const uint16_t *c, U32 type) {
    char a[256], b[96]; int i = 0;
    for (; t && t[i] && i < 255; i++) a[i] = (char)t[i];
    a[i] = 0; i = 0;
    for (; c && c[i] && i < 95; i++) b[i] = (char)c[i];
    b[i] = 0;
    return u_MessageBoxA(hw, a, c ? b : 0, type);
}

/* ---------------------------------------------------------------- symbol table: name -> our implementation */
typedef struct { const char *n; void *f; } WSym;
#define S(name, fn) { name, (void *)(fn) }
static const WSym WSYMS[] = {
    /* C runtime (msvcrt.dll, ucrtbase.dll, api-ms-win-crt-*.dll). Data exports point at the variable itself. */
    S("printf", w_printf), S("vprintf", w_vprintf), S("fprintf", w_fprintf), S("vfprintf", w_vfprintf), S("sprintf", w_sprintf), S("vsprintf", w_vsprintf),
    S("snprintf", w_snprintf), S("_snprintf", w_snprintf), S("vsnprintf", w_vsnprintf), S("_vsnprintf", w_vsnprintf), S("puts", w_puts), S("putchar", w_putchar),
    S("fputs", w_fputs), S("fputc", w_fputc), S("putc", w_fputc), S("fwrite", w_fwrite), S("fread", w_fread), S("fflush", w_fflush), S("fopen", w_fopen),
    S("fclose", w_fclose), S("fgets", w_fgets), S("fgetc", w_fgetc), S("getc", w_fgetc), S("getchar", w_getchar), S("feof", w_feof), S("ferror", w_ret0),
    S("fseek", w_fseek), S("ftell", w_ftell), S("rewind", w_rewind), S("setvbuf", w_setvbuf), S("_fileno", w_fileno), S("_isatty", w_isatty), S("_setmode", w_ret0),
    S("scanf", w_retm1), S("sscanf", w_sscanf), S("perror", w_perror), S("strerror", w_strerror),
    S("_iob", w_iob), S("__iob_func", w_iob_func), S("__acrt_iob_func", w_acrt_iob), S("__stdio_common_vfprintf", w_ucrt_vfprintf), S("__stdio_common_vsprintf", w_ucrt_vsprintf),
    S("malloc", w_malloc), S("calloc", w_calloc), S("realloc", w_realloc), S("free", w_free), S("_msize", w_msize),
    S("strlen", w_strlen), S("strcmp", w_strcmp), S("strncmp", w_strncmp), S("_stricmp", w_stricmp), S("stricmp", w_stricmp), S("_strnicmp", w_strnicmp),
    S("strcpy", w_strcpy), S("strncpy", w_strncpy), S("strcat", w_strcat), S("strncat", w_strncat), S("strchr", w_strchr), S("strrchr", w_strrchr),
    S("strstr", w_strstr), S("_strdup", w_strdup), S("strdup", w_strdup), S("strtok", w_strtok), S("memcpy", w_memcpy), S("memmove", w_memcpy),
    S("memset", w_memset), S("memcmp", w_memcmp), S("memchr", w_memchr), S("isspace", w_isspace), S("isdigit", w_isdigit), S("isalpha", w_isalpha),
    S("isalnum", w_isalnum), S("isupper", w_isupper), S("islower", w_islower), S("isxdigit", w_isxdigit), S("isprint", w_isprint), S("ispunct", w_ispunct),
    S("toupper", w_toupper), S("tolower", w_tolower), S("_isctype", w_isctype), S("_pctype", &w_pctype), S("__pctype_func", w_pctype_func),
    S("__mb_cur_max", &w_mbmax), S("___mb_cur_max_func", w_mbmax_func), S("__p___mb_cur_max", w_mbmax_func),
    S("strtol", w_strtol), S("strtoul", w_strtoul), S("atoi", w_atoi), S("atol", w_atoi), S("strtod", w_strtod), S("atof", w_atof),
    S("abs", w_abs), S("labs", w_abs), S("rand", w_rand), S("srand", w_srand), S("qsort", w_qsort),
    S("sqrt", w_sqrt), S("fabs", w_fabs), S("sin", w_sin), S("cos", w_cos), S("floor", w_floor), S("ceil", w_ceil), S("pow", w_pow),
    S("_fpreset", w_fpreset), S("fesetenv", w_ret0), S("_errno", w_errno_func), S("_controlfp", w_ret0), S("_control87", w_ret0),
    S("time", w_time32), S("_time32", w_time32), S("_time64", w_time64), S("clock", w_clock),
    S("localtime", w_localtime32), S("_localtime32", w_localtime32), S("_localtime64", w_localtime64),
    S("exit", w_exit), S("_exit", w__exit), S("_Exit", w__exit), S("abort", w_abort), S("atexit", w_atexit_f), S("_crt_atexit", w_atexit_f),
    S("_onexit", w_onexit), S("__dllonexit", w_dllonexit), S("_register_onexit_function", w_reg_onexit), S("_initialize_onexit_table", w_ret0),
    S("_execute_onexit_table", w_ret0), S("_initterm", w_initterm), S("_initterm_e", w_initterm_e), S("__getmainargs", w_getmainargs),
    S("__set_app_type", w_nop), S("_set_app_type", w_nop), S("__setusermatherr", w_nop), S("_configure_narrow_argv", w_ret0),
    S("_initialize_narrow_environment", w_ret0), S("_get_initial_narrow_environment", w_initial_env), S("__p___argc", w_p_argc), S("__p___argv", w_p_argv),
    S("__p__environ", w_p_environ), S("__p__acmdln", w_p_acmdln), S("__p__fmode", w_p_fmode), S("__p__commode", w_p_commode), S("_set_fmode", w_ret0),
    S("_set_new_mode", w_ret0), S("_configthreadlocale", w_ret0), S("_set_invalid_parameter_handler", w_ret0), S("_seh_filter_exe", w_ret0),
    S("__initenv", &w_initenv_v), S("_environ", &w_environ_v), S("__argc", &w_argc), S("__argv", &w_argv_v), S("_acmdln", &w_acmdln), S("_fmode", &w_fmode),
    S("_commode", &w_commode), S("_amsg_exit", w_amsg_exit), S("_cexit", w_nop), S("_c_exit", w_nop), S("_lock", w_nop), S("_unlock", w_nop),
    S("signal", w_signal), S("__p___initenv", w_p_initenv), S("__p__iob", w_p_iob), S("localeconv", w_localeconv), S("setlocale", w_setlocale),
    S("wcslen", w_wcslen), S("_ismbblead", w_ret0), S("_ismbbtrail", w_ret0), S("getenv", w_ret0), S("_getmbcp", w_ret0), S("___lc_codepage_func", w_ret0),
    /* kernel32.dll */
    S("ExitProcess", k_ExitProcess), S("GetStdHandle", k_GetStdHandle), S("WriteFile", k_WriteFile), S("ReadFile", k_ReadFile),
    S("WriteConsoleA", k_WriteConsoleA), S("WriteConsoleW", k_WriteConsoleW), S("CreateFileA", k_CreateFileA), S("CloseHandle", k_CloseHandle),
    S("GetFileSize", k_GetFileSize), S("GetFileType", k_GetFileType), S("FlushFileBuffers", k_one1), S("GetCommandLineA", k_GetCommandLineA),
    S("GetCommandLineW", k_GetCommandLineW), S("GetLastError", k_GetLastError), S("SetLastError", k_SetLastError),
    S("GetCurrentProcessId", k_GetCurrentProcessId), S("GetCurrentThreadId", k_GetCurrentThreadId), S("GetCurrentProcess", k_GetCurrentProcess),
    S("GetCurrentThread", k_GetCurrentThread), S("GetTickCount", k_GetTickCount), S("GetTickCount64", k_GetTickCount64),
    S("QueryPerformanceCounter", k_QPC), S("QueryPerformanceFrequency", k_QPF), S("Sleep", k_Sleep), S("Beep", k_Beep),
    S("GetLocalTime", k_GetLocalTime), S("GetSystemTime", k_GetSystemTime), S("GetSystemTimeAsFileTime", k_GetSystemTimeAsFileTime),
    S("GetComputerNameA", k_GetComputerNameA), S("GetVersion", k_GetVersion), S("GetVersionExA", k_GetVersionExA), S("GetSystemInfo", k_GetSystemInfo),
    S("GetStartupInfoA", k_GetStartupInfoA), S("GetModuleFileNameA", k_GetModuleFileNameA), S("GetModuleHandleA", k_GetModuleHandleA),
    S("GetModuleHandleW", k_GetModuleHandleW), S("GetProcAddress", k_GetProcAddress), S("LoadLibraryA", k_LoadLibraryA), S("FreeLibrary", k_one1),
    S("VirtualQuery", k_VirtualQuery), S("VirtualProtect", k_VirtualProtect), S("VirtualAlloc", k_VirtualAlloc), S("VirtualFree", k_VirtualFree),
    S("GetProcessHeap", k_GetProcessHeap), S("HeapCreate", k_HeapCreate), S("HeapAlloc", k_HeapAlloc), S("HeapFree", k_HeapFree),
    S("HeapReAlloc", k_HeapReAlloc), S("HeapSize", k_HeapSize),
    S("InitializeCriticalSection", k_void1), S("InitializeCriticalSectionAndSpinCount", k_one2), S("DeleteCriticalSection", k_void1),
    S("EnterCriticalSection", k_void1), S("LeaveCriticalSection", k_void1), S("TlsAlloc", k_TlsAlloc), S("TlsGetValue", k_TlsGetValue),
    S("TlsSetValue", k_TlsSetValue), S("TlsFree", k_one1), S("SetUnhandledExceptionFilter", k_zero1), S("UnhandledExceptionFilter", k_zero1),
    S("IsDebuggerPresent", k_zero0), S("GetEnvironmentVariableA", k_GetEnvironmentVariableA), S("SetEnvironmentVariableA", k_one2),
    S("GetEnvironmentStringsA", k_GetEnvStrings), S("GetEnvironmentStrings", k_GetEnvStrings), S("GetEnvironmentStringsW", k_GetEnvStrings),
    S("FreeEnvironmentStringsA", k_one1), S("FreeEnvironmentStringsW", k_one1), S("GetACP", k_GetACP), S("GetOEMCP", k_GetACP),
    S("MultiByteToWideChar", k_MultiByteToWideChar), S("WideCharToMultiByte", k_WideCharToMultiByte), S("lstrlenA", k_lstrlenA),
    S("GetConsoleMode", k_GetConsoleMode), S("SetConsoleMode", k_one2), S("SetConsoleTextAttribute", k_one2), S("SetConsoleTitleA", k_one1),
    S("GetConsoleScreenBufferInfo", k_GetConsoleSBI), S("GetConsoleCP", k_GetConsoleCP), S("GetConsoleOutputCP", k_GetConsoleCP),
    S("SetConsoleOutputCP", k_one1), S("SetConsoleCP", k_one1), S("SetConsoleCtrlHandler", k_one2),
    S("IsProcessorFeaturePresent", k_IsProcessorFeaturePresent), S("InterlockedIncrement", k_InterlockedIncrement),
    S("InterlockedDecrement", k_InterlockedDecrement), S("InterlockedExchange", k_InterlockedExchange),
    S("InterlockedCompareExchange", k_InterlockedCompareExchange), S("EncodePointer", k_ident1), S("DecodePointer", k_ident1),
    S("RaiseException", k_RaiseException), S("TerminateProcess", k_TerminateProcess), S("FormatMessageA", k_FormatMessageA),
    S("OutputDebugStringA", k_void1), S("GetTimeZoneInformation", k_GetTimeZoneInformation), S("SetThreadStackGuarantee", k_one1),
    S("SetErrorMode", k_zero1), S("GetErrorMode", k_zero0), S("InitializeSListHead", k_void1), S("IsValidCodePage", k_one1),
    S("GetCPInfo", k_zero2), S("CreateEventA", k_zero4), S("IsDBCSLeadByteEx", k_zero2), S("IsDBCSLeadByte", k_zero1),
    /* user32.dll, advapi32.dll */
    S("MessageBoxA", u_MessageBoxA), S("MessageBoxW", u_MessageBoxW), S("MessageBeep", k_one1), S("GetUserNameA", a_GetUserNameA),
};
#define NWSYM ((int)(sizeof(WSYMS) / sizeof(WSYMS[0])))
static const char *WDLLS[] = { "kernel32.dll", "msvcrt.dll", "ucrtbase.dll", "user32.dll", "advapi32.dll", "ntdll.dll", "kernelbase.dll", "shell32.dll" };
#define NWDLL 8
static int w_known_dll(const char *n) {
    char t[64]; int i = 0; for (; n[i] && i < 59; i++) t[i] = (char)wlow(n[i]);
    t[i] = 0;
    if (i < 4 || !wieq(t + i - 4, ".dll")) { t[i] = '.'; t[i + 1] = 'd'; t[i + 2] = 'l'; t[i + 3] = 'l'; t[i + 4] = 0; }
    if (!w_strncmp(t, "api-ms-win-", 11)) return 100;
    for (int k = 0; k < NWDLL; k++) if (!w_strcmp(t, WDLLS[k])) return k + 1;
    return 0;
}
static WAPI U32 k_GetModuleHandleA(const char *n) { if (!n) return wbase; int k = w_known_dll(n); return k ? 0x7FE00000u + (U32)k * 0x10000u : 0; }
static WAPI void *k_GetProcAddress(U32 h, const char *n) {
    if (!h || (U32)n < 0x10000) return 0;
    for (int i = 0; i < NWSYM; i++) if (!w_strcmp(WSYMS[i].n, n)) return WSYMS[i].f;
    w_lasterr = 127; return 0;
}

/* ---------------------------------------------------------------- kernel side: system calls from Windows programs */
static void win_syscall(struct regs *r) {
    uint32_t n = r->eax & 0xFFFF, a = r->ebx, b = r->ecx, ret = 0;
    switch (n) {
    case W_WRITE: { const char *p = (const char *)a; for (uint32_t i = 0; i < b; i++) if (p[i] != '\r') putc(p[i]); ret = b; break; }
    case W_EXIT: user_deadline = 0; user_return((int)a); break;
    case W_TICKS: ret = ticks; break;
    case W_UNIX: ret = (uint32_t)unix_time(); break;
    case W_SLEEP: {
        uint32_t t = (a + 9) / 10, t0 = ticks;
        __asm__ volatile("sti");
        while (ticks - t0 < t && (!user_deadline || (int32_t)(ticks - user_deadline) < 0)) __asm__ volatile("hlt");
        __asm__ volatile("cli"); break; }
    case W_BEEP: {
        uint32_t t0 = ticks, t = (b + 9) / 10; if (t > 300) t = 300;
        beep_on(a); __asm__ volatile("sti"); while (ticks - t0 < t) __asm__ volatile("hlt");
        __asm__ volatile("cli"); beep_off(); break; }
    case W_MSGBOX: {
        const char *t = (const char *)a, *c = (const char *)b;
        int L = (int)kstrlen(t); if (L < (int)kstrlen(c)) L = (int)kstrlen(c);
        if (L > 60) L = 60;
        puts("  +"); for (int i = 0; i < L + 2; i++) putc('-');
        puts("+\n  | "); puts(c); puts("\n  | "); puts(t); puts("\n  |   [ OK ]\n  +");
        for (int i = 0; i < L + 2; i++) putc('-');
        puts("+\n");
        notify(c, t); ret = 1; break; }
    case W_MISSING:
        puts("\n  [Tenketsu: this program called "); puts(a < (uint32_t)nmiss ? wmiss[a] : "?");
        puts(", a Windows function Tenketsu does not have yet - stopped it safely]\n");
        dbg("win32: missing "); dbg(a < (uint32_t)nmiss ? wmiss[a] : "?"); dbg("\n");
        user_deadline = 0; user_return(-2); break;
    }
    r->eax = ret;
}
static void user_crash(struct regs *r) {
    uint32_t eip = ((uint32_t *)r)[10]; char h[9];
    for (int i = 0; i < 8; i++) h[i] = "0123456789ABCDEF"[(eip >> (28 - 4 * i)) & 15];
    h[8] = 0;
    puts("\n  [the program crashed: "); puts(r->int_no < 20 ? EXC[r->int_no] : "exception"); puts(" at 0x"); puts(h);
    puts(" - Tenketsu stopped it; the system is fine]\n");
    dbg("user program crashed: "); dbg(r->int_no < 20 ? EXC[r->int_no] : "?"); dbg(" eip="); dbg(h); dbg("\n");
    user_deadline = 0; user_return(-1);
}
static void user_timeout(void) { puts("\n  [stopped: the program ran for more than 30 seconds]\n"); dbg("user program timed out\n"); user_deadline = 0; user_return(-3); }

/* ---------------------------------------------------------------- PE loader */
static char win_err[96];
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int win_exec(const uint8_t *img, uint32_t size, const char *name, const char *args) {
    win_err[0] = 0; nmiss = 0; nthunk = 0;
    { uint32_t sum = 0; for (uint32_t i = 0; i < size; i++) sum = sum * 31 + img[i]; dbgn("win32: file checksum ", sum); dbgn("win32: file at ", (uint32_t)img); }
    if (size < 0x40 || img[0] != 'M' || img[1] != 'Z') { scpy(win_err, "not a Windows program (no MZ header)", 96); return -1; }
    uint32_t pe = rd32(img + 0x3C);
    if (pe + 0xF8 > size || img[pe] != 'P' || img[pe + 1] != 'E' || img[pe + 2] || img[pe + 3]) { scpy(win_err, "not a PE file", 96); return -1; }
    const uint8_t *fh = img + pe + 4, *oh = fh + 20;
    if (rd16(fh) != 0x14C) { scpy(win_err, rd16(fh) == 0x8664 ? "this is a 64-bit .exe - Tenketsu runs 32-bit (x86) programs for now" : "not an x86 program", 96); return -1; }
    if (rd16(oh) != 0x10B) { scpy(win_err, "unsupported PE format", 96); return -1; }
    if (rd16(fh + 18) & 0x2000) { scpy(win_err, "this is a DLL, not a program", 96); return -1; }
    int nsec = rd16(fh + 2), subsys = rd16(oh + 68);
    uint32_t pbase = rd32(oh + 28), isize = rd32(oh + 56), hsize = rd32(oh + 60), nrva = rd32(oh + 92);
    const uint8_t *dd = oh + 96, *sec = oh + rd16(fh + 16);
    uint32_t memtop = mem_total_kb * 1024, lo_ok = (heap + 0x200000 + 0xFFFF) & ~0xFFFFu;
    uint32_t need = isize + 0x2000000, base = pbase;          /* image + 32 MB heap */
    if (base < lo_ok || base + need > memtop - 0x300000) {
        uint32_t rcnt = nrva > 5 ? rd32(dd + 44) : 0;
        if (!rcnt || (rd16(fh + 18) & 1)) { scpy(win_err, "this .exe can't be moved, and its fixed address is used by Tenketsu", 96); return -1; }
        base = 0x0A000000; if (base < lo_ok) base = lo_ok;
        if (base + need > memtop - 0x300000) { scpy(win_err, "not enough memory for this program", 96); return -1; }
    }
    /* map headers + sections */
    for (uint32_t i = 0; i < isize; i++) ((uint8_t *)base)[i] = 0;
    kmemcpy((void *)base, img, hsize < size ? hsize : size);
    for (int s = 0; s < nsec; s++) {
        const uint8_t *sh = sec + s * 40; uint32_t vs = rd32(sh + 8), va = rd32(sh + 12), rs = rd32(sh + 16), rp = rd32(sh + 20);
        uint32_t n = rs; if (vs && vs < n) n = vs;
        if (rp + n > size) n = rp < size ? size - rp : 0;
        if (va + n <= isize) kmemcpy((void *)(base + va), img + rp, n);
    }
    /* base relocations */
    uint32_t delta = base - pbase;
    if (delta && nrva > 5) {
        uint32_t ra = rd32(dd + 40), rs = rd32(dd + 44), off = 0;
        while (off + 8 <= rs) {
            const uint8_t *blk = (const uint8_t *)(base + ra + off); uint32_t page = rd32(blk), bs = rd32(blk + 4);
            if (bs < 8) break;
            for (uint32_t k = 8; k + 2 <= bs; k += 2) { uint16_t e = rd16(blk + k); if ((e >> 12) == 3) *(uint32_t *)(base + page + (e & 0xFFF)) += delta; }
            off += bs;
        }
    }
    wbase = base; wsize = isize;
    dbgn("win32: loaded at ", base); dbgn("win32: kernel heap ", heap);
    /* imports: point every imported function at our implementation (or at a stub that stops the program cleanly) */
    char baddll[64]; baddll[0] = 0;
    if (nrva > 1 && rd32(dd + 8)) {
        for (const uint8_t *id = (const uint8_t *)(base + rd32(dd + 8)); rd32(id + 12) || rd32(id + 16); id += 20) {
            const char *dll = (const char *)(base + rd32(id + 12));
            if (!w_known_dll(dll)) { if (!baddll[0]) scpy(baddll, dll, 64); continue; }
            uint32_t *ilt = (uint32_t *)(base + (rd32(id) ? rd32(id) : rd32(id + 16))), *iat = (uint32_t *)(base + rd32(id + 16));
            for (int k = 0; ilt[k]; k++) {
                const char *fn = (ilt[k] & 0x80000000u) ? "(by number)" : (const char *)(base + (ilt[k] & 0x7FFFFFFF) + 2);
                void *f = 0; for (int s = 0; s < NWSYM; s++) if (kstreq(WSYMS[s].n, fn)) { f = WSYMS[s].f; break; }
                if (!f) {
                    if (nmiss >= 200 || nthunk >= 255) { scpy(win_err, "this program needs too many Windows functions Tenketsu does not have yet", 96); return -1; }
                    scpy(wmiss[nmiss], dll, 20); scat(wmiss[nmiss], "!"); scat(wmiss[nmiss], fn);
                    dbg("win32: not yet: "); dbg(wmiss[nmiss]); dbg("\n");
                    if (!(ilt[k] & 0x80000000u)) {               /* debug: compare with the bytes in the file */
                        uint32_t rva = ilt[k] & 0x7FFFFFFF; dbgn("  name rva ", rva); dbgn("  ilt entry at rva ", (uint32_t)&ilt[k] - base);
                        for (int q = 0; q < nsec; q++) { const uint8_t *sh = sec + q * 40; uint32_t va = rd32(sh + 12), rs = rd32(sh + 16);
                            if (rva >= va && rva < va + rs) { dbg("  in file: "); dbg((const char *)(img + rd32(sh + 20) + rva - va + 2)); dbg("\n"); } }
                    }
                    uint8_t *t = wthunk + nthunk * 16; uint32_t id2 = 0x57000000u | W_MISSING, mi = (uint32_t)nmiss;
                    t[0] = 0xB8; kmemcpy(t + 1, &id2, 4); t[5] = 0xBB; kmemcpy(t + 6, &mi, 4); t[10] = 0xCD; t[11] = 0x80; t[12] = 0xC3;
                    f = t; nthunk++; nmiss++;
                }
                iat[k] = (uint32_t)f;
            }
        }
    }
    if (baddll[0]) { scpy(win_err, "needs ", 96); scat(win_err, baddll); scat(win_err, ", which is not installed on Tenketsu"); return -1; }
    /* heap, stack, TEB/PEB, TLS */
    wh_lo = wh_cur = (base + isize + 0xFFFF) & ~0xFFFFu; wh_hi = wh_lo + 0x2000000; wh_last = 0;
    uint32_t top = memtop - 0x100000, sp = top;
    for (int i = 0; i < 4096; i++) w_teb[i] = 0;
    for (int i = 0; i < 1024; i++) w_peb[i] = 0;
    for (int i = 0; i < 64; i++) w_tlsslots[i] = 0;
    w_runs++;
    uint32_t *teb = (uint32_t *)w_teb;
    teb[0] = 0xFFFFFFFF; teb[1] = top; teb[2] = top - 0x100000; teb[6] = (uint32_t)w_teb;
    teb[8] = k_GetCurrentProcessId(); teb[9] = k_GetCurrentThreadId(); teb[11] = (uint32_t)w_tlsarr; teb[12] = (uint32_t)w_peb;
    ((uint32_t *)w_peb)[2] = base; ((uint32_t *)w_peb)[6] = 0x00150000;
    w_tlsarr[0] = 0;
    if (nrva > 9 && rd32(dd + 72)) {
        const uint8_t *td = (const uint8_t *)(base + rd32(dd + 72)); uint32_t ts = rd32(td), te = rd32(td + 4), tidx = rd32(td + 8), tz = rd32(td + 16);
        uint32_t L = te > ts ? te - ts : 0; uint8_t *blk = w_malloc(L + tz + 16);
        if (blk) { kmemcpy(blk, (void *)ts, L); for (uint32_t i = 0; i < tz + 16; i++) blk[L + i] = 0; }
        w_tlsarr[0] = (uint32_t)blk; if (tidx) *(uint32_t *)tidx = 0;
    }
    gdt_set(6, (uint32_t)w_teb, 0xFFF, 0xF2, 0x40);           /* FS:0 = our thread block, like Windows */
    /* command line, arguments, streams, ctype table */
    scpy(w_exe, name, 40); scpy(w_cmd, name, 256); if (args && *args) { scat(w_cmd, " "); scat(w_cmd, args); }
    for (int i = 0; i < 256; i++) { w_cmdw[i] = (uint8_t)w_cmd[i]; if (!w_cmd[i]) break; }
    w_acmdln = w_cmd; scpy(w_argbuf, w_cmd, 256); w_argc = 0;
    for (char *p = w_argbuf; *p && w_argc < 16;) { while (*p == ' ') *p++ = 0; if (!*p) break; w_argv[w_argc++] = p; while (*p && *p != ' ') p++; }
    w_argv[w_argc] = 0; w_env[0] = 0; w_env[1] = 0; w_initenv_v = w_environ_v = w_env; w_argv_v = w_argv;
    for (int i = 0; i < 20; i++) { w_iob[i].flag = i < 3; w_iob[i].file = i; wf_fs[i] = -1; wf_pos[i] = 0; wf_eof[i] = 0; }
    for (int c = 0; c < 256; c++) {
        uint16_t m = 0;
        if (c >= 'A' && c <= 'Z') m |= 0x101;
        if (c >= 'a' && c <= 'z') m |= 0x102;
        if (c >= '0' && c <= '9') m |= 4;
        if (c == ' ' || (c >= 9 && c <= 13)) m |= 8;
        if (c == ' ' || c == 9) m |= 0x40;
        if (c < 32 || c == 127) m |= 0x20;
        if (c > 32 && c < 127 && !(m & 0x107)) m |= 0x10;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) m |= 0x80;
        w_ctab[c + 1] = m;
    }
    n_atexit = 0; w_ntls = 1; w_lasterr = 0; w_errno = 0; w_seed = 1;
    /* return address: if the entry point returns, exit with its return value (mov ebx,eax; mov eax,W_EXIT; int 0x80) */
    uint8_t *rt = wthunk + 255 * 16; uint32_t ex = 0x57000000u | W_EXIT;
    rt[0] = 0x89; rt[1] = 0xC3; rt[2] = 0xB8; kmemcpy(rt + 3, &ex, 4); rt[7] = 0xCD; rt[8] = 0x80;
    sp -= 16; sp &= ~15u; sp -= 4; *(uint32_t *)sp = (uint32_t)rt;
    wentry = base + rd32(oh + 16);
    dbg("win32: running "); dbg(name); dbg(subsys == 2 ? " (windows app)\n" : " (console)\n");
    user_fs = 0x33; user_deadline = ticks + 3000;
    int code = user_run(wentry, sp);
    user_fs = 0x23; user_deadline = 0;
    dbgn("win32: exit code ", (uint32_t)code);
    return code;
}

/* ---------------------------------------------------------------- programs list, install, terminal commands */
static void wprog_add(const char *n, const uint8_t *img, uint32_t sz, const char *d) {
    for (int i = 0; i < nwprog; i++) if (wieq(WPROG[i].name, n)) { WPROG[i].img = img; WPROG[i].size = sz; scpy(WPROG[i].desc, d, 64); return; }
    if (nwprog >= 24) return;
    scpy(WPROG[nwprog].name, n, 32); WPROG[nwprog].img = img; WPROG[nwprog].size = sz; scpy(WPROG[nwprog].desc, d, 64); nwprog++;
}
static void win_init(void) {
    if (nwprog) return;
    wprog_add("hello.exe", _binary_hello_exe_start, (uint32_t)(_binary_hello_exe_end - _binary_hello_exe_start), "hello world, Windows info, time, memory");
    wprog_add("bench.exe", _binary_bench_exe_start, (uint32_t)(_binary_bench_exe_end - _binary_bench_exe_start), "primes, sorting, decimals");
    wprog_add("notes.exe", _binary_notes_exe_start, (uint32_t)(_binary_notes_exe_end - _binary_notes_exe_start), "saves and reads a file (fopen)");
    wprog_add("msgbox.exe", _binary_msgbox_exe_start, (uint32_t)(_binary_msgbox_exe_end - _binary_msgbox_exe_start), "Windows app with a MessageBox");
}
static int w_endexe(const char *s, int L) { return L > 4 && wieq(s + L - 4, ".exe"); }
static int win_cmd(char *line) {
    win_init();
    if (kstreq(line, "exe") || kstreq(line, "windows") || kstreq(line, "winapps")) {
        puts("  Windows programs (.exe, 32-bit) installed on Tenketsu:\n");
        for (int i = 0; i < nwprog; i++) { puts("    "); puts(WPROG[i].name); puts("   "); putu(WPROG[i].size / 1024); puts(" KB - "); puts(WPROG[i].desc); putc(10); }
        puts("  Run one by typing its name. Get more:  install https://.../program.exe\n");
        return 1;
    }
    if (kstreq(line, "stack")) { puts("  deepest kernel stack use: "); putu(stack_used() / 1024); puts(" KB of 1024 KB\n"); dbgn("kernel stack used (bytes): ", stack_used()); return 1; }
    if (kstarts(line, "install ")) {
        const char *url = line + 8; while (*url == ' ') url++;
        int L = (int)kstrlen(url); const char *nm = url + L; while (nm > url && nm[-1] != '/') nm--;
        if (!w_endexe(nm, (int)kstrlen(nm))) { puts("  give a link that ends in .exe\n"); return 1; }
        static char *dl; if (!dl) dl = kmalloc(HCAP);
        puts("  downloading "); puts(nm); puts(" ...\n");
        int n = web_get(url, dl, HCAP);
        if (n < 64 || dl[0] != 'M' || dl[1] != 'Z') { puts("  download failed, or it is not a Windows program\n"); return 1; }
        uint8_t *keep = kmalloc((uint32_t)n); kmemcpy(keep, dl, (uint32_t)n);
        wprog_add(nm, keep, (uint32_t)n, "installed from the internet");
        puts("  installed "); puts(nm); puts(" ("); putu((uint32_t)n / 1024); puts(" KB). Run it by typing:  "); puts(nm);
        puts("\n  (kept in memory until restart)\n");
        dbg("win32: installed "); dbg(nm); dbg("\n");
        notify("Program installed", nm);
        return 1;
    }
    char nm[48]; const char *p = line;
    if (p[0] == '.' && p[1] == '/') p += 2;
    if (kstarts(p, "start ")) p += 6;
    int k = 0; while (p[k] && p[k] != ' ' && k < 47) { nm[k] = p[k]; k++; }
    nm[k] = 0;
    if (!w_endexe(nm, k)) return 0;
    const char *args = p + k; while (*args == ' ') args++;
    for (int i = 0; i < nwprog; i++) if (wieq(WPROG[i].name, nm)) {
        uint32_t t0 = ticks;
        int code = win_exec(WPROG[i].img, WPROG[i].size, WPROG[i].name, args);
        if (code == -1 && win_err[0]) { puts("  "); puts(win_err); putc(10); return 1; }
        puts("  [exited with code "); if (code < 0) { putc('-'); putu((uint32_t)-code); } else putu((uint32_t)code);
        puts(" after "); putu((ticks - t0) * 10); puts(" ms]\n");
        return 1;
    }
    puts("  "); puts(nm); puts(" is not installed (type exe to see programs)\n");
    return 1;
}
