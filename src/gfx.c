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
 *   1006 text_width(str, font)          1007 font_height(font)
 *   1008 sound(hz, ms)                  a tone on the speakers (HD Audio or PC speaker); hz 0 = silence
 *   1009 notify(title, text)            a desktop notification
 *   1010 http_get(url, buf, cap)        download a web page or file (http, https); waits; -> bytes or < 0
 *   1011 sysinfo(info)                  memory, uptime, CPU, screen size (struct tk_sysinfo in the SDK)
 * Events: 1 key, 2 mouse down, 3 mouse up, 4 mouse drag, 5 window closed by the user.
 * A program's windows close when it exits. At most 4 program windows at once.
 * One download runs at a time (the desktop performs it); other programs asking meanwhile wait their turn.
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
static void sdk_desktop_tick(void);
static void pw_desktop_tick(void) {
    sdk_desktop_tick();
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
/* ---------------------------------------------------------------- sound, notifications, internet, system info */
static uint32_t snd_stop; static int snd_on;
static char nt_title[4][48], nt_text[4][96]; static int nt_h, nt_t;
#define HG_CAP (1024 * 1024)
static char hg_url[300]; static char *hg_buf; static int hg_state, hg_pid, hg_result;   /* state: 0 idle, 1 asked, 2 done */
static uint32_t hg_count;
static void sdk_desktop_tick(void) {
    sock_tick();                                             /* program sockets: poll the card here, never inside the program */
    if (snd_on && (int32_t)(ticks - snd_stop) >= 0) { beep_off(); snd_on = 0; }
    while (nt_h != nt_t) { int k = nt_h % 4; notify(nt_title[k], nt_text[k]); nt_h++; }
    if (hg_state == 1) {                                         /* the desktop does the download (the network stack polls here) */
        if (!hg_buf) hg_buf = kmalloc(HG_CAP + 1);
        hg_result = hg_buf ? web_get(hg_url, hg_buf, HG_CAP) : -12;
        hg_state = 2; hg_count++;
        wake_blocked();
    }
}
static int sdk_sys(int n, uint32_t a, uint32_t b, uint32_t c) {
    switch (n) {
    case 1008:
        if (!a) { beep_off(); snd_on = 0; return 0; }
        if (a < 20 || a > 20000) return -22;
        beep_on(a); snd_on = 1; snd_stop = ticks + (b ? (b + 9) / 10 : 1); return 0;
    case 1009: {
        if (nt_t - nt_h >= 4) return -11;
        int k = nt_t % 4;
        if (!ustr(a, nt_title[k], 48) || (b && !ustr(b, nt_text[k], 96))) return -14;
        if (!b) nt_text[k][0] = 0;
        nt_t++; return 0; }
    case 1010: {
        int me = T[T[tcur].owner].pid;
        if (hg_state == 2 && hg_pid == me) {                     /* our download finished: hand it over */
            int r = hg_result; hg_state = 0;
            if (r < 0) return -5;                                /* EIO: no network, bad address or the server failed */
            if ((uint32_t)r > c) r = (int)c;
            if (!uok(b, (uint32_t)r + 1)) return -14;
            kmemcpy((void *)(uintptr_t)b, hg_buf, (uint32_t)r); ((char *)(uintptr_t)b)[r] = 0;
            return r; }
        if (hg_state == 2) {                                     /* someone else's result nobody collected: drop if that program is gone */
            int alive = 0; for (int i = 1; i < NTASK; i++) if (T[i].owner == i && T[i].pid == hg_pid && T[i].state != T_FREE && T[i].state != T_ZOMBIE) alive = 1;
            if (!alive) hg_state = 0;
        }
        if (hg_state == 0) {
            if (!c) return -22;
            if (!ustr(a, hg_url, 300)) return -14;
            hg_pid = me; hg_state = 1;
        }
        if (sig_interrupt()) return -4;
        return lblock(); }
    case 1011: {
        if (!uok(a, 96)) return -14;
        uint32_t *w = (uint32_t *)(uintptr_t)a; bzero_((uint8_t *)w, 96);
        int cpus = 1;
        w[0] = mem_total_kb; w[1] = (pmm_total - pmm_used) * 4; w[2] = ticks / 100; w[3] = (uint32_t)cpus;
        w[4] = (uint32_t)FW; w[5] = (uint32_t)FH; w[6] = (uint32_t)tasks_alive(); w[7] = 1;
        scpy((char *)(w + 8), cpu_name, 48);                    /* 48 bytes: the CPU's own name */
        return 0; }
    }
    return LNONE;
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
    return sdk_sys(n, a, b, c);
}
