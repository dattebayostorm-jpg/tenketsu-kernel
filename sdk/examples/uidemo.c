/* Tenketsu SDK example: uidemo. Every UI toolkit widget in one window: buttons, text box, checkbox, slider, list,
   progress bar - plus a notification and a saved screenshot. */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_window win;
    if (tk_window_open(&win, 560, 400, "UI toolkit") < 0) { tk_print("uidemo needs the Tenketsu desktop\n"); return 1; }
    tk_ui ui; tk_ui_init(&ui, &win);
    static const char *const fruits[] = { "Mango", "Banana", "Guava", "Jackfruit", "Papaya", "Pomegranate", "Chikoo", "Lychee" };
    char name[48] = "", status[96] = "Try everything!";
    int dark = 1, size = 40, sel = 0, scroll = 0, clicks = 0, frame = 0;
    for (;;) {
        tk_event ev;
        tk_ui_begin(&ui);
        while (tk_poll(&win, &ev)) { if (ev.type == TK_EV_CLOSE) return 0; tk_ui_feed(&ui, &ev); }
        tk_u32 bg = dark ? TK_UI_BG : 0x334155;
        tk_gradient(&win, 0, 0, win.w, win.h, bg, tk_mix(bg, 0x000000, 80));
        tk_text(&win, 24, 16, "Tenketsu UI toolkit", TK_UI_TEXT, TK_FONT_TITLE);

        tk_text(&win, 24, 66, "Name", TK_UI_DIM, TK_FONT_SMALL);
        if (tk_textbox(&ui, 24, 84, 240, name, sizeof(name))) tk_snprintf(status, sizeof(status), "Namaste, %s!", name[0] ? name : "friend");
        if (tk_button(&ui, 24, 130, 112, 34, "Greet")) tk_snprintf(status, sizeof(status), "Namaste, %s!", name[0] ? name : "friend");
        if (tk_button(&ui, 148, 130, 116, 34, "Notify")) { tk_notify("UI toolkit", name[0] ? name : "Hello from an SDK app"); clicks++; }
        tk_checkbox(&ui, 24, 184, "Dark background", &dark);
        tk_text(&win, 24, 220, "Circle size", TK_UI_DIM, TK_FONT_SMALL);
        tk_slider(&ui, 30, 244, 230, &size, 10, 80);
        tk_circle(&win, 150, 330, size / 2 + 4, tk_mix(ui.accent, 0xFFFFFF, size * 2));
        if (tk_list(&ui, 300, 84, 236, 182, fruits, 8, &sel, &scroll)) tk_snprintf(status, sizeof(status), "You picked %s", fruits[sel]);
        if (tk_button(&ui, 300, 280, 236, 34, "Save screenshot")) {
            int r = tk_window_save(&win, "/home/uidemo.bmp");
            tk_snprintf(status, sizeof(status), r == 0 ? "Saved /home/uidemo.bmp" : "Could not save: %s", tk_error_text(r));
        }
        tk_progress(&ui, 300, 330, 236, frame % 200, 199);
        tk_text(&win, 24, win.h - 30, status, TK_UI_TEXT, TK_FONT_UI);
        tk_ui_end(&ui);
        tk_show(&win);
        if (++frame == 20) tk_print("SDK UIDEMO OK\n");
        tk_sleep_ms(16);
    }
}
