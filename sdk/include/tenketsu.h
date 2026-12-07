/*
 * Tenketsu SDK 0.2 - tenketsu.h
 * One header, no C library needed. Programs built with it are tiny (a few KB) and start instantly.
 *
 *   #define TK_MAIN            // in exactly one file: provides _start, which calls tk_main(argc, argv)
 *   #include "tenketsu.h"
 *   int tk_main(int argc, char **argv) { tk_print("hello\n"); return 0; }
 *
 * Build:  gcc -m32 -static -nostdlib -fno-pie -no-pie -fno-stack-protector -fno-builtin -fno-tree-loop-distribute-patterns 
 *             -O2 -I sdk/include app.c -o app      (or just: make -C sdk)
 * Run:    copy `app` to a FAT32 USB stick, then in the Tenketsu terminal:  /usb/app
 *
 * Tenketsu programs use the Linux i386 system-call interface (int 0x80), so the same file also runs on Linux.
 * Normal C programs work too: gcc -m32 -static app.c (glibc) - see sdk/README.md.
 */
#ifndef TENKETSU_H
#define TENKETSU_H

typedef unsigned int tk_u32;
typedef int tk_i32;
typedef unsigned long long tk_u64;

/* ---------------------------------------------------------------- raw system calls */
static inline int tk_sys0(int n) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n) : "memory"); return r; }
static inline int tk_sys1(int n, int a) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a) : "memory"); return r; }
static inline int tk_sys2(int n, int a, int b) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b) : "memory"); return r; }
static inline int tk_sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static inline int tk_sys5(int n, int a, int b, int c, int d, int e) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory"); return r; }
static inline int tk_sys4(int n, int a, int b, int c, int d) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d) : "memory"); return r; }
/* ---------------------------------------------------------------- text */
static inline int tk_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static inline int tk_streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static inline void tk_memcpy(void *d, const void *s, int n) { char *o = d; const char *i = s; while (n--) *o++ = *i++; }
static inline void tk_memset(void *d, int v, int n) { char *o = d; while (n--) *o++ = (char)v; }
static inline int tk_write(int fd, const void *buf, int n) { return tk_sys3(4, fd, (int)buf, n); }
static inline void tk_print(const char *s) { tk_write(1, s, tk_strlen(s)); }
/* number to text: returns a pointer into buf (at least 12 bytes) */
static inline char *tk_itoa(int v, char *buf) {
    char *p = buf + 11; unsigned u = v < 0 ? (unsigned)-v : (unsigned)v; *p = 0;
    do { *--p = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) *--p = '-';
    return p;
}
static inline void tk_print_int(int v) { char b[12]; tk_print(tk_itoa(v, b)); }
static inline int tk_atoi(const char *s) { int n = 0, neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0'); return neg ? -n : n; }

/* ---------------------------------------------------------------- program */
static inline void tk_exit(int code) { tk_sys1(252, code); for (;;) {} }
static inline int tk_pid(void) { return tk_sys0(20); }
static inline void tk_yield(void) { tk_sys0(158); }

/* ---------------------------------------------------------------- time */
/* milliseconds since the computer started (10 ms steps) */
static inline tk_u32 tk_ticks_ms(void) { int ts[2]; tk_sys2(265, 1, (int)ts); return (tk_u32)ts[0] * 1000u + (tk_u32)ts[1] / 1000000u; }
/* seconds since 1 January 1970 (UTC) */
static inline int tk_time(void) { return tk_sys1(13, 0); }
static inline void tk_sleep_ms(int ms) { int ts[2] = { ms / 1000, (ms % 1000) * 1000000 }; tk_sys2(162, (int)ts, 0); }

/* ---------------------------------------------------------------- files (Tenketsu disk, and /usb read-only) */
#define TK_READ   0
#define TK_WRITE  (1 | 0x40 | 0x200)        /* write-only, create, truncate */
#define TK_APPEND (1 | 0x40 | 0x400)        /* write-only, create, append */
static inline int tk_open(const char *path, int mode) { return tk_sys3(5, (int)path, mode, 0644); }
static inline int tk_read(int fd, void *buf, int n) { return tk_sys3(3, fd, (int)buf, n); }
static inline int tk_close(int fd) { return tk_sys1(6, fd); }
static inline int tk_mkdir(const char *path) { return tk_sys2(39, (int)path, 0755); }
static inline int tk_remove(const char *path) { return tk_sys1(10, (int)path); }
static inline int tk_exists(const char *path) { return tk_sys2(33, (int)path, 0) == 0; }
/* whole file into buf; returns bytes read or a negative error */
static inline int tk_read_file(const char *path, void *buf, int max) {
    int fd = tk_open(path, TK_READ); if (fd < 0) return fd;
    int got = 0, n; while (got < max && (n = tk_read(fd, (char *)buf + got, max - got)) > 0) got += n;
    tk_close(fd); return got;
}
static inline int tk_write_file(const char *path, const void *buf, int n) {
    int fd = tk_open(path, TK_WRITE); if (fd < 0) return fd;
    int r = tk_write(fd, buf, n); tk_close(fd); return r;
}

/* ---------------------------------------------------------------- memory */
/* zeroed memory from the system (whole pages; kept until the program exits) */
static inline void *tk_alloc(int bytes) {
    int args[6] = { 0, bytes, 3, 0x22, -1, 0 };          /* old mmap: read+write, private+anonymous */
    int r = tk_sys1(90, (int)args);
    return (r < 0 && r > -4096) ? (void *)0 : (void *)r;
}

/* ---------------------------------------------------------------- threads */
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

/* ---------------------------------------------------------------- windows + graphics (SDK 0.2, Tenketsu only)
 * A real desktop window: draw into win.pix (0xRRGGBB pixels), then tk_show(&win) puts the frame on screen.
 *
 *   tk_window win;  if (tk_window_open(&win, 400, 300, "My app") < 0) return 1;
 *   tk_event ev;
 *   for (;;) {
 *       while (tk_poll(&win, &ev)) if (ev.type == TK_EV_CLOSE) return 0;     (or tk_wait: sleeps until an event)
 *       tk_clear(&win, 0x101828); tk_rect(&win, 20, 20, 100, 60, 0x22D3EE);
 *       tk_text(&win, 20, 100, "Hello", 0xFFFFFF, TK_FONT_UI); tk_show(&win); tk_sleep_ms(16);
 *   }
 */
#define TK_EV_KEY   1                        /* ev.key = the character (Enter '\n', Backspace '\b', arrows 0x11-0x14) */
#define TK_EV_DOWN  2                        /* mouse button pressed at ev.x, ev.y (ev.key: 1 left, 2 right) */
#define TK_EV_UP    3
#define TK_EV_DRAG  4                        /* mouse moved with the button held */
#define TK_EV_CLOSE 5                        /* the user closed the window */
#define TK_KEY_UP 0x11
#define TK_KEY_DOWN 0x12
#define TK_KEY_LEFT 0x13
#define TK_KEY_RIGHT 0x14
#define TK_FONT_SMALL 0
#define TK_FONT_UI    1
#define TK_FONT_BOLD  2
#define TK_FONT_BIG   3
#define TK_FONT_TITLE 4
typedef struct { int type, x, y, key; } tk_event;
typedef struct { int id, w, h; tk_u32 *pix; } tk_window;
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
static inline void tk_clear(tk_window *win, tk_u32 c) { int n = win->w * win->h; for (int i = 0; i < n; i++) win->pix[i] = c; }
static inline void tk_rect(tk_window *win, int x, int y, int w, int h, tk_u32 c) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > win->w ? win->w : x + w, y1 = y + h > win->h ? win->h : y + h;
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) win->pix[j * win->w + i] = c;
}
static inline void tk_line(tk_window *win, int x0, int y0, int x1, int y1, tk_u32 c) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0, sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) { tk_pixel(win, x0, y0, c); if (x0 == x1 && y0 == y1) break; int e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; } }
}
static inline void tk_circle(tk_window *win, int cx, int cy, int r, tk_u32 c) {     /* filled */
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) if (x * x + y * y <= r * r) tk_pixel(win, cx + x, cy + y, c);
}
/* text in the OS's own fonts (anti-aliased); returns the width in pixels */
static inline int tk_text(tk_window *win, int x, int y, const char *s, tk_u32 c, int font) {
    return tk_sys5(1005, (int)win->pix, (win->w << 16) | win->h, (x << 16) | (y & 0xFFFF), (int)s, (int)(((tk_u32)font << 24) | (c & 0xFFFFFF)));
}
static inline int tk_text_width(const char *s, int font) { return tk_sys2(1006, (int)s, font); }
static inline int tk_font_height(int font) { return tk_sys1(1007, font); }

/* ---------------------------------------------------------------- start-up */
#ifdef TK_MAIN
int tk_main(int argc, char **argv);
__attribute__((used, noinline)) void tk_start_c(int *sp) { int argc = sp[0]; char **argv = (char **)(sp + 1); tk_exit(tk_main(argc, argv)); }
__asm__(".global _start\n_start:\n\txor %ebp, %ebp\n\tmov %esp, %eax\n\tand $-16, %esp\n\tsub $12, %esp\n\tpush %eax\n\tcall tk_start_c\n\thlt\n");
#endif

#endif
