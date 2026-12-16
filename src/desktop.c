/*
 * Tenketsu OS desktop "Aurora" - graphics engine, window manager, shell UI and apps. Written from scratch.
 * Included at the end of kernel.c (single translation unit, no libc).
 */
#include "assets.h"

extern const uint8_t _binary_wall0_raw_start[], _binary_wall0b_raw_start[], _binary_wall1_raw_start[], _binary_wall1b_raw_start[],
    _binary_wall2_raw_start[], _binary_wall2b_raw_start[], _binary_wall3_raw_start[], _binary_wall3b_raw_start[];

/* ================================================================== graphics engine */
static uint32_t *fb, *bb, *tgt;
static int FW, FH, FPITCH;
static uint32_t ACC = 0x22D3EE;
#define C_TXT 0xF1F5F9
#define C_DIM 0x94A3B8
#define C_FAINT 0x64748B
#define C_PANEL 0x1A2035
#define TOPH 0
#define TBH 48                                   /* taskbar height (bottom of the screen) */
#define TITLEH 40

static void cpy32(uint32_t *d, const uint32_t *s, uint32_t n) { __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); }
static void set32(uint32_t *d, uint32_t v, uint32_t n) { __asm__ volatile("rep stosl" : "+D"(d), "+c"(n) : "a"(v) : "memory"); }
static void flip(void) {
    if (FPITCH == FW) cpy32(fb, bb, (uint32_t)(FW * FH));
    else for (int y = 0; y < FH; y++) cpy32(fb + y * FPITCH, bb + y * FW, (uint32_t)FW);
}
static inline uint32_t blend(uint32_t a, uint32_t b, uint32_t t) {
    if (t >= 255) return b;
    uint32_t rb = ((((a & 0xFF00FF) * (255 - t)) + ((b & 0xFF00FF) * t)) >> 8) & 0xFF00FF;
    uint32_t g = ((((a & 0x00FF00) * (255 - t)) + ((b & 0x00FF00) * t)) >> 8) & 0x00FF00;
    return rb | g;
}
static inline void bl(uint32_t *p, uint32_t c, uint32_t a) { if (a >= 255) *p = c; else if (a) *p = blend(*p, c, a); }
static inline void pset(int x, int y, uint32_t c) { if ((unsigned)x < (unsigned)FW && (unsigned)y < (unsigned)FH) tgt[y * FW + x] = c; }
static inline void pbl(int x, int y, uint32_t c, uint32_t a) { if ((unsigned)x < (unsigned)FW && (unsigned)y < (unsigned)FH) bl(&tgt[y * FW + x], c, a); }
static void fill(int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > FW) w = FW - x; if (y + h > FH) h = FH - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) set32(tgt + (y + j) * FW + x, c, (uint32_t)w);
}
static void shade(int x, int y, int w, int h, uint32_t c, uint32_t t) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > FW) w = FW - x; if (y + h > FH) h = FH - y;
    for (int j = 0; j < h; j++) { uint32_t *p = tgt + (y + j) * FW + x; for (int i = 0; i < w; i++) p[i] = blend(p[i], c, t); }
}

/* anti-aliased rounded corners: coverage of corner pixels, 4x4 supersampled, cached per radius */
#define MAXR 40
static uint8_t ctab[MAXR + 1][MAXR * MAXR], cdone[MAXR + 1];
static unsigned corner(int r, int dx, int dy) {        /* dx,dy in 0..r-1 from the corner, (r,r) is the arc centre */
    if (r <= 0) return 255;
    if (r > MAXR) r = MAXR;
    if (!cdone[r]) {
        for (int y = 0; y < r; y++) for (int x = 0; x < r; x++) {
            int n = 0;
            for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
                int px = x * 8 + sx * 2 + 1, py = y * 8 + sy * 2 + 1, cx = r * 8 - px, cy = r * 8 - py;
                if (cx < 0 || cy < 0 || cx * cx + cy * cy <= r * r * 64) n++;
            }
            ctab[r][y * r + x] = (uint8_t)(n * 255 / 16);
        }
        cdone[r] = 1;
    }
    if (dx >= r || dy >= r) return 255;
    return ctab[r][dy * r + dx];
}
static unsigned rcov(int i, int j, int w, int h, int r) {
    if (i < 0 || j < 0 || i >= w || j >= h) return 0;
    int dx = -1, dy = -1;
    if (i < r) dx = i; else if (i >= w - r) dx = w - 1 - i;
    if (j < r) dy = j; else if (j >= h - r) dy = h - 1 - j;
    if (dx < 0 || dy < 0) return 255;
    return corner(r, dx, dy);
}
static void rrect(int x, int y, int w, int h, int r, uint32_t c, unsigned a) {
    if (w <= 0 || h <= 0) return;
    if (r * 2 > w) r = w / 2; if (r * 2 > h) r = h / 2; if (r > MAXR) r = MAXR;
    for (int j = 0; j < h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        uint32_t *row = tgt + py * FW; int edge = j < r || j >= h - r;
        for (int i = 0; i < w; i++) {
            int px = x + i; if ((unsigned)px >= (unsigned)FW) continue;
            unsigned cv = (edge || i < r || i >= w - r) ? rcov(i, j, w, h, r) : 255;
            if (cv) bl(row + px, c, a * cv / 255);
        }
    }
}
static void rstroke(int x, int y, int w, int h, int r, uint32_t c, unsigned a) {
    if (w <= 2 || h <= 2) return;
    if (r * 2 > w) r = w / 2; if (r * 2 > h) r = h / 2; if (r > MAXR) r = MAXR;
    int ri = r > 0 ? r - 1 : 0;
    for (int j = 0; j < h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        int band = j <= r || j >= h - 1 - r;
        for (int i = 0; i < w; i++) {
            if (!band && i > r && i < w - 1 - r) { i = w - 2 - r; continue; }
            int px = x + i; if ((unsigned)px >= (unsigned)FW) continue;
            int o = (int)rcov(i, j, w, h, r), in = (int)rcov(i - 1, j - 1, w - 2, h - 2, ri), cv = o - in;
            if (cv > 0) bl(tgt + py * FW + px, c, a * (unsigned)cv / 255);
        }
    }
}
static void aadisc(int cx, int cy, int r, uint32_t c, unsigned a) { rrect(cx - r, cy - r, r * 2, r * 2, r, c, a); }
static void shadow(int x, int y, int w, int h, int r) {
    for (int k = 1; k <= 14; k++) rstroke(x - k, y - k + 7, w + 2 * k, h + 2 * k, r + k, 0x000000, (unsigned)(15 - k) * 6);
}
static void tline(int x0, int y0, int x1, int y1, int t, uint32_t c) {
    int dx = x1 - x0, dy = y1 - y0, adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy, n = adx > ady ? adx : ady;
    int r = t / 2; if (r < 1) r = 1;
    if (n == 0) { aadisc(x0, y0, r, c, 255); return; }
    for (int i = 0; i <= n; i += (r > 2 ? r / 2 : 1)) { int px = x0 + dx * i / n, py = y0 + dy * i / n; if (t <= 2) { pset(px, py, c); pset(px + 1, py, c); pset(px, py + 1, c); } else aadisc(px, py, r, c, 255); }
    aadisc(x1, y1, r, c, 255);
}

/* glass = the blurred wallpaper behind a panel, tinted */
static const uint32_t *wallp, *blurp;
static void glass(int x, int y, int w, int h, int r, uint32_t tint, unsigned ta, unsigned a) {
    if (w <= 0 || h <= 0) return;
    if (r * 2 > w) r = w / 2; if (r * 2 > h) r = h / 2; if (r > MAXR) r = MAXR;
    for (int j = 0; j < h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        uint32_t *row = tgt + py * FW; const uint32_t *src = blurp + py * FW; int edge = j < r || j >= h - r;
        for (int i = 0; i < w; i++) {
            int px = x + i; if ((unsigned)px >= (unsigned)FW) continue;
            unsigned cv = (edge || i < r || i >= w - r) ? rcov(i, j, w, h, r) : 255;
            if (cv) bl(row + px, blend(src[px], tint, ta), a * cv / 255);
        }
    }
}

