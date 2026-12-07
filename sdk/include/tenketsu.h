/*
 * Tenketsu SDK 1.0 - tenketsu.h
 * Everything for a Tenketsu OS program in ONE header, with no C library underneath. Programs are small (a few KB to
 * a few tens of KB) and start instantly.
 *
 *   #define TK_MAIN            // in exactly one file: provides _start, which calls tk_main(argc, argv)
 *   #include "tenketsu.h"
 *   int tk_main(int argc, char **argv) { tk_printf("hello %s, 2 + 2 = %d\n", "world", 4); return 0; }
 *
 * Build:  make -C sdk APP=myapp     (or by hand: gcc -m32 -static -nostdlib -fno-pie -no-pie -fno-stack-protector
 *         -fno-builtin -fno-tree-loop-distribute-patterns -O2 -I sdk/include app.c -o app -lgcc)
 * Run:    copy the program to a FAT32 USB stick, then in the Tenketsu terminal:  /usb/app
 *
 * Sections:  1 system calls   2 text + printf   3 memory (malloc)   4 maths + random   5 program, time, date
 *            6 files + folders   7 processes, pipes, environment, signals   8 threads   9 windows + drawing
 *            10 images (BMP/PPM)   11 UI toolkit   12 sound   13 internet   14 system (notifications, info)
 * Sections 1-8 use the Linux i386 system calls, so those programs also run on Linux. Sections 9-14 are Tenketsu's
 * own calls (1000-1011); on Linux they return an error instead of crashing.
 * Full reference: sdk/docs/API.md
 */
#ifndef TENKETSU_H
#define TENKETSU_H

#define TK_SDK_VERSION "1.0"
typedef unsigned int tk_u32;
typedef int tk_i32;
typedef unsigned long long tk_u64;
typedef long long tk_i64;
typedef unsigned char tk_u8;
typedef __builtin_va_list tk_va_list;
#define tk_va_start __builtin_va_start
#define tk_va_arg __builtin_va_arg
#define tk_va_end __builtin_va_end
#define TK_UNUSED __attribute__((unused))
#define TK_NULL ((void *)0)

/* ================================================================ 1. system calls */
static inline int tk_sys0(int n) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n) : "memory"); return r; }
static inline int tk_sys1(int n, int a) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a) : "memory"); return r; }
static inline int tk_sys2(int n, int a, int b) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b) : "memory"); return r; }
static inline int tk_sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static inline int tk_sys4(int n, int a, int b, int c, int d) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d) : "memory"); return r; }
static inline int tk_sys5(int n, int a, int b, int c, int d, int e) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory"); return r; }
/* errors come back as negative numbers (-2 no such file, -12 out of memory, ...). tk_error_text explains them. */
static inline const char *tk_error_text(int e) {
    switch (e < 0 ? -e : e) {
    case 2: return "no such file or folder"; case 4: return "interrupted"; case 5: return "input/output error";
    case 9: return "bad file number"; case 10: return "no child process"; case 11: return "try again";
    case 12: return "out of memory"; case 13: return "permission denied"; case 14: return "bad address";
    case 17: return "already exists"; case 20: return "not a folder"; case 21: return "is a folder"; case 22: return "invalid argument";
    case 24: return "too many open files"; case 28: return "disk full"; case 30: return "read-only (the USB stick)";
    case 32: return "broken pipe"; case 38: return "not supported here"; case 39: return "folder not empty";
    default: return "error";
    }
}

