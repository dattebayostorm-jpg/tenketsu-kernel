/* Tenketsu SDK example: piano. Click the keys or type a s d f g h j k (white) / w e t y u (black).
   P plays a melody. Sound comes from Tenketsu's own HD Audio driver. */
#define TK_MAIN
#include "tenketsu.h"

static const char *const WHITE[8] = { "C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5" };
static const char WKEYS[8] = { 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k' };
static const char *const BLACK[5] = { "C#4", "D#4", "F#4", "G#4", "A#4" };
static const char BKEYS[5] = { 'w', 'e', 't', 'y', 'u' };
static const int BPOS[5] = { 0, 1, 3, 4, 5 };                     /* black key after white key n */

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_window win;
    if (tk_window_open(&win, 520, 260, "Piano") < 0) { tk_print("piano needs the Tenketsu desktop\n"); return 1; }
    int lit = -1; tk_u32 lit_t = 0;
    for (;;) {
        tk_event ev;
        while (tk_poll(&win, &ev)) {
            if (ev.type == TK_EV_CLOSE) return 0;
            int note = -1;
            if (ev.type == TK_EV_KEY) {
                for (int i = 0; i < 8; i++) if (ev.key == WKEYS[i]) note = i;
                for (int i = 0; i < 5; i++) if (ev.key == BKEYS[i]) note = 10 + i;
                if (ev.key == 'p') tk_melody("E4:180 E4:180 F4:180 G4:180 G4:180 F4:180 E4:180 D4:180 C4:180 C4:180 D4:180 E4:180 E4:270 D4:90 D4:360");
            }
            if (ev.type == TK_EV_DOWN && ev.y > 60) {
                if (ev.y < 170) for (int i = 0; i < 5; i++) { int x = 20 + (BPOS[i] + 1) * 60 - 18; if (ev.x >= x && ev.x < x + 36) note = 10 + i; }
                if (note < 0) { int i = (ev.x - 20) / 60; if (i >= 0 && i < 8) note = i; }
            }
            if (note >= 0) { tk_tone(tk_note_hz(note >= 10 ? BLACK[note - 10] : WHITE[note]), 350); lit = note; lit_t = tk_ticks_ms(); }
        }
        if (lit >= 0 && tk_ticks_ms() - lit_t > 300) lit = -1;
        tk_clear(&win, 0x111827);
        tk_text(&win, 20, 16, "Piano  -  keys a s d f g h j k, w e t y u, P = melody", 0xCBD5E1, TK_FONT_UI);
        for (int i = 0; i < 8; i++) {
            tk_round_rect(&win, 20 + i * 60, 60, 58, 180, 6, lit == i ? 0x22D3EE : 0xF8FAFC);
            tk_text_center(&win, 20 + i * 60 + 29, 210, WHITE[i], 0x475569, TK_FONT_SMALL);
        }
        for (int i = 0; i < 5; i++) tk_round_rect(&win, 20 + (BPOS[i] + 1) * 60 - 18, 60, 36, 110, 5, lit == 10 + i ? 0x22D3EE : 0x0F172A);
        tk_show(&win);
        tk_sleep_ms(20);
    }
}