/* text */
static void emo_blit(int idx, int x, int y, int size) {           /* colour emoji, scaled (nearest) */
    const Img *im = EMOJI_IMG[idx];
    for (int j = 0; j < size; j++) { int py = y + j; if ((unsigned)py >= (unsigned)FH) continue; const unsigned char *srow = im->p + (j * im->h / size) * im->w * 4;
        for (int i = 0; i < size; i++) { int px = x + i; if ((unsigned)px >= (unsigned)FW) continue; const unsigned char *q = srow + (i * im->w / size) * 4; if (q[3]) bl(tgt + py * FW + px, ((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[2], q[3]); } }
}
static int ftext(int x, int y, const char *s, uint32_t c, const Font *f) {
    int x0 = x;
    for (; *s; s++) {
        unsigned ch = (unsigned char)*s;
        if (ch >= 0x80 && ch < 0x80 + NEMOJI_) { int sz = f->h * 85 / 100; emo_blit((int)(ch - 0x80), x + 1, y + (f->h - sz) / 2, sz); x += sz + 3; continue; }
        if (ch < 32 || ch > 126) ch = '?';
        const int *g = f->g[ch - 32]; int w = g[2];
        if (w) {
            const unsigned char *a = f->a + g[3]; int gx = x + g[1];
            for (int j = 0; j < f->h; j++) {
                int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
                uint32_t *row = tgt + py * FW; const unsigned char *ar = a + j * w;
                for (int i = 0; i < w; i++) { unsigned v = ar[i]; if (v) { int px = gx + i; if ((unsigned)px < (unsigned)FW) bl(row + px, c, v); } }
            }
        }
        x += g[0];
    }
    return x - x0;
}
static int ftw(const char *s, const Font *f) { int w = 0; for (; *s; s++) { unsigned ch = (unsigned char)*s; if (ch >= 0x80 && ch < 0x80 + NEMOJI_) { w += f->h * 85 / 100 + 3; continue; } if (ch < 32 || ch > 126) ch = '?'; w += f->g[ch - 32][0]; } return w; }
static void ftc(int cx, int y, const char *s, uint32_t c, const Font *f) { ftext(cx - ftw(s, f) / 2, y, s, c, f); }
static void ftr(int rx, int y, const char *s, uint32_t c, const Font *f) { ftext(rx - ftw(s, f), y, s, c, f); }

static void blit(const Img *im, int x, int y, unsigned alpha) {
    for (int j = 0; j < im->h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        const unsigned char *p = im->p + j * im->w * 4; uint32_t *row = tgt + py * FW;
        for (int i = 0; i < im->w; i++, p += 4) {
            unsigned a = p[3] * alpha / 255; if (!a) continue; int px = x + i; if ((unsigned)px >= (unsigned)FW) continue;
            bl(row + px, ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2], a);
        }
    }
}
static int inr(int px, int py, int x, int y, int w, int h) { return px >= x && py >= y && px < x + w && py < y + h; }
static int button(int x, int y, int w, int h, const char *label, int style) {
    int hov = inr(mx, my, x, y, w, h);
    uint32_t c = style == 1 ? ACC : style == 2 ? 0xEF4444 : 0x334155;
    rrect(x, y, w, h, h / 2, c, hov ? 255 : (style ? 230 : 200));
    if (!style) rstroke(x, y, w, h, h / 2, 0xFFFFFF, 30);
    ftc(x + w / 2, y + (h - F_UIB.h) / 2, label, style == 1 ? 0x06121A : C_TXT, &F_UIB);
    return 0;
}
static void num_str(uint32_t n, char *out) { char b[12]; int i = 0; if (!n) b[i++] = '0'; while (n) { b[i++] = (char)('0' + n % 10); n /= 10; } int j = 0; while (i) out[j++] = b[--i]; out[j] = 0; }
static void scat(char *d, const char *s) { while (*d) d++; while (*s) *d++ = *s++; *d = 0; }
static void scpy(char *d, const char *s, int max) { int i = 0; while (s[i] && i < max - 1) { d[i] = s[i]; i++; } d[i] = 0; }
static void two(char *d, int n) { d[0] = (char)('0' + n / 10 % 10); d[1] = (char)('0' + n % 10); d[2] = 0; }

/* PC speaker */
static int hda_ok; static void hda_tone(uint32_t hz); static void hda_stop(void);
static void beep_on(uint32_t hz) { if (hda_ok) { hda_tone(hz); return; } if (hz < 20) hz = 20; uint32_t d = 1193180 / hz; outb(0x43, 0xB6); outb(0x42, (uint8_t)(d & 0xFF)); outb(0x42, (uint8_t)(d >> 8)); outb(0x61, (uint8_t)(inb(0x61) | 3)); }
static void beep_off(void) { if (hda_ok) { hda_stop(); return; } outb(0x61, (uint8_t)(inb(0x61) & 0xFC)); }

/* wallpapers */
static int nwall = 4;
#define NWALL nwall
static const uint32_t *WALLS[5], *BLURS[5];
static const Img *WALL_THUMB[5] = { &IMG_THUMB0, &IMG_THUMB1, &IMG_THUMB2, &IMG_THUMB3, 0 };
static const char *const WALL_NAME[5] = { "Tenketsu", "Neon City", "Deep Space", "Aurora", "My picture" };
static int wall_idx;
static const uint32_t ACCENTS[6] = { 0x22D3EE, 0xA78BFA, 0xF472B6, 0xFB923C, 0x4ADE80, 0x60A5FA };
static int weather_ok; static char weather_line[64];
static int night_light, night_auto = 1, night_last = -1, dnd, cursor_big;
static void set_custom_wallpaper(const uint32_t *src, int sw, int sh, int sstride);
static void accent_from_wallpaper(void);
static uint32_t *ws_pix, *ws_blur;                       /* wallpaper scaled to a non-1024x768 screen */
static void set_wallpaper(int i) {
    if (i < 0 || i >= NWALL) return;
    wall_idx = i; wallp = WALLS[i]; blurp = BLURS[i];
    int sw = 1024, sh = 768;
    if (i == 4 || (FW == sw && FH == sh)) return;            /* built-in art is 1024x768; custom pictures are made at screen size */
    if (!ws_pix) { ws_pix = kmalloc((uint32_t)(FW * FH * 4)); ws_blur = kmalloc((uint32_t)(FW * FH * 4)); }
    for (int y = 0; y < FH; y++) { int sy = y * sh / FH; for (int x = 0; x < FW; x++) { int sx = x * sw / FW; ws_pix[y * FW + x] = WALLS[i][sy * sw + sx]; ws_blur[y * FW + x] = BLURS[i][sy * sw + sx]; } }
    wallp = ws_pix; blurp = ws_blur;
}

/* ================================================================== in-memory file system */
#define NFILE 32
#define FMAX 4096
typedef struct { char name[28]; char data[FMAX]; int len, used; } File;
static File FS[NFILE];
static int fs_find(const char *n) { for (int i = 0; i < NFILE; i++) if (FS[i].used && kstreq(FS[i].name, n)) return i; return -1; }
static int fs_create(const char *n) {
    int i = fs_find(n); if (i >= 0) return i;
    for (i = 0; i < NFILE; i++) if (!FS[i].used) { FS[i].used = 1; scpy(FS[i].name, n, 28); FS[i].len = 0; FS[i].data[0] = 0; return i; }
    return -1;
}
static void fs_write(int i, const char *s, int n) { if (i < 0) return; if (n > FMAX - 1) n = FMAX - 1; kmemcpy(FS[i].data, s, (uint32_t)n); FS[i].data[n] = 0; FS[i].len = n; }
static void fs_put(const char *n, const char *s) { fs_write(fs_create(n), s, (int)kstrlen(s)); }
static int fs_count(void) { int c = 0; for (int i = 0; i < NFILE; i++) c += FS[i].used; return c; }
static void fs_init(void) {
    fs_put("readme.txt", "Welcome to Tenketsu OS!\n\nEverything you see - the kernel, the drivers, the graphics,\nthe windows and these apps - was written from scratch.\nNo Linux. No Windows. No libc.\n\nTry: open the Terminal and type  help\n");
    fs_put("todo.txt", "- learn how an OS works\n- show Tenketsu OS to the world\n- beat the big labs\n");
    fs_put("ideas.txt", "Tenketsu OS ideas:\n* real disk driver\n* networking\n* USB keyboard + mouse\n");
}

/* ================================================================== apps */
enum { A_FILES, A_TERM, A_EDIT, A_CALC, A_PAINT, A_CLOCK, A_CAL, A_TASK, A_SET, A_STORE, A_ABOUT, A_SNAKE, A_MINES, A_PIANO, A_PHOTOS, A_2048, A_TTT, A_MUSIC, A_NOTES, A_PRIV, A_BROWSER, A_TODO, A_SHEETS, A_ASSIST, A_TIPS, A_SOL, A_CHESS, A_SUDOKU, A_DOCS, A_SLIDES, A_WEATHER, A_NEWS, A_SNIP, A_SEC, A_DISK, A_BACKUP, A_TIMER, NCORE };
#define NMAX 128
static int napp = NCORE;
#define NAPP napp
typedef struct { const char *name, *cmd, *desc; int cw, ch, store; } AppInfo;
typedef struct { const char *name, *cmd, *desc; int cw, ch, store; uint32_t c1, c2; const char *glyph;
                 void (*open)(void); void (*draw)(int, int, int, int); void (*mouse)(int, int, int);
                 void (*key)(char); void (*tick)(void); } ExtApp;
static const ExtApp *EXT[NMAX];                         /* plug-in apps (index >= NCORE) */
static AppInfo AI[NMAX] = {
    { "Files", "files", "Browse and manage your files", 560, 400, 0 },
    { "Terminal", "terminal", "The tsh command line", 0, 0, 0 },
    { "Text Editor", "editor", "Write notes and text files", 600, 420, 0 },
    { "Calculator", "calculator", "Everyday maths", 300, 430, 0 },
    { "Paint", "paint", "Draw with colours and brushes", 640, 440, 0 },
    { "Clock", "clock", "Clock and stopwatch", 380, 390, 0 },
    { "Calendar", "calendar", "Month view of your calendar", 420, 360, 0 },
    { "Task Manager", "tasks", "Running apps and performance", 480, 400, 0 },
    { "Settings", "settings", "Accent, wallpaper and user accounts", 540, 530, 0 },
    { "App Store", "store", "Get more apps for Tenketsu OS", 660, 560, 0 },
    { "About", "about", "About Tenketsu OS", 440, 400, 0 },
    { "Snake", "snake", "Classic Snake - with an AI autopilot", 456, 344, 1 },
    { "Minesweeper", "mines", "Clear the field without a boom", 336, 372, 1 },
    { "Piano", "piano", "Play music on the PC speaker", 560, 220, 1 },
    { "Photos", "photos", "View and set wallpapers", 600, 430, 1 },
    { "2048", "2048", "Slide and merge tiles to reach 2048", 400, 470, 1 },
    { "Tic-tac-toe", "tictactoe", "Play an AI that never loses", 360, 430, 1 },
    { "Music", "music", "Songs on the PC speaker", 440, 300, 1 },
    { "Sticky Notes", "notes", "Quick notes, saved to your files", 520, 400, 0 },
    { "Privacy Center", "privacy", "What Tenketsu OS can and cannot do", 520, 420, 0 },
    { "Browser", "browser", "Browse the web - our own network stack", 820, 560, 0 },
    { "To Do", "todo", "Lists for your day", 460, 440, 0 },
    { "Tenketsu Sheets", "sheets", "Spreadsheets with formulas", 660, 440, 0 },
    { "Assistant", "assistant", "Your offline helper", 520, 460, 0 },
    { "Tips", "tips", "Get to know Tenketsu OS", 520, 400, 0 },
    { "Solitaire", "solitaire", "The classic card game", 640, 470, 1 },
    { "Chess", "chess", "Play chess against the computer", 520, 470, 1 },
    { "Sudoku", "sudoku", "Number puzzles, three levels", 420, 480, 1 },
    { "Tenketsu Docs", "docs", "Write documents - Tenketsu Office", 700, 500, 0 },
    { "Tenketsu Slides", "slides", "Make presentations - Tenketsu Office", 760, 520, 0 },
    { "Weather", "weather", "Live weather from the internet", 520, 360, 0 },
    { "News", "news", "Today's news in the Browser", 400, 200, 0 },
    { "Snipping Tool", "snip", "Take screenshots", 660, 480, 0 },
    { "Security", "security", "Firewall, network and connection log", 560, 470, 0 },
    { "Disk Usage", "disk", "See what uses your storage", 520, 420, 0 },
    { "Backup", "backup", "Snapshots of your files", 520, 420, 0 },
    { "Timer & Alarms", "timer", "Timers, alarms and focus sessions", 440, 420, 0 },
};
typedef struct { int x, y, w, h, open, min, inst, max, sx, sy, sw, sh, vd; } Win;   /* vd = virtual desktop */
static int vd_cur;                                        /* the virtual desktop on screen (w11_vdesk.c) */
/* Windows 11 shell modules (each in its own file, included after shell_ui2.c). Hooks the core calls: */
static void snap_draw(void); static int snap_click(int x, int y); static void snap_drag(int a, int x, int y);
static int snap_release(int a, int x, int y); static int snap_shortcut(int sc);                       /* w11_snap.c */
static int vd_open; static void vd_draw(void); static int vd_click(int x, int y); static int vd_key(char c);
static int vd_shortcut(int sc); static void vd_toggle(void); static void vd_close(void);              /* w11_vdesk.c */
static void wg_draw(void); static int wg_click(int x, int y); static int wg_key(char c); static int wg_shortcut(int sc);
static void wg_close_all(void); static int wg_any_open(void);
static void wg_taskbar_draw(int x, int y, int w, int h); static int wg_taskbar_w(void); static void wg_taskbar_click(void); /* w11_widgets.c */
static Win W[NMAX];
static int Z[NMAX], NZ;
static int win_shown(int a) { return W[a].open && !W[a].min && W[a].vd == vd_cur; }
static int top_app(void) { for (int i = NZ - 1; i >= 0; i--) if (win_shown(Z[i])) return Z[i]; return -1; }


/* ---------------------------------------------------------------- app icons: built-in art, or generated for plug-in apps */
static void grad_rrect(int x, int y, int w, int h, int r, uint32_t c1, uint32_t c2, unsigned a) {
    if (r * 2 > w) r = w / 2; if (r * 2 > h) r = h / 2; if (r > MAXR) r = MAXR;
    for (int j = 0; j < h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        uint32_t c = blend(c1, c2, (uint32_t)(j * 255 / (h > 1 ? h - 1 : 1)));
        for (int i = 0; i < w; i++) { int px = x + i; if ((unsigned)px >= (unsigned)FW) continue; unsigned cv = rcov(i, j, w, h, r); if (cv) bl(tgt + py * FW + px, c, a * cv / 255); }
    }
}
static void aicon(int a, int kind, int x, int y, unsigned alpha) {   /* kind 0 = 22 px, 1 = 50 px, 2 = 72 px */
    if (a < NICON) { blit(kind == 0 ? ICON_T[a] : kind == 1 ? ICON_S[a] : ICON_L[a], x, y, alpha); return; }
    const ExtApp *e = EXT[a]; int s = kind == 0 ? 22 : kind == 1 ? 50 : 72;
    uint32_t c1 = e ? e->c1 : 0x64748B, c2 = e ? e->c2 : 0x334155;
    grad_rrect(x, y, s, s, s * 235 / 1000 + 1, c1, c2, alpha);
    shade(x + s / 6, y + 1, s - s / 3, s / 3, 0xFFFFFF, alpha / 10);
    rstroke(x, y, s, s, s * 235 / 1000 + 1, 0xFFFFFF, alpha / 5);
    const char *g = e && e->glyph ? e->glyph : "?";
    const Font *f = kind == 0 ? &F_SM : kind == 1 ? &F_TITLE : &F_MID;
    ftc(x + s / 2, y + (s - f->h) / 2, g, 0xFFFFFF, f);
}
#include "ui_fx.c"
#include "apps2.c"
#include "apps3.c"
#include "net.c"
#include "crypto.c"
#include "tls.c"
#include "disk.c"
#include "js.c"
#include "browser.c"
#include "apps4.c"
#include "apps5.c"
#include "apps6.c"
#include "extra.c"
#include "apps7.c"
#include "apps8.c"
#include "apps9.c"
#include "extA.c"
#include "extB.c"
#include "extC.c"
#include "extD.c"

/* ---------------------------------------------------------------- plug-in apps */
static void ext_register(const ExtApp *t, int n) {
    for (int i = 0; i < n && napp < NMAX; i++) {
        AI[napp].name = t[i].name; AI[napp].cmd = t[i].cmd; AI[napp].desc = t[i].desc;
        AI[napp].cw = t[i].cw; AI[napp].ch = t[i].ch; AI[napp].store = t[i].store; EXT[napp] = &t[i]; napp++;
    }
}
static const ExtApp EXT_EXTRA[] = {
    { "Contacts", "contacts", "Your address book", 520, 440, 0, 0x60A5FA, 0x1E40AF, "@", contacts_open, contacts_draw, contacts_mouse, contacts_key, contacts_tick },
    { "Converter", "convert", "Length, weight, temperature, data", 440, 420, 0, 0x34D399, 0x065F46, "<>", convert_open, convert_draw, convert_mouse, convert_key, convert_tick },
    { "Scientific", "scientific", "Scientific calculator", 360, 500, 0, 0xFB923C, 0x9A3412, "fx", calcsci_open, calcsci_draw, calcsci_mouse, calcsci_key, calcsci_tick },
    { "World Clock", "worldclock", "Time around the world", 520, 400, 0, 0x1F2937, 0x030712, "24", worldclock_open, worldclock_draw, worldclock_mouse, worldclock_key, worldclock_tick },
    { "Characters", "characters", "Symbols and text faces", 480, 420, 0, 0xF472B6, 0x9D174D, ":)", chars_open, chars_draw, chars_mouse, chars_key, chars_tick },
    { "Reader", "reader", "Read your documents", 600, 460, 0, 0xE2E8F0, 0x64748B, "Aa", reader_open, reader_draw, reader_mouse, reader_key, reader_tick },
    { "Wikipedia", "wikipedia", "Read Wikipedia articles", 640, 480, 0, 0xF8FAFC, 0x94A3B8, "W", wiki_open, wiki_draw, wiki_mouse, wiki_key, wiki_tick },
    { "Search", "search", "Search the web", 640, 480, 0, 0x22D3EE, 0x4F46E5, "?", search_open, search_draw, search_mouse, search_key, search_tick },
    { "News Reader", "headlines", "Today's headlines", 560, 480, 0, 0xF87171, 0x991B1B, "N", headlines_open, headlines_draw, headlines_mouse, headlines_key, headlines_tick },
    { "Dictionary", "dictionary", "Look up any word", 520, 440, 0, 0xA78BFA, 0x5B21B6, "Dd", dict_open, dict_draw, dict_mouse, dict_key, dict_tick },
    { "Network", "network", "Your connection, IP and speed", 520, 440, 0, 0x38BDF8, 0x0C4A6E, "IP", netinfo_open, netinfo_draw, netinfo_mouse, netinfo_key, netinfo_tick },
};

/* ---------------------------------------------------------------- Terminal */
#define TCOLS 74
#define TROWS 20
static char tbuf[TROWS][TCOLS];
static uint8_t tatt[TROWS][TCOLS];
static int tr, tc; static uint8_t tattr;
static char tlin[128]; static int tlen;
static void term_clear(void) { for (int r = 0; r < TROWS; r++) for (int c = 0; c < TCOLS; c++) { tbuf[r][c] = ' '; tatt[r][c] = 0; } tr = tc = 0; }
static void term_newline(void) {
    tc = 0;
    if (++tr >= TROWS) {
        for (int r = 1; r < TROWS; r++) for (int c = 0; c < TCOLS; c++) { tbuf[r - 1][c] = tbuf[r][c]; tatt[r - 1][c] = tatt[r][c]; }
        for (int c = 0; c < TCOLS; c++) { tbuf[TROWS - 1][c] = ' '; tatt[TROWS - 1][c] = 0; }
        tr = TROWS - 1;
    }
}
static void term_putc(char c) {
    if (c == '\n') { term_newline(); return; }
    if (c == '\b') { if (tc > 0) { tc--; tbuf[tr][tc] = ' '; } return; }
    tbuf[tr][tc] = c; tatt[tr][tc] = tattr;
    if (++tc >= TCOLS) term_newline();
}
static void term_prompt(void) { tattr = 1; puts("tenketsu"); tattr = 2; puts(" ~ "); tattr = 0; }
static int term_started;
static void term_open(void) {
    if (term_started) return;
    term_started = 1; term_clear();
    tattr = 1; puts("Tenketsu OS 0.3 Aurora"); tattr = 2; puts("   type help\n\n"); tattr = 0;
    term_prompt();
}
static int (*tsh_key_hook)(char);
static void tsh_line(char *line0);
static int tsh_meta(const char *l) { for (; *l; l++) if (*l == '|' || *l == '>' || *l == '$') return 1; return 0; }
static int term_fg_pid;
static char term_tq[128]; static int term_tqn;     /* keys typed while a program was running (type-ahead) */
static void term_stop_fg(void);
static int tty_key(char c);                              /* process.c: keyboard input for a program that reads it */
static void term_key(char c) {
    if (term_fg_pid && tty_key(c)) return;
    if (term_fg_pid) {                                   /* a program is running here: Ctrl+C stops it, other keys wait */
        if (c == 0x16) term_stop_fg(); else if (term_tqn < 128) term_tq[term_tqn++] = c;
        return;
    }
    if (tsh_key_hook && tsh_key_hook(c)) return;
    if (c == '\n') { tlin[tlen] = 0; term_newline(); if (tsh_meta(tlin)) tsh_line(tlin); else run_cmd(tlin); tlen = 0; if (!term_fg_pid) term_prompt(); }
    else if (c == '\b') { if (tlen) { tlen--; term_putc('\b'); } }
    else if (c >= ' ' && c < 127 && tlen < 120) { tlin[tlen++] = c; term_putc(c); }
}
static void term_replay(void) {                       /* feed the type-ahead keys in once the program has finished */
    char q[128]; int n = term_tqn; for (int i = 0; i < n; i++) q[i] = term_tq[i];
    term_tqn = 0;
    for (int i = 0; i < n; i++) term_key(q[i]);
}
static int mono_w(void) { return F_MONO.g['M' - 32][0]; }
static void term_draw(int x, int y, int w, int h) {
    rrect(x + 8, y + 6, w - 16, h - 14, 10, 0x070A12, 200);
    static const uint32_t col[3] = { 0xDCE3EE, 0x22D3EE, 0x64748B };
    int cw = mono_w(), lh = F_MONO.h;
    for (int r = 0; r < TROWS; r++) {
        char line[TCOLS + 1]; int any = 0;
        for (int c = 0; c < TCOLS; c++) if (tbuf[r][c] != ' ') any = 1;
        if (!any) continue;
        for (int c = 0; c < TCOLS; c++) {
            if (tbuf[r][c] == ' ') continue;
            line[0] = tbuf[r][c]; line[1] = 0;
            ftext(x + 18 + c * cw, y + 14 + r * lh, line, tatt[r][c] == 1 ? ACC : col[tatt[r][c] % 3], &F_MONO);
        }
    }
    (void)h;
    if ((ticks / 50) % 2 == 0) fill(x + 18 + tc * cw, y + 14 + tr * lh + lh - 3, cw, 2, ACC);
}

/* ---------------------------------------------------------------- Text Editor */
static char eb[FMAX]; static int elen, ecur, edirty, emsg_t; static char efile[28] = "untitled.txt";
static void edit_load(int fi) {
    if (fi >= 0) { scpy(efile, FS[fi].name, 28); kmemcpy(eb, FS[fi].data, (uint32_t)FS[fi].len + 1); elen = FS[fi].len; }
    else { scpy(efile, "untitled.txt", 28); elen = 0; eb[0] = 0; }
    ecur = elen; edirty = 0;
}
static void clip_set(const char *s);
static void notify(const char *t, const char *x);
static char eub[FMAX]; static int eulen, eucur, ehas_undo, esel; static uint32_t esnap_t;
static void edit_snap(void) { if (ticks - esnap_t > 100 || !ehas_undo) { kmemcpy(eub, eb, (uint32_t)elen + 1); eulen = elen; eucur = ecur; ehas_undo = 1; } esnap_t = ticks; }
static void edit_open(void) { }
static void edit_save(void) { fs_write(fs_create(efile), eb, elen); edirty = 0; emsg_t = (int)ticks; }
static void edit_key(char c) {
    if (c == K_CA) { esel = 1; return; }
    if (c == K_CS) { edit_save(); notify("Saved", efile); return; }
    if (c == K_CC || c == K_CX) {
        char t[128]; int k = 0;
        if (esel) { for (int i = 0; i < elen && k < 127; i++) t[k++] = eb[i]; }
        else { int ls = ecur; while (ls > 0 && eb[ls - 1] != 10) ls--; for (int i = ls; i < elen && eb[i] != 10 && k < 127; i++) t[k++] = eb[i]; }
        t[k] = 0; clip_set(t);
        if (c == K_CX && esel) { edit_snap(); elen = 0; ecur = 0; eb[0] = 0; edirty = 1; }
        notify(c == K_CC ? "Copied" : "Cut", esel ? "the whole text" : "the current line");
        esel = 0; return;
    }
    if (c == K_CZ) { if (ehas_undo) { static char tmp[FMAX]; int tl = elen, tc = ecur; kmemcpy(tmp, eb, (uint32_t)elen + 1); kmemcpy(eb, eub, (uint32_t)eulen + 1); elen = eulen; ecur = eucur; kmemcpy(eub, tmp, (uint32_t)tl + 1); eulen = tl; eucur = tc; edirty = 1; } return; }
    if (esel && ((c >= 32 && c < 127) || c == 8 || c == 10)) { edit_snap(); elen = 0; ecur = 0; eb[0] = 0; esel = 0; if (c == 8) return; }
    esel = 0;
    if (c == 8 || (c >= 32 && c < 127) || c == 10) edit_snap();
    if (c == K_LEFT) { if (ecur) ecur--; return; }
    if (c == K_RIGHT) { if (ecur < elen) ecur++; return; }
    if (c == K_UP || c == K_DOWN) {
        int ls = ecur; while (ls > 0 && eb[ls - 1] != '\n') ls--;
        int col = ecur - ls;
        if (c == K_UP) { if (!ls) return; int ps = ls - 1; while (ps > 0 && eb[ps - 1] != '\n') ps--; int pl = ls - 1 - ps; ecur = ps + (col < pl ? col : pl); }
        else { int ne = ecur; while (ne < elen && eb[ne] != '\n') ne++; if (ne >= elen) return; int ns = ne + 1, nl = 0; while (ns + nl < elen && eb[ns + nl] != '\n') nl++; ecur = ns + (col < nl ? col : nl); }
        return;
    }
    if (c == '\b') { if (!ecur) return; for (int i = ecur - 1; i < elen; i++) eb[i] = eb[i + 1]; elen--; ecur--; edirty = 1; return; }
    if (c == 27) return;
    if ((c >= ' ' && c < 127) || c == '\n' || c == '\t') {
        if (c == '\t') c = ' ';
        if (elen >= FMAX - 2) return;
        for (int i = elen; i >= ecur; i--) eb[i + 1] = eb[i];
        eb[ecur++] = c; elen++; edirty = 1;
    }
}
static void edit_draw(int x, int y, int w, int h) {
    rrect(x + 12, y + 8, w - 24, 38, 10, C_PANEL, 220);
    blit(ICON_T[A_EDIT], x + 22, y + 16, 255);
    char t[40]; scpy(t, efile, 28); if (edirty) scat(t, "  *");
    ftext(x + 52, y + 17, t, C_TXT, &F_UIB);
    if (emsg_t && ticks - (uint32_t)emsg_t < 200) ftext(x + 52 + ftw(t, &F_UIB) + 14, y + 17, "saved", 0x4ADE80, &F_UI);
    button(x + w - 104, y + 13, 80, 28, "Save", 1);
    button(x + w - 194, y + 13, 80, 28, "New", 0);
    int ex = x + 12, ey = y + 54, ew = w - 24, eh = h - 64;
    rrect(ex, ey, ew, eh, 10, esel ? blend(0xF8FAFC, ACC, 60) : 0xF8FAFC, 245);
    ftr(x + w - 206, y + 18, "Ctrl+A C X V Z S", C_FAINT, &F_SM);
    int cw = mono_w(), lh = F_MONO.h, cols = (ew - 28) / cw, rows = (eh - 20) / lh;
    int r = 0, c = 0, cx = -1, cy = -1;
    char one[2] = { 0, 0 };
    for (int i = 0; i <= elen && r < rows; i++) {
        if (i == ecur) { cx = c; cy = r; }
        if (i == elen) break;
        char ch = eb[i];
        if (ch == '\n') { r++; c = 0; continue; }
        if (c >= cols) { r++; c = 0; if (r >= rows) break; }
        one[0] = ch; ftext(ex + 14 + c * cw, ey + 10 + r * lh, one, 0x0F172A, &F_MONO); c++;
    }
    if (cx >= 0 && (ticks / 50) % 2 == 0) fill(ex + 14 + cx * cw, ey + 10 + cy * lh + 1, 2, lh - 2, ACC);
}
static void edit_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1) return;
    if (inr(lx, ly, w - 104, 13, 80, 28)) edit_save();
    else if (inr(lx, ly, w - 194, 13, 80, 28)) {
        char n[28] = "note"; char b[8]; int k = 1; do { scpy(n, "note", 28); num_str((uint32_t)k, b); scat(n, b); scat(n, ".txt"); k++; } while (fs_find(n) >= 0 && k < 99);
        scpy(efile, n, 28); elen = 0; eb[0] = 0; ecur = 0; edirty = 1;
    }
}

/* ---------------------------------------------------------------- Files */
static int fsel = -1; static uint32_t flast_t; static int flast_i = -1;
static void open_app(int a);
static void to_bin(int i) {                        /* delete = move to the Recycle Bin (".bin:" prefix) */
    if (i < 0 || !FS[i].used) return;
    char n[28]; scpy(n, ".bin:", 28); scat(n, FS[i].name); n[27] = 0;
    int old = fs_find(n); if (old >= 0) FS[old].used = 0;
    scpy(FS[i].name, n, 28);
}
static int fren; static char frbuf[28]; static int frn;
static void files_rename_start(void) { if (fsel < 0) return; fren = 1; scpy(frbuf, FS[fsel].name, 28); frn = (int)kstrlen(frbuf); }
static void files_key(char c) {
    if (!fren) return;
    if (c == 27) { fren = 0; return; }
    if (c == 10) { frbuf[frn] = 0; if (frn && fs_find(frbuf) < 0 && fsel >= 0) scpy(FS[fsel].name, frbuf, 28); fren = 0; return; }
    if (c == 8) { if (frn) frn--; frbuf[frn] = 0; return; }
    if (c > ' ' && c < 127 && c != '/' && frn < 26) { frbuf[frn++] = c; frbuf[frn] = 0; }
}
static void files_open(void) { fsel = -1; fren = 0; }
static void files_draw(int x, int y, int w, int h) {
    rrect(x + 12, y + 8, 150, h - 20, 12, C_PANEL, 200);
    ftext(x + 28, y + 22, "Places", C_FAINT, &F_SM);
    rrect(x + 20, y + 42, 134, 30, 8, ACC, 50); blit(ICON_T[A_FILES], x + 28, y + 46, 255); ftext(x + 58, y + 48, "Home", C_TXT, &F_UI);
    ftext(x + 58, y + 84, "Desktop", C_DIM, &F_UI); ftext(x + 58, y + 114, "Documents", C_DIM, &F_UI);
    char b[80]; num_str((uint32_t)fs_count(), b); scat(b, " files - "); scat(b, stor_status);
    ftext(x + 24, y + h - 60, "F2 rename  -  Ctrl+Shift+C copy name", C_FAINT, &F_SM);
    ftext(x + 24, y + h - 40, b, C_FAINT, &F_SM);
    int lx = x + 174, lw = w - 186;
    ftext(lx + 6, y + 14, "Home", C_TXT, &F_TITLE);
    button(x + w - 252, y + 12, 76, 28, "New", 1); button(x + w - 170, y + 12, 76, 28, "Open", 0); button(x + w - 88, y + 12, 76, 28, "Delete", 2);
    ftext(lx + 46, y + 56, "Name", C_FAINT, &F_SM); ftr(lx + lw - 12, y + 56, "Size", C_FAINT, &F_SM);
    int row = 0;
    for (int i = 0; i < NFILE; i++) if (FS[i].used && FS[i].name[0] != '.') {
        int ry = y + 76 + row * 34;
        if (ry + 34 > y + h - 8) break;
        if (i == fsel) rrect(lx, ry, lw, 32, 8, ACC, 70); else if (inr(mx, my, lx, ry, lw, 32)) rrect(lx, ry, lw, 32, 8, 0xFFFFFF, 18);
        blit(ICON_T[A_EDIT], lx + 10, ry + 5, 255);
        if (fren && i == fsel) { rrect(lx + 40, ry + 3, 260, 26, 6, 0x0B1220, 255); rstroke(lx + 40, ry + 3, 260, 26, 6, ACC, 255); ftext(lx + 46, ry + 7, frbuf, C_TXT, &F_UI); if ((ticks / 50) % 2 == 0) fill(lx + 47 + ftw(frbuf, &F_UI), ry + 8, 2, 16, ACC); }
        else ftext(lx + 46, ry + 7, FS[i].name, C_TXT, &F_UI);
        num_str((uint32_t)FS[i].len, b); scat(b, " B"); ftr(lx + lw - 12, ry + 7, b, C_DIM, &F_UI);
        row++;
    }
}
static void files_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1) return;
    if (inr(lx, ly, w - 252, 12, 76, 28)) { edit_load(-1); open_app(A_EDIT); { char n[28]; char b[8]; int k = 1; do { scpy(n, "note", 28); num_str((uint32_t)k, b); scat(n, b); scat(n, ".txt"); k++; } while (fs_find(n) >= 0 && k < 99); scpy(efile, n, 28); edirty = 1; } return; }
    if (inr(lx, ly, w - 170, 12, 76, 28)) { if (fsel >= 0) { edit_load(fsel); open_app(A_EDIT); } return; }
    if (inr(lx, ly, w - 88, 12, 76, 28)) { if (fsel >= 0) { to_bin(fsel); fsel = -1; notify("Moved to Recycle Bin", "Open Recycle Bin to restore it"); } return; }
    int row = 0;
    for (int i = 0; i < NFILE; i++) if (FS[i].used && FS[i].name[0] != '.') {
        if (inr(lx, ly, 174, 76 + row * 34, w - 186, 32)) {
            if (flast_i == i && ticks - flast_t < 45) { edit_load(i); open_app(A_EDIT); }
            fsel = i; flast_i = i; flast_t = ticks; return;
        }
        row++;
    }
    fsel = -1;
}

