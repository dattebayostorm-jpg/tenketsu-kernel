/* Tenketsu OS — shell chrome: Quick Settings, power, context, Alt+Tab, emoji, clipboard, notifications. */

static int ui_qs_open;
static int ui_power_open;
static int ui_ctx_open, ui_ctx_x, ui_ctx_y;
static int ui_emo_open;
static int ui_clip_open;
static int ui_nc_open;

/* ================================================================== shared chrome */
static void ui_panel(int x, int y, int w, int h, int r) {
    shadow(x, y, w, h, r);
    rrect(x, y, w, h, r, C_PANEL, 235);
    rstroke(x, y, w, h, r, 0xFFFFFF, 40);
}

static void ui_cycle_accent(void) {
    int i, cur = 0;
    for (i = 0; i < 6; i++) if (ACC == ACCENTS[i]) { cur = i; break; }
    ACC = ACCENTS[(cur + 1) % 6];
}

static void ui_next_wall(void) {
    set_wallpaper((wall_idx + 1) % NWALL);
}

static int ui_mdays(int m, int y) {
    static const int md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2) {
        int leap = ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    if (m < 1 || m > 12) return 30;
    return md[m - 1];
}

static void ui_mon_title(char *out, int m, int y) {
    static const char *const MN[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    int i = 0, j;
    const char *n = MN[(m - 1) % 12];
    char num[12];
    while (n[i]) { out[i] = n[i]; i++; }
    out[i++] = ' ';
    num_str((uint32_t)y, num);
    for (j = 0; num[j]; j++) out[i++] = num[j];
    out[i] = 0;
}

static void ui_draw_cal(int x, int y, int w, int h, int year, int month, int today_d, int today_m, int today_y) {
    static const char *const WD[7] = { "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su" };
    char title[40], num[8];
    int i, day, days, start, sun, cell_w, cell_h, gx, gy, hdr;

    (void)h;
    ui_mon_title(title, month, year);
    ftc(x + w / 2, y + 4, title, C_TXT, &F_UIB);

    hdr = y + 28;
    gx = x + 8;
    gy = hdr + 22;
    cell_w = (w - 16) / 7;
    cell_h = 26;

    for (i = 0; i < 7; i++)
        ftc(gx + i * cell_w + cell_w / 2, hdr, WD[i], C_DIM, &F_SM);

    sun = weekday(year, month, 1); /* 0 = Sunday */
    start = sun == 0 ? 6 : sun - 1;
    days = ui_mdays(month, year);

    for (day = 1; day <= days; day++) {
        int idx = start + day - 1;
        int col = idx % 7;
        int row = idx / 7;
        int cx = gx + col * cell_w + cell_w / 2;
        int cy = gy + row * cell_h;
        num_str((uint32_t)day, num);
        if (day == today_d && month == today_m && year == today_y) {
            aadisc(cx, cy + F_UI.h / 2, 12, ACC, 220);
            ftc(cx, cy, num, C_TXT, &F_UIB);
        } else {
            ftc(cx, cy, num, C_TXT, &F_UI);
        }
    }
}

/* ================================================================== 1. Quick Settings */
static void ui_qs_geom(int *x, int *y, int *w, int *h) {
    *w = 340; *h = 360;
    *x = FW - *w - 14;
    *y = FH - TBH - 12 - *h;
}

static void ui_qs_tile(int x, int y, int w, int h, const char *label, int on, int hov) {
    uint32_t fillc = on ? ACC : 0x243049;
    unsigned fa = on ? 230u : (hov ? 220u : 190u);
    rrect(x, y, w, h, 14, fillc, fa);
    if (!on) rstroke(x, y, w, h, 14, 0xFFFFFF, hov ? 55 : 28);
    else rstroke(x, y, w, h, 14, 0xFFFFFF, 50);
    ftext(x + 14, y + 14, label, on ? 0x06121A : C_TXT, &F_UIB);
    ftext(x + 14, y + h - 28, on ? "On" : "Off", on ? 0x0B2830 : C_DIM, &F_SM);
}

static void ui_qs_draw(void) {
    int x, y, w, h, tw, th, gap, ox, oy, i;
    static const char *const LAB[6] = {
        "Network", "Night light", "Do not disturb",
        "Wallpaper", "Accent", "Lock"
    };
    int on[6];
    if (!ui_qs_open) return;
    ui_qs_geom(&x, &y, &w, &h);
    ui_panel(x, y, w, h, 16);
    ftext(x + 18, y + 16, "Quick settings", C_TXT, &F_UIB);

    on[0] = net_up;
    on[1] = night_light;
    on[2] = dnd;
    on[3] = 0;
    on[4] = 0;
    on[5] = 0;

    gap = 10;
    tw = (w - 36 - gap) / 2;
    th = 72;
    ox = x + 18;
    oy = y + 48;
    for (i = 0; i < 6; i++) {
        int tx = ox + (i % 2) * (tw + gap);
        int ty = oy + (i / 2) * (th + gap);
        int hov = inr(mx, my, tx, ty, tw, th);
        if (i == 3) {
            rrect(tx, ty, tw, th, 14, 0x243049, hov ? 220 : 190);
            rstroke(tx, ty, tw, th, 14, 0xFFFFFF, hov ? 55 : 28);
            ftext(tx + 14, ty + 14, LAB[i], C_TXT, &F_UIB);
            ftext(tx + 14, ty + th - 28, WALL_NAME[wall_idx % NWALL], C_DIM, &F_SM);
        } else if (i == 4) {
            rrect(tx, ty, tw, th, 14, 0x243049, hov ? 220 : 190);
            rstroke(tx, ty, tw, th, 14, 0xFFFFFF, hov ? 55 : 28);
            ftext(tx + 14, ty + 14, LAB[i], C_TXT, &F_UIB);
            aadisc(tx + 28, ty + th - 22, 10, ACC, 255);
            rstroke(tx + 16, ty + th - 34, 24, 24, 12, 0xFFFFFF, 80);
            ftext(tx + 48, ty + th - 30, "Cycle", C_DIM, &F_SM);
        } else if (i == 5) {
            rrect(tx, ty, tw, th, 14, 0x243049, hov ? 220 : 190);
            rstroke(tx, ty, tw, th, 14, 0xFFFFFF, hov ? 55 : 28);
            ftext(tx + 14, ty + 14, LAB[i], C_TXT, &F_UIB);
            ftext(tx + 14, ty + th - 28, "Lock screen", C_DIM, &F_SM);
        } else {
            ui_qs_tile(tx, ty, tw, th, LAB[i], on[i], hov);
        }
    }

    /* footer */
    {
        int fy = y + h - 52;
        shade(x + 16, fy - 8, w - 32, 1, 0xFFFFFF, 28);
        blit(&IMG_LOGO18, x + 18, fy + 10, 255);
        ftext(x + 44, fy + 12, "Tenketsu OS", C_TXT, &F_UI);
        {
            int px = x + w - 48, py = fy + 6;
            int hov = inr(mx, my, px, py, 32, 32);
            rrect(px, py, 32, 32, 16, hov ? 0xEF4444 : 0x334155, hov ? 255 : 210);
            aadisc(px + 16, py + 16, 5, C_TXT, 230);
            rstroke(px + 14, py + 8, 4, 8, 2, C_TXT, 230);
        }
    }
}

static int ui_qs_click(int x, int y) {
    int px, py, w, h, tw, th, gap, ox, oy, i;
    if (!ui_qs_open) return 0;
    ui_qs_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) return 0;

    gap = 10;
    tw = (w - 36 - gap) / 2;
    th = 72;
    ox = px + 18;
    oy = py + 48;
    for (i = 0; i < 6; i++) {
        int tx = ox + (i % 2) * (tw + gap);
        int ty = oy + (i / 2) * (th + gap);
        if (!inr(x, y, tx, ty, tw, th)) continue;
        if (i == 0) {
            if (net_up) net_off();
            else net_init();
        } else if (i == 1) {
            night_light = !night_light;
        } else if (i == 2) {
            dnd = !dnd;
        } else if (i == 3) {
            ui_next_wall();
        } else if (i == 4) {
            ui_cycle_accent();
        } else if (i == 5) {
            lock_now();
            ui_qs_open = 0;
        }
        return 1;
    }

    {
        int fy = py + h - 52;
        int bx = px + w - 48, by = fy + 6;
        if (inr(x, y, bx, by, 32, 32)) {
            ui_power_open = 1;
            ui_qs_open = 0;
            return 1;
        }
    }
    return 1;
}

