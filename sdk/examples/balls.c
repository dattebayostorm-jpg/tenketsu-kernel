/* Tenketsu SDK example: balls. A desktop window with bouncing balls (SDK 0.2 graphics).
   Click to add a ball, Space pauses, Q quits. About 60 lines of C, no C library. */
#define TK_MAIN
#include "tenketsu.h"

#define MAXB 40
static int bx[MAXB], by[MAXB], vx[MAXB], vy[MAXB], br[MAXB]; static tk_u32 bc[MAXB]; static int nb;
static tk_u32 seed = 12345;
static int rnd(int n) { seed = seed * 1103515245u + 12345u; return (int)((seed >> 16) % (tk_u32)n); }
static const tk_u32 COLS[6] = { 0x22D3EE, 0xF472B6, 0xFBBF24, 0x34D399, 0xA78BFA, 0xFB7185 };
static void add_ball(int x, int y) {
    if (nb >= MAXB) return;
    bx[nb] = x * 16; by[nb] = y * 16; vx[nb] = (rnd(7) - 3) * 16 + 20; vy[nb] = (rnd(7) - 3) * 16 - 30;
    br[nb] = 8 + rnd(14); bc[nb] = COLS[rnd(6)]; nb++;
}

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_window win;
    if (tk_window_open(&win, 480, 320, "Bouncing balls") < 0) { tk_print("could not open a window (run me on the Tenketsu desktop)\n"); return 1; }
    seed ^= (tk_u32)tk_ticks_ms();
    for (int i = 0; i < 6; i++) add_ball(60 + rnd(360), 60 + rnd(160));
    int paused = 0, frames = 0, total = 0; tk_u32 t0 = tk_ticks_ms(); int fps = 0;
    for (;;) {
        tk_event ev;
        while (tk_poll(&win, &ev)) {
            if (ev.type == TK_EV_CLOSE) { tk_print("SDK GFX BYE (window closed)\n"); return 0; }
            if (ev.type == TK_EV_DOWN) add_ball(ev.x, ev.y);
            if (ev.type == TK_EV_KEY && ev.key == ' ') paused = !paused;
            if (ev.type == TK_EV_KEY && (ev.key == 'q' || ev.key == 'Q')) { tk_print("SDK GFX KEY q\n"); tk_window_close(&win); tk_print("SDK GFX BYE\n"); return 0; }
        }
        if (!paused) for (int i = 0; i < nb; i++) {
            vy[i] += 6;                                              /* gravity */
            bx[i] += vx[i]; by[i] += vy[i];
            int r = br[i] * 16;
            if (bx[i] < r) { bx[i] = r; vx[i] = -vx[i]; }
            if (bx[i] > win.w * 16 - r) { bx[i] = win.w * 16 - r; vx[i] = -vx[i]; }
            if (by[i] > win.h * 16 - r) { by[i] = win.h * 16 - r; vy[i] = -vy[i] * 9 / 10; }
            if (by[i] < r) { by[i] = r; vy[i] = -vy[i]; }
        }
        for (int y = 0; y < win.h; y++) { tk_u32 g = (tk_u32)(16 + y * 24 / win.h); tk_rect(&win, 0, y, win.w, 1, (g << 16) | (g << 8) | (g * 2 + 8)); }
        for (int i = 0; i < nb; i++) tk_circle(&win, bx[i] / 16, by[i] / 16, br[i], bc[i]);
        tk_text(&win, 14, 10, "Tenketsu SDK 0.2 - a real program in its own window", 0xFFFFFF, TK_FONT_BOLD);
        char b[12], line[64]; line[0] = 0;
        const char *parts[4] = { "balls: ", tk_itoa(nb, b), "   fps: ", 0 };
        int k = 0; for (int p = 0; p < 3; p++) for (const char *q = parts[p]; *q; q++) line[k++] = *q;
        char b2[12]; for (const char *q = tk_itoa(fps, b2); *q; q++) line[k++] = *q; line[k] = 0;
        tk_text(&win, 14, 34, line, 0x94A3B8, TK_FONT_SMALL);
        tk_text(&win, 14, win.h - 26, paused ? "paused - Space to go on" : "click: add a ball   Space: pause   Q: quit", 0x94A3B8, TK_FONT_SMALL);
        tk_show(&win);
        frames++; total++;
        if (total == 30) tk_print("SDK GFX OK (30 frames shown)\n");
        if (tk_ticks_ms() - t0 >= 1000) { fps = frames; frames = 0; t0 = tk_ticks_ms(); }
        tk_sleep_ms(16);
    }
}