/* ---------------------------------------------------------------- Calculator (fixed point, 4 decimals) */
#define CS 10000LL
static long long cacc, cval; static char cop; static int cfresh = 1, cerr, cdot;
static char cexpr[40];
static void calc_fmt(long long v, char *o) {
    int neg = v < 0; unsigned long long u = (unsigned long long)(neg ? -v : v);
    unsigned long long ip = u / CS; unsigned fr = (unsigned)(u % CS);
    char b[24]; int i = 0; if (!ip) b[i++] = '0'; while (ip) { b[i++] = (char)('0' + ip % 10); ip /= 10; }
    int j = 0; if (neg) o[j++] = '-'; while (i) o[j++] = b[--i];
    if (fr) { o[j++] = '.'; char f[5]; for (int k = 3; k >= 0; k--) { f[k] = (char)('0' + fr % 10); fr /= 10; } int e = 3; while (e >= 0 && f[e] == '0') e--; for (int k = 0; k <= e; k++) o[j++] = f[k]; }
    o[j] = 0;
}
static long long calc_do(long long a, long long b, char op) {
    if (op == '+') return a + b; if (op == '-') return a - b;
    if (op == '*') return a * b / CS;
    if (op == '/') { if (!b) { cerr = 1; return 0; } return a * CS / b; }
    return b;
}
static void calc_open(void) { cacc = cval = 0; cop = 0; cfresh = 1; cerr = 0; cdot = 0; cexpr[0] = 0; }
static void calc_press(const char *k) {
    char c = k[0];
    if (cerr && c != 'C') return;
    if (c >= '0' && c <= '9') {
        if (cfresh) { cval = 0; cdot = 0; cfresh = 0; }
        int d = c - '0';
        if (!cdot) { if (cval < 100000000000LL) cval = cval * 10 + d * CS; }
        else if (cdot < 5) { long long p = CS; for (int i = 0; i < cdot; i++) p /= 10; cval += (cval < 0 ? -d : d) * p; cdot++; }
        return;
    }
    if (c == '.') { if (cfresh) { cval = 0; cfresh = 0; } if (!cdot) cdot = 1; return; }
    if (c == 'C') { calc_open(); return; }
    if (k[0] == '+' && k[1] == '/') { cval = -cval; return; }
    if (c == '%') { cval /= 100; return; }
    if (c == '=') {
        if (cop) { char a[24], b[24]; calc_fmt(cacc, a); calc_fmt(cval, b); scpy(cexpr, a, 40); char o[4] = { ' ', cop, ' ', 0 }; scat(cexpr, o); scat(cexpr, b); scat(cexpr, " ="); cval = calc_do(cacc, cval, cop); cop = 0; }
        cfresh = 1; return;
    }
    if (c == '+' || c == '-' || c == '*' || c == '/') {
        if (cop && !cfresh) cval = calc_do(cacc, cval, cop);
        cacc = cval; cop = c; cfresh = 1; { char a[24]; calc_fmt(cacc, a); scpy(cexpr, a, 40); char o[3] = { ' ', c, 0 }; scat(cexpr, o); }
    }
}
static const char *const CKEYS[20] = { "C", "+/-", "%", "/", "7", "8", "9", "*", "4", "5", "6", "-", "1", "2", "3", "+", "0", ".", "<", "=" };
static void calc_draw(int x, int y, int w, int h) {
    rrect(x + 14, y + 10, w - 28, 104, 14, 0x070A12, 170);
    ftr(x + w - 30, y + 24, cexpr, C_DIM, &F_UI);
    char v[32]; if (cerr) scpy(v, "Error", 32); else calc_fmt(cval, v);
    ftr(x + w - 30, y + 46, v, C_TXT, &F_CALC);
    int bw = (w - 28 - 3 * 10) / 4, bh = (h - 132 - 4 * 10) / 5;
    for (int i = 0; i < 20; i++) {
        int bx = x + 14 + (i % 4) * (bw + 10), by = y + 124 + (i / 4) * (bh + 10);
        int op = (i % 4 == 3), top = i < 3;
        uint32_t c = op ? 0xF59E0B : top ? 0x475569 : 0x1E293B;
        if (i == 19) c = ACC;
        rrect(bx, by, bw, bh, 14, c, inr(mx, my, bx, by, bw, bh) ? 255 : 225);
        const char *lab = CKEYS[i]; if (lab[0] == '*') lab = "x"; if (lab[0] == '<') lab = "DEL";
        ftc(bx + bw / 2, by + (bh - F_TITLE.h) / 2, lab, (i == 19) ? 0x06121A : 0xFFFFFF, &F_TITLE);
    }
}
static void calc_mouse(int lx, int ly, int kind, int w, int h) {
    if (kind != 1) return;
    int bw = (w - 28 - 3 * 10) / 4, bh = (h - 132 - 4 * 10) / 5;
    for (int i = 0; i < 20; i++) {
        int bx = 14 + (i % 4) * (bw + 10), by = 124 + (i / 4) * (bh + 10);
        if (inr(lx, ly, bx, by, bw, bh)) {
            if (CKEYS[i][0] == '<') { if (!cfresh) { cval = cval / 10 / CS * CS; } }
            else calc_press(CKEYS[i]);
            return;
        }
    }
}
static void calc_key(char c) {
    char k[2] = { c, 0 };
    if ((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' || c == '%') calc_press(k);
    else if (c == '\n' || c == '=') calc_press("=");
    else if (c == 'c' || c == 'C' || c == 27) calc_press("C");
    else if (c == '\b') { if (!cfresh) cval = cval / 10 / CS * CS; }
}

/* ---------------------------------------------------------------- Paint */
static uint32_t *canvas; static int CW, CH, pcol, psz = 1, plx = -1, ply = -1;
static const uint32_t PAL[10] = { 0x111111, 0xFFFFFF, 0xEF4444, 0xF97316, 0xFACC15, 0x22C55E, 0x22D3EE, 0x3B82F6, 0xA855F7, 0xEC4899 };
static const int BRUSH[3] = { 2, 5, 10 };
static void paint_open(void) {
    CW = AI[A_PAINT].cw - 24; CH = AI[A_PAINT].ch - 60;
    if (!canvas) { canvas = kmalloc((uint32_t)(CW * CH * 4)); for (int i = 0; i < CW * CH; i++) canvas[i] = 0xFFFFFF; }
}
static void paint_dot(int x, int y) {
    int r = BRUSH[psz];
    for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) if (dx * dx + dy * dy <= r * r) {
        int px = x + dx, py = y + dy; if (px >= 0 && py >= 0 && px < CW && py < CH) canvas[py * CW + px] = PAL[pcol]; }
}
static void paint_mouse(int lx, int ly, int kind) {
    if (kind == 3) { plx = -1; return; }
    if (ly < 48) {
        if (kind != 1) return;
        for (int i = 0; i < 10; i++) if (inr(lx, ly, 14 + i * 32, 10, 28, 28)) pcol = i;
        for (int i = 0; i < 3; i++) if (inr(lx, ly, 352 + i * 34, 10, 30, 28)) psz = i;
        if (inr(lx, ly, CW + 12 - 74, 10, 74, 28)) for (int i = 0; i < CW * CH; i++) canvas[i] = 0xFFFFFF;
        if (inr(lx, ly, CW + 12 - 196, 10, 114, 28)) set_custom_wallpaper(canvas, CW, CH, CW);
        return;
    }
    int x = lx - 12, y = ly - 52;
    if (kind == 1 || plx < 0) { paint_dot(x, y); plx = x; ply = y; return; }
    int dx = x - plx, dy = y - ply, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, n = ax > ay ? ax : ay;
    for (int i = 1; i <= n; i++) paint_dot(plx + dx * i / n, ply + dy * i / n);
    plx = x; ply = y;
}
static void paint_draw(int x, int y, int w, int h) {
    (void)w; (void)h;
    for (int i = 0; i < 10; i++) { aadisc(x + 28 + i * 32, y + 24, 12, PAL[i], 255); if (i == pcol) { rstroke(x + 13 + i * 32, y + 9, 30, 30, 15, ACC, 255); } else if (i == 1) rstroke(x + 16 + i * 32, y + 12, 24, 24, 12, 0x000000, 60); }
    for (int i = 0; i < 3; i++) { int bx = x + 352 + i * 34; rrect(bx, y + 10, 30, 28, 8, i == psz ? ACC : 0x334155, i == psz ? 120 : 200); aadisc(bx + 15, y + 24, BRUSH[i] / 2 + 2, 0xFFFFFF, 255); }
    button(x + CW + 12 - 74, y + 10, 74, 28, "Clear", 0);
    button(x + CW + 12 - 196, y + 10, 114, 28, "Wallpaper", 1);
    int cx = x + 12, cy = y + 52;
    for (int j = 0; j < CH; j++) { int py = cy + j; if ((unsigned)py >= (unsigned)FH) continue; int n = CW; if (cx + n > FW) n = FW - cx; if (cx >= 0 && n > 0) cpy32(tgt + py * FW + cx, canvas + j * CW, (uint32_t)n); }
    rstroke(cx - 1, cy - 1, CW + 2, CH + 2, 4, 0xFFFFFF, 40);
}

/* ---------------------------------------------------------------- Snake (+ AI autopilot) */
#define GW 24
#define GH 16
#define CELL 18
static int sx[GW * GH], sy[GW * GH], slen, sdir, sndir, fx, fy, alive, score, sbest, autop;
static uint32_t rng = 12345, slast;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void snake_food(void) { for (;;) { fx = (int)(rnd() % GW); fy = (int)(rnd() % GH); int ok = 1; for (int i = 0; i < slen; i++) if (sx[i] == fx && sy[i] == fy) ok = 0; if (ok) return; } }
static void snake_open(void) { rng ^= ticks * 2654435761u; slen = 4; sdir = sndir = 3; for (int i = 0; i < slen; i++) { sx[i] = 8 - i; sy[i] = GH / 2; } alive = 1; score = 0; snake_food(); }
static int snake_free(int x, int y, int upto) { if (x < 0 || y < 0 || x >= GW || y >= GH) return 0; for (int i = 0; i < upto; i++) if (sx[i] == x && sy[i] == y) return 0; return 1; }
static int snake_room(int x, int y) {
    static uint8_t seen[GW * GH]; static int qx[GW * GH], qy[GW * GH];
    static const int DX[4] = { 0, 0, -1, 1 }, DY[4] = { -1, 1, 0, 0 };
    for (int i = 0; i < GW * GH; i++) seen[i] = 0;
    for (int i = 0; i < slen - 1; i++) seen[sy[i] * GW + sx[i]] = 1;
    int hd = 0, t = 0, n = 0; qx[t] = x; qy[t] = y; t++; seen[y * GW + x] = 1;
    while (hd < t && n < 120) { int cx = qx[hd], cy = qy[hd]; hd++; n++;
        for (int d = 0; d < 4; d++) { int nx = cx + DX[d], ny = cy + DY[d]; if (nx >= 0 && ny >= 0 && nx < GW && ny < GH && !seen[ny * GW + nx]) { seen[ny * GW + nx] = 1; qx[t] = nx; qy[t] = ny; t++; } } }
    return n;
}
static void snake_ai(void) {
    static const int DX[4] = { 0, 0, -1, 1 }, DY[4] = { -1, 1, 0, 0 };
    int bd = -1, bs = -1000000;
    for (int d = 0; d < 4; d++) {
        if ((d == 0 && sdir == 1) || (d == 1 && sdir == 0) || (d == 2 && sdir == 3) || (d == 3 && sdir == 2)) continue;
        int nx = sx[0] + DX[d], ny = sy[0] + DY[d];
        if (!snake_free(nx, ny, slen - 1)) continue;
        int room = snake_room(nx, ny), dist = (nx > fx ? nx - fx : fx - nx) + (ny > fy ? ny - fy : fy - ny);
        int sc = (room >= slen + 2 ? 1000 : room * 5) - dist * 10;
        if (sc > bs) { bs = sc; bd = d; }
    }
    if (bd >= 0) sndir = bd;
}
static void snake_key(char c) {
    if (c == 'a' || c == 'A') { autop = !autop; return; }
    if (!alive) { if (c == ' ' || c == '\n') snake_open(); return; }
    if (c == K_UP && sdir != 1) sndir = 0; else if (c == K_DOWN && sdir != 0) sndir = 1;
    else if (c == K_LEFT && sdir != 3) sndir = 2; else if (c == K_RIGHT && sdir != 2) sndir = 3;
}
static void snake_step(void) {
    if (!alive) { if (autop) snake_open(); return; }
    if (autop) snake_ai();
    sdir = sndir;
    int nx = sx[0] + (sdir == 3) - (sdir == 2), ny = sy[0] + (sdir == 1) - (sdir == 0);
    if (!snake_free(nx, ny, slen - 1)) { alive = 0; if (score > sbest) sbest = score; return; }
    int grow = nx == fx && ny == fy;
    if (grow && slen < GW * GH) slen++;
    for (int i = slen - 1; i > 0; i--) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
    sx[0] = nx; sy[0] = ny;
    if (grow) { score += 10; snake_food(); }
}
static void snake_tick(void) { if (top_app() == A_SNAKE && ticks - slast >= 9) { slast = ticks; snake_step(); } }
static void snake_draw(int x, int y, int w, int h) {
    (void)h; char b[16];
    rrect(x + 12, y + 8, 110, 30, 15, C_PANEL, 230); ftext(x + 26, y + 14, "Score", C_DIM, &F_UI); num_str((uint32_t)score, b); ftext(x + 76, y + 14, b, C_TXT, &F_UIB);
    rrect(x + 130, y + 8, 100, 30, 15, C_PANEL, 230); ftext(x + 144, y + 14, "Best", C_DIM, &F_UI); num_str((uint32_t)sbest, b); ftext(x + 186, y + 14, b, C_TXT, &F_UIB);
    if (autop) { rrect(x + w - 182, y + 8, 170, 30, 15, ACC, 220); ftc(x + w - 97, y + 14, "AI autopilot ON", 0x06121A, &F_UIB); }
    else ftr(x + w - 16, y + 14, "arrows  -  A: AI plays", C_DIM, &F_SM);
    int gx = x + 12, gy = y + 46;
    rrect(gx - 2, gy - 2, GW * CELL + 4, GH * CELL + 4, 10, 0x0A0F1C, 235);
    aadisc(gx + fx * CELL + CELL / 2, gy + fy * CELL + CELL / 2, 7, 0xF43F5E, 255);
    aadisc(gx + fx * CELL + CELL / 2 - 2, gy + fy * CELL + CELL / 2 - 3, 2, 0xFFFFFF, 160);
    for (int i = slen - 1; i >= 0; i--) {
        uint32_t c = i ? blend(0x4ADE80, 0x15803D, (uint32_t)(i * 200 / slen)) : 0x86EFAC;
        rrect(gx + sx[i] * CELL + 1, gy + sy[i] * CELL + 1, CELL - 2, CELL - 2, 5, c, 255);
    }
    if (!alive) { shade(gx, gy, GW * CELL, GH * CELL, 0x000000, 140); ftc(gx + GW * CELL / 2, gy + GH * CELL / 2 - 34, "Game over", 0xFFFFFF, &F_TITLE); ftc(gx + GW * CELL / 2, gy + GH * CELL / 2 + 6, "press space to play again", C_TXT, &F_UI); }
    else if (top_app() != A_SNAKE) { shade(gx, gy, GW * CELL, GH * CELL, 0x000000, 110); ftc(gx + GW * CELL / 2, gy + GH * CELL / 2 - 10, "paused - click to play", C_TXT, &F_UI); }
}

/* ---------------------------------------------------------------- Task Manager */
static uint32_t frames, fps, fps_t, fps_hist[60];
static void close_app(int a);
static void task_draw(int x, int y, int w, int h) {
    (void)h; char b[48];
    static const char *const LAB[4] = { "CPU", "Memory", "Uptime", "Graphics" };
    for (int i = 0; i < 4; i++) {
        int cx = x + 12 + (i % 2) * ((w - 34) / 2 + 10), cy = y + 8 + (i / 2) * 62, cw = (w - 34) / 2;
        rrect(cx, cy, cw, 54, 12, C_PANEL, 230);
        ftext(cx + 14, cy + 8, LAB[i], C_DIM, &F_SM);
        if (i == 0) { scpy(b, cpu_name, 30); }
        else if (i == 1) { num_str(mem_total_kb / 1024, b); scat(b, " MB  -  "); char t[12]; num_str((heap - heap_start) / 1024, t); scat(b, t); scat(b, " KB used"); }
        else if (i == 2) { uint32_t s = ticks / 100; num_str(s / 60, b); scat(b, " min "); char t[12]; num_str(s % 60, t); scat(b, t); scat(b, " s"); }
        else { num_str(fps, b); scat(b, " frames / s"); }
        ftext(cx + 14, cy + 26, b, C_TXT, &F_UIB);
    }
    int gx = x + 12, gy = y + 136, gw = w - 24, gh = 70;
    rrect(gx, gy, gw, gh, 12, C_PANEL, 230);
    for (int i = 0; i < 60; i++) { int v = (int)fps_hist[i]; if (v > 60) v = 60; int bh = v * (gh - 16) / 60; int bx = gx + 10 + i * (gw - 20) / 60; rrect(bx, gy + gh - 8 - bh, (gw - 20) / 60 - 2, bh, 2, blend(0xA78BFA, ACC, (uint32_t)(i * 4)), 255); }
    ftext(x + 16, y + 216, "Running apps", C_TXT, &F_UIB);
    int row = 0;
    for (int a = 0; a < NAPP; a++) if (W[a].open) {
        int ry = y + 242 + row * 36; if (ry > y + h - 36) break;
        rrect(x + 12, ry, w - 24, 32, 8, 0xFFFFFF, 12);
        aicon(a, 0, x + 22, ry + 5, 255); ftext(x + 54, ry + 7, AI[a].name, C_TXT, &F_UI);
        if (W[a].min) ftext(x + 200, ry + 7, "minimised", C_FAINT, &F_SM);
        if (a != A_TASK) button(x + w - 104, ry + 3, 84, 26, "End task", 2);
        row++;
    }
}
static void task_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1) return;
    int row = 0;
    for (int a = 0; a < NAPP; a++) if (W[a].open) { int ry = 242 + row * 36; if (a != A_TASK && inr(lx, ly, w - 104, ry + 3, 84, 26)) { close_app(a); return; } row++; }
}

/* ---------------------------------------------------------------- Settings */
static int dock_mag = 1;
static int set_page;                                         /* 0 = look and feel, 1 = user accounts */
static void set_users_draw(int x, int y, int w, int h);
static void set_users_mouse(int lx, int ly, int kind, int w);
static void set_users_key(char c);
static void set_draw(int x, int y, int w, int h) {
    if (set_page) { set_users_draw(x, y, w, h); return; }
    (void)h;
    ftext(x + 18, y + 10, "Accent colour", C_TXT, &F_UIB);
    for (int i = 0; i < 6; i++) { int cx = x + 34 + i * 46, cy = y + 52; aadisc(cx, cy, 15, ACCENTS[i], 255); if (ACC == ACCENTS[i]) { rstroke(cx - 20, cy - 20, 40, 40, 20, 0xFFFFFF, 220); } }
    ftext(x + 18, y + 86, "Wallpaper", C_TXT, &F_UIB);
    for (int i = 0; i < NWALL; i++) {
        int tx = x + 18 + i * 128, ty = y + 112;
        blit(WALL_THUMB[i], tx, ty, 255);
        rstroke(tx - 3, ty - 3, 126, 96, 8, i == wall_idx ? ACC : 0xFFFFFF, i == wall_idx ? 255 : 40);
        ftext(tx, ty + 98, WALL_NAME[i], i == wall_idx ? C_TXT : C_DIM, &F_SM);
    }
    ftext(x + 18, y + 290, "Dock magnification", C_TXT, &F_UI);
    int sx0 = x + w - 76, sy0 = y + 288;
    rrect(sx0, sy0, 50, 26, 13, dock_mag ? ACC : 0x475569, 255); aadisc(dock_mag ? sx0 + 37 : sx0 + 13, sy0 + 13, 10, 0xFFFFFF, 255);
    static const char *const RL[3] = { "Night light (auto 7 pm - 6 am)", "Do not disturb", "Large mouse pointer" };
    int *RV[3] = { &night_light, &dnd, &cursor_big };
    for (int i = 0; i < 3; i++) { int ry = y + 326 + i * 36; ftext(x + 18, ry + 2, RL[i], C_TXT, &F_UI); rrect(sx0, ry, 50, 26, 13, *RV[i] ? ACC : 0x475569, 255); aadisc(*RV[i] ? sx0 + 37 : sx0 + 13, ry + 13, 10, 0xFFFFFF, 255); }
    button(x + 18, y + 436, 200, 28, "Match accent to wallpaper", 0);
    button(x + 228, y + 436, 130, 28, "Startup apps", 0);
    button(x + 368, y + 436, 150, 28, "Users", 1);
    y += 120;
    rrect(x + 12, y + 330, w - 24, 52, 12, C_PANEL, 220);
    blit(&IMG_LOGO40, x + 22, y + 334, 255);
    ftext(x + 72, y + 336, "Tenketsu OS 0.3 Aurora", C_TXT, &F_UIB);
    char b[48]; num_str(mem_total_kb / 1024, b); scat(b, " MB memory  -  1024 x 768  -  from scratch");
    ftext(x + 72, y + 356, b, C_DIM, &F_SM);
}
static void set_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1) return;
    if (set_page) { set_users_mouse(lx, ly, kind, w); return; }
    for (int i = 0; i < 6; i++) if (inr(lx, ly, 34 + i * 46 - 18, 52 - 18, 36, 36)) ACC = ACCENTS[i];
    for (int i = 0; i < NWALL; i++) if (inr(lx, ly, 18 + i * 128, 112, 120, 112)) set_wallpaper(i);
    if (inr(lx, ly, w - 76, 288, 50, 26)) dock_mag = !dock_mag;
    if (inr(lx, ly, w - 76, 326, 50, 26)) { night_light = !night_light; night_auto = 0; }
    if (inr(lx, ly, w - 76, 362, 50, 26)) dnd = !dnd;
    if (inr(lx, ly, w - 76, 398, 50, 26)) cursor_big = !cursor_big;
    if (inr(lx, ly, 18, 436, 200, 28)) accent_from_wallpaper();
    if (inr(lx, ly, 228, 436, 130, 28)) { for (int a = NCORE; a < NAPP; a++) if (kstreq(AI[a].cmd, "startup")) want_open = a; }
    if (inr(lx, ly, 368, 436, 150, 28)) set_page = 1;
}