/* ================================================================ 2. text + printf */
static inline int tk_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static inline int tk_streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static inline int tk_strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (tk_u8)*a - (tk_u8)*b; }
static inline int tk_strncmp(const char *a, const char *b, int n) { for (; n > 0; n--, a++, b++) { if (*a != *b || !*a) return (tk_u8)*a - (tk_u8)*b; } return 0; }
static inline int tk_starts_with(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
static inline char *tk_strcpy(char *d, const char *s) { char *o = d; while ((*d++ = *s++)) {} return o; }
static inline char *tk_strncpy0(char *d, const char *s, int cap) { int i = 0; if (cap <= 0) return d; for (; i < cap - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; return d; }   /* always 0-terminated */
static inline char *tk_strcat(char *d, const char *s) { tk_strcpy(d + tk_strlen(d), s); return d; }
static inline char *tk_strchr(const char *s, int c) { for (; *s; s++) if (*s == (char)c) return (char *)s; return c ? (char *)0 : (char *)s; }
static inline char *tk_strrchr(const char *s, int c) { const char *r = 0; for (; *s; s++) if (*s == (char)c) r = s; return (char *)r; }
static inline char *tk_strstr(const char *h, const char *n) { if (!*n) return (char *)h; for (; *h; h++) if (tk_starts_with(h, n)) return (char *)h; return (char *)0; }
static inline void tk_memcpy(void *d, const void *s, int n) { char *o = d; const char *i = s; while (n-- > 0) *o++ = *i++; }
static inline void tk_memmove(void *d, const void *s, int n) { char *o = d; const char *i = s; if (o < i) while (n-- > 0) *o++ = *i++; else while (n-- > 0) o[n] = i[n]; }
static inline void tk_memset(void *d, int v, int n) { char *o = d; while (n-- > 0) *o++ = (char)v; }
static inline int tk_memcmp(const void *a, const void *b, int n) { const tk_u8 *x = a, *y = b; for (int i = 0; i < n; i++) if (x[i] != y[i]) return x[i] - y[i]; return 0; }
/* the compiler may call these by itself (struct copies, zeroed arrays); weak, so several files can include this */
__attribute__((weak)) void *memset(void *d, int v, unsigned n) { char *o = d; while (n--) *o++ = (char)v; return d; }
__attribute__((weak)) void *memcpy(void *d, const void *s, unsigned n) { char *o = d; const char *i = s; while (n--) *o++ = *i++; return d; }
__attribute__((weak)) void *memmove(void *d, const void *s, unsigned n) { char *o = d; const char *i = s; if (o < i) while (n--) *o++ = *i++; else while (n--) o[n] = i[n]; return d; }
__attribute__((weak)) int memcmp(const void *a, const void *b, unsigned n) { const unsigned char *x = a, *y = b; for (unsigned k = 0; k < n; k++) if (x[k] != y[k]) return x[k] - y[k]; return 0; }
static inline int tk_isdigit(int c) { return c >= '0' && c <= '9'; }
static inline int tk_isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static inline int tk_isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static inline int tk_tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int tk_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static inline int tk_write(int fd, const void *buf, int n) { return tk_sys3(4, fd, (int)buf, n); }
static inline void tk_print(const char *s) { tk_write(1, s, tk_strlen(s)); }
static inline void tk_eprint(const char *s) { tk_write(2, s, tk_strlen(s)); }
/* number to text: returns a pointer into buf (at least 12 bytes) */
static inline char *tk_itoa(int v, char *buf) {
    char *p = buf + 11; unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v; *p = 0;
    do { *--p = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) *--p = '-';
    return p;
}
static inline void tk_print_int(int v) { char b[12]; tk_print(tk_itoa(v, b)); }
static inline int tk_atoi(const char *s) { int n = 0, neg = 0; while (tk_isspace(*s)) s++; if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++; while (tk_isdigit(*s)) n = n * 10 + (*s++ - '0'); return neg ? -n : n; }
static inline double tk_atof(const char *s) {
    double v = 0, sc = 1; int neg = 0; while (tk_isspace(*s)) s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    while (tk_isdigit(*s)) v = v * 10 + (*s++ - '0');
    if (*s == '.') { s++; while (tk_isdigit(*s)) { sc /= 10; v += (*s++ - '0') * sc; } }
    if (*s == 'e' || *s == 'E') { int e = tk_atoi(s + 1); while (e > 0) { v *= 10; e--; } while (e < 0) { v /= 10; e++; } }
    return neg ? -v : v;
}
/* printf family: %d %i %u %x %X %o %c %s %p %f %e-less floats %% ; flags - 0 + space; width; .precision; l/ll */
typedef struct { char *buf; int cap, len; } tk__out;
static inline void tk__put(tk__out *o, char c) { if (o->len + 1 < o->cap) o->buf[o->len] = c; o->len++; }
static inline void tk__pad(tk__out *o, char c, int n) { while (n-- > 0) tk__put(o, c); }
static inline void tk__num(tk__out *o, tk_u64 u, int neg, int base, int upper, int width, int prec, int left, int zero, char sign) {
    char t[24]; int n = 0; const char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { t[n++] = dg[u % (tk_u64)base]; u /= (tk_u64)base; } while (u);
    while (n < prec) t[n++] = '0';
    char sg = neg ? '-' : sign; int len = n + (sg ? 1 : 0);
    if (!left && !zero) tk__pad(o, ' ', width - len);
    if (sg) tk__put(o, sg);
    if (!left && zero) tk__pad(o, '0', width - len);
    while (n) tk__put(o, t[--n]);
    if (left) tk__pad(o, ' ', width - len);
}
static inline int tk_vsnprintf(char *buf, int cap, const char *f, tk_va_list ap) {
    tk__out o = { buf, cap, 0 };
    for (; *f; f++) {
        if (*f != '%') { tk__put(&o, *f); continue; }
        f++;
        int left = 0, zero = 0, width = 0, prec = -1, lng = 0; char sign = 0;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+') sign = '+'; else if (*f == ' ') { if (!sign) sign = ' '; } else break; }
        if (*f == '*') { width = tk_va_arg(ap, int); f++; } else while (tk_isdigit(*f)) width = width * 10 + (*f++ - '0');
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = tk_va_arg(ap, int); f++; } else while (tk_isdigit(*f)) prec = prec * 10 + (*f++ - '0'); }
        while (*f == 'l' || *f == 'h' || *f == 'z') { if (*f == 'l') lng++; f++; }
        switch (*f) {
        case 'd': case 'i': { tk_i64 v = lng >= 2 ? tk_va_arg(ap, tk_i64) : tk_va_arg(ap, int); tk__num(&o, v < 0 ? (tk_u64)(-v) : (tk_u64)v, v < 0, 10, 0, width, prec, left, zero && prec < 0, sign); break; }
        case 'u': case 'x': case 'X': case 'o': { tk_u64 v = lng >= 2 ? tk_va_arg(ap, tk_u64) : tk_va_arg(ap, unsigned); tk__num(&o, v, 0, *f == 'u' ? 10 : *f == 'o' ? 8 : 16, *f == 'X', width, prec, left, zero && prec < 0, 0); break; }
        case 'p': { tk__put(&o, '0'); tk__put(&o, 'x'); tk__num(&o, (tk_u32)tk_va_arg(ap, void *), 0, 16, 0, 8, 8, 0, 1, 0); break; }
        case 'c': { char c = (char)tk_va_arg(ap, int); if (!left) tk__pad(&o, ' ', width - 1); tk__put(&o, c); if (left) tk__pad(&o, ' ', width - 1); break; }
        case 's': { const char *s = tk_va_arg(ap, const char *); if (!s) s = "(null)"; int L = tk_strlen(s); if (prec >= 0 && L > prec) L = prec;
                    if (!left) tk__pad(&o, ' ', width - L); for (int i = 0; i < L; i++) tk__put(&o, s[i]); if (left) tk__pad(&o, ' ', width - L); break; }
        case 'f': case 'F': case 'g': {
            double v = tk_va_arg(ap, double); if (prec < 0) prec = 6; if (prec > 12) prec = 12;
            int neg = v < 0; if (neg) v = -v;
            if (v != v) { tk__put(&o, 'n'); tk__put(&o, 'a'); tk__put(&o, 'n'); break; }
            if (v > 1e18) { if (neg) tk__put(&o, '-'); tk__put(&o, 'i'); tk__put(&o, 'n'); tk__put(&o, 'f'); break; }
            double r = 0.5; for (int i = 0; i < prec; i++) r /= 10; v += r;
            tk_u64 ip = (tk_u64)v; double fr = v - (double)ip;
            char t[40]; int n = 0; tk_u64 u = ip; do { t[n++] = (char)('0' + u % 10); u /= 10; } while (u);
            int len = n + (prec ? prec + 1 : 0) + (neg || sign ? 1 : 0);
            if (!left && !zero) tk__pad(&o, ' ', width - len);
            if (neg) tk__put(&o, '-'); else if (sign) tk__put(&o, sign);
            if (!left && zero) tk__pad(&o, '0', width - len);
            while (n) tk__put(&o, t[--n]);
            if (prec) { tk__put(&o, '.'); for (int i = 0; i < prec; i++) { fr *= 10; int d = (int)fr; if (d > 9) d = 9; tk__put(&o, (char)('0' + d)); fr -= d; } }
            if (left) tk__pad(&o, ' ', width - len);
            break; }
        case '%': tk__put(&o, '%'); break;
        case 0: f--; break;
        default: tk__put(&o, '%'); tk__put(&o, *f); break;
        }
    }
    if (cap > 0) o.buf[o.len < cap ? o.len : cap - 1] = 0;
    return o.len;
}
static inline int tk_snprintf(char *buf, int cap, const char *f, ...) { tk_va_list ap; tk_va_start(ap, f); int n = tk_vsnprintf(buf, cap, f, ap); tk_va_end(ap); return n; }
static inline int tk_fprintf(int fd, const char *f, ...) {
    char b[1024]; tk_va_list ap; tk_va_start(ap, f); int n = tk_vsnprintf(b, sizeof(b), f, ap); tk_va_end(ap);
    tk_write(fd, b, n < (int)sizeof(b) ? n : (int)sizeof(b) - 1); return n;
}
#define tk_printf(...) tk_fprintf(1, __VA_ARGS__)

/* ================================================================ 3. memory */
/* zeroed pages straight from the system (kept until the program exits) */
static inline void *tk_alloc(int bytes) {
    int args[6] = { 0, bytes, 3, 0x22, -1, 0 };                    /* old mmap: read+write, private+anonymous */
    int r = tk_sys1(90, (int)args);
    return (r < 0 && r > -4096) ? (void *)0 : (void *)r;
}
/* malloc/free: blocks in size classes (16 B ... 1 MB), freed blocks are reused; bigger ones come straight from
   tk_alloc. One heap per C file that includes this header (most programs are one file). */
