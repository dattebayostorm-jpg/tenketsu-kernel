/* Tenketsu SDK example: imageview. Shows a .bmp or .ppm picture:  /usb/imageview /usb/photo.bmp
   With no file it paints a picture itself, saves it as /home/art.bmp, loads it back and shows it. */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/home/art.bmp";
    if (argc < 2) {                                               /* make a picture: a sunset over the sea */
        int w = 320, h = 200; tk_u32 *pix = tk_malloc(w * h * 4);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            tk_u32 c = y < 120 ? tk_mix(0x1E1B4B, 0xFB923C, y * 255 / 120) : tk_mix(0x0E7490, 0x082F49, (y - 120) * 255 / 80);
            int dx = x - 160, dy = y - 112; if (dx * dx + dy * dy < 34 * 34 && y < 120) c = 0xFDE68A;
            if (y >= 120 && (x + y * 3) % 23 == 0 && y % 4 == 0) c = 0xFDBA74;      /* sun glitter on the water */
            pix[y * w + x] = c;
        }
        int r = tk_image_save_bmp(pix, w, h, path);
        tk_printf(r == 0 ? "painted and saved %s\n" : "could not save %s\n", path);
    }
    tk_image im;
    int r = tk_image_load(&im, path);
    if (r < 0) { tk_printf("can't open %s: %s (BMP 24/32-bit or PPM P6)\n", path, tk_error_text(r)); return 1; }
    tk_printf("%s: %d x %d\n", path, im.w, im.h);
    int ww = im.w < 1000 ? im.w : 1000, wh = im.h < 640 ? im.h : 640;
    if (ww < 200) ww = 200; if (wh < 120) wh = 120;
    tk_window win;
    if (tk_window_open(&win, ww, wh + 30, "Image viewer") < 0) { tk_print("loaded it, but a window needs the Tenketsu desktop\n"); return 0; }
    tk_clear(&win, 0x0B1020);
    if (im.w <= ww && im.h <= wh) tk_draw_image(&win, &im, (ww - im.w) / 2, (wh - im.h) / 2);
    else { int sw = ww, sh = im.h * ww / im.w; if (sh > wh) { sh = wh; sw = im.w * wh / im.h; } tk_draw_image_scaled(&win, &im, (ww - sw) / 2, (wh - sh) / 2, sw, sh); }
    tk_textf(&win, 10, wh + 6, 0x94A3B8, TK_FONT_SMALL, "%s  -  %d x %d", path, im.w, im.h);
    tk_show(&win);
    tk_print("SDK IMAGE OK\n");
    tk_event ev;
    while (tk_wait(&win, &ev)) if (ev.type == TK_EV_CLOSE || (ev.type == TK_EV_KEY && (ev.key == 'q' || ev.key == 0x1B))) break;
    return 0;
}