/* ---------------------------------------------------------------- App Store */
static int inst_app = -1; static uint32_t inst_t;
#define SCOLS 3
static void store_card(int k, int w, int *cx, int *cy, int *cw) { *cw = (w - 44) / SCOLS; *cx = 12 + (k % SCOLS) * (*cw + 10); *cy = 86 + (k / SCOLS) * 120; }
static void store_draw(int x, int y, int w, int h) {
    (void)h;
    shade(x + 12, y + 8, w - 24, 66, ACC, 40);
    ftext(x + 28, y + 14, "App Store", C_TXT, &F_TITLE);
    ftext(x + 28, y + 46, "Apps made for Tenketsu OS. Free, offline, instant.", C_DIM, &F_UI);
    int k = 0;
    for (int a = 0; a < NAPP; a++) if (AI[a].store) {
        int cx, cy, cw; store_card(k, w, &cx, &cy, &cw); cx += x; cy += y;
        rrect(cx, cy, cw, 110, 14, C_PANEL, 235); rstroke(cx, cy, cw, 110, 14, 0xFFFFFF, 25);
        aicon(a, 1, cx + 12, cy + 12, 255);
        ftext(cx + 72, cy + 16, AI[a].name, C_TXT, &F_UIB);
        ftext(cx + 72, cy + 38, "Tenketsu Systems", C_FAINT, &F_SM);
        if (inst_app == a) {
            uint32_t p = (ticks - inst_t) * 100 / 150; if (p > 100) p = 100;
            rrect(cx + 12, cy + 82, cw - 24, 8, 4, 0x334155, 255); rrect(cx + 12, cy + 82, (int)((uint32_t)(cw - 24) * p / 100), 8, 4, ACC, 255);
            ftext(cx + 12, cy + 64, "Installing...", C_DIM, &F_SM);
        } else if (W[a].inst) { button(cx + 12, cy + 74, 64, 26, "Open", 1); button(cx + 82, cy + 74, 76, 26, "Remove", 0); }
        else button(cx + 12, cy + 74, 64, 26, "Get", 1);
        k++;
    }
}
static void store_tick(void) { if (inst_app >= 0 && ticks - inst_t >= 150) { W[inst_app].inst = 1; inst_app = -1; } }
static void store_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1 || inst_app >= 0) return;
    int k = 0;
    for (int a = 0; a < NAPP; a++) if (AI[a].store) {
        int cx, cy, cw; store_card(k, w, &cx, &cy, &cw);
        if (W[a].inst) { if (inr(lx, ly, cx + 12, cy + 74, 64, 26)) { open_app(a); return; } if (inr(lx, ly, cx + 82, cy + 74, 76, 26)) { close_app(a); W[a].inst = 0; return; } }
        else if (inr(lx, ly, cx + 12, cy + 74, 64, 26)) { inst_app = a; inst_t = ticks; return; }
        k++;
    }
}

/* ---------------------------------------------------------------- About */
static void about_draw(int x, int y, int w, int h) {
    (void)h;
    blit(&IMG_LOGO120, x + w / 2 - 66, y + 8, 255);
    ftc(x + w / 2, y + 148, "Tenketsu OS", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 182, "Version 0.3  -  Aurora", ACC, &F_UI);
    ftc(x + w / 2, y + 216, "Kernel, drivers, graphics, window manager,", C_TXT, &F_UI);
    ftc(x + w / 2, y + 236, "file system and apps - written from scratch.", C_TXT, &F_UI);
    ftc(x + w / 2, y + 256, "No Linux. No Windows. No libc.", C_DIM, &F_UI);
    ftc(x + w / 2, y + 296, "Built by Tenketsu Systems", C_DIM, &F_SM);
    ftc(x + w / 2, y + 316, FONT_CREDIT, C_FAINT, &F_SM);
}

/* ================================================================== app dispatch */
static void app_open_cb(int a) {
    if (a >= NCORE) { if (EXT[a] && EXT[a]->open) EXT[a]->open(); return; }

    switch (a) {
    case A_TERM: term_open(); break; case A_EDIT: edit_open(); break; case A_FILES: files_open(); break;
    case A_SET: set_page = 0; break;
    case A_CALC: calc_open(); break; case A_PAINT: paint_open(); break; case A_SNAKE: snake_open(); break;
    case A_CLOCK: clock_open(); break; case A_CAL: cal_open(); break; case A_MINES: mines_open(); break;
    case A_PIANO: piano_open(); break; case A_PHOTOS: photos_open(); break;
    case A_2048: g2048_open(); break; case A_TTT: ttt_open(); break; case A_MUSIC: music_open(); break; case A_NOTES: notes_open(); break; case A_PRIV: privacy_open(); break; case A_BROWSER: browser_open(); break; case A_TODO: todo_open(); break; case A_SHEETS: sheets_open(); break; case A_ASSIST: assist_open(); break; case A_TIPS: tips_open(); break; case A_SOL: sol_open(); break; case A_CHESS: chess_open(); break; case A_SUDOKU: sudoku_open(); break; case A_DOCS: docs_open(); break; case A_SLIDES: slides_open(); break; case A_WEATHER: weather_open(); break; case A_SNIP: snip_open(); break; case A_DISK: disk_open(); break; case A_BACKUP: backup_open(); break; case A_TIMER: timer_open(); break; default: break;
    }
}
static void app_draw(int a, int x, int y, int w, int h) {
    if (a >= NCORE) { if (EXT[a] && EXT[a]->draw) EXT[a]->draw(x, y, w, h); return; }

    switch (a) {
    case A_TERM: term_draw(x, y, w, h); break; case A_EDIT: edit_draw(x, y, w, h); break; case A_FILES: files_draw(x, y, w, h); break;
    case A_CALC: calc_draw(x, y, w, h); break; case A_PAINT: paint_draw(x, y, w, h); break; case A_SNAKE: snake_draw(x, y, w, h); break;
    case A_TASK: task_draw(x, y, w, h); break; case A_SET: set_draw(x, y, w, h); break; case A_STORE: store_draw(x, y, w, h); break;
    case A_ABOUT: about_draw(x, y, w, h); break;
    case A_CLOCK: clock_draw(x, y, w, h); break; case A_CAL: cal_draw(x, y, w, h); break; case A_MINES: mines_draw(x, y, w, h); break;
    case A_PIANO: piano_draw(x, y, w, h); break; case A_PHOTOS: photos_draw(x, y, w, h); break;
    case A_2048: g2048_draw(x, y, w, h); break; case A_TTT: ttt_draw(x, y, w, h); break; case A_MUSIC: music_draw(x, y, w, h); break; case A_NOTES: notes_draw(x, y, w, h); break; case A_PRIV: privacy_draw(x, y, w, h); break; case A_BROWSER: browser_draw(x, y, w, h); break; case A_TODO: todo_draw(x, y, w, h); break; case A_SHEETS: sheets_draw(x, y, w, h); break; case A_ASSIST: assist_draw(x, y, w, h); break; case A_TIPS: tips_draw(x, y, w, h); break; case A_SOL: sol_draw(x, y, w, h); break; case A_CHESS: chess_draw(x, y, w, h); break; case A_SUDOKU: sudoku_draw(x, y, w, h); break; case A_DOCS: docs_draw(x, y, w, h); break; case A_SLIDES: slides_draw(x, y, w, h); break; case A_WEATHER: weather_draw(x, y, w, h); break; case A_SNIP: snip_draw(x, y, w, h); break; case A_SEC: security_draw(x, y, w, h); break; case A_DISK: disk_draw(x, y, w, h); break; case A_BACKUP: backup_draw(x, y, w, h); break; case A_TIMER: timer_draw(x, y, w, h); break; default: break;
    }
}
static void app_mouse(int a, int lx, int ly, int kind, int w, int h) {
    if (a >= NCORE) { if (EXT[a] && EXT[a]->mouse) EXT[a]->mouse(lx, ly, kind); return; }

    switch (a) {
    case A_EDIT: edit_mouse(lx, ly, kind, w); break; case A_FILES: files_mouse(lx, ly, kind, w); break;
    case A_CALC: calc_mouse(lx, ly, kind, w, h); break; case A_PAINT: paint_mouse(lx, ly, kind); break;
    case A_TASK: task_mouse(lx, ly, kind, w); break; case A_SET: set_mouse(lx, ly, kind, w); break; case A_STORE: store_mouse(lx, ly, kind, w); break;
    case A_CLOCK: clock_mouse(lx, ly, kind); break; case A_CAL: cal_mouse(lx, ly, kind); break; case A_MINES: mines_mouse(lx, ly, kind); break;
    case A_PIANO: piano_mouse(lx, ly, kind); break; case A_PHOTOS: photos_mouse(lx, ly, kind); break;
    case A_2048: g2048_mouse(lx, ly, kind); break; case A_TTT: ttt_mouse(lx, ly, kind); break; case A_MUSIC: music_mouse(lx, ly, kind); break; case A_NOTES: notes_mouse(lx, ly, kind); break; case A_PRIV: privacy_mouse(lx, ly, kind); break; case A_BROWSER: browser_mouse(lx, ly, kind, w, h); break; case A_TODO: todo_mouse(lx, ly, kind); break; case A_SHEETS: sheets_mouse(lx, ly, kind); break; case A_ASSIST: assist_mouse(lx, ly, kind); break; case A_TIPS: tips_mouse(lx, ly, kind); break; case A_SOL: sol_mouse(lx, ly, kind); break; case A_CHESS: chess_mouse(lx, ly, kind); break; case A_SUDOKU: sudoku_mouse(lx, ly, kind); break; case A_DOCS: docs_mouse(lx, ly, kind); break; case A_SLIDES: slides_mouse(lx, ly, kind); break; case A_WEATHER: weather_mouse(lx, ly, kind, w); break; case A_SNIP: snip_mouse(lx, ly, kind, w, h); break; case A_SEC: security_mouse(lx, ly, kind, w); break; case A_DISK: disk_mouse(lx, ly, kind); break; case A_BACKUP: backup_mouse(lx, ly, kind); break; case A_TIMER: timer_mouse(lx, ly, kind); break; default: break;
    }
}
static void app_key(int a, char c) {
    if (a >= NCORE) { if (EXT[a] && EXT[a]->key) EXT[a]->key(c); return; }

    switch (a) {
    case A_TERM: term_key(c); break; case A_SET: set_users_key(c); break; case A_FILES: files_key(c); break; case A_EDIT: edit_key(c); break; case A_CALC: calc_key(c); break; case A_SNAKE: snake_key(c); break;
    case A_CLOCK: clock_key(c); break; case A_CAL: cal_key(c); break; case A_MINES: mines_key(c); break;
    case A_PIANO: piano_key(c); break; case A_PHOTOS: photos_key(c); break;
    case A_2048: g2048_key(c); break; case A_TTT: ttt_key(c); break; case A_MUSIC: music_key(c); break; case A_NOTES: notes_key(c); break; case A_PRIV: privacy_key(c); break; case A_BROWSER: browser_key(c); break; case A_TODO: todo_key(c); break; case A_SHEETS: sheets_key(c); break; case A_ASSIST: assist_key(c); break; case A_TIPS: tips_key(c); break; case A_SOL: sol_key(c); break; case A_CHESS: chess_key(c); break; case A_SUDOKU: sudoku_key(c); break; case A_DOCS: docs_key(c); break; case A_SLIDES: slides_key(c); break; case A_WEATHER: weather_key(c); break; case A_DISK: disk_key(c); break; case A_BACKUP: backup_key(c); break; case A_TIMER: timer_key(c); break; default: break;
    }
}
static void app_tick(int a) {
    if (a >= NCORE) { if (EXT[a] && EXT[a]->tick) EXT[a]->tick(); return; }

    switch (a) {
    case A_SNAKE: snake_tick(); break; case A_STORE: store_tick(); break;
    case A_CLOCK: clock_tick(); break; case A_CAL: cal_tick(); break; case A_MINES: mines_tick(); break;
    case A_PIANO: piano_tick(); break; case A_PHOTOS: photos_tick(); break;
    case A_2048: g2048_tick(); break; case A_TTT: ttt_tick(); break; case A_MUSIC: music_tick(); break; case A_NOTES: notes_tick(); break; case A_PRIV: privacy_tick(); break; case A_TODO: todo_tick(); break; case A_SHEETS: sheets_tick(); break; case A_ASSIST: assist_tick(); break; case A_TIPS: tips_tick(); break; case A_SOL: sol_tick(); break; case A_CHESS: chess_tick(); break; case A_SUDOKU: sudoku_tick(); break; case A_DOCS: docs_tick(); break; case A_SLIDES: slides_tick(); break; case A_DISK: disk_tick(); break; case A_BACKUP: backup_tick(); break; case A_TIMER: timer_tick(); break; default: break;
    }
}

/* ================================================================== window manager */
static void raise_app(int a) { int k = -1; for (int i = 0; i < NZ; i++) if (Z[i] == a) k = i; if (k < 0) return; for (int i = k; i < NZ - 1; i++) Z[i] = Z[i + 1]; Z[NZ - 1] = a; W[a].min = 0; }
static void win_geometry(int a) {
    int cw = AI[a].cw, ch = AI[a].ch;
    if (a == A_TERM) { cw = TCOLS * mono_w() + 40; ch = TROWS * F_MONO.h + 34; }
    W[a].w = cw + 2; W[a].h = ch + TITLEH + 2;
    W[a].x = (FW - W[a].w) / 2 + ((a * 37) % 160) - 80; W[a].y = 44 + ((a * 23) % 70);
    if (W[a].x < 8) W[a].x = 8; if (W[a].y + W[a].h > FH - TBH - 8) W[a].y = 38;
}
static void open_app(int a) {
    if (a < 0 || a >= NAPP) return;
    if (a == A_NEWS) { open_app(A_BROWSER); browser_open(); b_navigate("68k.news", 1); return; }
    if (AI[a].store && !W[a].inst) { a = A_STORE; }
    if (W[a].open) { raise_app(a); return; }
    if (!W[a].w) win_geometry(a);
    W[a].open = 1; W[a].min = 0; W[a].vd = vd_cur; Z[NZ++] = a; app_open_cb(a);
    fx_window_open(W[a].x, W[a].y, W[a].w, W[a].h);
}
static void close_app(int a) {
    if (!W[a].open) return;
    W[a].open = 0; W[a].min = 0; int k = 0; for (int i = 0; i < NZ; i++) if (Z[i] != a) Z[k++] = Z[i]; NZ = k;
    if (a == A_PIANO || a == A_MUSIC) beep_off();
}
static int resizable(int a) {
    if (a == A_BROWSER || a == A_EDIT || a == A_FILES || a == A_TASK) return 1;
    if (a >= NCORE) { const char *c = AI[a].cmd; return kstreq(c, "wikipedia") || kstreq(c, "reader") || kstreq(c, "search") || kstreq(c, "headlines") || kstreq(c, "dictionary"); }
    return 0;
}
static void toggle_max(int a) {
    Win *w = &W[a];
    if (!resizable(a)) { w->x = (FW - w->w) / 2; w->y = TOPH + (FH - TOPH - TBH - 8 - w->h) / 2; if (w->y < TOPH + 4) w->y = TOPH + 4; return; }
    if (!w->max) { w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h; w->x = 0; w->y = TOPH; w->w = FW; w->h = FH - TOPH - TBH; w->max = 1; }
    else { w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh; w->max = 0; }
}
/* Windows 11 style frame: icon + title on the left, minimise / maximise / close on the right */
#define CAPW 46
static int cap_hit(const Win *w, int x, int y) {              /* 0 = close, 1 = minimise, 2 = maximise, -1 = none */
    if (y < w->y || y >= w->y + TITLEH - 6) return -1;
    int r = w->x + w->w - x;
    if (r <= 0) return -1; if (r <= CAPW) return 0; if (r <= CAPW * 2) return 2; if (r <= CAPW * 3) return 1;
    return -1;
}
static void draw_window(int a) {
    Win *w = &W[a]; int x = w->x, y = w->y, ww = w->w, hh = w->h, f = top_app() == a, rad = w->max ? 0 : 9;
    if (!w->max) shadow(x, y, ww, hh, 12);
    glass(x, y, ww, hh, rad, 0x1B1D22, 232, 255);
    rstroke(x, y, ww, hh, rad, f ? ACC : 0xFFFFFF, f ? 90 : 30);
    aicon(a, 0, x + 12, y + (TITLEH - 22) / 2, f ? 255 : 150);
    ftext(x + 44, y + (TITLEH - F_UI.h) / 2, AI[a].name, f ? C_TXT : C_DIM, &F_UI);
    int hv = cap_hit(w, mx, my), by = y + (TITLEH - 8) / 2;
    for (int k = 0; k < 3; k++) {                              /* k: 0 close, 1 maximise, 2 minimise (right to left) */
        int bx = x + ww - CAPW * (k + 1), cx = bx + CAPW / 2, kind = k == 0 ? 0 : (k == 1 ? 2 : 1);
        if (hv == kind) { if (kind == 0) fill(bx, y + 1, CAPW - (k == 0 ? rad / 2 : 0), TITLEH - 7, 0xC42B1C); else shade(bx, y + 1, CAPW, TITLEH - 7, 0xFFFFFF, 26); }
        uint32_t ic = (hv == kind && kind == 0) ? 0xFFFFFF : (f ? C_TXT : C_DIM);
        if (kind == 0) { tline(cx - 5, by - 1, cx + 5, by + 9, 1, ic); tline(cx - 5, by + 9, cx + 5, by - 1, 1, ic); }
        else if (kind == 1) fill(cx - 5, by + 4, 11, 1, ic);
        else if (w->max) { rstroke(cx - 3, by - 1, 8, 8, 2, ic, 255); fill(cx - 5, by + 2, 8, 8, 0x1B1D22); rstroke(cx - 5, by + 1, 8, 8, 2, ic, 255); }
        else rstroke(cx - 5, by - 1, 10, 10, 2, ic, 255);
    }
    app_draw(a, x + 1, y + TITLEH + 1, ww - 2, hh - TITLEH - 2);
    if (resizable(a) && !w->max) for (int k = 0; k < 3; k++) tline(x + ww - 6 - k * 5, y + hh - 4, x + ww - 4, y + hh - 6 - k * 5, 1, 0x6B7280);
}