static char *tk__arena TK_UNUSED; static int tk__arena_left TK_UNUSED; static void *tk__free_list[18] TK_UNUSED;
static inline int tk__class(int n) { int c = 0, s = 16; while (s < n) { s <<= 1; c++; } return c; }
static inline void *tk_malloc(int n) {
    if (n <= 0) n = 1;
    int need = n + 8;
    if (need > (1 << 20)) { int *b = tk_alloc(need); if (!b) return 0; b[0] = -1; b[1] = need; return b + 2; }
    int c = tk__class(need), sz = 16 << c;
    if (tk__free_list[c]) { void **b = tk__free_list[c]; tk__free_list[c] = *b; int *h = (int *)b; h[0] = c; h[1] = n; return h + 2; }
    if (tk__arena_left < sz) { int chunk = sz > (1 << 20) ? sz : (1 << 20); tk__arena = tk_alloc(chunk); if (!tk__arena) return 0; tk__arena_left = chunk; }
    int *h = (int *)tk__arena; tk__arena += sz; tk__arena_left -= sz;
    h[0] = c; h[1] = n; return h + 2;
}
static inline void tk_free(void *p) {
    if (!p) return;
    int *h = (int *)p - 2; int c = h[0];
    if (c < 0 || c >= 18) return;                                 /* big blocks: kept by the system */
    *(void **)h = tk__free_list[c]; tk__free_list[c] = h;
}
static inline void *tk_calloc(int n, int sz) { void *p = tk_malloc(n * sz); if (p) tk_memset(p, 0, n * sz); return p; }
static inline void *tk_realloc(void *p, int n) {
    if (!p) return tk_malloc(n);
    int *h = (int *)p - 2; int old = h[1];
    if (h[0] >= 0 && n + 8 <= (16 << h[0])) { h[1] = n; return p; }
    void *q = tk_malloc(n); if (!q) return 0;
    tk_memcpy(q, p, old < n ? old : n); tk_free(p); return q;
}
static inline char *tk_strdup(const char *s) { int L = tk_strlen(s); char *d = tk_malloc(L + 1); if (d) tk_memcpy(d, s, L + 1); return d; }

/* ================================================================ 4. maths + random */
#define TK_PI 3.14159265358979323846
static inline double tk_fabs(double x) { return x < 0 ? -x : x; }
static inline int tk_abs(int x) { return x < 0 ? -x : x; }
static inline int tk_min(int a, int b) { return a < b ? a : b; }
static inline int tk_max(int a, int b) { return a > b ? a : b; }
static inline int tk_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline double tk_sqrt(double x) { double r; __asm__("fsqrt" : "=t"(r) : "0"(x)); return r; }
static inline double tk_sin(double x) { double r; __asm__("fsin" : "=t"(r) : "0"(x)); return r; }
static inline double tk_cos(double x) { double r; __asm__("fcos" : "=t"(r) : "0"(x)); return r; }
static inline double tk_tan(double x) { return tk_sin(x) / tk_cos(x); }
static inline double tk_atan2(double y, double x) { double r; __asm__("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)"); return r; }
static inline double tk_atan(double x) { return tk_atan2(x, 1.0); }
static inline double tk_log(double x) { double r; __asm__("fldln2\n\tfxch\n\tfyl2x" : "=t"(r) : "0"(x) : "st(1)"); return r; }   /* natural log, x > 0 */
static inline double tk_floor(double x) { tk_i64 i = (tk_i64)x; double d = (double)i; return d > x ? d - 1 : d; }
static inline double tk_ceil(double x) { double f = tk_floor(x); return f < x ? f + 1 : f; }
static inline double tk_round(double x) { return tk_floor(x + 0.5); }
static inline double tk_exp(double x) {
    double t = x * 1.4426950408889634;                            /* e^x = 2^(x * log2 e) */
    double k = tk_floor(t), f = t - k, m, r;
    __asm__("f2xm1" : "=t"(m) : "0"(f)); m += 1.0;                /* 2^f, f in [0, 1) */
    __asm__("fscale" : "=t"(r) : "0"(m), "u"(k));                 /* m * 2^k */
    return r;
}
static inline double tk_pow(double x, double y) {
    if (y == 0) return 1;
    if (x == 0) return 0;
    if (x < 0) { tk_i64 iy = (tk_i64)y; if ((double)iy != y) return 0.0 / 0.0; double r = tk_exp(y * tk_log(-x)); return (iy & 1) ? -r : r; }
    return tk_exp(y * tk_log(x));
}
static tk_u32 tk__seed TK_UNUSED = 2463534242u;
static inline void tk_srand(tk_u32 s) { tk__seed = s ? s : 1; }
static inline tk_u32 tk_rand(void) { tk__seed ^= tk__seed << 13; tk__seed ^= tk__seed >> 17; tk__seed ^= tk__seed << 5; return tk__seed; }
static inline int tk_rand_range(int lo, int hi) { return hi <= lo ? lo : lo + (int)(tk_rand() % (tk_u32)(hi - lo + 1)); }   /* lo..hi inclusive */

/* ================================================================ 5. program, time, date */
static char **tk__envp TK_UNUSED;
static inline void tk_exit(int code) { tk_sys1(252, code); for (;;) {} }
static inline int tk_pid(void) { return tk_sys0(20); }
static inline int tk_parent_pid(void) { return tk_sys0(64); }
static inline void tk_yield(void) { tk_sys0(158); }
/* milliseconds since the computer started (10 ms steps) */
static inline tk_u32 tk_ticks_ms(void) { int ts[2]; tk_sys2(265, 1, (int)ts); return (tk_u32)ts[0] * 1000u + (tk_u32)ts[1] / 1000000u; }
/* seconds since 1 January 1970 (UTC) */
static inline int tk_time(void) { return tk_sys1(13, 0); }
static inline void tk_sleep_ms(int ms) { int ts[2] = { ms / 1000, (ms % 1000) * 1000000 }; tk_sys2(162, (int)ts, 0); }
typedef struct { int year, month, day, hour, minute, second, weekday; } tk_date;   /* weekday 0 = Sunday */
/* local date + time (Indian Standard Time, UTC+5:30, like Tenketsu's clock) */
static inline void tk_now(tk_date *d) {
    tk_i64 t = (tk_i64)tk_time() + 19800; tk_i64 days = t / 86400; int sod = (int)(t % 86400);
    d->hour = sod / 3600; d->minute = sod / 60 % 60; d->second = sod % 60; d->weekday = (int)((days + 4) % 7);
    tk_i64 z = days + 719468, era = z / 146097; int doe = (int)(z - era * 146097);
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153; d->day = doy - (153 * mp + 2) / 5 + 1; d->month = mp < 10 ? mp + 3 : mp - 9;
    d->year = (int)(yoe + era * 400) + (d->month <= 2);
}