/* ================================================================== 2. Power menu */
static void ui_power_geom(int *x, int *y, int *w, int *h) {
    *w = 360; *h = 320;
    *x = (FW - *w) / 2;
    *y = (FH - *h) / 2;
}

static void ui_power_draw(void) {
    int x, y, w, h, i, bw, bh, bx, by;
    static const char *const LAB[3] = { "Lock", "Restart", "Shut down" };
    static const int STY[3] = { 0, 0, 2 };
    if (!ui_power_open) return;
    shade(0, 0, FW, FH, 0x000000, 110);
    ui_power_geom(&x, &y, &w, &h);
    ui_panel(x, y, w, h, 16);
    ftc(x + w / 2, y + 22, "Power", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 52, "What would you like to do?", C_DIM, &F_SM);

    bw = w - 64;
    bh = 44;
    bx = x + 32;
    by = y + 88;
    for (i = 0; i < 3; i++) {
        button(bx, by + i * (bh + 12), bw, bh, LAB[i], STY[i]);
    }
    button(bx, y + h - 56, bw, 36, "Cancel", 0);
}

static int ui_power_click(int x, int y) {
    int px, py, w, h, bw, bh, bx, by;
    if (!ui_power_open) return 0;
    ui_power_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) {
        ui_power_open = 0;
        return 0;
    }
    bw = w - 64;
    bh = 44;
    bx = px + 32;
    by = py + 88;
    if (inr(x, y, bx, by, bw, bh)) { lock_now(); ui_power_open = 0; return 1; }
    if (inr(x, y, bx, by + (bh + 12), bw, bh)) { do_restart(); ui_power_open = 0; return 1; }
    if (inr(x, y, bx, by + 2 * (bh + 12), bw, bh)) { do_shutdown(); ui_power_open = 0; return 1; }
    if (inr(x, y, bx, py + h - 56, bw, 36)) { ui_power_open = 0; return 1; }
    return 1;
}