/* ================================================================== shell UI: top bar, dock, launcher, lock screen, toast */
static const char *const WDAY[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const MONTH[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static int weekday(int y, int m, int d) { static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }; if (m < 3) y -= 1; return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7; }
static int ch_, cm_, cs_, cd_, cmo_, cy_;
static void clock_str(char *b) { two(b, ch_); b[2] = ':'; two(b + 3, cm_); }
static void date_str(char *b, int full) {
    b[0] = 0; const char *wd = WDAY[weekday(cy_, cmo_, cd_)];
    if (full) { scat(b, wd); scat(b, ", "); } else { char s[4] = { wd[0], wd[1], wd[2], 0 }; scat(b, s); scat(b, " "); }
    char n[8]; num_str((uint32_t)cd_, n); scat(b, n); scat(b, " ");
    if (full) scat(b, MONTH[(cmo_ - 1) % 12]); else { char s[4] = { MONTH[(cmo_ - 1) % 12][0], MONTH[(cmo_ - 1) % 12][1], MONTH[(cmo_ - 1) % 12][2], 0 }; scat(b, s); }
}

static int launcher, lsel; static char lq[24]; static int lqn;
static int locked = 1, unlocking; static uint32_t unlock_t, toast_t;

/* ================================================================== shell plumbing: clipboard, notifications, power, wallpaper, shortcuts */
#define NEMOJI NEMOJI_
static int alttab, alttab_sel, ss_on;
static char clip_hist[8][128]; static int clip_n;
static char notif_title[16][48], notif_text[16][96]; static uint32_t notif_t[16]; static int notif_n;
static int startup_apps[8]; static int n_startup;
static void launcher_key(char c);
static void unlock(void);
static void ux_lock_widgets(int off_y);
static int shk_dir, shk_n, shk_lastx; static uint32_t shk_t;
static void emoji_draw(int idx, int x, int y, int size) { if (idx >= 0 && idx < NEMOJI_) emo_blit(idx, x, y, size); }
static void clip_set(const char *s) {
    for (int i = 7; i > 0; i--) scpy(clip_hist[i], clip_hist[i - 1], 128);
    scpy(clip_hist[0], s, 128); if (clip_n < 8) clip_n++;
}
static void paste_text(const char *s) { int a = top_app(); for (; *s; s++) { if (launcher) launcher_key(*s); else if (a >= 0) app_key(a, *s); } }
static void notify(const char *t, const char *x) {
    for (int i = 15; i > 0; i--) { scpy(notif_title[i], notif_title[i - 1], 48); scpy(notif_text[i], notif_text[i - 1], 96); notif_t[i] = notif_t[i - 1]; }
    scpy(notif_title[0], t, 48); scpy(notif_text[0], x, 96); notif_t[0] = ticks; if (notif_n < 16) notif_n++;
    if (!dnd) { toast_t = ticks; fx_notify_sound(); }
}
static void net_off(void) { if (net_found && net_up) { net_card_off(); net_up = 0; net_log("network turned off", ""); } }
static void lock_now(void) { locked = 1; unlocking = 0; launcher = 0; }
static void acpi_poweroff(void); static void acpi_reset(void);
static void do_restart(void) { acpi_reset(); uint8_t g = 0x02; while (g & 0x02) g = inb(0x64); outb(0x64, 0xFE); }
static void do_shutdown(void) {
    for (int i = 0; i <= 20; i++) { fx_shutdown_frame(i, 20); flip(); sleep_ms(40); }
    acpi_poweroff();                                                       /* real ACPI power off */
    outw(0x604, 0x2000); outw(0xB004, 0x2000); outw(0x4004, 0x3400);       /* QEMU / Bochs / VirtualBox power off */
    tgt = bb; set32(bb, 0, (uint32_t)(FW * FH)); ftc(FW / 2, FH / 2 - 10, "It's now safe to turn off your computer.", 0xE2E8F0, &F_MID); flip();
    for (;;) __asm__ volatile("cli; hlt");
}
static int desk_saved[NMAX], desk_hidden;
static void show_desktop(void) {
    if (!desk_hidden) { for (int a = 0; a < NAPP; a++) { desk_saved[a] = W[a].open && !W[a].min; if (desk_saved[a]) W[a].min = 1; } desk_hidden = 1; }
    else { for (int a = 0; a < NAPP; a++) if (desk_saved[a] && W[a].open) W[a].min = 0; desk_hidden = 0; }
}
/* a picture as wallpaper: scaled to the screen, blurred copy for the glass */
static uint32_t *cw_pix, *cw_blur; static unsigned char *cw_thumb; static Img cw_img; static int cw_quiet;
static void box_blur_pass(const uint32_t *src, uint32_t *dst, int n, int stride, int count, int step, int r) {
    for (int line = 0; line < count; line++) {
        const uint32_t *s0 = src + line * stride; uint32_t *d0 = dst + line * stride;
        uint32_t sr = 0, sg = 0, sb = 0; int win = 0;
        for (int i = -r; i < n; i++) {
            int add = i + r, rem = i - r - 1;
            if (add < n) { uint32_t p = s0[add * step]; sr += (p >> 16) & 255; sg += (p >> 8) & 255; sb += p & 255; win++; }
            if (rem >= 0) { uint32_t p = s0[rem * step]; sr -= (p >> 16) & 255; sg -= (p >> 8) & 255; sb -= p & 255; win--; }
            if (i >= 0) d0[i * step] = ((sr / (uint32_t)win) << 16) | ((sg / (uint32_t)win) << 8) | (sb / (uint32_t)win);
        }
    }
}
static void set_custom_wallpaper(const uint32_t *src, int sw, int sh, int sstride) {
    if (!cw_pix) { cw_pix = kmalloc((uint32_t)(FW * FH * 4)); cw_blur = kmalloc((uint32_t)(FW * FH * 4)); cw_thumb = kmalloc(120 * 90 * 4); }
    for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) cw_pix[y * FW + x] = src[(y * sh / FH) * sstride + x * sw / FW];
    for (int k = 0; k < 2; k++) {                                   /* two box-blur passes each way ~ a soft Gaussian */
        box_blur_pass(k ? cw_blur : cw_pix, cw_blur, FW, FW, FH, 1, 14);
        box_blur_pass(cw_blur, cw_blur, FH, 1, FW, FW, 14);
    }
    for (int j = 0; j < 90; j++) for (int i = 0; i < 120; i++) { uint32_t p = cw_pix[(j * FH / 90) * FW + i * FW / 120]; unsigned char *q = cw_thumb + (j * 120 + i) * 4; q[0] = (unsigned char)(p >> 16); q[1] = (unsigned char)(p >> 8); q[2] = (unsigned char)p; q[3] = 255; }
    cw_img.w = 120; cw_img.h = 90; cw_img.p = cw_thumb;
    WALLS[4] = cw_pix; BLURS[4] = cw_blur; WALL_THUMB[4] = &cw_img; nwall = 5; set_wallpaper(4);
    if (!cw_quiet) notify("Wallpaper changed", "Your picture is now the desktop background");
}
/* "Bloom": the default wallpaper, drawn at start-up at the screen's own size - a deep blue field
 * with soft overlapping petals of light, so it is sharp on any resolution. Integer maths only. */
static void bloom_wallpaper(void) {
    uint32_t *b = kmalloc((uint32_t)(FW * FH * 4)); if (!b) return;
    for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) {               /* background: navy -> near black */
        int t = (y * 255) / FH, u = (x * 255) / FW;
        int r = 10 + (20 * (255 - t)) / 255, g = 18 + (40 * (255 - t)) / 255 + u / 40, bb2 = 40 + (90 * (255 - t)) / 255;
        b[y * FW + x] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bb2;
    }
    /* petals: centre, radii (fraction of screen /100), tilt (dx per dy /100), colour, strength */
    static const int P[6][7] = {
        { 52, 60, 30, 44, -35, 0x1E6FFF, 200 }, { 60, 58, 26, 40, 40, 0x38BDF8, 170 }, { 46, 64, 24, 36, 10, 0x6366F1, 150 },
        { 56, 50, 18, 30, -60, 0x22D3EE, 140 }, { 50, 70, 34, 20, 0, 0x0EA5E9, 120 }, { 64, 66, 16, 26, 70, 0xA78BFA, 110 } };
    for (int k = 0; k < 6; k++) {
        int cx = P[k][0] * FW / 100, cy = P[k][1] * FH / 100, rx = P[k][2] * FW / 100, ry = P[k][3] * FH / 100, tilt = P[k][4];
        uint32_t c = (uint32_t)P[k][5]; int str = P[k][6];
        int y0 = cy - ry - rx, y1 = cy + ry + rx; if (y0 < 0) y0 = 0; if (y1 > FH) y1 = FH;
        for (int y = y0; y < y1; y++) {
            int dy = y - cy;
            for (int x = 0; x < FW; x++) {
                int dx = x - cx - dy * tilt / 100;                         /* lean the petal */
                long long d = (long long)dx * dx * 10000 / ((long long)rx * rx) + (long long)dy * dy * 10000 / ((long long)ry * ry);
                if (d >= 10000) continue;
                int a = (int)((10000 - d) * str / 10000); a = a * a / 255;  /* soft falloff */
                uint32_t *q = &b[y * FW + x]; uint32_t o = *q;             /* add light (screen-like) */
                int r = (int)((o >> 16) & 255) + (int)(((c >> 16) & 255) * (unsigned)a / 255);
                int g = (int)((o >> 8) & 255) + (int)(((c >> 8) & 255) * (unsigned)a / 255);
                int bl2 = (int)(o & 255) + (int)((c & 255) * (unsigned)a / 255);
                *q = ((uint32_t)(r > 255 ? 255 : r) << 16) | ((uint32_t)(g > 255 ? 255 : g) << 8) | (uint32_t)(bl2 > 255 ? 255 : bl2);
            }
        }
    }
    cw_quiet = 1; set_custom_wallpaper(b, FW, FH, FW); cw_quiet = 0;
    kfree(b);
}
static void accent_from_wallpaper(void) {                          /* pick the most vivid bright colour in the wallpaper */
    uint32_t best = ACC; int bs = -1;
    for (int k = 0; k < 4000; k++) {
        uint32_t s = (uint32_t)k * 2654435761u; uint32_t p = wallp[(s >> 8) % (uint32_t)(FW * FH)];
        int r = (int)((p >> 16) & 255), g = (int)((p >> 8) & 255), b = (int)(p & 255);
        int mx_ = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
        int sc = (mx_ - mn) * 2 + mx_; if (mx_ < 90) continue;
        if (sc > bs) { bs = sc; best = p; }
    }
    ACC = best; notify("Accent colour", "Matched to your wallpaper");
}

/* ================================================================== taskbar (Windows 11 style)
 * One bar along the bottom: Start + Search + pinned and running apps in the centre, the tray
 * (network, sound, battery -> Quick Settings) and the clock (-> notifications + calendar) on the right. */
#define TB_PINNED 8
static const int PINNED[TB_PINNED] = { A_FILES, A_BROWSER, A_TERM, A_EDIT, A_STORE, A_SET, A_CALC, A_PAINT };
static int dock_items(int *out) {
    int n = 0;
    for (int i = 0; i < TB_PINNED; i++) out[n++] = PINNED[i];
    for (int a = 0; a < NAPP; a++) if (W[a].open && W[a].vd == vd_cur) { int p = 0; for (int i = 0; i < TB_PINNED; i++) if (PINNED[i] == a) p = 1; if (!p) out[n++] = a; }
    return n;
}
#define TBS 44                                            /* taskbar button size */
#define TBG 4
static int tb_x0(int n) { int slots = n + 3; return (FW - (slots * TBS + (slots - 1) * TBG)) / 2; }   /* +3 = Start, Search, Task View */
static int tb_slot_x(int n, int i) { return tb_x0(n) + i * (TBS + TBG); }                            /* i: 0 Start, 1 Search, 2 Task View, 3.. apps */
#define TB_FIXED 3
static int tb_clock_w(void) { return 92; }
static int tb_tray_w(void) { return 96; }
static int tb_tray_x(void) { return FW - 12 - tb_clock_w() - 4 - tb_tray_w(); }
static int tb_one_x(void) { return tb_tray_x() - 4 - 40; }                 /* Tenketsu One (assistant) button */
static void tb_icon_wifi(int cx, int cy, uint32_t c) { for (int i = 0; i < 4; i++) fill(cx - 7 + i * 4, cy + 5 - i * 3, 3, 3 + i * 3, c); }
static void tb_icon_vol(int cx, int cy, uint32_t c) {
    fill(cx - 7, cy - 2, 4, 5, c); for (int i = 0; i < 5; i++) fill(cx - 3 + i, cy - 2 - i, 1, 5 + i * 2, c);
    tline(cx + 5, cy - 3, cx + 6, cy + 3, 1, c); tline(cx + 8, cy - 6, cx + 9, cy + 6, 1, c);
}
static void tb_icon_batt(int cx, int cy, uint32_t c) { rstroke(cx - 9, cy - 5, 17, 10, 2, c, 255); fill(cx + 8, cy - 2, 2, 4, c); fill(cx - 7, cy - 3, 10, 6, c); }
static void draw_dock(void) {                              /* the taskbar */
    int ty = FH - TBH;
    glass(0, ty, FW, TBH, 0, 0x16181D, 205, 255);
    shade(0, ty, FW, 1, 0xFFFFFF, 30);
    int it[NMAX + TB_PINNED], n = dock_items(it), by = ty + (TBH - 40) / 2, hv = -1;
    if (wg_taskbar_w() > 0) wg_taskbar_draw(8, by, wg_taskbar_w(), 40);   /* Widgets button (weather), far left */
    for (int i = 0; i < n + TB_FIXED; i++) { int bx = tb_slot_x(n, i); if (inr(mx, my, bx, by, TBS, 40)) hv = i; }
    for (int i = 0; i < n + TB_FIXED; i++) {
        int bx = tb_slot_x(n, i), cx = bx + TBS / 2, cy = by + 20;
        int act = (i == 0 && launcher) || (i == 2 && vd_open) || (i >= TB_FIXED && top_app() == it[i - TB_FIXED] && !launcher);
        if (i == hv || act) rrect(bx, by, TBS, 40, 6, 0xFFFFFF, act ? 26 : 18);
        if (i == 0) blit(&IMG_LOGO18, cx - 9, cy - 9, 255);
        else if (i == 1) { rstroke(cx - 8, cy - 8, 12, 12, 6, C_TXT, 255); tline(cx + 2, cy + 2, cx + 7, cy + 7, 2, C_TXT); }
        else if (i == 2) { rstroke(cx - 9, cy - 7, 12, 10, 2, C_TXT, 255); fill(cx - 3, cy - 3, 12, 10, 0x1E2026); rstroke(cx - 3, cy - 3, 12, 10, 2, C_TXT, 255); }  /* Task View */
        else {
            int a = it[i - TB_FIXED]; aicon(a, 0, cx - 11, cy - 13, 255);
            if (W[a].open) { int f = top_app() == a && !W[a].min, pw = f ? 16 : 6; rrect(cx - pw / 2, by + 36, pw, 3, 1, f ? ACC : 0x9CA3AF, 255); }
        }
    }
    if (hv >= 0 && !launcher) {                             /* tooltip above the hovered button */
        const char *nm = hv == 0 ? "Start" : hv == 1 ? "Search" : hv == 2 ? "Task View" : AI[it[hv - TB_FIXED]].name;
        int tw = ftw(nm, &F_SM) + 20, tx = tb_slot_x(n, hv) + TBS / 2 - tw / 2, tyy = ty - 34;
        rrect(tx, tyy, tw, 26, 6, 0x2B2E35, 245); rstroke(tx, tyy, tw, 26, 6, 0xFFFFFF, 30);
        ftc(tx + tw / 2, tyy + (26 - F_SM.h) / 2, nm, C_TXT, &F_SM);
    }
    int trx = tb_tray_x(), cy = ty + TBH / 2;               /* tray */
    { int ox = tb_one_x(), on = W[A_ASSIST].open && win_shown(A_ASSIST);   /* Tenketsu One button, like Copilot's */
      if (on || inr(mx, my, ox, by, 40, 40)) rrect(ox, by, 40, 40, 6, 0xFFFFFF, on ? 26 : 18);
      blit(&IMG_LOGO18, ox + 11, by + 11, 255);
      if (inr(mx, my, ox, by, 40, 40)) { const char *nm = "Tenketsu One (Win+C)"; int tw = ftw(nm, &F_SM) + 20, tx = ox + 20 - tw / 2; if (tx + tw > FW - 4) tx = FW - 4 - tw;
          rrect(tx, ty - 34, tw, 26, 6, 0x2B2E35, 245); rstroke(tx, ty - 34, tw, 26, 6, 0xFFFFFF, 30); ftc(tx + tw / 2, ty - 34 + (26 - F_SM.h) / 2, nm, C_TXT, &F_SM); } }
    if (inr(mx, my, trx, by, tb_tray_w(), 40)) rrect(trx, by, tb_tray_w(), 40, 6, 0xFFFFFF, 18);
    tb_icon_wifi(trx + 22, cy, C_TXT); tb_icon_vol(trx + 50, cy, C_TXT); tb_icon_batt(trx + 76, cy, C_TXT);
    int clx = FW - 12 - tb_clock_w();
    if (inr(mx, my, clx, by, tb_clock_w(), 40)) rrect(clx, by, tb_clock_w(), 40, 6, 0xFFFFFF, 18);
    char t[8], d[16]; clock_str(t);
    two(d, cd_); d[2] = '-'; two(d + 3, cmo_); d[5] = '-'; num_str((uint32_t)cy_, d + 6);
    ftr(clx + tb_clock_w() - 10, by + 3, t, C_TXT, &F_SM); ftr(clx + tb_clock_w() - 10, by + 21, d, C_TXT, &F_SM);
    shade(FW - 6, ty + 10, 1, TBH - 20, 0xFFFFFF, 40);      /* show-desktop sliver */
}
/* where a press on the taskbar lands: -10 Start, -11 Search, -12 tray, -13 clock, -14 Task View, -15 Widgets, -16 Tenketsu One, app index, -1 empty, -2 not taskbar */
static int dock_hit(int x, int y) {
    if (y < FH - TBH) return -2;
    int it[NMAX + TB_PINNED], n = dock_items(it), by = FH - TBH + (TBH - 40) / 2;
    for (int i = 0; i < n + TB_FIXED; i++) if (inr(x, y, tb_slot_x(n, i), by, TBS, 40)) return i == 0 ? -10 : i == 1 ? -11 : i == 2 ? -14 : it[i - TB_FIXED];
    if (wg_taskbar_w() > 0 && inr(x, y, 8, by, wg_taskbar_w(), 40)) return -15;
    if (inr(x, y, tb_tray_x(), by, tb_tray_w(), 40)) return -12;
    if (inr(x, y, tb_one_x(), by, 40, 40)) return -16;
    if (inr(x, y, FW - 12 - tb_clock_w(), by, tb_clock_w(), 40)) return -13;
    return -1;
}

__attribute__((unused)) static void draw_widget(void) {
    char t[8], d[40]; clock_str(t); date_str(d, 1);
    ftext(52, 54, t, 0xFFFFFF, &F_BIG);
    ftext(58, 54 + F_BIG.h - 6, d, 0xE2E8F0, &F_MID);
}

/* ================================================================== Start menu
 * Search box, Pinned apps (or All apps / search results), Recommended files, the user and the power button. */
static char acct_name[32];
static int lall, lscroll;
static const int START_PIN[] = { A_BROWSER, A_FILES, A_EDIT, A_TERM, A_STORE, A_SET, A_CALC, A_PAINT, A_PHOTOS, A_MUSIC,
    A_DOCS, A_SHEETS, A_SLIDES, A_TODO, A_CAL, A_CLOCK, A_TASK, A_SNIP };