/* ================================================================ 6. files + folders (Tenketsu's disk; /usb read-only) */
#define TK_READ   0
#define TK_WRITE  (1 | 0x40 | 0x200)        /* write-only, create, truncate */
#define TK_APPEND (1 | 0x40 | 0x400)        /* write-only, create, append */
#define TK_RW     (2 | 0x40)                /* read + write, create */
static inline int tk_open(const char *path, int mode) { return tk_sys3(5, (int)path, mode, 0644); }
static inline int tk_read(int fd, void *buf, int n) { return tk_sys3(3, fd, (int)buf, n); }
static inline int tk_close(int fd) { return tk_sys1(6, fd); }
static inline int tk_seek(int fd, int off, int whence) { return tk_sys3(19, fd, off, whence); }   /* whence 0 start, 1 here, 2 end */
static inline int tk_mkdir(const char *path) { return tk_sys2(39, (int)path, 0755); }
static inline int tk_remove(const char *path) { return tk_sys1(10, (int)path); }
static inline int tk_rmdir(const char *path) { return tk_sys1(40, (int)path); }
static inline int tk_rename(const char *from, const char *to) { return tk_sys2(38, (int)from, (int)to); }
static inline int tk_exists(const char *path) { return tk_sys2(33, (int)path, 0) == 0; }
static inline int tk_chdir(const char *path) { return tk_sys1(12, (int)path); }
static inline int tk_getcwd(char *buf, int cap) { return tk_sys2(183, (int)buf, cap); }
typedef struct { tk_u32 size; int is_dir; int mtime; } tk_stat;
static inline int tk_stat_path(const char *path, tk_stat *st) {
    tk_u8 b[256]; int r = tk_sys5(383, -100, (int)path, 0, 0x7FF, (int)b);   /* statx */
    if (r < 0) return r;
    unsigned mode = b[28] | (b[29] << 8);
    st->is_dir = (mode & 0170000) == 0040000; st->size = *(tk_u32 *)(b + 40); st->mtime = *(int *)(b + 112);
    return 0;
}
static inline int tk_file_size(const char *path) { tk_stat st; int r = tk_stat_path(path, &st); return r < 0 ? r : (int)st.size; }
/* whole file into buf; returns bytes read or a negative error */
static inline int tk_read_file(const char *path, void *buf, int max) {
    int fd = tk_open(path, TK_READ); if (fd < 0) return fd;
    int got = 0, n; while (got < max && (n = tk_read(fd, (char *)buf + got, max - got)) > 0) got += n;
    tk_close(fd); return got;
}
static inline int tk_write_file(const char *path, const void *buf, int n) {
    int fd = tk_open(path, TK_WRITE); if (fd < 0) return fd;
    int done = 0; while (done < n) { int k = tk_write(fd, (const char *)buf + done, n - done); if (k <= 0) break; done += k; }
    tk_close(fd); return done;
}
static inline int tk_append_file(const char *path, const void *buf, int n) {
    int fd = tk_open(path, TK_APPEND); if (fd < 0) return fd;
    int r = tk_write(fd, buf, n); tk_close(fd); return r;
}
static inline int tk_copy_file(const char *from, const char *to) {
    int in = tk_open(from, TK_READ); if (in < 0) return in;
    int out = tk_open(to, TK_WRITE); if (out < 0) { tk_close(in); return out; }
    char b[4096]; int n, total = 0;
    while ((n = tk_read(in, b, sizeof(b))) > 0) { if (tk_write(out, b, n) != n) { total = -28; break; } total += n; }
    tk_close(in); tk_close(out); return total;
}
/* every entry in a folder: fn(name, is_dir, ctx); return non-zero from fn to stop. Returns the count or an error. */
static inline int tk_list_dir(const char *path, int (*fn)(const char *name, int is_dir, void *ctx), void *ctx) {
    int fd = tk_sys3(5, (int)path, 0x10000, 0); if (fd < 0) return fd;          /* O_DIRECTORY */
    static char b[4096]; int count = 0, n, stop = 0;
    while (!stop && (n = tk_sys3(220, fd, (int)b, sizeof(b))) > 0) {
        for (int off = 0; off < n && !stop; ) {
            int reclen = (tk_u8)b[off + 16] | ((tk_u8)b[off + 17] << 8); char type = b[off + 18]; const char *name = b + off + 19;
            if (!(name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))) { count++; if (fn && fn(name, type == 4, ctx)) stop = 1; }
            if (reclen <= 0) break; off += reclen;
        }
    }
    tk_close(fd); return count;
}

/* ================================================================ 7. processes, pipes, environment, signals */
static inline int tk_fork(void) { return tk_sys0(2); }
static inline int tk_exec(const char *path, char *const argv[], char *const envp[]) { return tk_sys3(11, (int)path, (int)argv, (int)envp); }
/* wait for a child; returns its exit code (128 + signal if a signal stopped it) or a negative error */
static inline int tk_wait_pid(int pid) {
    int st = 0; int r = tk_sys4(114, pid, (int)&st, 0, 0);
    if (r < 0) return r;
    return (st & 0x7F) ? 128 + (st & 0x7F) : (st >> 8) & 0xFF;
}
/* start another program file (argv[0] is its name, list ends with 0); returns its process id */
static inline int tk_spawn(const char *path, char *const argv[]) {
    int pid = tk_fork();
    if (pid == 0) { tk_exec(path, argv, tk__envp); tk_exit(127); }
    return pid;
}
static inline int tk_run(const char *path, char *const argv[]) { int pid = tk_spawn(path, argv); return pid < 0 ? pid : tk_wait_pid(pid); }
static inline int tk_pipe(int fds[2]) { return tk_sys1(42, (int)fds); }        /* fds[0] read end, fds[1] write end */
static inline int tk_dup2(int from, int to) { return tk_sys2(63, from, to); }
/* run a program and collect what it prints (up to cap-1 bytes, 0-terminated); returns its exit code */
static inline int tk_run_capture(const char *path, char *const argv[], char *out, int cap) {
    int p[2]; if (tk_pipe(p) < 0) return -24;
    int pid = tk_fork();
    if (pid == 0) { tk_close(p[0]); tk_dup2(p[1], 1); tk_close(p[1]); tk_exec(path, argv, tk__envp); tk_exit(127); }
    tk_close(p[1]);
    int got = 0, n; while (got < cap - 1 && (n = tk_read(p[0], out + got, cap - 1 - got)) > 0) got += n;
    char sink[256]; while (tk_read(p[0], sink, sizeof(sink)) > 0) {}
    out[got] = 0; tk_close(p[0]);
    return tk_wait_pid(pid);
}
static inline const char *tk_getenv(const char *name) {
    if (!tk__envp) return 0;
    int L = tk_strlen(name);
    for (char **e = tk__envp; *e; e++) if (tk_strncmp(*e, name, L) == 0 && (*e)[L] == '=') return *e + L + 1;
    return 0;
}
#define TK_SIGINT 2
#define TK_SIGKILL 9
#define TK_SIGTERM 15
#define TK_SIGCHLD 17
static inline int tk_kill(int pid, int sig) { return tk_sys2(37, pid, sig); }
void tk__sig_restorer(void);
__asm__(".pushsection .text\n.weak tk__sig_restorer\ntk__sig_restorer:\n\tmov $173, %eax\n\tint $0x80\n.popsection\n");
/* run fn(sig) when the signal arrives (e.g. TK_SIGINT = Ctrl+C in the Terminal) */
static inline int tk_on_signal(int sig, void (*fn)(int)) {
    tk_u32 act[5] = { (tk_u32)fn, 0x04000000u | 0x10000000u, (tk_u32)tk__sig_restorer, 0, 0 };   /* SA_RESTORER | SA_RESTART */
    return tk_sys4(174, sig, (int)act, 0, 8);
}

