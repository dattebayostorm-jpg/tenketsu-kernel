/* Tenketsu SDK example: sysmon. A live system monitor window: memory, uptime, programs and a memory graph. */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_sysinfo si;
    if (tk_system_info(&si) < 0) { tk_print("sysmon runs on Tenketsu OS\n"); return 1; }
    tk_window win;
    if (tk_window_open(&win, 440, 300, "System monitor") < 0) return 1;
    int hist[100]; for (int i = 0; i < 100; i++) hist[i] = 0;
    for (int frame = 0;; frame++) {
        tk_event ev;
        while (tk_poll(&win, &ev)) if (ev.type == TK_EV_CLOSE) return 0;
        tk_system_info(&si);
        int used = (int)((si.mem_total_kb - si.mem_free_kb) / 1024), total = (int)(si.mem_total_kb / 1024);
        for (int i = 0; i < 99; i++) hist[i] = hist[i + 1];
        hist[99] = total ? used * 100 / total : 0;
        tk_clear(&win, 0x0F172A);
        tk_text(&win, 20, 14, "System monitor", 0xE2E8F0, TK_FONT_TITLE);
        tk_textf(&win, 20, 56, 0xCBD5E1, TK_FONT_UI, "CPU: %s", si.cpu);
        tk_textf(&win, 20, 80, 0xCBD5E1, TK_FONT_UI, "Memory: %d MB used of %d MB", used, total);
        tk_textf(&win, 20, 104, 0xCBD5E1, TK_FONT_UI, "Up %u min %u s  -  %u programs  -  screen %ux%u", si.uptime_s / 60, si.uptime_s % 60, si.programs, si.screen_w, si.screen_h);
        tk_round_rect(&win, 20, 140, 400, 130, 8, 0x1E293B);
        for (int i = 1; i < 100; i++) tk_thick_line(&win, 20 + (i - 1) * 4, 260 - hist[i - 1] * 110 / 100, 20 + i * 4, 260 - hist[i] * 110 / 100, 2, 0x22D3EE);
        tk_text(&win, 28, 146, "memory used %", 0x94A3B8, TK_FONT_SMALL);
        tk_show(&win);
        if (frame == 3) tk_print("SDK SYSMON OK\n");
        tk_sleep_ms(500);
    }
}