#define NSTART_PIN (int)(sizeof(START_PIN) / sizeof(START_PIN[0]))
static int lmatch(int a) {
    if (AI[a].cmd[0] == '_') return 0;                 /* program windows (gfx.c) are not apps to launch */
    if (AI[a].store && !W[a].inst) return 0;
    if (!lqn) return 1;
    const char *n = AI[a].name;
    for (int i = 0; n[i]; i++) { int k = 0; while (k < lqn && n[i + k]) { char x = n[i + k], y = lq[k]; if (x >= 'A' && x <= 'Z') x = (char)(x + 32); if (y >= 'A' && y <= 'Z') y = (char)(y + 32); if (x != y) break; k++; } if (k == lqn) return 1; }
    return 0;
}
static int start_list(int *out) {
    int n = 0;
    if (!lqn && !lall) { for (int i = 0; i < NSTART_PIN; i++) if (lmatch(START_PIN[i])) out[n++] = START_PIN[i]; return n; }
    for (int a = 0; a < NAPP; a++) if (lmatch(a)) out[n++] = a;
    return n;
}
#define LCOLS 6
#define LCW 100
#define LCH 88
static void start_geom(int *x, int *y, int *w, int *h) { *w = 640; *h = 640; if (*h > FH - TBH - 24) *h = FH - TBH - 24; *x = (FW - *w) / 2; *y = FH - TBH - 12 - *h; }
static int start_rows(void) { int x, y, w, h; start_geom(&x, &y, &w, &h); int avail = h - 90 - 64 - (lqn || lall ? 0 : 150); return avail / LCH < 1 ? 1 : avail / LCH; }
static void launcher_geom(int k, int *x, int *y) { int sx, sy, sw, sh; start_geom(&sx, &sy, &sw, &sh); int r = k / LCOLS - lscroll; *x = sx + (sw - LCOLS * LCW) / 2 + (k % LCOLS) * LCW; *y = sy + 112 + r * LCH; }
static int start_visible(int k) { int r = k / LCOLS - lscroll; return r >= 0 && r < start_rows(); }
static int recent_files(int *out, int max) { int n = 0; for (int i = 0; i < NFILE && n < max; i++) if (FS[i].used && FS[i].name[0] != '.') out[n++] = i; return n; }
static void draw_launcher(void) {
    int x, y, w, h; start_geom(&x, &y, &w, &h);
    shadow(x, y, w, h, 12);
    glass(x, y, w, h, 10, 0x1F2229, 236, 255);
    rstroke(x, y, w, h, 10, 0xFFFFFF, 34);
    int sx = x + 32, sw = w - 64;                           /* search box */
    rrect(sx, y + 28, sw, 38, 19, 0x111317, 230); fill(sx + 19, y + 64, sw - 38, 2, ACC);
    rstroke(sx + 16, y + 39, 12, 12, 6, C_DIM, 255); tline(sx + 26, y + 49, sx + 30, y + 53, 2, C_DIM);
    if (lqn) { lq[lqn] = 0; ftext(sx + 42, y + 28 + (38 - F_UI.h) / 2, lq, C_TXT, &F_UI); if ((ticks / 50) % 2 == 0) fill(sx + 43 + ftw(lq, &F_UI), y + 38, 1, 18, C_TXT); }
    else ftext(sx + 42, y + 28 + (38 - F_UI.h) / 2, "Search for apps, settings and files", C_FAINT, &F_UI);
    const char *hd = lqn ? "Best matches" : lall ? "All apps" : "Pinned";
    ftext(x + 52, y + 82, hd, C_TXT, &F_UIB);
    if (!lqn) { const char *bt = lall ? "< Back" : "All apps >"; int bw = ftw(bt, &F_SM) + 22, bx = x + w - 52 - bw;
        rrect(bx, y + 78, bw, 24, 4, 0xFFFFFF, inr(mx, my, bx, y + 78, bw, 24) ? 34 : 18); ftc(bx + bw / 2, y + 78 + (24 - F_SM.h) / 2, bt, C_TXT, &F_SM); }
    int list[NMAX], n = start_list(list);
    for (int k = 0; k < n; k++) {
        if (!start_visible(k)) continue;
        int ax, ay; launcher_geom(k, &ax, &ay);
        if (k == lsel || inr(mx, my, ax, ay, LCW - 4, LCH - 4)) rrect(ax, ay, LCW - 4, LCH - 4, 6, 0xFFFFFF, k == lsel ? 26 : 16);
        aicon(list[k], 1, ax + (LCW - 4) / 2 - 25, ay + 6, 255);
        char nm[16]; scpy(nm, AI[list[k]].name, 15); if (kstrlen(AI[list[k]].name) > 14) { nm[12] = '.'; nm[13] = '.'; nm[14] = 0; }
        ftc(ax + (LCW - 4) / 2, ay + 62, nm, C_TXT, &F_SM);
    }
    if (!n) ftc(x + w / 2, y + 170, "No results", C_DIM, &F_UI);
    int rows = start_rows(), total = (n + LCOLS - 1) / LCOLS;
    if (total > rows) { int tr = y + 112, th = rows * LCH, kh = th * rows / total, ky = tr + th * lscroll / total; rrect(x + w - 14, tr, 4, th, 2, 0xFFFFFF, 20); rrect(x + w - 14, ky, 4, kh, 2, 0xFFFFFF, 90); }
    if (!lqn && !lall) {                                     /* Recommended */
        int ry = y + 112 + rows * LCH + 8;
        ftext(x + 52, ry, "Recommended", C_TXT, &F_UIB);
        int fi[4], nf = recent_files(fi, 4);
        for (int i = 0; i < nf; i++) {
            int cx = x + 40 + (i % 2) * ((w - 80) / 2), cy = ry + 30 + (i / 2) * 50;
            if (inr(mx, my, cx, cy, (w - 80) / 2 - 8, 44)) rrect(cx, cy, (w - 80) / 2 - 8, 44, 6, 0xFFFFFF, 16);
            aicon(A_EDIT, 0, cx + 10, cy + 11, 255);
            ftext(cx + 44, cy + 6, FS[fi[i]].name, C_TXT, &F_SM); ftext(cx + 44, cy + 24, "Document", C_FAINT, &F_SM);
        }
        if (!nf) ftext(x + 52, ry + 34, "Files you create will show up here.", C_DIM, &F_SM);
    }
    int fy = y + h - 64;                                     /* user + power */
    fill(x + 1, fy, w - 2, 1, 0x30333A); shade(x + 1, fy + 1, w - 2, 62, 0x000000, 50);
    int ux = x + 40, uy = fy + 12;
    if (inr(mx, my, ux - 8, uy, 200, 40)) rrect(ux - 8, uy, 200, 40, 6, 0xFFFFFF, 16);
    aadisc(ux + 14, uy + 20, 14, ACC, 255);
    char ini[2] = { acct_name[0] ? acct_name[0] : 'T', 0 }; if (ini[0] >= 'a' && ini[0] <= 'z') ini[0] = (char)(ini[0] - 32);
    ftc(ux + 14, uy + 20 - F_UIB.h / 2, ini, 0x0B0F14, &F_UIB);
    ftext(ux + 38, uy + (40 - F_UI.h) / 2, acct_name[0] ? acct_name : "Tenketsu", C_TXT, &F_UI);
    int px = x + w - 40 - 40;
    if (inr(mx, my, px, uy, 40, 40)) rrect(px, uy, 40, 40, 6, 0xFFFFFF, 16);
    rstroke(px + 11, uy + 11, 18, 18, 9, C_TXT, 255); fill(px + 16, uy + 9, 8, 6, 0x24272D); fill(px + 19, uy + 8, 2, 11, C_TXT);
}
static int launcher_nth(int k) { int list[NMAX], n = start_list(list); return k >= 0 && k < n ? list[k] : -1; }
static void start_follow(void) { int r = lsel / LCOLS, rows = start_rows(); if (r < lscroll) lscroll = r; if (r >= lscroll + rows) lscroll = r - rows + 1; }
static void launcher_key(char c) {
    if (c == 27) { if (lqn || lall) { lqn = 0; lall = 0; lsel = 0; lscroll = 0; } else launcher = 0; return; }
    if (c == '\n') { int a = launcher_nth(lsel); if (a >= 0) { open_app(a); launcher = 0; } return; }
    if (c == '\b') { if (lqn) lqn--; lsel = 0; lscroll = 0; return; }
    if (c == K_RIGHT) { if (launcher_nth(lsel + 1) >= 0) lsel++; start_follow(); return; }
    if (c == K_LEFT) { if (lsel) lsel--; start_follow(); return; }
    if (c == K_DOWN) { if (launcher_nth(lsel + LCOLS) >= 0) lsel += LCOLS; start_follow(); return; }
    if (c == K_UP) { if (lsel >= LCOLS) lsel -= LCOLS; start_follow(); return; }
    if (c >= ' ' && c < 127 && lqn < 20) { lq[lqn++] = c; lsel = 0; lscroll = 0; }
}
static void start_open(void) { launcher = 1; lqn = 0; lsel = 0; lall = 0; lscroll = 0; }
static void start_scroll(int z) { int list[NMAX], n = start_list(list), total = (n + LCOLS - 1) / LCOLS, rows = start_rows(); lscroll += z; if (lscroll > total - rows) lscroll = total - rows; if (lscroll < 0) lscroll = 0; }
static int start_power_click(void);
static void launcher_click(int x, int y) {
    int sx, sy, sw, sh; start_geom(&sx, &sy, &sw, &sh);
    if (!inr(x, y, sx, sy, sw, sh)) { launcher = 0; return; }
    if (!lqn) { const char *bt = lall ? "< Back" : "All apps >"; int bw = ftw(bt, &F_SM) + 22, bx = sx + sw - 52 - bw;
        if (inr(x, y, bx, sy + 78, bw, 24)) { lall = !lall; lsel = 0; lscroll = 0; return; } }
    int list[NMAX], n = start_list(list);
    for (int k = 0; k < n; k++) { if (!start_visible(k)) continue; int ax, ay; launcher_geom(k, &ax, &ay); if (inr(x, y, ax, ay, LCW - 4, LCH - 4)) { open_app(list[k]); launcher = 0; return; } }
    if (!lqn && !lall) {
        int ry = sy + 112 + start_rows() * LCH + 8, fi[4], nf = recent_files(fi, 4);
        for (int i = 0; i < nf; i++) { int cx = sx + 40 + (i % 2) * ((sw - 80) / 2), cy = ry + 30 + (i / 2) * 50;
            if (inr(x, y, cx, cy, (sw - 80) / 2 - 8, 44)) { edit_load(fi[i]); open_app(A_EDIT); launcher = 0; return; } }
    }
    int fy = sy + sh - 64, uy = fy + 12;
    if (inr(x, y, sx + sw - 80, uy, 40, 40)) { launcher = 0; start_power_click(); return; }
    if (inr(x, y, sx + 32, uy, 200, 40)) { launcher = 0; open_app(A_SET); return; }
}

/* ================================================================== user accounts
 * Several people can sign in. Each one has a name, a numeric id (the first admin is 1000, so older
 * programs that expect that id keep working), an admin flag, and a home folder /home/<name>.
 * A password is never stored as text: only a random salt and a SHA-256 hash of (salt + password),
 * stirred 2000 more times. The file .users holds that record. Old disks with a single .account
 * line are read once and turned into the first admin.
 * login_uid / login_admin are what getuid and the file checks look at. */