/* ================================================================== 3. Desktop context menu */
#define UI_CTX_N 7
static const char *const ui_ctx_lab[UI_CTX_N] = {
    "Change wallpaper",
    "Settings",
    "Terminal",
    "New sticky note",
    "Show desktop",
    "Refresh",
    "About Tenketsu OS"
};
static const int ui_ctx_icon[UI_CTX_N] = {
    A_PHOTOS, A_SET, A_TERM, A_NOTES, A_FILES, A_TASK, A_ABOUT
};

static void ui_ctx_geom(int *x, int *y, int *w, int *h) {
    *w = 220;
    *h = 16 + UI_CTX_N * 34 + 8;
    *x = ui_ctx_x;
    *y = ui_ctx_y;
    if (*x + *w > FW - 8) *x = FW - *w - 8;
    if (*y + *h > FH - 8) *y = FH - *h - 8;
    if (*x < 8) *x = 8;
    if (*y < TOPH + 4) *y = TOPH + 4;
}

static void ui_ctx_show(int x, int y) {
    ui_ctx_x = x;
    ui_ctx_y = y;
    ui_ctx_open = 1;
}

static void ui_ctx_draw(void) {
    int x, y, w, h, i, row_h = 34;
    if (!ui_ctx_open) return;
    ui_ctx_geom(&x, &y, &w, &h);
    ui_panel(x, y, w, h, 14);
    for (i = 0; i < UI_CTX_N; i++) {
        int ry = y + 12 + i * row_h;
        int hov = inr(mx, my, x + 6, ry, w - 12, row_h - 2);
        if (hov) rrect(x + 6, ry, w - 12, row_h - 2, 10, ACC, 70);
        aicon(ui_ctx_icon[i], 0, x + 14, ry + 5, 255);
        ftext(x + 44, ry + (row_h - 2 - F_UI.h) / 2, ui_ctx_lab[i], C_TXT, &F_UI);
        if (i == 3 || i == 5) {
            shade(x + 14, ry + row_h - 1, w - 28, 1, 0xFFFFFF, 22);
        }
    }
}

static int ui_ctx_click(int x, int y) {
    int px, py, w, h, i, row_h = 34;
    if (!ui_ctx_open) return 0;
    ui_ctx_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) {
        ui_ctx_open = 0;
        return 0;
    }
    for (i = 0; i < UI_CTX_N; i++) {
        int ry = py + 12 + i * row_h;
        if (!inr(x, y, px + 6, ry, w - 12, row_h - 2)) continue;
        if (i == 0) ui_next_wall();
        else if (i == 1) open_app(A_SET);
        else if (i == 2) open_app(A_TERM);
        else if (i == 3) open_app(A_NOTES);
        else if (i == 4) show_desktop();
        else if (i == 5) { /* Refresh — no-op */ }
        else if (i == 6) open_app(A_ABOUT);
        ui_ctx_open = 0;
        return 1;
    }
    return 1;
}