/* ================================================================ 8. threads */
typedef struct { volatile int id; } tk_thread;
/* start fn(arg) on its own stack (stack_size bytes). tk_join waits for it. */
static inline int tk_thread_start(tk_thread *t, void (*fn)(int), int arg, int stack_size) {
    char *stk = tk_alloc(stack_size); if (!stk) return -12;
    int *sp = (int *)(stk + stack_size); *--sp = arg; *--sp = (int)fn;
    t->id = 1;
    int flags = 0x100 | 0x200 | 0x400 | 0x800 | 0x10000 | 0x200000;   /* VM FS FILES SIGHAND THREAD CHILD_CLEARTID */
    int r;
    __asm__ volatile(
        "int $0x80\n\t"
        "test %%eax, %%eax\n\t"
        "jnz 1f\n\t"
        "pop %%eax\n\t"
        "call *%%eax\n\t"
        "mov $1, %%eax\n\t"
        "xor %%ebx, %%ebx\n\t"
        "int $0x80\n\t"
        "1:\n\t"
        : "=a"(r) : "a"(120), "b"(flags), "c"(sp), "d"(0), "S"(0), "D"(&t->id) : "memory");
    return r;
}
static inline void tk_join(tk_thread *t) { while (t->id) tk_yield(); }
typedef struct { volatile int v; } tk_mutex;
static inline void tk_lock(tk_mutex *m) { while (__sync_lock_test_and_set(&m->v, 1)) tk_yield(); }
static inline void tk_unlock(tk_mutex *m) { __sync_lock_release(&m->v); }

/* ================================================================ 9. windows + drawing (Tenketsu)
 * A real desktop window: draw into win.pix (0xRRGGBB pixels), then tk_show(&win) puts the frame on screen.
 *   tk_window win;  if (tk_window_open(&win, 400, 300, "My app") < 0) return 1;
 *   tk_event ev;
 *   for (;;) {
 *       while (tk_poll(&win, &ev)) if (ev.type == TK_EV_CLOSE) return 0;     (or tk_wait: sleeps until an event)
 *       tk_clear(&win, 0x101828); tk_rect(&win, 20, 20, 100, 60, 0x22D3EE);
 *       tk_text(&win, 20, 100, "Hello", 0xFFFFFF, TK_FONT_UI); tk_show(&win); tk_sleep_ms(16);
 *   }
 */
#define TK_EV_KEY   1                        /* ev.key = the character (Enter '\n', Backspace '\b', arrows below) */
#define TK_EV_DOWN  2                        /* mouse button pressed at ev.x, ev.y (ev.key: 1 left, 2 right) */
#define TK_EV_UP    3
#define TK_EV_DRAG  4                        /* mouse moved with the button held */
#define TK_EV_CLOSE 5                        /* the user closed the window */
#define TK_KEY_UP 0x11
#define TK_KEY_DOWN 0x12
#define TK_KEY_LEFT 0x13
#define TK_KEY_RIGHT 0x14
#define TK_KEY_ESC 0x1B
#define TK_FONT_SMALL 0
#define TK_FONT_UI    1
#define TK_FONT_BOLD  2
#define TK_FONT_BIG   3
#define TK_FONT_TITLE 4
typedef struct { int type, x, y, key; } tk_event;
typedef struct { int id, w, h; tk_u32 *pix; } tk_window;
static inline tk_u32 tk_rgb(int r, int g, int b) { return ((tk_u32)tk_clamp(r, 0, 255) << 16) | ((tk_u32)tk_clamp(g, 0, 255) << 8) | (tk_u32)tk_clamp(b, 0, 255); }
static inline tk_u32 tk_mix(tk_u32 a, tk_u32 b, int t) {            /* t = 0 -> a ... 255 -> b */
    int r = (int)((a >> 16) & 255) + (((int)((b >> 16) & 255) - (int)((a >> 16) & 255)) * t) / 255;
    int g = (int)((a >> 8) & 255) + (((int)((b >> 8) & 255) - (int)((a >> 8) & 255)) * t) / 255;
    int bl = (int)(a & 255) + (((int)(b & 255) - (int)(a & 255)) * t) / 255;
    return tk_rgb(r, g, bl);
}
static inline int tk_window_open(tk_window *win, int w, int h, const char *title) {
    win->w = w; win->h = h; win->pix = (tk_u32 *)tk_alloc(w * h * 4);
    if (!win->pix) return -12;
    win->id = tk_sys3(1000, w, h, (int)title);
    return win->id;
}
static inline int tk_show(tk_window *win) { return tk_sys2(1001, win->id, (int)win->pix); }
static inline int tk_poll(tk_window *win, tk_event *ev) { return tk_sys2(1002, win->id, (int)ev) == 1; }
static inline int tk_wait(tk_window *win, tk_event *ev) { return tk_sys2(1004, win->id, (int)ev) == 1; }
static inline void tk_window_close(tk_window *win) { tk_sys1(1003, win->id); }
static inline void tk_pixel(tk_window *win, int x, int y, tk_u32 c) { if ((unsigned)x < (unsigned)win->w && (unsigned)y < (unsigned)win->h) win->pix[y * win->w + x] = c; }
static inline tk_u32 tk_get_pixel(tk_window *win, int x, int y) { return ((unsigned)x < (unsigned)win->w && (unsigned)y < (unsigned)win->h) ? win->pix[y * win->w + x] : 0; }
static inline void tk_blend_pixel(tk_window *win, int x, int y, tk_u32 c, int alpha) { if ((unsigned)x < (unsigned)win->w && (unsigned)y < (unsigned)win->h) { tk_u32 *p = &win->pix[y * win->w + x]; *p = tk_mix(*p, c, alpha); } }
static inline void tk_clear(tk_window *win, tk_u32 c) { int n = win->w * win->h; for (int i = 0; i < n; i++) win->pix[i] = c; }
static inline void tk_rect(tk_window *win, int x, int y, int w, int h, tk_u32 c) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > win->w ? win->w : x + w, y1 = y + h > win->h ? win->h : y + h;
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) win->pix[j * win->w + i] = c;
}
static inline void tk_rect_alpha(tk_window *win, int x, int y, int w, int h, tk_u32 c, int alpha) {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) tk_blend_pixel(win, i, j, c, alpha);
}
static inline void tk_rect_outline(tk_window *win, int x, int y, int w, int h, tk_u32 c) {
    tk_rect(win, x, y, w, 1, c); tk_rect(win, x, y + h - 1, w, 1, c); tk_rect(win, x, y, 1, h, c); tk_rect(win, x + w - 1, y, 1, h, c);
}
static inline void tk_round_rect(tk_window *win, int x, int y, int w, int h, int r, tk_u32 c) {
    if (r * 2 > w) r = w / 2; if (r * 2 > h) r = h / 2;
    for (int j = 0; j < h; j++) {
        int inset = 0;
        if (j < r || j >= h - r) { int dy = j < r ? r - j : j - (h - r - 1); int k = 0; while (k < r && (r - k) * (r - k) + dy * dy > r * r) k++; inset = k; }
        tk_rect(win, x + inset, y + j, w - 2 * inset, 1, c);
    }
}
static inline void tk_gradient(tk_window *win, int x, int y, int w, int h, tk_u32 top, tk_u32 bottom) {
    for (int j = 0; j < h; j++) tk_rect(win, x, y + j, w, 1, tk_mix(top, bottom, h > 1 ? j * 255 / (h - 1) : 0));
}
static inline void tk_line(tk_window *win, int x0, int y0, int x1, int y1, tk_u32 c) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0, sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) { tk_pixel(win, x0, y0, c); if (x0 == x1 && y0 == y1) break; int e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; } }
}
static inline void tk_thick_line(tk_window *win, int x0, int y0, int x1, int y1, int t, tk_u32 c) {
    for (int a = -t / 2; a <= t / 2; a++) { tk_line(win, x0 + a, y0, x1 + a, y1, c); tk_line(win, x0, y0 + a, x1, y1 + a, c); }
}
static inline void tk_circle(tk_window *win, int cx, int cy, int r, tk_u32 c) {     /* filled */
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) if (x * x + y * y <= r * r) tk_pixel(win, cx + x, cy + y, c);
}
static inline void tk_circle_outline(tk_window *win, int cx, int cy, int r, tk_u32 c) {
    int x = r, y = 0, e = 1 - r;
    while (x >= y) {
        tk_pixel(win, cx + x, cy + y, c); tk_pixel(win, cx + y, cy + x, c); tk_pixel(win, cx - y, cy + x, c); tk_pixel(win, cx - x, cy + y, c);
        tk_pixel(win, cx - x, cy - y, c); tk_pixel(win, cx - y, cy - x, c); tk_pixel(win, cx + y, cy - x, c); tk_pixel(win, cx + x, cy - y, c);
        y++; if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; }
    }
}
static inline void tk_triangle(tk_window *win, int x0, int y0, int x1, int y1, int x2, int y2, tk_u32 c) {   /* filled */
    int minx = tk_min(x0, tk_min(x1, x2)), maxx = tk_max(x0, tk_max(x1, x2)), miny = tk_min(y0, tk_min(y1, y2)), maxy = tk_max(y0, tk_max(y1, y2));
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) {
        int a = (x1 - x0) * (y - y0) - (y1 - y0) * (x - x0), b = (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1), d = (x0 - x2) * (y - y2) - (y0 - y2) * (x - x2);
        if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) tk_pixel(win, x, y, c);
    }
}
/* text in the OS's own fonts (anti-aliased); returns the width in pixels */
static inline int tk_text(tk_window *win, int x, int y, const char *s, tk_u32 c, int font) {
    return tk_sys5(1005, (int)win->pix, (win->w << 16) | win->h, (x << 16) | (y & 0xFFFF), (int)s, (int)(((tk_u32)font << 24) | (c & 0xFFFFFF)));
}
static inline int tk_text_width(const char *s, int font) { return tk_sys2(1006, (int)s, font); }
static inline int tk_font_height(int font) { return tk_sys1(1007, font); }
static inline void tk_text_center(tk_window *win, int cx, int y, const char *s, tk_u32 c, int font) { tk_text(win, cx - tk_text_width(s, font) / 2, y, s, c, font); }
static inline int tk_textf(tk_window *win, int x, int y, tk_u32 c, int font, const char *f, ...) {
    char b[256]; tk_va_list ap; tk_va_start(ap, f); tk_vsnprintf(b, sizeof(b), f, ap); tk_va_end(ap); return tk_text(win, x, y, b, c, font);
}

