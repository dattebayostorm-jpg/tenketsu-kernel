/* __NAME__ - a Tenketsu OS window app (made with: make new NAME=__NAME__)
   Build: make APP=__NAME__      Run on Tenketsu: copy out/__NAME__ to a USB stick, then /usb/__NAME__ & */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_window win;
    if (tk_window_open(&win, 480, 320, "__NAME__") < 0) { tk_print("__NAME__ needs the Tenketsu desktop\n"); return 1; }
    tk_ui ui; tk_ui_init(&ui, &win);
    int clicks = 0;
    char name[40] = "";
    for (;;) {
        tk_event ev;
        tk_ui_begin(&ui);
        while (tk_poll(&win, &ev)) { if (ev.type == TK_EV_CLOSE) return 0; tk_ui_feed(&ui, &ev); }

        tk_clear(&win, TK_UI_BG);
        tk_text(&win, 24, 20, "__NAME__", TK_UI_TEXT, TK_FONT_TITLE);
        tk_text(&win, 24, 64, "Your name:", TK_UI_DIM, TK_FONT_UI);
        tk_textbox(&ui, 24, 88, 260, name, sizeof(name));
        if (tk_button(&ui, 24, 136, 140, 36, "Click me")) clicks++;
        tk_textf(&win, 24, 190, TK_UI_TEXT, TK_FONT_UI, "Hello %s - you clicked %d times", name[0] ? name : "there", clicks);

        tk_ui_end(&ui);
        tk_show(&win);
        tk_sleep_ms(16);
    }
}