/* ================================================================== 4. Alt+Tab switcher */
static int ui_alttab_list(int *out) {
    int n = 0, i;
    for (i = NZ - 1; i >= 0; i--) {
        int a = Z[i];
        if (W[a].open && W[a].vd == vd_cur) out[n++] = a;      /* this desktop only */
    }
    return n;
}

static void ui_alttab_draw(int sel_index) {
    int list[128], n, i, card_w, card_h, x, y, slot, gap, total_w;
    n = ui_alttab_list(list);
    if (n <= 0) {
        card_w = 280; card_h = 120;
        x = (FW - card_w) / 2; y = (FH - card_h) / 2;
        ui_panel(x, y, card_w, card_h, 16);
        ftc(x + card_w / 2, y + 48, "No open windows", C_DIM, &F_UI);
        return;
    }
    if (sel_index < 0) sel_index = 0;
    if (sel_index >= n) sel_index = n - 1;

    slot = 108;
    gap = 16;
    total_w = n * slot + (n - 1) * gap + 48;
    if (total_w > FW - 40) total_w = FW - 40;
    card_h = 170;
    card_w = total_w;
    x = (FW - card_w) / 2;
    y = (FH - card_h) / 2;
    ui_panel(x, y, card_w, card_h, 16);
    ftc(x + card_w / 2, y + 14, "Switch windows", C_DIM, &F_SM);

    {
        int inner = card_w - 48;
        int used = n * slot + (n > 1 ? (n - 1) * gap : 0);
        int sx = x + 24 + (inner > used ? (inner - used) / 2 : 0);
        for (i = 0; i < n; i++) {
            int a = list[i];
            int ix = sx + i * (slot + gap);
            int iy = y + 40;
            int sel = (i == sel_index);
            if (sel) {
                rrect(ix - 6, iy - 6, slot + 4, 118, 14, ACC, 60);
                rstroke(ix - 6, iy - 6, slot + 4, 118, 14, ACC, 220);
            } else if (inr(mx, my, ix - 4, iy - 4, slot, 116)) {
                rrect(ix - 4, iy - 4, slot, 116, 12, 0xFFFFFF, 24);
            }
            aicon(a, 2, ix + (slot - 72) / 2, iy + 8, 255);
            ftc(ix + slot / 2, iy + 90, AI[a].name, sel ? C_TXT : C_DIM, &F_SM);
        }
    }
}

/* ================================================================== 5. Emoji picker */
static int ui_emo_recent[8];
static int ui_emo_rn;

static void ui_emo_push_recent(int idx) {
    int i;
    for (i = 0; i < ui_emo_rn; i++) {
        if (ui_emo_recent[i] == idx) {
            int j;
            for (j = i; j > 0; j--) ui_emo_recent[j] = ui_emo_recent[j - 1];
            ui_emo_recent[0] = idx;
            return;
        }
    }
    if (ui_emo_rn < 8) ui_emo_rn++;
    for (i = ui_emo_rn - 1; i > 0; i--) ui_emo_recent[i] = ui_emo_recent[i - 1];
    ui_emo_recent[0] = idx;
}

static void ui_emo_geom(int *x, int *y, int *w, int *h) {
    *w = 380; *h = 300;
    *x = (FW - *w) / 2;
    *y = FH - *h - 96;
    if (*y < TOPH + 8) *y = TOPH + 8;
}