/* ================================================================ 10. images (BMP 24/32-bit and PPM P6) */
typedef struct { int w, h; tk_u32 *pix; } tk_image;                /* pix: 0xAARRGGBB (AA = 0 means opaque) */
static inline int tk_image_new(tk_image *im, int w, int h) { im->w = w; im->h = h; im->pix = tk_malloc(w * h * 4); if (!im->pix) return -12; tk_memset(im->pix, 0, w * h * 4); return 0; }
static inline void tk_image_free(tk_image *im) { tk_free(im->pix); im->pix = 0; }
static inline tk_u32 tk__rd32(const tk_u8 *p) { return (tk_u32)p[0] | ((tk_u32)p[1] << 8) | ((tk_u32)p[2] << 16) | ((tk_u32)p[3] << 24); }
static inline void tk__wr32(tk_u8 *p, tk_u32 v) { p[0] = (tk_u8)v; p[1] = (tk_u8)(v >> 8); p[2] = (tk_u8)(v >> 16); p[3] = (tk_u8)(v >> 24); }
/* load a .bmp (24 or 32 bit, uncompressed) or .ppm (P6) file */
static inline int tk_image_load(tk_image *im, const char *path) {
    int size = tk_file_size(path); if (size < 0) return size;
    if (size < 16) return -22;
    tk_u8 *d = tk_malloc(size); if (!d) return -12;
    if (tk_read_file(path, d, size) != size) { tk_free(d); return -5; }
    int r = -22;
    if (d[0] == 'B' && d[1] == 'M' && size >= 54) {
        tk_u32 off = tk__rd32(d + 10); int w = (int)tk__rd32(d + 18), h = (int)tk__rd32(d + 22), bpp = d[28] | (d[29] << 8);
        int flip = h > 0; if (h < 0) h = -h;
        tk_u32 comp = tk__rd32(d + 30);
        if ((bpp == 24 || bpp == 32) && w > 0 && h > 0 && w <= 8192 && h <= 8192 && (comp == 0 || (bpp == 32 && comp == 3))) {
            int stride = ((w * bpp / 8) + 3) & ~3;
            if ((int)off + stride * h <= size && tk_image_new(im, w, h) == 0) {
                for (int y = 0; y < h; y++) { const tk_u8 *row = d + off + (flip ? h - 1 - y : y) * stride;
                    for (int x = 0; x < w; x++) { const tk_u8 *p = row + x * (bpp / 8); im->pix[y * w + x] = (tk_u32)p[0] | ((tk_u32)p[1] << 8) | ((tk_u32)p[2] << 16); } }
                r = 0;
            }
        }
    } else if (d[0] == 'P' && d[1] == '6') {
        int i = 2, v[3] = { 0, 0, 0 };
        for (int k = 0; k < 3; k++) { while (i < size && (tk_isspace(d[i]) || d[i] == '#')) { if (d[i] == '#') while (i < size && d[i] != '\n') i++; else i++; } while (i < size && tk_isdigit(d[i])) v[k] = v[k] * 10 + (d[i++] - '0'); }
        i++;
        if (v[0] > 0 && v[1] > 0 && v[2] == 255 && i + v[0] * v[1] * 3 <= size && tk_image_new(im, v[0], v[1]) == 0) {
            for (int p = 0; p < v[0] * v[1]; p++) im->pix[p] = ((tk_u32)d[i + p * 3] << 16) | ((tk_u32)d[i + p * 3 + 1] << 8) | d[i + p * 3 + 2];
            r = 0;
        }
    }
    tk_free(d); return r;
}
/* save as .bmp (24-bit) - opens in every image viewer */
static inline int tk_image_save_bmp(const tk_u32 *pix, int w, int h, const char *path) {
    int stride = (w * 3 + 3) & ~3, size = 54 + stride * h;
    tk_u8 *d = tk_malloc(size); if (!d) return -12;
    tk_memset(d, 0, 54); d[0] = 'B'; d[1] = 'M'; tk__wr32(d + 2, (tk_u32)size); tk__wr32(d + 10, 54); tk__wr32(d + 14, 40);
    tk__wr32(d + 18, (tk_u32)w); tk__wr32(d + 22, (tk_u32)h); d[26] = 1; d[28] = 24; tk__wr32(d + 34, (tk_u32)(stride * h));
    for (int y = 0; y < h; y++) { tk_u8 *row = d + 54 + (h - 1 - y) * stride; tk_memset(row, 0, stride);
        for (int x = 0; x < w; x++) { tk_u32 c = pix[y * w + x]; row[x * 3] = (tk_u8)c; row[x * 3 + 1] = (tk_u8)(c >> 8); row[x * 3 + 2] = (tk_u8)(c >> 16); } }
    int r = tk_write_file(path, d, size); tk_free(d); return r == size ? 0 : -28;
}
static inline int tk_window_save(tk_window *win, const char *path) { return tk_image_save_bmp(win->pix, win->w, win->h, path); }
/* draw an image; pixels whose top byte (alpha) is 1..255 are blended, 0 = opaque */
static inline void tk_draw_image(tk_window *win, const tk_image *im, int x, int y) {
    for (int j = 0; j < im->h; j++) for (int i = 0; i < im->w; i++) {
        tk_u32 c = im->pix[j * im->w + i]; int a = (int)(c >> 24);
        if (!a) tk_pixel(win, x + i, y + j, c); else tk_blend_pixel(win, x + i, y + j, c & 0xFFFFFF, a);
    }
}
static inline void tk_draw_image_scaled(tk_window *win, const tk_image *im, int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) tk_pixel(win, x + i, y + j, im->pix[(j * im->h / h) * im->w + i * im->w / w] & 0xFFFFFF);
}

