/*
 * Windows for programs (Tenketsu SDK 0.2) - written from scratch (7 Dec 2026).
 * A user program (Linux ELF, ring 3) can open real desktop windows: it draws into its own pixel buffer and hands
 * the frame to the kernel, which shows it inside a normal Tenketsu window (title bar, drag, close, focus).
 * Keys and mouse clicks in that window come back to the program as events.
 *
 * Tenketsu system calls (numbers above Linux's range, int 0x80):
 *   1000 win_open(w, h, title)          -> window id (0..3)
 *   1001 win_show(id, pixels)           copy w*h 0xRRGGBB pixels to the screen
 *   1002 win_event(id, ev)              -> 1 if an event was copied into ev {type, x, y, key}, else 0
 *   1003 win_close(id)
 *   1004 win_wait(id, ev)               like win_event, but waits (no CPU) until there is one
 *   1005 text(pixels, w<<16|h, x<<16|y, str, font<<24|0xRRGGBB)   draw text with the OS fonts into a pixel buffer
 *   1006 text_width(str, font)
 * Events: 1 key, 2 mouse down, 3 mouse up, 4 mouse drag, 5 window closed by the user.
 * A program's windows close when it exits. At most 4 program windows at once.
 */
#define NPW 4
#define PW_EVQ 64
typedef struct { int used, pid, app, w, h, closed, want_open, release; uint32_t *pix; char title[40]; int ev[PW_EVQ][4]; int eh, et; } PWin;
static PWin PW[NPW];
static int pw_base = -1;
static uint32_t pw_frames, pw_opened;
static void pw_push(int n, int type, int x, int y, int key) {
    PWin *p = &PW[n];
    if (p->et - p->eh >= PW_EVQ) return;                        /* queue full: drop (the program is not reading) */
    int *e = p->ev[p->et % PW_EVQ]; e[0] = type; e[1] = x; e[2] = y; e[3] = key; p->et++;
    for (int i = 1; i < NTASK; i++) if (T[i].owner == i && T[i].pid == p->pid) { for (int k = 1; k < NTASK; k++) if (T[k].owner == i && T[k].state == T_SLEEP && T[k].in_block) T[k].state = T_READY; }
}
static void pw_draw(int n, int x, int y, int w, int h) {
    PWin *p = &PW[n];
    fill(x, y, w, h, 0x0B1020);
    if (!p->used || !p->pix) { ftc(x + w / 2, y + h / 2 - 8, "(program ended)", C_DIM, &F_UI); return; }
    int cw = p->w < w ? p->w : w, ch = p->h < h ? p->h : h;
    for (int j = 0; j < ch; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        uint32_t *row = tgt + py * FW; const uint32_t *src = p->pix + j * p->w;
        for (int i = 0; i < cw; i++) { int px = x + i; if ((unsigned)px < (unsigned)FW) row[px] = src[i] & 0xFFFFFF; }
    }
}
static void pw_mouse(int n, int lx, int ly, int kind) {
    if (!PW[n].used) return;
    int t = kind == 1 ? 2 : kind == 3 ? 3 : kind == 2 ? 4 : kind == 4 ? 2 : 0;
    if (t) pw_push(n, t, lx, ly, kind == 4 ? 2 : 1);           /* key field = button (1 left, 2 right) */
}
static void pw_key(int n, char c) { if (PW[n].used) pw_push(n, 1, 0, 0, (unsigned char)c); }
static void close_app(int a);
static void pw_tick(int n) {                                     /* desktop side, every frame */
    PWin *p = &PW[n];
    if (p->release) {                                            /* the program closed it or exited */
        p->release = 0; close_app(pw_base + n);
        if (p->pix) kfree(p->pix);
        p->pix = 0; p->used = 0; p->pid = 0;
    }
}
static void pw_nop(void) {}
#define PWFUN(n) static void pw_draw##n(int x, int y, int w, int h) { pw_draw(n, x, y, w, h); } \
                 static void pw_mouse##n(int x, int y, int k) { pw_mouse(n, x, y, k); } \
                 static void pw_key##n(char c) { pw_key(n, c); } \
                 static void pw_tick##n(void) { pw_tick(n); }