#define NUSER 16
typedef struct { char name[32]; uint32_t uid; uint8_t admin, has_pw, used; uint8_t salt[16], hash[32]; } User;
static User users[NUSER]; static int cur_user;
static char acct_name[32] = "Tenketsu"; static uint8_t acct_salt[16], acct_hash[32]; static int acct_has_pw;
static uint32_t login_uid = 1000; static int login_admin = 1;
static char pw_buf[64]; static int pw_n; static uint32_t pw_err_t;
static char set_nm[32], set_pw[48]; static int set_nn, set_pn, set_focus, set_adm, set_from, set_bad;
static char set_msg[80];
static void user_make_home(const char *name);
static void user_seal_disk(void);
static void pw_derive(const char *pw, const uint8_t salt[16], uint8_t out[32]) {
    uint8_t b[80]; int L = (int)kstrlen(pw); if (L > 48) L = 48;
    kmemcpy(b, salt, 16); kmemcpy(b + 16, pw, (uint32_t)L); sha256(b, (uint32_t)(16 + L), out);
    for (int i = 0; i < 2000; i++) { kmemcpy(b, out, 32); kmemcpy(b + 32, salt, 16); sha256(b, 48, out); }
}
static void hexs(const uint8_t *p, int n, char *o) { const char *h = "0123456789abcdef"; for (int i = 0; i < n; i++) { o[i * 2] = h[p[i] >> 4]; o[i * 2 + 1] = h[p[i] & 15]; } o[n * 2] = 0; }
static void pw_wipe(char *s, int n) { for (int i = 0; i < n; i++) s[i] = 0; }
static int user_name_ok(const char *n) {
    int L = (int)kstrlen(n); if (L < 1 || L > 31) return 0;
    if (!((n[0] >= 'A' && n[0] <= 'Z') || (n[0] >= 'a' && n[0] <= 'z'))) return 0;
    for (int i = 0; i < L; i++) { char c = n[i]; if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') continue; return 0; }
    return 1;
}
static int user_find(const char *n) { for (int i = 0; i < NUSER; i++) if (users[i].used && kstreq(users[i].name, n)) return i; return -1; }
static int user_count(void) { int c = 0; for (int i = 0; i < NUSER; i++) c += users[i].used; return c; }
static int user_admins(void) { int c = 0; for (int i = 0; i < NUSER; i++) c += users[i].used && users[i].admin; return c; }
static uint32_t users_admin_uid(void) { for (int i = 0; i < NUSER; i++) if (users[i].used && users[i].admin) return users[i].uid ? users[i].uid : 1000; return 1000; }
static int user_nth(int n) { for (int i = 0; i < NUSER; i++) if (users[i].used) { if (!n) return i; n--; } return -1; }
/* need is a mask: 4 read, 2 write, 1 search. A stored mode has bit 15 set; a zero mode is an old disk. */
static int cred_may(uint32_t uid, uint32_t mode, int isdir, int need) {
    if (login_admin || !need) return 1;
    uint32_t perm = (mode & 0x8000u) ? (mode & 07777u) : (isdir ? 0755u : 0644u);
    uint32_t own = uid ? uid : users_admin_uid();
    int sh = (login_uid == own) ? 6 : 0;
    return ((int)(perm >> sh) & need) == need;
}
static void user_apply(int i) {
    if (i < 0 || i >= NUSER || !users[i].used) return;
    cur_user = i; scpy(acct_name, users[i].name, 32);
    login_uid = users[i].uid ? users[i].uid : 1000; login_admin = users[i].admin ? 1 : 0;
    acct_has_pw = users[i].has_pw ? 1 : 0;
    kmemcpy(acct_salt, users[i].salt, 16); kmemcpy(acct_hash, users[i].hash, 32);
}
static int user_pw_ok(int i, const char *pw) {
    if (i < 0 || !users[i].used) return 0;
    if (!users[i].has_pw) return 1;
    uint8_t h[32]; pw_derive(pw ? pw : "", users[i].salt, h); return memeq(h, users[i].hash, 32);
}
static int acct_check(const char *pw) { return user_pw_ok(cur_user, pw); }
static char users_blob[FMAX];
static void users_save(void) {
    int n = 0; users_blob[0] = 0;
    for (int i = 0; i < NUSER; i++) if (users[i].used) {
        char line[180]; line[0] = 0; scpy(line, users[i].name, 40); scat(line, "|");
        char num[16]; num_str(users[i].uid, num); scat(line, num); scat(line, users[i].admin ? "|A|" : "|U|");
        if (users[i].has_pw) { char h[80]; hexs(users[i].salt, 16, h); scat(line, h); scat(line, "|"); hexs(users[i].hash, 32, h); scat(line, h); }
        scat(line, "\n");
        int ll = (int)kstrlen(line); if (n + ll >= FMAX - 1) break;
        for (int k = 0; k <= ll; k++) users_blob[n++] = line[k];
        n--;
    }
    fs_put(".users", users_blob);
    char leg[200]; leg[0] = 0; scpy(leg, acct_name, 40); scat(leg, "|");
    if (acct_has_pw) { char h[80]; hexs(acct_salt, 16, h); scat(leg, h); scat(leg, "|"); hexs(acct_hash, 32, h); scat(leg, h); }
    fs_put(".account", leg);
    user_seal_disk();
}
static void user_clear(User *u) { for (uint32_t i = 0; i < sizeof(User); i++) ((uint8_t *)u)[i] = 0; }
static int users_parse(const char *d) {
    int n = 0;
    while (*d && n < NUSER) {
        while (*d == '\n' || *d == '\r') d++;
        if (!*d) break;
        char name[32]; int k = 0;
        while (*d && *d != '|' && *d != '\n' && k < 31) name[k++] = *d++;
        name[k] = 0;
        if (*d != '|') { while (*d && *d != '\n') d++; continue; }
        d++; uint32_t uid = 0; while (*d >= '0' && *d <= '9') uid = uid * 10u + (uint32_t)(*d++ - '0');
        if (*d != '|') { while (*d && *d != '\n') d++; continue; }
        d++; int admin = (*d == 'A'); if (*d && *d != '\n') d++; if (*d == '|') d++;
        int has = 0; uint8_t salt[16], hash[32];
        if (*d && *d != '\n') {
            char hx[80], hh[80]; int hs = 0, ht = 0;
            while (*d && *d != '|' && *d != '\n' && hs < 79) hx[hs++] = *d++;
            hx[hs] = 0; if (*d == '|') d++;
            while (*d && *d != '|' && *d != '\n' && ht < 79) hh[ht++] = *d++;
            hh[ht] = 0;
            if (hs == 32 && ht == 64) { unhex(hx, salt); unhex(hh, hash); has = 1; }
        }
        while (*d && *d != '\n') d++; if (*d == '\n') d++;
        if (!name[0] || !uid) continue;
        User *u = &users[n++]; user_clear(u);
        u->used = 1; scpy(u->name, name, 32); u->uid = uid; u->admin = (uint8_t)(admin ? 1 : 0); u->has_pw = (uint8_t)(has ? 1 : 0);
        if (has) { kmemcpy(u->salt, salt, 16); kmemcpy(u->hash, hash, 32); }
    }
    return n;
}
static void users_from_account(void) {
    user_clear(&users[0]); users[0].used = 1; users[0].uid = 1000; users[0].admin = 1; scpy(users[0].name, "Tenketsu", 32);
    int f = fs_find(".account"); if (f < 0) return;
    const char *d = FS[f].data; char name[32]; int k = 0;
    while (*d && *d != '|' && k < 31) name[k++] = *d++;
    name[k] = 0; if (user_name_ok(name)) scpy(users[0].name, name, 32);
    if (*d == '|' && kstrlen(d) >= 1 + 32 + 1 + 64) {
        char hx[80]; for (int i = 0; i < 32; i++) hx[i] = d[1 + i]; hx[32] = 0; unhex(hx, users[0].salt);
        for (int i = 0; i < 64; i++) hx[i] = d[34 + i]; hx[64] = 0; unhex(hx, users[0].hash);
        users[0].has_pw = 1;
    }
}
static void acct_load(void) {
    for (int i = 0; i < NUSER; i++) users[i].used = 0;
    int f = fs_find(".users"); int n = (f >= 0 && FS[f].data[0]) ? users_parse(FS[f].data) : 0;
    if (!n) users_from_account();
    int pick = -1, af = fs_find(".account");
    if (af >= 0) {
        char nm[32]; int k = 0; const char *d = FS[af].data;
        while (*d && *d != '|' && k < 31) nm[k++] = *d++;
        nm[k] = 0; pick = user_find(nm);
    }
    if (pick < 0) for (int i = 0; i < NUSER; i++) if (users[i].used && users[i].admin) { pick = i; break; }
    if (pick < 0) for (int i = 0; i < NUSER; i++) if (users[i].used) { pick = i; break; }
    if (pick >= 0 && !user_admins()) users[pick].admin = 1;
    user_apply(pick);
    for (int i = 0; i < NUSER; i++) if (users[i].used) user_make_home(users[i].name);
    users_save();
    dbg("users: signed in as "); dbg(acct_name); dbg(login_admin ? " (admin)\n" : "\n");
    dbgn("users: id ", login_uid); dbgn("users: accounts ", (uint32_t)user_count());
}
static void user_set_pw(int i, const char *pw) {
    if (i < 0 || !users[i].used) return;
    if (!pw || !pw[0]) { users[i].has_pw = 0; pw_wipe((char *)users[i].salt, 16); pw_wipe((char *)users[i].hash, 32); }
    else { rnd_bytes(users[i].salt, 16); pw_derive(pw, users[i].salt, users[i].hash); users[i].has_pw = 1; }
    if (i == cur_user) user_apply(i);
    users_save();
}
static int user_slot(void) { for (int i = 0; i < NUSER; i++) if (!users[i].used) return i; return -1; }
static uint32_t user_next_uid(void) { uint32_t u = 1000; for (int i = 0; i < NUSER; i++) if (users[i].used && users[i].uid >= u) u = users[i].uid + 1; return u < 1000 ? 1000 : u; }
static int user_add(const char *name, const char *pw, int admin, char *err, int el) {
    if (!login_admin) { scpy(err, "only an admin can add users", el); return 0; }
    if (!user_name_ok(name)) { scpy(err, "use a name of letters, digits, _ or -", el); return 0; }
    if (user_find(name) >= 0) { scpy(err, "that name is already used", el); return 0; }
    int s = user_slot(); if (s < 0) { scpy(err, "the user list is full (16)", el); return 0; }
    User *u = &users[s]; user_clear(u);
    u->used = 1; scpy(u->name, name, 32); u->uid = user_next_uid(); u->admin = (uint8_t)(admin ? 1 : 0);
    if (pw && pw[0]) { rnd_bytes(u->salt, 16); pw_derive(pw, u->salt, u->hash); u->has_pw = 1; }
    users_save(); user_make_home(name);
    scpy(err, "added", el); return 1;
}
static int user_remove(int i, char *err, int el) {
    if (!login_admin) { scpy(err, "only an admin can remove users", el); return 0; }
    if (i < 0 || i >= NUSER || !users[i].used) { scpy(err, "no such user", el); return 0; }
    if (i == cur_user) { scpy(err, "that is you - switch with su first", el); return 0; }
    if (users[i].admin && user_admins() <= 1) { scpy(err, "the last admin has to stay", el); return 0; }
    pw_wipe((char *)users[i].hash, 32); pw_wipe((char *)users[i].salt, 16); users[i].used = 0;
    users_save(); scpy(err, "removed", el); return 1;
}
static int user_role(int i, int on, char *err, int el) {
    if (!login_admin) { scpy(err, "only an admin can change roles", el); return 0; }
    if (i < 0 || !users[i].used) { scpy(err, "no such user", el); return 0; }
    if (!on && users[i].admin && user_admins() <= 1) { scpy(err, "the last admin has to stay", el); return 0; }
    users[i].admin = (uint8_t)(on ? 1 : 0);
    if (i == cur_user) user_apply(i);
    users_save(); scpy(err, on ? "is now an admin" : "is now a normal user", el); return 1;
}
static void take2(const char *a, char *p1, int n1, char *p2, int n2) {
    while (*a == ' ') a++; int k = 0; while (*a && *a != ' ' && k < n1 - 1) p1[k++] = *a++; p1[k] = 0;
    while (*a == ' ') a++; k = 0; while (*a && k < n2 - 1) p2[k++] = *a++; p2[k] = 0;
    while (k && p2[k - 1] == ' ') p2[--k] = 0;
}
static int acct_cmd(char *line) {
    if (kstarts(line, "users") && (line[5] == 0 || line[5] == ' ')) {
        puts("  name             id    role     home\n");
        for (int i = 0; i < NUSER; i++) if (users[i].used) {
            puts("  "); puts(users[i].name);
            int pad = 16 - (int)kstrlen(users[i].name); if (pad < 1) pad = 1; for (int k = 0; k < pad; k++) putc(' ');
            putu(users[i].uid); puts(users[i].admin ? "  admin    /home/" : "  user     /home/"); puts(users[i].name);
            if (i == cur_user) puts("    (signed in)");
            putc(10);
        }
        return 1;
    }
    if (kstarts(line, "adduser") && (line[7] == 0 || line[7] == ' ')) {
        const char *a = line + 7; while (*a == ' ') a++;
        if (!*a) { puts("  usage: adduser [-a] NAME [PASSWORD]\n  -a makes an admin. The password is stored as a salted SHA-256 hash, never as text.\n"); return 1; }
        int admin = 0;
        if (a[0] == '-' && a[1] == 'a' && (a[2] == ' ' || !a[2])) { admin = 1; a += 2; while (*a == ' ') a++; }
        char name[32], pw[48]; take2(a, name, 32, pw, 48);
        char err[80]; int ok = user_add(name, pw, admin, err, 80);
        puts("  "); puts(err); if (ok) { puts(" "); puts(name); puts(admin ? " (admin)  home /home/" : "  home /home/"); puts(name); }
        putc(10); pw_wipe(pw, 48); return 1;
    }
    if (kstarts(line, "passwd") && (line[6] == 0 || line[6] == ' ')) {
        const char *a = line + 6; while (*a == ' ') a++;
        char p1[48], p2[48]; take2(a, p1, 48, p2, 48);
        int other = p1[0] ? user_find(p1) : -1;
        if (login_admin && other >= 0 && other != cur_user && p2[0] && !(acct_has_pw && acct_check(p1))) {
            if (p2[0] == '-' && !p2[1]) { user_set_pw(other, ""); puts("  password removed for "); puts(users[other].name); putc(10); }
            else { user_set_pw(other, p2); puts("  password set for "); puts(users[other].name); puts(" (salted SHA-256 hash, never the text)\n"); }
            pw_wipe(p1, 48); pw_wipe(p2, 48); return 1;
        }
        if (acct_has_pw) {
            if (!p1[0]) { puts("  usage: passwd OLD NEW   (or passwd OLD -  to remove it)\n  an admin can also: passwd USER NEW\n"); pw_wipe(p1, 48); pw_wipe(p2, 48); return 1; }
            if (!acct_check(p1)) { puts("  wrong current password\n"); pw_wipe(p1, 48); pw_wipe(p2, 48); return 1; }
            if (p2[0] == '-' && !p2[1]) { user_set_pw(cur_user, ""); puts("  password removed\n"); pw_wipe(p1, 48); pw_wipe(p2, 48); return 1; }
            if (!p2[0]) { puts("  usage: passwd OLD NEW\n"); pw_wipe(p1, 48); pw_wipe(p2, 48); return 1; }
            user_set_pw(cur_user, p2); puts("  password changed (stored as a salted SHA-256 hash, never as text)\n");
        } else {
            if (!p1[0]) { puts("  usage: passwd NEW\n"); pw_wipe(p1, 48); pw_wipe(p2, 48); return 1; }
            user_set_pw(cur_user, p1); puts("  password set - the lock screen will ask for it (Win+L to try)\n");
        }
        pw_wipe(p1, 48); pw_wipe(p2, 48); return 1;
    }
    if (kstarts(line, "su") && (line[2] == 0 || line[2] == ' ')) {
        const char *a = line + 2; while (*a == ' ') a++;
        if (!*a) { puts("  usage: su NAME [PASSWORD]\n  an admin can switch without the other person's password\n"); return 1; }
        char name[32], pw[48]; take2(a, name, 32, pw, 48);
        int j = user_find(name);
        if (j < 0) { puts("  no such user\n"); pw_wipe(pw, 48); return 1; }
        if (j == cur_user) { puts("  already signed in as "); puts(acct_name); putc(10); pw_wipe(pw, 48); return 1; }
        int ok = pw[0] ? user_pw_ok(j, pw) : (login_admin || !users[j].has_pw);
        if (!ok) { puts(pw[0] ? "  wrong password\n" : "  usage: su NAME PASSWORD\n"); pw_wipe(pw, 48); return 1; }
        user_apply(j); users_save();
        puts("  signed in as "); puts(acct_name); puts("  (id "); putu(login_uid); puts(login_admin ? ", admin)\n" : ")\n");
        pw_wipe(pw, 48); return 1;
    }
    if (kstarts(line, "setname ")) {
        char nm[32]; scpy(nm, line + 8, 32); int L = (int)kstrlen(nm); while (L && nm[L - 1] == ' ') nm[--L] = 0;
        if (!user_name_ok(nm)) { puts("  use a name of letters, digits, _ or -\n"); return 1; }
        int o = user_find(nm); if (o >= 0 && o != cur_user) { puts("  that name is already used\n"); return 1; }
        scpy(users[cur_user].name, nm, 32); user_apply(cur_user); users_save(); user_make_home(nm);
        puts("  hello, "); puts(acct_name); putc(10); return 1;
    }
    if (kstreq(line, "whoami")) { puts("  "); puts(acct_name); putc(10); return 1; }
    return 0;
}
/* the Users page inside Settings: add and remove people. Passwords leave the box as soon as they are hashed. */
static void set_note(const char *s, int bad) { scpy(set_msg, s, 80); set_bad = bad; }
static void set_field(int x, int y, int w, int h, const char *text, const char *hint, int on) {
    rrect(x, y, w, h, 8, C_PANEL, 235); rstroke(x, y, w, h, 8, on ? ACC : 0xFFFFFF, on ? 220 : 45);
    int ty = y + (h - F_UI.h) / 2;
    if (text && text[0]) ftext(x + 10, ty, text, C_TXT, &F_UI); else ftext(x + 10, ty, hint, C_DIM, &F_UI);
    if (on && text && (ticks / 40) % 2 == 0) fill(x + 12 + ftw(text, &F_UI), ty, 2, F_UI.h, ACC);
}
static void set_users_draw(int x, int y, int w, int h) {
    (void)h;
    if (set_from && user_nth(set_from) < 0) set_from = 0;
    ftext(x + 18, y + 12, "Users", C_TXT, &F_TITLE);
    button(x + w - 110, y + 12, 92, 28, "Back", 0);
    ftext(x + 18, y + 48, "Signed in as", C_DIM, &F_SM);
    ftext(x + 110, y + 46, acct_name, C_TXT, &F_UIB);
    ftext(x + 110 + ftw(acct_name, &F_UIB) + 8, y + 48, login_admin ? "admin" : "user", ACC, &F_SM);
    ftext(x + 18, y + 72, "Passwords are stored as a salted SHA-256 hash, never as text.", C_DIM, &F_SM);
    int shown = 0, total = user_count();
    for (int row = 0; row < 6; row++) {
        int i = user_nth(set_from + row); int ry = y + 104 + row * 32;
        if (i < 0) break;
        shown++;
        rrect(x + 12, ry, w - 24, 28, 8, 0xFFFFFF, i == cur_user ? 28 : 12);
        ftext(x + 22, ry + 5, users[i].name, C_TXT, &F_UI);
        char id[16]; num_str(users[i].uid, id); ftext(x + 200, ry + 5, id, C_DIM, &F_SM);
        ftext(x + 260, ry + 5, users[i].admin ? "Admin" : "User", users[i].admin ? ACC : C_DIM, &F_UI);
        if (i != cur_user) button(x + w - 100, ry + 1, 76, 26, "Remove", 2);
    }
    if (!shown) ftext(x + 22, y + 112, "No users yet", C_DIM, &F_UI);
    if (total > 6) { button(x + 18, y + 300, 80, 26, "Earlier", 0); button(x + 108, y + 300, 80, 26, "Later", 0); }
    if (!login_admin) { ftext(x + 18, y + 348, "Only an admin can add or remove users.", C_DIM, &F_UI); }
    else {
        ftext(x + 18, y + 336, "New user", C_TXT, &F_UIB);
        char dots[24]; int dn = set_pn > 20 ? 20 : set_pn; for (int i = 0; i < dn; i++) dots[i] = '*'; dots[dn] = 0;
        set_field(x + 18, y + 364, 246, 34, set_nm, "Name", set_focus == 1);
        set_field(x + 276, y + 364, 246, 34, dots, "Password (optional)", set_focus == 2);
        rrect(x + 18, y + 412, 18, 18, 4, set_adm ? ACC : 0x1E293B, 255); rstroke(x + 18, y + 412, 18, 18, 4, 0xFFFFFF, 50);
        if (set_adm) ftext(x + 22, y + 413, "x", 0x06121A, &F_SM);
        ftext(x + 44, y + 413, "Admin", C_TXT, &F_UI);
        button(x + 160, y + 406, 120, 28, "Add user", 1);
    }
    if (set_msg[0]) ftext(x + 18, y + 456, set_msg, set_bad ? 0xFCA5A5 : 0x86EFAC, &F_SM);
}
static void set_users_go(void) {
    char err[80]; set_nm[set_nn] = 0; set_pw[set_pn] = 0;
    int ok = user_add(set_nm, set_pw, set_adm, err, 80);
    set_note(ok ? "User added. The password was hashed and is not kept." : err, !ok);
    if (ok) { pw_wipe(set_nm, 32); pw_wipe(set_pw, 48); set_nn = set_pn = set_adm = 0; }
    else { pw_wipe(set_pw, 48); set_pn = 0; }
}
static void set_users_mouse(int lx, int ly, int kind, int w) {
    if (kind != 1) return;
    if (inr(lx, ly, w - 110, 12, 92, 28)) { set_page = 0; pw_wipe(set_pw, 48); set_pn = 0; set_focus = 0; return; }
    for (int row = 0; row < 6; row++) {
        int i = user_nth(set_from + row); int ry = 104 + row * 32; if (i < 0) break;
        if (i != cur_user && inr(lx, ly, w - 100, ry + 1, 76, 26)) { char err[80]; int ok = user_remove(i, err, 80); set_note(ok ? "User removed. Their home folder was kept." : err, !ok); return; }
        if (login_admin && inr(lx, ly, 250, ry, 80, 28)) { char err[80]; int ok = user_role(i, !users[i].admin, err, 80); set_note(err, !ok); return; }
    }
    if (user_count() > 6 && inr(lx, ly, 18, 300, 80, 26) && set_from >= 6) set_from -= 6;
    if (user_count() > 6 && inr(lx, ly, 108, 300, 80, 26) && user_nth(set_from + 6) >= 0) set_from += 6;
    if (!login_admin) return;
    if (inr(lx, ly, 18, 364, 246, 34)) { set_focus = 1; return; }
    if (inr(lx, ly, 276, 364, 246, 34)) { set_focus = 2; return; }
    if (inr(lx, ly, 18, 408, 130, 26)) { set_adm = !set_adm; return; }
    if (inr(lx, ly, 160, 406, 120, 28)) set_users_go();
}
static void set_users_key(char c) {
    if (!set_page || !login_admin) { if (c == 27) set_page = 0; return; }
    if (c == 27) { set_page = 0; pw_wipe(set_pw, 48); set_pn = 0; set_focus = 0; return; }
    if (c == '\t') { set_focus = set_focus == 1 ? 2 : 1; return; }
    if (c == '\n') { set_users_go(); return; }
    if (!set_focus) set_focus = 1;
    char *buf = set_focus == 2 ? set_pw : set_nm; int *n = set_focus == 2 ? &set_pn : &set_nn; int max = set_focus == 2 ? 47 : 31;
    if (c == 8 || c == 127) { if (*n) buf[--*n] = 0; return; }
    if (c >= 32 && c < 127 && *n < max) buf[(*n)++] = c;
}
static void lock_key(char c) {                       /* typing on the lock screen */
    if (!acct_has_pw) { unlock(); return; }
    if (c == 10) { pw_buf[pw_n] = 0; if (acct_check(pw_buf)) unlock(); else pw_err_t = ticks ? ticks : 1; pw_n = 0; return; }
    if (c == 27) { pw_n = 0; return; }
    if (c == 8) { if (pw_n) pw_n--; return; }
    if (c >= 32 && c < 127 && pw_n < 60) pw_buf[pw_n++] = c;
}

static void draw_lock(int off) {
    for (int y = 0; y < FH - off; y++) cpy32(bb + y * FW, blurp + (y + off) * FW, (uint32_t)FW);
    if (off) shade(0, FH - off, FW, off, 0, 0);
    shade(0, 0, FW, FH - off, 0x000000, 70);
    int dy = -off;
    char t[8], d[40]; clock_str(t); date_str(d, 1);
    ftc(FW / 2, dy + 92, t, 0xFFFFFF, &F_BIG);
    ftc(FW / 2, dy + 92 + F_BIG.h, d, 0xE2E8F0, &F_MID);
    aadisc(FW / 2, dy + 430, 62, 0xFFFFFF, 40); rstroke(FW / 2 - 62, dy + 368, 124, 124, 62, 0xFFFFFF, 90);
    blit(&IMG_LOGO120, FW / 2 - 66, dy + 364, 255);
    ftc(FW / 2, dy + 508, acct_name, 0xFFFFFF, &F_TITLE);
    int pw = 300, px = (FW - pw) / 2, py = dy + 556;
    glass(px, py, pw, 40, 20, 0xFFFFFF, 40, 255); rstroke(px, py, pw, 40, 20, 0xFFFFFF, 80);
    if (acct_has_pw) {
        int shake = (pw_err_t && ticks - pw_err_t < 30) ? (int)((ticks / 2) % 2 ? 8 : -8) : 0;
        if (pw_n) { for (int i = 0; i < pw_n && i < 20; i++) aadisc(FW / 2 - pw_n * 7 + 7 + i * 14 + shake, py + 20, 4, 0xFFFFFF, 255); }
        else ftc(FW / 2 + shake, py + (40 - F_UI.h) / 2, "Type your password and press Enter", C_DIM, &F_UI);
        if (pw_err_t && ticks - pw_err_t < 200) ftc(FW / 2, py + 50, "Wrong password - try again", 0xFCA5A5, &F_UI);
    } else ftc(FW / 2, py + (40 - F_UI.h) / 2, "Click or press any key to unlock", C_TXT, &F_UI);
    ftc(FW / 2, dy + FH - 36, "Tenketsu OS - written from scratch", 0xCBD5E1, &F_SM);
    if (!off) fx_lock_particles();
    ux_lock_widgets(off);
}
static void draw_toast(void) {
    if (!toast_t) return;
    uint32_t t = ticks - toast_t; if (t > 700) return;
    int slide = t < 30 ? (int)(30 - t) * 12 : t > 660 ? (int)(t - 660) * 9 : 0;
    int w = 330, h = 78, x = FW - w - 14 + slide, y = TOPH + 12;
    shadow(x, y, w, h, 16);
    glass(x, y, w, h, 16, 0x0B1020, 150, 255); rstroke(x, y, w, h, 16, 0xFFFFFF, 60);
    blit(&IMG_LOGO40, x + 14, y + 17, 255);
    ftext(x + 66, y + 16, notif_n ? notif_title[0] : "Tenketsu OS", C_TXT, &F_UIB);
    ftext(x + 66, y + 38, notif_n ? notif_text[0] : "", C_DIM, &F_SM);
}

#include "shell_ui.c"
#include "shell_ui2.c"
#include "w11_snap.c"
#include "w11_vdesk.c"
#include "w11_widgets.c"
static int start_power_click(void) { ui_qs_open = ui_nc_open = 0; ui_power_open = 1; return 1; }
#include "extE.c"
#include "extF.c"
static void stu_open(void) { }
static void stu_draw(int x, int y, int w, int h) { ux_startup_draw(x, y, w, h); }
static void stu_mouse(int lx, int ly, int kind) { if (kind == 1) ux_startup_click(lx, ly, 460); }
static void stu_key(char c) { (void)c; }
static void stu_tick(void) { }
static const ExtApp EXT_SYS[] = { { "Startup Apps", "startup", "Apps that open when you sign in", 460, 440, 0, 0x34D399, 0x0F766E, "On", stu_open, stu_draw, stu_mouse, stu_key, stu_tick } };
static int panels_open(void) { return ui_qs_open || ui_power_open || ui_ctx_open || ui_emo_open || ui_clip_open || ui_nc_open || ux_osk_open; }
static void panels_close(void) { ui_qs_open = ui_power_open = ui_ctx_open = ui_emo_open = ui_clip_open = ui_nc_open = 0; wg_close_all(); vd_close(); }
static int alttab_ids[NMAX], alttab_n;
static void snap_top(int where) {
    int a = top_app(); if (a < 0) return; Win *w = &W[a];
    if (where == 0) { w->x = 6; w->y = TOPH + 6; } else if (where == 1) { w->x = FW - w->w - 6; w->y = TOPH + 6; }
    else if (where == 2) { w->x = (FW - w->w) / 2; w->y = TOPH + (FH - TOPH - TBH - 8 - w->h) / 2; if (w->y < TOPH + 4) w->y = TOPH + 4; }
    else w->min = 1;
}
static void tenketsu_one_toggle(void) {               /* the on-device Tenketsu One assistant (A_ASSIST) */
    if (W[A_ASSIST].open && win_shown(A_ASSIST) && top_app() == A_ASSIST) close_app(A_ASSIST); else open_app(A_ASSIST);
}
static void handle_shortcut(int sc) {
    if (locked) { if (sc == SC_WIN && !acct_has_pw) unlock(); return; }
    if (snap_shortcut(sc) || vd_shortcut(sc) || wg_shortcut(sc)) return;
    if (sc >= SC_WIN_1 && sc <= SC_WIN_9) {                                  /* Win+1..9: the n-th taskbar app */
        int it[NMAX + TB_PINNED], n = dock_items(it), k = sc - SC_WIN_1;
        if (k < n) { int a = it[k]; if (W[a].open && top_app() == a) W[a].min = 1; else open_app(a); }
        return;
    }
    switch (sc) {
    case SC_WIN_S: panels_close(); start_open(); break;
    case SC_WIN_C: tenketsu_one_toggle(); break;
    case SC_WIN: panels_close(); if (launcher) launcher = 0; else start_open(); break;
    case SC_WIN_D: show_desktop(); break;
    case SC_WIN_E: open_app(A_FILES); break;
    case SC_WIN_L: lock_now(); break;
    case SC_WIN_DOT: ui_emo_open = !ui_emo_open; break;
    case SC_WIN_V: ui_clip_open = !ui_clip_open; break;
    case SC_WIN_I: open_app(A_SET); break;
    case SC_WIN_A: ui_qs_open = !ui_qs_open; break;
    case SC_WIN_N: ui_nc_open = !ui_nc_open; break;
    case SC_WIN_LEFT: snap_top(0); break; case SC_WIN_RIGHT: snap_top(1); break; case SC_WIN_UP: snap_top(2); break; case SC_WIN_DOWN: snap_top(3); break;
    case SC_WIN_PLUS: ux_mag_on = 1; break; case SC_WIN_MINUS: ux_mag_on = 0; break;
    case SC_WIN_CTRL_O: ux_osk_open = !ux_osk_open; break;
    case SC_ALT_TAB: case SC_ALT_SHIFT_TAB:
        alttab_n = ui_alttab_list(alttab_ids); if (alttab_n < 1) break;
        if (!alttab) { alttab = 1; alttab_sel = alttab_n > 1 ? 1 : 0; }
        else alttab_sel = (alttab_sel + (sc == SC_ALT_TAB ? 1 : alttab_n - 1)) % alttab_n;
        break;
    case SC_ALT_UP: if (alttab) { alttab = 0; if (alttab_sel < alttab_n) raise_app(alttab_ids[alttab_sel]); } break;
    case SC_ALT_F4: { int a = top_app(); if (a >= 0) close_app(a); else ui_power_open = 1; } break;
    case SC_CTRL_ALT_DEL: open_app(A_TASK); break;
    case SC_PRTSC: snap_wait = 1; snap_t = ticks - 300; notify("Screenshot taken", "Open the Snipping Tool to see it or set it as wallpaper"); break;
    case SC_CTRL_V: if (clip_n) paste_text(clip_hist[0]); break;
    case SC_F2: if (top_app() == A_FILES && fsel >= 0) { files_rename_start(); } break;
    case SC_CTRL_SHIFT_C: if (top_app() == A_FILES && fsel >= 0) { clip_set(FS[fsel].name); notify("Copied", FS[fsel].name); } break;
    default: break;
    }
}
/* ================================================================== input */
static int rsz_app = -1;
static int drag_app = -1, drag_dx, drag_dy, cap_app = -1, prev_l, prev_r;
static void unlock(void) { if (!unlocking && locked) { unlocking = 1; unlock_t = ticks; } }
static void on_press(int x, int y) {
    fx_click_ripple(x, y);
    if (locked) { if (!acct_has_pw) unlock(); return; }
    if (x >= FW - 8 && y >= FH - TBH) { show_desktop(); return; }          /* show-desktop sliver, bottom-right corner */
    if (vd_open && y < FH - TBH) { vd_click(x, y); return; }                 /* Task View covers the desktop */
    if (wg_any_open() && wg_click(x, y)) return;                             /* Widgets / Run / Win+X */
    if (snap_click(x, y)) return;                                            /* snap layouts flyout */
    if (ui_power_open) { if (!ui_power_click(x, y)) ui_power_open = 0; return; }
    if (ux_osk_open && ux_osk_click(x, y)) return;
    if (ui_qs_open) { if (ui_qs_click(x, y)) return; ui_qs_open = 0; if (dock_hit(x, y) == -12) return; }
    if (ui_ctx_open) { int u = ui_ctx_click(x, y); ui_ctx_open = 0; if (u) return; }
    if (ui_emo_open) { if (ui_emo_click(x, y)) return; ui_emo_open = 0; }
    if (ui_clip_open) { if (ui_clip_click(x, y)) return; ui_clip_open = 0; }
    if (ui_nc_open) { if (ui_nc_click(x, y)) return; ui_nc_open = 0; if (dock_hit(x, y) == -13) return; }
    if (launcher) { if (y >= FH - TBH && dock_hit(x, y) == -10) { launcher = 0; return; } if (y < FH - TBH) { launcher_click(x, y); return; } launcher = 0; }
    if (y >= FH - TBH) {                                                  /* taskbar */
        int d = dock_hit(x, y);
        if (d == -10 || d == -11) start_open();
        else if (d == -12) { ui_nc_open = 0; ui_qs_open = !ui_qs_open; }
        else if (d == -13) { ui_qs_open = 0; ui_nc_open = !ui_nc_open; }
        else if (d == -14) vd_toggle();
        else if (d == -15) wg_taskbar_click();
        else if (d == -16) tenketsu_one_toggle();
        else if (d >= 0) { if (W[d].open && top_app() == d && !W[d].min) W[d].min = 1; else open_app(d); }
        return;
    }
    if (slides_present && W[A_SLIDES].open) { raise_app(A_SLIDES); app_mouse(A_SLIDES, x - W[A_SLIDES].x - 1, y - W[A_SLIDES].y - TITLEH - 1, 1, W[A_SLIDES].w - 2, W[A_SLIDES].h - TITLEH - 2); return; }
    for (int i = NZ - 1; i >= 0; i--) {
        int a = Z[i]; Win *w = &W[a];
        if (!win_shown(a) || !inr(x, y, w->x, w->y, w->w, w->h)) continue;
        raise_app(a);
        if (y < w->y + TITLEH) {
            { int k = cap_hit(w, x, y); if (k >= 0) { if (k == 0) close_app(a); else if (k == 1) w->min = 1; else toggle_max(a); return; } }
            static uint32_t lt_t; static int lt_a = -1;
            if (lt_a == a && ticks - lt_t < 40) { toggle_max(a); lt_a = -1; return; }
            lt_a = a; lt_t = ticks;
            if (w->max) return;
            drag_app = a; drag_dx = x - w->x; drag_dy = y - w->y; shk_lastx = x; shk_n = 0; return;
        }
        if (resizable(a) && !w->max && x >= w->x + w->w - 18 && y >= w->y + w->h - 18) { rsz_app = a; return; }
        cap_app = a; app_mouse(a, x - w->x - 1, y - w->y - TITLEH - 1, 1, w->w - 2, w->h - TITLEH - 2);
        return;
    }
}
static void on_right(int x, int y) {
    if (locked || launcher) return;
    if (panels_open()) panels_close();
    for (int i = NZ - 1; i >= 0; i--) {
        int a = Z[i]; Win *w = &W[a];
        if (!win_shown(a) || !inr(x, y, w->x, w->y, w->w, w->h)) continue;
        raise_app(a);
        if (y >= w->y + TITLEH) app_mouse(a, x - w->x - 1, y - w->y - TITLEH - 1, 4, w->w - 2, w->h - TITLEH - 2);
        return;
    }
    if (y < FH - TBH) ui_ctx_show(x, y);
}
static void on_drag(int x, int y) {
    if (rsz_app >= 0) { Win *w = &W[rsz_app]; int nw = x - w->x, nh = y - w->y; if (nw < 380) nw = 380; if (nh < 260) nh = 260; if (w->x + nw > FW) nw = FW - w->x; if (w->y + nh > FH - 8) nh = FH - 8 - w->y; w->w = nw; w->h = nh; return; }
    if (drag_app >= 0) {
        int dx = x - shk_lastx;
        if (dx > 25 || dx < -25) {
            int d = dx > 0 ? 1 : -1;
            if (d != shk_dir) { if (ticks - shk_t > 70) shk_n = 0; shk_n++; shk_t = ticks; shk_dir = d; }
            shk_lastx = x;
            if (shk_n >= 5) { for (int a = 0; a < NAPP; a++) if (a != drag_app && W[a].open) W[a].min = 1; shk_n = 0; notify("Shake", "Other windows minimised"); }
        }
        int nx = x - drag_dx, ny = y - drag_dy;
        if (ny < TOPH) ny = TOPH; if (ny > FH - 60) ny = FH - 60;
        if (nx < -W[drag_app].w + 80) nx = -W[drag_app].w + 80; if (nx > FW - 80) nx = FW - 80;
        W[drag_app].x = nx; W[drag_app].y = ny;
        snap_drag(drag_app, x, y);
    } else if (cap_app >= 0 && W[cap_app].open) { Win *w = &W[cap_app]; app_mouse(cap_app, x - w->x - 1, y - w->y - TITLEH - 1, 2, w->w - 2, w->h - TITLEH - 2); }
}
static void on_release(int x, int y) {
    if (cap_app >= 0 && W[cap_app].open) { Win *w = &W[cap_app]; app_mouse(cap_app, x - w->x - 1, y - w->y - TITLEH - 1, 3, w->w - 2, w->h - TITLEH - 2); }
    if (drag_app >= 0) snap_release(drag_app, x, y);
    drag_app = -1; cap_app = -1; rsz_app = -1;
}

#include "tsh.c"
#include "sched.c"
#include "linux.c"
#include "vfs.c"
#include "usb.c"
#include "nvme.c"
#include "ahci.c"
#include "acpi.c"
#include "smp.c"
#include "hda.c"
#include "hdamic.c"
#include "fat.c"
#include "diag.c"
#include "linuxfs.c"
#include "win32.c"
#include "runfile.c"
#include "install.c"
#include "process.c"
#include "gfx.c"
/* a person's home folder on disk, owned by them. An old disk with no owner field is left as it is. */
static void user_make_home(const char *name) {
    if (!vfs_ok || !name || !name[0] || kstrlen(name) > 31) return;
    char p[48]; scpy(p, "/home/", 48); scat(p, name);
    uint32_t ino = vfs_lookup(p);
    if (ino) { Inode n; iget(ino, &n); if (n.type != IT_DIR) return; }
    else { ino = vfs_create(p, IT_DIR); if (!ino) return; }
    int u = user_find(name); Inode n; iget(ino, &n);
    n.uid = u >= 0 && users[u].uid ? users[u].uid : (login_uid ? login_uid : 1000);
    n.mode = (uint16_t)(0x8000u | 0755u);
    iput(ino, &n); sb_save();
}
static void user_seal_disk(void) { if (!vfs_ok) return; vfs_seal("/home/.users"); vfs_seal("/home/.account"); }
/* the flat file list is /home. A person who is not an admin may read world-readable files, not the password store. */
static int shell_home_ok(const char *name, int need) {
    if (login_admin) return 1;
    if (!name || !name[0] || name[0] == '.' || kstrlen(name) > 40) return 0;
    for (const char *s = name; *s; s++) if (*s == '/' || *s == '\\') return 0;
    if (!vfs_ok) return need == 4;
    char p[64]; scpy(p, "/home/", 64); scat(p, name);
    uint32_t home = vfs_lookup("/home"), ino = vfs_lookup(p);
    if (need & 2) { if (!vfs_may(home, 3)) return 0; if (ino && !vfs_may(ino, 2)) return 0; return 1; }
    if (!ino) return 1;
    return vfs_may(ino, 4);
}
/* ================================================================== terminal extras: files + open */
static int term_extra(char *line) {
    if (diag_cmd(line)) return 1;
    if (install_cmd(line)) return 1;
    if (acct_cmd(line)) return 1;
    if (tasks_cmd(line)) return 1;
    if (usb_cmd(line)) return 1;
    if (nvme_cmd(line)) return 1;
    if (sata_cmd(line)) return 1;
    if (mm_cmd(line)) return 1;
    if (acpi_cmd(line)) return 1;
    if (smp_cmd(line)) return 1;
    if (hda_cmd_term(line)) return 1;
    if (hda_mic_term(line)) return 1;
    if (fat_cmd(line)) return 1;
    if (vfs_cmd(line)) return 1;
    if (run_file_cmd(line)) return 1;
    if (linux_cmd(line)) return 1;
    if (win_cmd(line)) return 1;
    if (tsh_extra(line)) return 1;
    if (net_cmd(line)) return 1;
    if (kstreq(line, "disk")) { puts("  "); puts(stor_status); puts("  -  saves: "); putu(stor_saves); putc(10); return 1; }
    if (kstreq(line, "sync")) { puts(stor_save() ? "  saved to disk" : "  no disk"); putc(10); return 1; }
    if (kstreq(line, "ls")) { for (int i = 0; i < NFILE; i++) if (FS[i].used && FS[i].name[0] != '.') { puts("  "); puts(FS[i].name); puts("   "); putu((uint32_t)FS[i].len); puts(" B\n"); } return 1; }
    if (kstarts(line, "cat ")) { if (!shell_home_ok(line + 4, 4)) { puts("  permission denied\n"); return 1; } int i = fs_find(line + 4); if (i < 0) { puts("  no such file\n"); return 1; } puts(FS[i].data); if (FS[i].len && FS[i].data[FS[i].len - 1] != '\n') putc('\n'); return 1; }
    if (kstarts(line, "rm ")) { if (!shell_home_ok(line + 3, 2)) { puts("  permission denied\n"); return 1; } int i = fs_find(line + 3); if (i < 0) puts("  no such file\n"); else { to_bin(i); puts("  moved to the Recycle Bin\n"); } return 1; }
    if (kstarts(line, "touch ")) { if (!shell_home_ok(line + 6, 2)) { puts("  permission denied\n"); return 1; } fs_create(line + 6); return 1; }
    if (kstarts(line, "write ")) {          /* write name text... */
        char *p = line + 6, n[28]; int k = 0; while (*p && *p != ' ' && k < 27) n[k++] = *p++; n[k] = 0; while (*p == ' ') p++;
        if (!shell_home_ok(n, 2)) { puts("  permission denied\n"); return 1; }
        int i = fs_create(n); if (i >= 0) { int L = FS[i].len, m = (int)kstrlen(p); if (L + m + 1 < FMAX) { kmemcpy(FS[i].data + L, p, (uint32_t)m); FS[i].data[L + m] = '\n'; FS[i].len = L + m + 1; FS[i].data[FS[i].len] = 0; } }
        return 1;
    }
    if (kstreq(line, "apps")) { for (int a = 0; a < NAPP; a++) { if (AI[a].cmd[0] == '_') continue; puts("  "); puts(AI[a].cmd); if (AI[a].store && !W[a].inst) puts("  (App Store)"); putc('\n'); } return 1; }
    if (kstarts(line, "open ")) {
        for (int a = 0; a < NAPP; a++) if (kstreq(line + 5, AI[a].cmd) || kstreq(line + 5, AI[a].name)) { want_open = a; puts("  opening "); puts(AI[a].name); putc('\n'); return 1; }
        puts("  no app called "); puts(line + 5); puts("  (type apps)\n"); return 1;
    }
    return 0;
}

/* ================================================================== crash screen + boot */
static void panic_screen(const char *msg, uint32_t err) {
    if (gfx_on && fb) {
        bb = fb; tgt = fb; FW = FPITCH;
        for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) fb[y * FPITCH + x] = 0x1E0B14;
        ftext(80, 120, "Tenketsu OS stopped to protect your computer.", 0xFFFFFF, &F_TITLE);
        ftext(80, 170, msg, 0xFCA5A5, &F_MID);
        char b[16]; num_str(err, b); ftext(80, 220, "error code", C_DIM, &F_UI); ftext(170, 220, b, 0xFFFFFF, &F_UIB);
        ftext(80, 270, "Saving a crash report to the USB stick...", C_DIM, &F_UI);
        int r = diag_panic_save();
        fill(80, 270, FW - 160, 30, 0x1E0B14);
        ftext(80, 270, r == 0 ? "A crash report was saved to the USB stick: tenketsu/bootlog.txt - please send it to us." : "Could not save a crash report (no Tenketsu boot stick).", C_DIM, &F_UI);
        return;
    }
    set_color(WHITE, RED); puts("\n Tenketsu OS stopped: "); puts(msg); puts(" (error "); puthex(err); puts(") \n");
}
static void splash(void) {
    fx_boot_sound();
    for (int i = 0; i <= 40; i++) { fx_boot_frame(i, 40); flip(); uint32_t t0 = ticks; while (ticks - t0 < 6) { fx_tick(); __asm__ volatile("hlt"); } }
}