/* ================================================================ 11. UI toolkit (immediate mode)
 * Each frame: feed it the window's events, then call the widgets - they draw themselves and say what happened.
 *   tk_ui ui; tk_ui_init(&ui, &win);
 *   for (;;) {
 *       tk_ui_begin(&ui);  while (tk_poll(&win, &ev)) { if (ev.type == TK_EV_CLOSE) return 0; tk_ui_feed(&ui, &ev); }
 *       tk_clear(&win, TK_UI_BG);
 *       if (tk_button(&ui, 20, 20, 120, 32, "Say hi")) tk_notify("Hi!", "from my app");
 *       tk_checkbox(&ui, 20, 70, "Dark mode", &dark);  tk_slider(&ui, 20, 110, 200, &volume, 0, 100);
 *       if (tk_textbox(&ui, 20, 150, 240, name, sizeof(name))) ... (Enter pressed)
 *       tk_ui_end(&ui); tk_show(&win); tk_sleep_ms(16);
 *   }
 */
#define TK_UI_BG 0x0F172A
#define TK_UI_PANEL 0x1E293B
#define TK_UI_TEXT 0xE2E8F0
#define TK_UI_DIM 0x94A3B8
#define TK_UI_ACCENT 0x22D3EE
typedef struct { tk_window *win; int mx, my, down, pressed, released, active, focus, id, nkeys; char keys[32]; tk_u32 accent; } tk_ui;
static inline void tk_ui_init(tk_ui *ui, tk_window *win) { tk_memset(ui, 0, sizeof(*ui)); ui->win = win; ui->active = -1; ui->focus = -1; ui->accent = TK_UI_ACCENT; }
static inline void tk_ui_begin(tk_ui *ui) { ui->id = 0; }
static inline void tk_ui_feed(tk_ui *ui, const tk_event *ev) {
    if (ev->type == TK_EV_DOWN) { ui->mx = ev->x; ui->my = ev->y; ui->down = 1; ui->pressed = 1; }
    else if (ev->type == TK_EV_DRAG) { ui->mx = ev->x; ui->my = ev->y; }
    else if (ev->type == TK_EV_UP) { ui->mx = ev->x; ui->my = ev->y; ui->down = 0; ui->released = 1; }
    else if (ev->type == TK_EV_KEY && ui->nkeys < 32) ui->keys[ui->nkeys++] = (char)ev->key;
}
static inline void tk_ui_end(tk_ui *ui) { ui->pressed = 0; ui->nkeys = 0; if (ui->released) { ui->released = 0; ui->active = -1; } }
static inline int tk__in(tk_ui *ui, int x, int y, int w, int h) { return ui->mx >= x && ui->my >= y && ui->mx < x + w && ui->my < y + h; }
static inline void tk_label(tk_ui *ui, int x, int y, const char *s) { tk_text(ui->win, x, y, s, TK_UI_TEXT, TK_FONT_UI); }
static inline int tk_button(tk_ui *ui, int x, int y, int w, int h, const char *label) {
    int id = ui->id++, in = tk__in(ui, x, y, w, h), clicked = 0;
    if (ui->pressed && in) { ui->active = id; ui->focus = -1; }
    if (ui->released && ui->active == id && in) clicked = 1;
    tk_u32 bg = (ui->active == id && ui->down) ? tk_mix(ui->accent, 0x000000, 90) : in ? tk_mix(TK_UI_PANEL, ui->accent, 60) : TK_UI_PANEL;
    tk_round_rect(ui->win, x, y, w, h, 8, bg);
    int fh = tk_font_height(TK_FONT_BOLD); tk_text_center(ui->win, x + w / 2, y + (h - fh) / 2, label, TK_UI_TEXT, TK_FONT_BOLD);
    return clicked;
}
static inline int tk_checkbox(tk_ui *ui, int x, int y, const char *label, int *v) {
    int id = ui->id++, tw = tk_text_width(label, TK_FONT_UI), in = tk__in(ui, x, y, 26 + tw, 22), ch = 0;
    if (ui->pressed && in) ui->active = id;
    if (ui->released && ui->active == id && in) { *v = !*v; ch = 1; }
    tk_round_rect(ui->win, x, y + 1, 20, 20, 5, *v ? ui->accent : TK_UI_PANEL);
    if (*v) { tk_thick_line(ui->win, x + 5, y + 11, x + 9, y + 15, 2, 0x0F172A); tk_thick_line(ui->win, x + 9, y + 15, x + 15, y + 6, 2, 0x0F172A); }
    tk_text(ui->win, x + 28, y + 2, label, TK_UI_TEXT, TK_FONT_UI);
    return ch;
}
static inline int tk_slider(tk_ui *ui, int x, int y, int w, int *v, int lo, int hi) {
    int id = ui->id++, old = *v;
    if (ui->pressed && tk__in(ui, x - 8, y - 8, w + 16, 24)) ui->active = id;
    if (ui->active == id && ui->down && hi > lo) *v = lo + tk_clamp(ui->mx - x, 0, w) * (hi - lo) / w;
    int px = hi > lo ? x + (*v - lo) * w / (hi - lo) : x;
    tk_round_rect(ui->win, x, y + 2, w, 5, 2, TK_UI_PANEL); tk_round_rect(ui->win, x, y + 2, px - x, 5, 2, ui->accent);
    tk_circle(ui->win, px, y + 4, 8, ui->active == id ? 0xFFFFFF : TK_UI_TEXT);
    return *v != old;
}
static inline int tk_textbox(tk_ui *ui, int x, int y, int w, char *buf, int cap) {
    int id = ui->id++, enter = 0;
    if (ui->pressed) { if (tk__in(ui, x, y, w, 30)) ui->focus = id; else if (ui->focus == id) ui->focus = -1; }
    if (ui->focus == id) for (int i = 0; i < ui->nkeys; i++) {
        char k = ui->keys[i]; int L = tk_strlen(buf);
        if (k == '\b') { if (L) buf[L - 1] = 0; }
        else if (k == '\n') enter = 1;
        else if (k >= ' ' && k < 127 && L < cap - 1) { buf[L] = k; buf[L + 1] = 0; }
    }
    tk_round_rect(ui->win, x, y, w, 30, 7, ui->focus == id ? tk_mix(TK_UI_PANEL, ui->accent, 40) : TK_UI_PANEL);
    tk_rect(ui->win, x + 2, y + 2, w - 4, 26, 0x0B1222);
    int tw = tk_text(ui->win, x + 10, y + 6, buf, TK_UI_TEXT, TK_FONT_UI);
    if (ui->focus == id && (tk_ticks_ms() / 500) % 2 == 0) tk_rect(ui->win, x + 11 + tw, y + 6, 2, 18, ui->accent);
    return enter;
}
static inline int tk_list(tk_ui *ui, int x, int y, int w, int h, const char *const *items, int n, int *sel, int *scroll) {
    int id = ui->id++, rh = 26, rows = h / rh, changed = 0;
    if (ui->pressed && tk__in(ui, x, y, w, h)) { ui->focus = id; int k = *scroll + (ui->my - y) / rh; if (k >= 0 && k < n && k != *sel) { *sel = k; changed = 1; } }
    if (ui->focus == id) for (int i = 0; i < ui->nkeys; i++) {
        if (ui->keys[i] == TK_KEY_DOWN && *sel < n - 1) { (*sel)++; changed = 1; }
        if (ui->keys[i] == TK_KEY_UP && *sel > 0) { (*sel)--; changed = 1; }
    }
    if (*sel < *scroll) *scroll = *sel; if (*sel >= *scroll + rows) *scroll = *sel - rows + 1; if (*scroll < 0) *scroll = 0;
    tk_round_rect(ui->win, x, y, w, h, 8, TK_UI_PANEL);
    for (int r = 0; r < rows && *scroll + r < n; r++) {
        int k = *scroll + r;
        if (k == *sel) tk_round_rect(ui->win, x + 4, y + r * rh + 2, w - 8, rh - 2, 6, tk_mix(TK_UI_PANEL, ui->accent, 110));
        tk_text(ui->win, x + 12, y + r * rh + 5, items[k], TK_UI_TEXT, TK_FONT_UI);
    }
    return changed;
}
static inline void tk_progress(tk_ui *ui, int x, int y, int w, int value, int max) {
    tk_round_rect(ui->win, x, y, w, 10, 5, TK_UI_PANEL);
    if (max > 0) tk_round_rect(ui->win, x, y, w * tk_clamp(value, 0, max) / max, 10, 5, ui->accent);
}