PWFUN(0) PWFUN(1) PWFUN(2) PWFUN(3)
static const ExtApp EXT_PW[NPW] = {
    { "Program", "_win0", "A program's window", 320, 240, 0, 0x22D3EE, 0x4F46E5, "SDK", pw_nop, pw_draw0, pw_mouse0, pw_key0, pw_tick0 },
    { "Program", "_win1", "A program's window", 320, 240, 0, 0x22D3EE, 0x4F46E5, "SDK", pw_nop, pw_draw1, pw_mouse1, pw_key1, pw_tick1 },
    { "Program", "_win2", "A program's window", 320, 240, 0, 0x22D3EE, 0x4F46E5, "SDK", pw_nop, pw_draw2, pw_mouse2, pw_key2, pw_tick2 },
    { "Program", "_win3", "A program's window", 320, 240, 0, 0x22D3EE, 0x4F46E5, "SDK", pw_nop, pw_draw3, pw_mouse3, pw_key3, pw_tick3 },
};
static void pw_register(void) { pw_base = napp; ext_register(EXT_PW, NPW); }
/* desktop loop: open windows programs asked for; release windows whose program is gone */
static void pw_desktop_tick(void) {
    if (pw_base < 0) return;
    for (int n = 0; n < NPW; n++) {
        PWin *p = &PW[n];
        if (p->used && p->want_open) {
            int a = pw_base + n; p->want_open = 0;
            AI[a].name = p->title; AI[a].cw = p->w; AI[a].ch = p->h;
            W[a].w = 0; open_app(a); raise_app(a);
        }
        if (p->used && !p->release) {
            int alive = 0;
            for (int i = 1; i < NTASK; i++) if (T[i].owner == i && T[i].pid == p->pid && T[i].state != T_FREE && T[i].state != T_ZOMBIE) alive = 1;
            if (!alive) p->release = 1;
        }
        if (p->release && !W[pw_base + n].open) pw_tick(n);
    }
}
static int pw_mine(int id) {
    if (id < 0 || id >= NPW || !PW[id].used || PW[id].release) return 0;
    return PW[id].pid == T[T[tcur].owner].pid;
}
static int pw_event(int id, uint32_t uev, int wait) {
    if (!pw_mine(id)) return -9;
    if (!uok(uev, 16)) return -14;
    PWin *p = &PW[id];
    if (!p->closed && !p->want_open && pw_base >= 0 && !W[pw_base + id].open) { p->closed = 1; pw_push(id, 5, 0, 0, 0); }   /* user clicked X */
    if (p->eh == p->et) { if (!wait) return 0; if (sig_interrupt()) return -4; return lblock(); }
    int *e = p->ev[p->eh % PW_EVQ]; p->eh++;
    int *u = (int *)(uintptr_t)uev; u[0] = e[0]; u[1] = e[1]; u[2] = e[2]; u[3] = e[3];
    return 1;
}
static const Font *pw_font(int f) { return f == 0 ? &F_SM : f == 1 ? &F_UI : f == 2 ? &F_UIB : f == 3 ? &F_MID : &F_TITLE; }
static int gfx_sys(int n, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
    switch (n) {
    case 1000: {                                                 /* win_open(w, h, title) */
        int w = (int)a, h = (int)b;
        if (w < 32 || h < 32 || w > 1280 || h > 760) return -22;
        if (pw_base < 0) return -19;                             /* ENODEV: no desktop (text mode) */
        int id = -1; for (int i = 0; i < NPW; i++) if (!PW[i].used) { id = i; break; }
        if (id < 0) return -24;
        PWin *p = &PW[id];
        p->pix = kmalloc((uint32_t)(w * h * 4)); if (!p->pix) return -12;
        for (int i = 0; i < w * h; i++) p->pix[i] = 0x0B1020;
        char t[40]; if (!c || !ustr(c, t, 40)) scpy(t, "Program", 40);
        if (!t[0]) scpy(t, "Program", 40);
        scpy(p->title, t, 40);
        p->w = w; p->h = h; p->pid = T[T[tcur].owner].pid; p->eh = p->et = 0; p->closed = 0; p->release = 0;
        p->used = 1; p->want_open = 1;
        pw_opened++;
        return id; }
    case 1001: {                                                 /* win_show(id, pixels) */
        int id = (int)a; if (!pw_mine(id)) return -9;
        PWin *p = &PW[id]; uint32_t bytes = (uint32_t)(p->w * p->h * 4);
        if (!uok(b, bytes)) return -14;
        const uint32_t *s = (const uint32_t *)(uintptr_t)b;
        for (int i = 0; i < p->w * p->h; i++) p->pix[i] = s[i];
        pw_frames++;
        return 0; }
    case 1002: return pw_event((int)a, b, 0);
    case 1004: return pw_event((int)a, b, 1);
    case 1003: { int id = (int)a; if (!pw_mine(id)) return -9; PW[id].release = 1; return 0; }
    case 1005: {                                                 /* text(pixels, w<<16|h, x<<16|y, str, font<<24|rgb) */
        int bw = (int)(b >> 16), bh = (int)(b & 0xFFFF), x = (int)(int16_t)(c >> 16), y = (int)(int16_t)(c & 0xFFFF);
        if (bw <= 0 || bh <= 0 || bw > 4096 || bh > 4096) return -22;
        if (!uok(a, (uint32_t)(bw * bh * 4))) return -14;
        char s[256]; if (!ustr(d, s, 256)) return -14;
        uint32_t *ot = tgt; int ofw = FW, ofh = FH;
        tgt = (uint32_t *)(uintptr_t)a; FW = bw; FH = bh;        /* the desktop isn't drawing now (we're in a system call) */
        int wdt = ftext(x, y, s, e & 0xFFFFFF, pw_font((int)(e >> 24)));
        tgt = ot; FW = ofw; FH = ofh;
        return wdt; }
    case 1006: { char s[256]; if (!ustr(a, s, 256)) return -14; return ftw(s, pw_font((int)b)); }
    case 1007: return (int)(pw_font((int)a)->h);                  /* font height */
    }
    return LNONE;
}
