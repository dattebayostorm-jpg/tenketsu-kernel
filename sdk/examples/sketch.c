/* Tenketsu SDK example: sketch. Draw with the mouse in a window; keys 1-6 pick a colour, C clears,
   S saves the picture to /home/sketch.ppm (a normal image file other programs can open). */
#define TK_MAIN
#include "tenketsu.h"

static const tk_u32 PAL[6] = { 0xFFFFFF, 0x22D3EE, 0xF472B6, 0xFBBF24, 0x34D399, 0xF87171 };

static void ui(tk_window *w, int col, const char *msg) {
    tk_rect(w, 0, 0, w->w, 34, 0x111827);
    for (int i = 0; i < 6; i++) { tk_rect(w, 10 + i * 30, 7, 22, 20, PAL[i]); if (i == col) tk_rect(w, 10 + i * 30, 29, 22, 3, 0xFFFFFF); }
    tk_text(w, 200, 9, msg, 0xCBD5E1, TK_FONT_SMALL);
}
static void save(tk_window *w) {
    static char hdr[] = "P6\n000 000\n255\n";
    hdr[3] = (char)('0' + w->w / 100); hdr[4] = (char)('0' + w->w / 10 % 10); hdr[5] = (char)('0' + w->w % 10);
    hdr[7] = (char)('0' + w->h / 100); hdr[8] = (char)('0' + w->h / 10 % 10); hdr[9] = (char)('0' + w->h % 10);
    int fd = tk_open("/home/sketch.ppm", TK_WRITE); if (fd < 0) return;
    tk_write(fd, hdr, 15);
    static unsigned char row[3 * 1024];
    for (int y = 0; y < w->h; y++) {
        for (int x = 0; x < w->w; x++) { tk_u32 c = w->pix[y * w->w + x]; row[x * 3] = (unsigned char)(c >> 16); row[x * 3 + 1] = (unsigned char)(c >> 8); row[x * 3 + 2] = (unsigned char)c; }
        tk_write(fd, row, w->w * 3);
    }
    tk_close(fd);
}

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_window win;
    if (tk_window_open(&win, 560, 380, "Sketch") < 0) { tk_print("could not open a window\n"); return 1; }
    int col = 1, lx = -1, ly = -1;
    tk_clear(&win, 0x0B1020); ui(&win, col, "drag to draw  1-6 colour  C clear  S save"); tk_show(&win);
    tk_event ev;
    while (tk_wait(&win, &ev)) {                                  /* sleeps until something happens: no CPU used */
        if (ev.type == TK_EV_CLOSE) break;
        if (ev.type == TK_EV_DOWN) { lx = ev.x; ly = ev.y; if (ly < 34 && lx >= 10 && lx < 190) col = (lx - 10) / 30; }
        if (ev.type == TK_EV_DRAG && lx >= 0 && ly >= 34 && ev.y >= 34) {
            for (int o = -1; o <= 1; o++) { tk_line(&win, lx + o, ly, ev.x + o, ev.y, PAL[col]); tk_line(&win, lx, ly + o, ev.x, ev.y + o, PAL[col]); }
            lx = ev.x; ly = ev.y;
        }
        if (ev.type == TK_EV_UP) lx = -1;
        if (ev.type == TK_EV_KEY) {
            if (ev.key >= '1' && ev.key <= '6') col = ev.key - '1';
            if (ev.key == 'c' || ev.key == 'C') tk_rect(&win, 0, 34, win.w, win.h - 34, 0x0B1020);
            if (ev.key == 's' || ev.key == 'S') { save(&win); ui(&win, col, "saved to /home/sketch.ppm"); tk_show(&win); tk_print("SDK SKETCH SAVED\n"); continue; }
        }
        ui(&win, col, "drag to draw  1-6 colour  C clear  S save");
        tk_show(&win);
    }
    return 0;
}