static void ui_emo_draw(void) {
    int x, y, w, h, cols = 8, cell = 40, i, hover = -1;
    int gx, gy, max_rows, grid_y;
    if (!ui_emo_open) return;
    ui_emo_geom(&x, &y, &w, &h);
    ui_panel(x, y, w, h, 16);
    ftext(x + 16, y + 14, "Emoji", C_TXT, &F_UIB);

    /* recently used */
    ftext(x + 16, y + 40, "Recently used", C_DIM, &F_SM);
    for (i = 0; i < 8; i++) {
        int rx = x + 16 + i * cell;
        int ry = y + 58;
        if (i < ui_emo_rn) {
            if (inr(mx, my, rx, ry, cell - 4, cell - 4)) {
                rrect(rx - 2, ry - 2, cell, cell, 10, ACC, 70);
                hover = ui_emo_recent[i];
            }
            emoji_draw(ui_emo_recent[i], rx + 4, ry + 4, 28);
        } else {
            rrect(rx, ry, cell - 6, cell - 6, 8, 0xFFFFFF, 12);
        }
    }

    shade(x + 16, y + 100, w - 32, 1, 0xFFFFFF, 24);
    ftext(x + 16, y + 108, "All emoji", C_DIM, &F_SM);

    gx = x + 16;
    gy = y + 128;
    grid_y = gy;
    max_rows = (h - (gy - y) - 36) / cell;
    for (i = 0; i < NEMOJI; i++) {
        int col = i % cols;
        int row = i / cols;
        int ex, ey;
        if (row >= max_rows) break;
        ex = gx + col * cell;
        ey = grid_y + row * cell;
        if (inr(mx, my, ex, ey, cell - 4, cell - 4)) {
            rrect(ex - 2, ey - 2, cell, cell, 10, ACC, 70);
            hover = i;
        }
        emoji_draw(i, ex + 4, ey + 4, 28);
    }

    if (hover >= 0 && hover < NEMOJI) {
        const char *nm = EMOJI_NAME[hover];
        int tw = ftw(nm, &F_SM) + 20;
        int tx = mx + 14;
        int ty = my - 28;
        if (tx + tw > FW - 4) tx = FW - tw - 4;
        if (ty < TOPH + 4) ty = my + 18;
        rrect(tx, ty, tw, 24, 8, 0x0B0F1A, 240);
        rstroke(tx, ty, tw, 24, 8, 0xFFFFFF, 40);
        ftc(tx + tw / 2, ty + (24 - F_SM.h) / 2, nm, C_TXT, &F_SM);
    }
}

static int ui_emo_click(int x, int y) {
    int px, py, w, h, cols = 8, cell = 40, i, gx, gy, max_rows;
    if (!ui_emo_open) return 0;
    ui_emo_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) return 0;

    for (i = 0; i < ui_emo_rn; i++) {
        int rx = px + 16 + i * cell;
        int ry = py + 58;
        if (inr(x, y, rx, ry, cell - 4, cell - 4)) {
            char s[2];
            int idx = ui_emo_recent[i];
            s[0] = (char)(0x80 + idx);
            s[1] = 0;
            paste_text(s);
            ui_emo_push_recent(idx);
            return 1;
        }
    }

    gx = px + 16;
    gy = py + 128;
    max_rows = (h - (gy - py) - 36) / cell;
    for (i = 0; i < NEMOJI; i++) {
        int col = i % cols;
        int row = i / cols;
        int ex, ey;
        if (row >= max_rows) break;
        ex = gx + col * cell;
        ey = gy + row * cell;
        if (inr(x, y, ex, ey, cell - 4, cell - 4)) {
            char s[2];
            s[0] = (char)(0x80 + i);
            s[1] = 0;
            paste_text(s);
            ui_emo_push_recent(i);
            return 1;
        }
    }
    return 1;
}

/* ================================================================== 6. Clipboard history */
static void ui_clip_geom(int *x, int *y, int *w, int *h) {
    *w = 360; *h = 380;
    *x = (FW - *w) / 2;
    *y = (FH - *h) / 2;
}

static void ui_clip_draw(void) {
    int x, y, w, h, i, n, card_h = 48;
    if (!ui_clip_open) return;
    ui_clip_geom(&x, &y, &w, &h);
    ui_panel(x, y, w, h, 16);
    ftext(x + 18, y + 16, "Clipboard history", C_TXT, &F_UIB);
    ftext(x + 18, y + 38, "Win + V", C_DIM, &F_SM);

    n = clip_n;
    if (n > 8) n = 8;
    if (n <= 0) {
        ftc(x + w / 2, y + h / 2, "Clipboard is empty", C_DIM, &F_UI);
        ftc(x + w / 2, y + h / 2 + 22, "Copied text will show up here", C_FAINT, &F_SM);
        return;
    }

    /* newest first: clip_hist[0] .. */
    for (i = 0; i < n; i++) {
        int cy = y + 64 + i * (card_h + 8);
        int hov;
        if (cy + card_h > y + h - 16) break;
        hov = inr(mx, my, x + 16, cy, w - 32, card_h);
        rrect(x + 16, cy, w - 32, card_h, 12, hov ? 0x2A3350 : 0x222A40, hov ? 240 : 210);
        if (hov) rstroke(x + 16, cy, w - 32, card_h, 12, ACC, 160);
        else rstroke(x + 16, cy, w - 32, card_h, 12, 0xFFFFFF, 28);
        {
            char line[64];
            int k = 0;
            const char *s = clip_hist[i];
            while (s[k] && k < 52) {
                char c = s[k];
                if (c == '\n' || c == '\r') c = ' ';
                line[k] = c;
                k++;
            }
            if (s[k]) {
                if (k > 3) { line[k - 3] = '.'; line[k - 2] = '.'; line[k - 1] = '.'; }
            }
            line[k] = 0;
            ftext(x + 28, cy + (card_h - F_UI.h) / 2, line[0] ? line : "(empty)", line[0] ? C_TXT : C_FAINT, &F_UI);
        }
    }
}