static void desktop(void) {
    gfx_on = 1;
    MW = FW; MH = FH;
    mouse_init();
    usb_init();                                       /* USB keyboard, mouse and pen drives */
    nvme_init();                                      /* NVMe SSD, read-only */
    ahci_init();                                      /* SATA disks, read-only */
    acpi_init();                                      /* ACPI: tables, power off, restart, CPU cores */
    smp_init();                                       /* wake the other CPU cores */
    hda_init();                                       /* HD Audio: real speakers */
    hda_mic_init();                                   /* ... and the microphone */
    cpu_detect();
    diag_boot();                                      /* hardware list + boot log -> tenketsu/bootlog.txt on the boot stick */
    WALLS[0] = (const uint32_t *)_binary_wall0_raw_start; BLURS[0] = (const uint32_t *)_binary_wall0b_raw_start;
    WALLS[1] = (const uint32_t *)_binary_wall1_raw_start; BLURS[1] = (const uint32_t *)_binary_wall1b_raw_start;
    WALLS[2] = (const uint32_t *)_binary_wall2_raw_start; BLURS[2] = (const uint32_t *)_binary_wall2b_raw_start;
    WALLS[3] = (const uint32_t *)_binary_wall3_raw_start; BLURS[3] = (const uint32_t *)_binary_wall3b_raw_start;
    set_wallpaper(0);
    bloom_wallpaper();                                /* default: Bloom, drawn at the screen's own size */
    bb = kmalloc((uint32_t)(FW * FH * 4)); tgt = bb;
    ext_register(EXT_EXTRA, (int)(sizeof(EXT_EXTRA) / sizeof(EXT_EXTRA[0])));
    ext_register(EXT_SYS, 1);
    ext_register(EXT_E, 2);
    ext_register(EXT_J, 1);
    ext_register(EXT_F, 1);
    install_register();
    ext_register(EXT_A, 10); ext_register(EXT_B, 10); ext_register(EXT_C, 10); ext_register(EXT_D, 10);
    pw_register();                                      /* windows for SDK programs (gfx.c) */
    for (int a = 0; a < NAPP; a++) W[a].inst = !AI[a].store;
    fs_init();
    stor_init();
    acct_load();
    dbg(mm_selftest() ? "memory manager self-test: PASS" : "memory manager self-test: FAIL"); dbgn("  free page frames: ", pmm_total - pmm_used);
    if (mm_nrgn) {
        dbgn("memory: firmware map regions ", (uint32_t)mm_nrgn); dbgn("memory: free RAM MB ", mm_usable_kb / 1024);
        dbgn("memory: kernel heap limit MB ", kheap_end >> 20); dbgn("memory: kernel starts at KB ", (uint32_t)(uintptr_t)kernel_start >> 10); dbgn("memory: kernel ends at KB ", heap_start >> 10);
        for (int i = 0; i < mm_nrgn; i++) if (mm_rgn[i].type != 1 && mm_rgn[i].base < heap_start && mm_rgn[i].base + mm_rgn[i].len > (uint32_t)(uintptr_t)kernel_start) {
            dbgn("memory: reserved region at KB ", (uint32_t)(mm_rgn[i].base >> 10)); dbgn("memory:   size KB ", (uint32_t)(mm_rgn[i].len >> 10)); dbgn("memory:   type ", mm_rgn[i].type);
        } dbg(mm_kernel_ok ? "memory: kernel in free RAM\n" : "memory: WARNING kernel overlaps reserved RAM\n");
    } else dbg("memory: no firmware map, using the size guess\n");
    { int r = crypto_selftest(); dbg("Tenketsu crypto self-test: "); dbg(r == 31 ? "ALL PASS" : "FAIL"); dbgn("  mask=", (uint32_t)r); }
    outc = term_putc; clearfn = term_clear; out_width = TCOLS; extra_cmd = term_extra; tsh_key_hook = tsh_key;
    splash();
    uint32_t last = 0;
    for (;;) {
        rtc_read(&ch_, &cm_, &cs_, &cd_, &cmo_, &cy_);
        while (sc_tail != sc_head) { int sc = scq[sc_tail]; sc_tail = (uint8_t)((sc_tail + 1) & 31); handle_shortcut(sc); }
        { static uint32_t last_in; static int lmx, lmy; if (mx != lmx || my != lmy || khead != ktail || mev_head != mev_tail) { last_in = ticks; lmx = mx; lmy = my; if (ss_on) { ss_on = 0; mmoved = 1; } } if (!locked && !ss_on && ticks - last_in > 12000) ss_on = 1; }
        if (night_auto) { int nl = (ch_ >= 19 || ch_ < 6); if (nl != night_last) { night_light = nl; night_last = nl; } }
        while (haskey()) {
            char c = kbuf[ktail++];
            if (locked) { if (!unlocking) lock_key(c); continue; }
            if (c == 27 && (panels_open() || alttab)) { panels_close(); ux_osk_open = 0; alttab = 0; continue; }
            if (vd_open && vd_key(c)) continue;
            if (wg_any_open() && wg_key(c)) continue;
            if (launcher) { launcher_key(c); continue; }
            int a = top_app();
            if (a >= 0) app_key(a, c);
        }
        while (mev_tail != mev_head) {                  /* every press/release, in order, from the mouse driver */
            struct mevent e; e.type = mev[mev_tail].type; e.x = mev[mev_tail].x; e.y = mev[mev_tail].y; mev_tail++;
            if (e.type == 1) { on_press(e.x, e.y); prev_l = 1; }
            else if (e.type == 0) { if (prev_l) on_release(e.x, e.y); prev_l = 0; }
            else if (e.type == 3) { on_right(e.x, e.y); prev_r = 1; }
            else prev_r = 0;
        }
        if (prev_l && (mbtn & 1) && mmoved) on_drag(mx, my);
        if (mwheel) {
            int z = mwheel; mwheel = 0;
            if (launcher) { start_scroll(z > 0 ? 1 : -1); z = 0; }
            for (int i = NZ - 1; i >= 0; i--) {
                int a = Z[i]; Win *w = &W[a];
                if (!win_shown(a) || !inr(mx, my, w->x, w->y, w->w, w->h)) continue;
                if (a == A_BROWSER) b_scroll_by(z * 80, w->h - TITLEH - BBAR - 32);
                else if (resizable(a) || a == A_TIPS) { char k = z > 0 ? K_DOWN : K_UP; int n = (z > 0 ? z : -z) * 2; for (int j = 0; j < n; j++) app_key(a, k); }
                break;
            }
        }
        if (want_open >= 0) { open_app(want_open); want_open = -1; }
        pw_desktop_tick();
        for (int a = 0; a < NAPP; a++) if (W[a].open) app_tick(a);
        fx_tick();
        stor_tick();
        if (unlocking && ticks - unlock_t >= 30) {
            unlocking = 0; locked = 0;
            static int first = 1; if (first) { first = 0; notify("Welcome to Tenketsu OS", "Everything on screen is written from scratch."); dbg("signed in\n"); diag_save(); }
            for (int i = 0; i < n_startup; i++) open_app(startup_apps[i]);
        }
        if (ticks - fps_t >= 100) { fps = frames; frames = 0; fps_t = ticks; for (int i = 0; i < 59; i++) fps_hist[i] = fps_hist[i + 1]; fps_hist[59] = fps; }
        if (mmoved || ticks - last >= 3) {
            mmoved = 0; last = ticks;
            if (ss_on) ss_draw();
            else if (locked && !unlocking) draw_lock(0);
            else {
                cpy32(bb, wallp, (uint32_t)(FW * FH));
                for (int i = 0; i < NZ; i++) if (win_shown(Z[i]) && !(Z[i] == A_SNIP && snap_wait)) draw_window(Z[i]);
                snap_draw();
                fx_draw_window_anims();
                if (vd_open) vd_draw();
                draw_dock();
                wg_draw();
                draw_toast();
                if (ui_qs_open) ui_qs_draw();
                if (ui_ctx_open) ui_ctx_draw();
                if (ui_emo_open) ui_emo_draw();
                if (ui_clip_open) ui_clip_draw();
                if (ui_nc_open) ui_nc_draw();
                if (ux_osk_open) ux_osk_draw();
                if (ui_power_open) ui_power_draw();
                if (alttab) ui_alttab_draw(alttab_sel);
                if (launcher) draw_launcher();
                if (slides_present && W[A_SLIDES].open) slides_draw_present();
                if (unlocking) { uint32_t t = ticks - unlock_t; int off = (int)(t * t * FH / 900); if (off < FH) draw_lock(off); }
            }
            fx_draw_ripples();
            if (night_light) shade(0, 0, FW, FH, 0xFF8A2A, 34);
            if (ux_mag_on) ux_mag_draw();
            if (snap_due()) snap_take();
            if (cursor_big) { const Img *c = &IMG_CURSOR; for (int j = 0; j < c->h * 2; j++) for (int i = 0; i < c->w * 2; i++) { const unsigned char *q = c->p + ((j / 2) * c->w + i / 2) * 4; if (q[3]) pbl(mx - 1 + i, my - 1 + j, ((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[2], q[3]); } }
            else blit(&IMG_CURSOR, mx - 1, my - 1, 255);
            flip(); frames++;
        }
        usb_poll();                                   /* USB keyboard / mouse reports */
        tasks_reap();                                 /* report + clean up finished programs */
        task_yield();                                 /* let running programs use the CPU */
        __asm__ volatile("hlt");
    }
}

/* ================================================================== start */
void kmain(uint32_t magic, struct mb_info *mb) {
    set_color(LGREY, BLACK);
    gdt_init();
    idt_init();
    timer_init(100);
    __asm__ volatile("sti");
    int ok = magic == 0x2BADB002;
    static struct mb_info mbc;                        /* copy the boot info before the heap can grow over it */
    if (ok) { for (uint32_t i = 0; i < sizeof mbc; i++) ((volatile uint8_t *)&mbc)[i] = ((uint8_t *)mb)[i]; mb = &mbc; }
    if (ok && (mb->flags & (1u << 6)) && mb->mmap_length) mm_read_map(mb->mmap_addr, mb->mmap_length);
    if (ok && (mb->flags & (1u << 31)) && mb->config_table) acpi_rsdp_hint = mb->config_table;   /* Tenketsu Boot passes the ACPI RSDP */
    mem_total_kb = (ok && (mb->flags & 1)) ? mb->mem_upper + 1024 : 0;
    heap = heap_start = ((uint32_t)kernel_end + 0xFFF) & ~0xFFFu;
    mm_limit_heap();
    stack_guard_init();
    task_init();
    pmm_init();
    vm_wp();                                          /* kernel writes to a shared page must fault and copy it */
    if (ok && (mb->flags & (1 << 12)) && mb->fb_type == 1 && mb->fb_bpp == 32 && mb->fb_addr < 0xFFFFFFFFull) {
        fb = (uint32_t *)(uint32_t)mb->fb_addr; FW = (int)mb->fb_width; FH = (int)mb->fb_height; FPITCH = (int)(mb->fb_pitch / 4);
        desktop();
    }
    /* no graphics: the classic text shell */
    vga_clear();
    char *line = kmalloc(128);
    cpu_detect();
    putc('\n'); logo(); putc('\n');
    set_color(DGREY, BLACK);
    puts("  [ok] memory segments (GDT)\n  [ok] interrupts (IDT, PIC)\n  [ok] timer 100 Hz\n  [ok] keyboard\n  [ok] ");
    putu(mem_total_kb / 1024); puts(" MB RAM\n\n");
    set_color(LGREY, BLACK); puts("  Type "); set_color(WHITE, BLACK); puts("help"); set_color(LGREY, BLACK); puts(" to see what I can do.\n\n");
    for (;;) {
        set_color(LCYAN, BLACK); puts("tenketsu"); set_color(DGREY, BLACK); puts(" > "); set_color(WHITE, BLACK);
        int n = 0;
        for (;;) {
            char c = getch();
            if (c == '\n') { putc('\n'); break; }
            if (c == '\b') { if (n) { n--; putc('\b'); } continue; }
            if (n < 126 && c >= ' ' && c < 127) { line[n++] = c; putc(c); }
        }
        line[n] = 0;
        run_cmd(line);
    }
}