/* ================================================================ 12. sound */
/* a tone on the speakers; returns at once (the tone stops by itself after ms) */
static inline int tk_tone(int hz, int ms) { return tk_sys2(1008, hz, ms); }
static inline void tk_silence(void) { tk_sys2(1008, 0, 0); }
static inline void tk_play(int hz, int ms) { if (hz > 0) tk_tone(hz, ms); tk_sleep_ms(ms); }   /* tone and wait */
static inline void tk_beep(void) { tk_play(880, 120); }
/* "C4" "F#5" "Bb3" -> Hz (A4 = 440) */
static inline int tk_note_hz(const char *n) {
    static const int semi[7] = { 9, 11, 0, 2, 4, 5, 7 };          /* A B C D E F G from C */
    int c = tk_toupper(n[0]); if (c < 'A' || c > 'G') return 0;
    int s = semi[c - 'A'], i = 1;
    if (n[i] == '#') { s++; i++; } else if (n[i] == 'b') { s--; i++; }
    int oct = tk_isdigit(n[i]) ? n[i] - '0' : 4;
    int k = (oct - 4) * 12 + s - 9;                              /* semitones from A4 */
    double f = 440.0; while (k > 0) { f *= 1.0594630943592953; k--; } while (k < 0) { f /= 1.0594630943592953; k++; }
    return (int)(f + 0.5);
}
/* play a melody: "C4:200 E4:200 G4:400 R:100 C5:600"  (R = rest; times in ms) */
static inline void tk_melody(const char *m) {
    while (*m) {
        while (*m == ' ') m++; if (!*m) break;
        char note[6]; int k = 0; while (*m && *m != ':' && *m != ' ' && k < 5) note[k++] = *m++; note[k] = 0;
        int ms = 200; if (*m == ':') { m++; ms = tk_atoi(m); while (tk_isdigit(*m)) m++; }
        int hz = (note[0] == 'R' || note[0] == 'r') ? 0 : tk_note_hz(note);
        tk_play(hz, ms * 9 / 10); tk_silence(); tk_sleep_ms(ms / 10);
    }
}

/* ================================================================ 13. internet */
/* download a web page or file (http:// or https://) into buf (0-terminated). Waits for it.
   Returns the number of bytes, or a negative error (no network, unknown site...). Up to 1 MB per call. */
static inline int tk_http_get(const char *url, char *buf, int cap) { return tk_sys3(1010, (int)url, (int)buf, cap - 1); }

/* ================================================================ 14. system */
static inline int tk_notify(const char *title, const char *text) { return tk_sys2(1009, (int)title, (int)text); }
typedef struct { tk_u32 mem_total_kb, mem_free_kb, uptime_s, cpus, screen_w, screen_h, programs, version; char cpu[48]; tk_u32 spare[4]; } tk_sysinfo;
static inline int tk_system_info(tk_sysinfo *si) { tk_memset(si, 0, sizeof(*si)); return tk_sys1(1011, (int)si); }
/* 1 if running on Tenketsu OS (0 on Linux, where the Tenketsu-only calls are missing) */
static inline int tk_is_tenketsu(void) { tk_sysinfo si; return tk_system_info(&si) == 0; }

/* ================================================================ start-up */
#ifdef TK_MAIN
int tk_main(int argc, char **argv);
__attribute__((used, noinline)) void tk_start_c(int *sp) {
    int argc = sp[0]; char **argv = (char **)(sp + 1); tk__envp = argv + argc + 1;
    tk_srand((tk_u32)tk_ticks_ms() * 2654435761u ^ (tk_u32)tk_pid());
    tk_exit(tk_main(argc, argv));
}
__asm__(".pushsection .text\n.global _start\n_start:\n\txor %ebp, %ebp\n\tmov %esp, %eax\n\tand $-16, %esp\n\tsub $12, %esp\n\tpush %eax\n\tcall tk_start_c\n\thlt\n.popsection\n");
#endif

#endif