static int ui_clip_click(int x, int y) {
    int px, py, w, h, i, n, card_h = 48;
    if (!ui_clip_open) return 0;
    ui_clip_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) return 0;

    n = clip_n;
    if (n > 8) n = 8;
    for (i = 0; i < n; i++) {
        int cy = py + 64 + i * (card_h + 8);
        if (cy + card_h > py + h - 16) break;
        if (inr(x, y, px + 16, cy, w - 32, card_h)) {
            paste_text(clip_hist[i]);
            ui_clip_open = 0;
            return 1;
        }
    }
    return 1;
}

/* ================================================================== 7. Notification centre + calendar */
static void ui_nc_geom(int *x, int *y, int *w, int *h) {
    *w = 340;
    *h = FH - TBH - 24;
    if (*h > 620) *h = 620;
    *x = FW - *w - 12;
    *y = FH - TBH - 12 - *h;
}

static void ui_nc_draw(void) {
    int x, y, w, h, i, n, ny, cal_h = 210;
    int hh, mm, ss, dd, mo, yr;
    char clear[16] = "Clear all";
    if (!ui_nc_open) return;
    ui_nc_geom(&x, &y, &w, &h);
    ui_panel(x, y, w, h, 16);
    ftext(x + 18, y + 16, "Notifications", C_TXT, &F_UIB);

    if (dnd) {
        rrect(x + 16, y + 44, w - 32, 28, 10, 0x334155, 200);
        ftc(x + w / 2, y + 50, "Do not disturb is on", C_DIM, &F_SM);
        ny = y + 82;
    } else {
        ny = y + 48;
    }

    {
        int cw = ftw(clear, &F_SM) + 18;
        int cx = x + w - 16 - cw;
        int cy = y + 14;
        int hov = inr(mx, my, cx, cy, cw, 22);
        if (hov) rrect(cx, cy, cw, 22, 8, 0xFFFFFF, 28);
        ftc(cx + cw / 2, cy + (22 - F_SM.h) / 2, clear, hov ? C_TXT : C_DIM, &F_SM);
    }

    n = notif_n;
    if (n > 16) n = 16;
    if (n <= 0) {
        ftc(x + w / 2, ny + 36, "No new notifications", C_DIM, &F_UI);
    } else {
        int max_cards = (h - cal_h - (ny - y) - 36) / 70;
        if (max_cards < 1) max_cards = 1;
        /* newest first: last written is notif_n-1 */
        for (i = 0; i < n && i < max_cards; i++) {
            int idx = n - 1 - i;
            int cy = ny + i * 70;
            rrect(x + 16, cy, w - 32, 62, 12, 0x222A40, 220);
            rstroke(x + 16, cy, w - 32, 62, 12, 0xFFFFFF, 28);
            ftext(x + 28, cy + 10, notif_title[idx], C_TXT, &F_UIB);
            ftext(x + 28, cy + 32, notif_text[idx], C_DIM, &F_SM);
            (void)notif_t[idx];
        }
    }

    /* calendar at bottom */
    {
        int cy = y + h - cal_h - 12;
        shade(x + 16, cy - 10, w - 32, 1, 0xFFFFFF, 24);
        rrect(x + 16, cy, w - 32, cal_h, 14, 0x1C2438, 220);
        rtc_read(&hh, &mm, &ss, &dd, &mo, &yr);
        (void)hh; (void)mm; (void)ss;
        ui_draw_cal(x + 16, cy + 8, w - 32, cal_h - 16, yr, mo, dd, mo, yr);
    }
}

static int ui_nc_click(int x, int y) {
    int px, py, w, h, cw;
    char clear[16] = "Clear all";
    if (!ui_nc_open) return 0;
    ui_nc_geom(&px, &py, &w, &h);
    if (!inr(x, y, px, py, w, h)) return 0;

    cw = ftw(clear, &F_SM) + 18;
    if (inr(x, y, px + w - 16 - cw, py + 14, cw, 22)) {
        notif_n = 0;
        return 1;
    }
    return 1;
}
