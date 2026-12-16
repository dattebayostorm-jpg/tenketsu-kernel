/*
 * Tenketsu OS - Snap, Windows 11 style. Written from scratch.
 *  - Snap layouts flyout: hover the maximise button of the focused window (~0.4 s) or press Win+Z;
 *    hover a zone (it lights up in the accent colour), click it and the window snaps there.
 *  - Drag a window by its title bar: left/right edge = half, a corner = quarter, the top edge = maximise.
 *    Dragging towards the top centre shows the snap bar (the same layouts; drop the window on a zone).
 *    A translucent preview shows where the window will go; dragging a snapped window gives it its old size back.
 *  - Win+Left/Right/Up/Down like Windows (halves, quarters, maximise, restore, minimise).
 *  - Snap assist: after snapping into a half or a layout zone, the other open windows are offered as cards
 *    in the empty space; pick one to fill it.
 * Hooks called by the core (desktop.c): snap_draw, snap_click, snap_drag, snap_release, snap_shortcut.
 * Non-resizable apps keep their size: they are centred inside the zone instead.
 */

/* ---------------------------------------------------------------- zones and layouts */
typedef struct { signed char x0, x1, y0, y1; } SnZone;        /* x in twelfths of the work area, y in halves */
#define SN_NL 6
static const SnZone SN_LAY[SN_NL][4] = {
    { { 0, 6, 0, 2 }, { 6, 12, 0, 2 } },                                     /* halves */
    { { 0, 8, 0, 2 }, { 8, 12, 0, 2 } },                                     /* two thirds + one third */
    { { 0, 4, 0, 2 }, { 4, 8, 0, 2 }, { 8, 12, 0, 2 } },                     /* thirds */
    { { 0, 6, 0, 2 }, { 6, 12, 0, 1 }, { 6, 12, 1, 2 } },                    /* half + two quarters */
    { { 0, 6, 0, 1 }, { 6, 12, 0, 1 }, { 0, 6, 1, 2 }, { 6, 12, 1, 2 } },    /* quarters */
    { { 0, 4, 0, 2 }, { 4, 12, 0, 2 } },                                     /* one third + two thirds */
};
static const int SN_NZ[SN_NL] = { 2, 2, 3, 3, 4, 2 };
#define SN_QUART 4                                             /* the quarters layout (corner snaps) */

static void sn_rect(SnZone z, int *x, int *y, int *w, int *h) {           /* zone -> pixels of the work area */
    int wh = FH - TOPH - TBH;
    int x0 = FW * z.x0 / 12, x1 = FW * z.x1 / 12, y0 = TOPH + wh * z.y0 / 2, y1 = TOPH + wh * z.y1 / 2;
    *x = x0; *y = y0; *w = x1 - x0; *h = y1 - y0;
}

/* ---------------------------------------------------------------- per-window snap state */
static int sn_on[NMAX];                         /* 1 = we snapped it (valid while it still has the geometry in sn_r) */
static int sn_r[NMAX][4], sn_f[NMAX][4];        /* the rect we gave it, and its free (unsnapped) geometry */
static SnZone sn_z[NMAX];

static int sn_snapped(int a) {
    const Win *w = &W[a];
    return sn_on[a] && !w->max && w->x == sn_r[a][0] && w->y == sn_r[a][1] && w->w == sn_r[a][2] && w->h == sn_r[a][3];
}
static void sn_apply(int a, SnZone z) {
    Win *w = &W[a];
    if (w->max) {                                              /* from maximised: its restore geometry is in sx..sh */
        int under = sn_on[a] && w->sx == sn_r[a][0] && w->sy == sn_r[a][1] && w->sw == sn_r[a][2] && w->sh == sn_r[a][3];
        if (!under) { sn_f[a][0] = w->sx; sn_f[a][1] = w->sy; sn_f[a][2] = w->sw; sn_f[a][3] = w->sh; }
        w->max = 0;
    } else if (!sn_snapped(a)) { sn_f[a][0] = w->x; sn_f[a][1] = w->y; sn_f[a][2] = w->w; sn_f[a][3] = w->h; }
    int rx, ry, rw, rh; sn_rect(z, &rx, &ry, &rw, &rh);
    if (resizable(a)) { w->x = rx; w->y = ry; w->w = rw; w->h = rh; }
    else {                                                     /* fixed-size app: centre it inside the zone */
        w->x = rx + (rw - w->w) / 2; w->y = ry + (rh - w->h) / 2;
        if (w->x + w->w > FW) w->x = FW - w->w; if (w->x < 0) w->x = 0;
        if (w->y + w->h > FH - TBH) w->y = FH - TBH - w->h; if (w->y < TOPH) w->y = TOPH;
    }
    w->sx = sn_f[a][0]; w->sy = sn_f[a][1]; w->sw = sn_f[a][2]; w->sh = sn_f[a][3];
    sn_on[a] = 1; sn_z[a] = z; sn_r[a][0] = w->x; sn_r[a][1] = w->y; sn_r[a][2] = w->w; sn_r[a][3] = w->h;
}
static void sn_unsnap(int a) {                                 /* back to the size and place it had before snapping */
    Win *w = &W[a]; sn_on[a] = 0;
    if (sn_f[a][2] <= 0 || sn_f[a][3] <= 0) return;
    w->x = sn_f[a][0]; w->y = sn_f[a][1]; w->w = sn_f[a][2]; w->h = sn_f[a][3];
    if (w->x > FW - 80) w->x = FW - 80; if (w->x < -w->w + 80) w->x = -w->w + 80;
    if (w->y > FH - TBH - 60) w->y = FH - TBH - 60; if (w->y < TOPH) w->y = TOPH;
}

/* ---------------------------------------------------------------- shared state */
static int sn_fly, sn_fly_app = -1, sn_fx, sn_fy; static uint32_t sn_fly_leave;   /* flyout: 1 = hover, 2 = Win+Z */
static int sn_hov_on, sn_hov_a = -1, sn_hov_used; static uint32_t sn_hov_t;
static int sn_drag_on, sn_drag_a = -1, sn_follow, sn_fdx;                        /* dragging a title bar */
static int sn_tk, sn_tl, sn_tz, sn_tas;           /* drop target: kind 0 none / 1 zone / 2 maximise, layout, zone, assist */
static int sn_bar;                                /* snap bar at the top: 0 hidden, 1 handle, 2 open */
static int sn_pv[4];                              /* animated preview rect */
static int sn_as, sn_as_l, sn_as_zi; static unsigned sn_as_done; static unsigned char sn_as_used[NMAX];   /* snap assist */

static int sn_busy(void) {                        /* something else owns the screen: Start, Task View, a panel ... */
    return locked || launcher || vd_open || alttab || ui_qs_open || ui_power_open || ui_ctx_open || ui_emo_open || ui_clip_open
        || ui_nc_open || ux_osk_open || wg_any_open();
}

/* ---------------------------------------------------------------- the layouts panel (flyout and snap bar) */
#define SN_TW 86
#define SN_TH 58
#define SN_G 10
#define SN_P 12
#define SN_PW (SN_P * 2 + SN_TW * 3 + SN_G * 2)
#define SN_PH (SN_P * 2 + SN_TH * 2 + SN_G)
static void sn_mini(int tx, int ty, int tw, int th, int g, SnZone z, int *x, int *y, int *w, int *h) {
    int x0 = tx + tw * z.x0 / 12, x1 = tx + tw * z.x1 / 12, y0 = ty + th * z.y0 / 2, y1 = ty + th * z.y1 / 2;
    if (z.x0 > 0) x0 += g; if (z.x1 < 12) x1 -= g; if (z.y0 > 0) y0 += g; if (z.y1 < 2) y1 -= g;
    *x = x0; *y = y0; *w = x1 - x0; *h = y1 - y0;
}
static void sn_tile(int px, int py, int l, int *tx, int *ty) { *tx = px + SN_P + (l % 3) * (SN_TW + SN_G); *ty = py + SN_P + (l / 3) * (SN_TH + SN_G); }
static int sn_panel_hit(int px, int py, int x, int y, int *l, int *zi) {
    for (int k = 0; k < SN_NL; k++) {
        int tx, ty; sn_tile(px, py, k, &tx, &ty);
        if (!inr(x, y, tx, ty, SN_TW, SN_TH)) continue;
        for (int z = 0; z < SN_NZ[k]; z++) {
            int zx, zy, zw, zh; sn_mini(tx, ty, SN_TW, SN_TH, 2, SN_LAY[k][z], &zx, &zy, &zw, &zh);
            if (inr(x, y, zx, zy, zw, zh)) { *l = k; *zi = z; return 1; }
        }
    }
    return 0;
}
static void sn_panel_draw(int px, int py) {
    shadow(px, py, SN_PW, SN_PH, 10);
    glass(px, py, SN_PW, SN_PH, 10, 0x1F2229, 236, 255);
    rstroke(px, py, SN_PW, SN_PH, 10, 0xFFFFFF, 34);
    int hl = -1, hz = -1; sn_panel_hit(px, py, mx, my, &hl, &hz);
    for (int k = 0; k < SN_NL; k++) {
        int tx, ty; sn_tile(px, py, k, &tx, &ty);
        for (int z = 0; z < SN_NZ[k]; z++) {
            int zx, zy, zw, zh; sn_mini(tx, ty, SN_TW, SN_TH, 2, SN_LAY[k][z], &zx, &zy, &zw, &zh);
            if (k == hl && z == hz) { rrect(zx, zy, zw, zh, 4, ACC, 255); rstroke(zx, zy, zw, zh, 4, 0xFFFFFF, 70); }
            else { rrect(zx, zy, zw, zh, 4, 0xFFFFFF, k == hl ? 50 : 30); rstroke(zx, zy, zw, zh, 4, 0xFFFFFF, k == hl ? 70 : 40); }
        }
    }
}
static void sn_fly_open(int a, int kind) {                     /* under the maximise button of window a */
    const Win *w = &W[a];
    int cx = w->x + w->w - CAPW - CAPW / 2, px = cx - SN_PW / 2, py = w->y + TITLEH - 2;
    if (px > FW - SN_PW - 8) px = FW - SN_PW - 8; if (px < 8) px = 8;
    if (py + SN_PH > FH - TBH - 8) py = FH - TBH - 8 - SN_PH; if (py < TOPH + 4) py = TOPH + 4;
    sn_fly = kind; sn_fly_app = a; sn_fx = px; sn_fy = py; sn_fly_leave = ticks;
}
static void sn_bar_draw(void) {                                /* drag towards the top centre: handle, then the layouts */
    if (sn_bar == 2) { sn_panel_draw(FW / 2 - SN_PW / 2, TOPH + 10); return; }
    int w = 128, h = 30, x = FW / 2 - w / 2, y = TOPH + 8;
    shadow(x, y, w, h, 15);
    glass(x, y, w, h, 15, 0x1F2229, 236, 255);
    rstroke(x, y, w, h, 15, 0xFFFFFF, 40);
    static const int show[3] = { 0, 1, SN_QUART };
    for (int k = 0; k < 3; k++) {
        int tx = x + 16 + k * 34, ty = y + 7;
        for (int z = 0; z < SN_NZ[show[k]]; z++) {
            int zx, zy, zw, zh; sn_mini(tx, ty, 26, 16, 1, SN_LAY[show[k]][z], &zx, &zy, &zw, &zh);
            rrect(zx, zy, zw, zh, 2, 0xFFFFFF, 90);
        }
    }
}

/* ---------------------------------------------------------------- snap assist */
#define SN_CW 196
#define SN_CH 132
#define SN_CG 14
#define SN_CT 64
#define SN_CP 24
static int sn_as_list(int *ids) {                              /* the other open windows, most recent first */
    int n = 0;
    for (int i = NZ - 1; i >= 0; i--) { int a = Z[i]; if (W[a].open && W[a].vd == vd_cur && !sn_as_used[a]) ids[n++] = a; }
    return n;
}
static int sn_as_geom(int k, int n, int *cx, int *cy, int *cw) {   /* card k of n; returns how many cards fit */
    int zx, zy, zw, zh; sn_rect(SN_LAY[sn_as_l][sn_as_zi], &zx, &zy, &zw, &zh);
    int w = SN_CW, cols = (zw - 2 * SN_CP + SN_CG) / (SN_CW + SN_CG);
    if (cols < 1) { cols = 1; w = zw - 2 * SN_CP; if (w < 80) w = 80; }
    int rows = (zh - SN_CT - SN_CP + SN_CG) / (SN_CH + SN_CG); if (rows < 1) rows = 1;
    if (n > cols * rows) n = cols * rows;
    int uc = n < cols ? n : cols; if (uc < 1) uc = 1;
    int gx = zx + (zw - (uc * w + (uc - 1) * SN_CG)) / 2;
    *cx = gx + (k % cols) * (w + SN_CG); *cy = zy + SN_CT + (k / cols) * (SN_CH + SN_CG); *cw = w;
    return n;
}
static void sn_as_next(void) {                                 /* move on to the next empty zone of the layout */
    sn_as = 0;
    for (int z = 0; z < SN_NZ[sn_as_l]; z++) if (!(sn_as_done & (1u << z))) {
        int ids[NMAX]; if (sn_as_list(ids) > 0) { sn_as = 1; sn_as_zi = z; }
        return;
    }
}
static void sn_as_start(int a, int l, int zi) {
    for (int i = 0; i < NMAX; i++) sn_as_used[i] = 0;
    sn_as_used[a] = 1; sn_as_l = l; sn_as_done = 1u << zi;
    sn_as_next();
}
static void sn_as_draw(void) {
    int zx, zy, zw, zh; sn_rect(SN_LAY[sn_as_l][sn_as_zi], &zx, &zy, &zw, &zh);
    glass(zx + 6, zy + 6, zw - 12, zh - 12, 10, 0x15171C, 200, 255);
    rstroke(zx + 6, zy + 6, zw - 12, zh - 12, 10, 0xFFFFFF, 34);
    ftext(zx + SN_CP, zy + 28, zw > 400 ? "Choose a window to snap here" : "Choose a window", C_DIM, &F_UI);
    int ids[NMAX], n = sn_as_list(ids), cx, cy, cw, m = n ? sn_as_geom(0, n, &cx, &cy, &cw) : 0;
    for (int k = 0; k < m; k++) {
        sn_as_geom(k, n, &cx, &cy, &cw);
        int a = ids[k], hv = inr(mx, my, cx, cy, cw, SN_CH);
        rrect(cx, cy, cw, SN_CH, 8, hv ? 0x353943 : 0x25282F, 250);
        rstroke(cx, cy, cw, SN_CH, 8, hv ? ACC : 0xFFFFFF, hv ? 220 : 36);
        aicon(a, 0, cx + 10, cy + 8, 255);
        char nm[24]; scpy(nm, AI[a].name, 24);
        int l = (int)kstrlen(nm); while (l > 3 && ftw(nm, &F_SM) > cw - 52) { l--; nm[l] = 0; nm[l - 1] = '.'; nm[l - 2] = '.'; }
        ftext(cx + 40, cy + 8 + (22 - F_SM.h) / 2, nm, C_TXT, &F_SM);
        rrect(cx + 8, cy + 38, cw - 16, SN_CH - 46, 6, 0x000000, 70);
        aicon(a, 1, cx + cw / 2 - 25, cy + 38 + (SN_CH - 46 - 50) / 2, 255);
    }
}
static int sn_as_click(int x, int y) {
    if (y >= FH - TBH) { sn_as = 0; return 0; }               /* the taskbar still works */
    int ids[NMAX], n = sn_as_list(ids), cx, cy, cw, m = n ? sn_as_geom(0, n, &cx, &cy, &cw) : 0;
    for (int k = 0; k < m; k++) {
        sn_as_geom(k, n, &cx, &cy, &cw);
        if (!inr(x, y, cx, cy, cw, SN_CH)) continue;
        int b = ids[k]; raise_app(b); sn_apply(b, SN_LAY[sn_as_l][sn_as_zi]);
        sn_as_used[b] = 1; sn_as_done |= 1u << sn_as_zi; sn_as_next();
        return 1;
    }
    sn_as = 0; return 1;                                       /* a click anywhere else just dismisses it */
}

/* ---------------------------------------------------------------- hooks */
static void snap_draw(void) {
    /* hovering the maximise button of the focused window opens the flyout */
    int a = top_app(), over = 0;
    if (a >= 0 && !(mbtn & 1) && !sn_drag_on && !sn_as && !sn_busy()) over = cap_hit(&W[a], mx, my) == 2;
    if (!over) { sn_hov_on = 0; sn_hov_used = 0; }
    else if (!sn_hov_on || sn_hov_a != a) { sn_hov_on = 1; sn_hov_a = a; sn_hov_t = ticks; sn_hov_used = 0; }
    else if (!sn_hov_used && !sn_fly && ticks - sn_hov_t >= 40) { sn_hov_used = 1; sn_fly_open(a, 1); }
    if (sn_fly) {
        int f = sn_fly_app;
        if (sn_busy() || f < 0 || !win_shown(f) || top_app() != f || sn_drag_on) sn_fly = 0;
        else if (sn_fly == 1) {                                /* a hover flyout closes when the mouse wanders off */
            const Win *w = &W[f];
            int in = inr(mx, my, sn_fx - 10, sn_fy - 10, SN_PW + 20, SN_PH + 20) || cap_hit(w, mx, my) == 2
                  || inr(mx, my, w->x + w->w - 2 * CAPW, w->y, CAPW, sn_fy - w->y + 2);
            if (in) sn_fly_leave = ticks; else if (ticks - sn_fly_leave > 30) sn_fly = 0;
        }
    }
    if (sn_as) { int t = top_app(); if (sn_busy() || t < 0 || !sn_as_used[t]) sn_as = 0; }
    if (sn_as) sn_as_draw();
    if (sn_drag_on && sn_tk && sn_drag_a >= 0 && win_shown(sn_drag_a)) {     /* drop preview, under the dragged window */
        int t[4];
        if (sn_tk == 2) { t[0] = 0; t[1] = TOPH; t[2] = FW; t[3] = FH - TOPH - TBH; }
        else sn_rect(SN_LAY[sn_tl][sn_tz], &t[0], &t[1], &t[2], &t[3]);
        for (int k = 0; k < 4; k++) { int d = t[k] - sn_pv[k], s = d / 2; if (!s && d) s = d > 0 ? 1 : -1; sn_pv[k] += s; }
        int px = sn_pv[0] + 6, py = sn_pv[1] + 6, pw = sn_pv[2] - 12, ph = sn_pv[3] - 12;
        if (pw > 24 && ph > 24) {
            glass(px, py, pw, ph, 10, 0x2A2E36, 120, 225);
            rrect(px, py, pw, ph, 10, ACC, 44);
            rstroke(px, py, pw, ph, 10, ACC, 210);
            rstroke(px + 1, py + 1, pw - 2, ph - 2, 9, 0xFFFFFF, 40);
        }
        draw_window(sn_drag_a);
    }
    if (sn_drag_on && sn_bar) sn_bar_draw();
    if (sn_fly) sn_panel_draw(sn_fx, sn_fy);
}

static int snap_click(int x, int y) {
    if (sn_fly) {
        int f = sn_fly_app, kind = sn_fly, l, zi;
        if (sn_panel_hit(sn_fx, sn_fy, x, y, &l, &zi)) {
            sn_fly = 0;
            if (f >= 0 && W[f].open) { raise_app(f); sn_apply(f, SN_LAY[l][zi]); sn_as_start(f, l, zi); }
            return 1;
        }
        if (inr(x, y, sn_fx, sn_fy, SN_PW, SN_PH)) return 1;
        sn_fly = 0;
        return kind == 2 && y < FH - TBH;                      /* Win+Z flyout: the click only closes it */
    }
    if (sn_as) return sn_as_click(x, y);
    return 0;
}

static void snap_drag(int a, int x, int y) {
    Win *w = &W[a];
    if (!sn_drag_on) {                                         /* the drag starts */
        sn_drag_on = 1; sn_drag_a = a; sn_follow = 0; sn_tk = 0; sn_bar = 0; sn_fly = 0; sn_as = 0;
        if (sn_snapped(a)) {                                   /* pulling a snapped window out: old size back */
            sn_on[a] = 0;
            if (resizable(a) && sn_f[a][2] > 0 && sn_f[a][3] > 0) {
                int fw = sn_f[a][2], off = (x - w->x) * fw / (w->w > 0 ? w->w : 1);
                if (off > fw - CAPW * 3 - 12) off = fw - CAPW * 3 - 12; if (off < 24) off = 24;
                w->w = fw; w->h = sn_f[a][3]; sn_fdx = off; sn_follow = 1;
            }
        }
    }
    if (sn_follow) { int nx = x - sn_fdx; if (nx < -w->w + 80) nx = -w->w + 80; if (nx > FW - 80) nx = FW - 80; w->x = nx; }
    int wh = FH - TOPH - TBH, c = 60, bot = TOPH + wh, tk = 0, tl = 0, tz = 0, tas = 0;
    if (x <= 2 || x >= FW - 3) {                               /* side edges: half, or a quarter near the corners */
        int r = x > 2;
        if (y < TOPH + c) { tk = 1; tl = SN_QUART; tz = r; }
        else if (y >= bot - c) { tk = 1; tl = SN_QUART; tz = 2 + r; }
        else { tk = 1; tl = 0; tz = r; tas = 1; }
    } else if (y <= TOPH + 2) {                                /* top edge: maximise (quarters at its ends) */
        if (x < c) { tk = 1; tl = SN_QUART; tz = 0; } else if (x >= FW - c) { tk = 1; tl = SN_QUART; tz = 1; } else tk = 2;
    } else if (y >= FH - 3 && (x < c || x >= FW - c)) { tk = 1; tl = SN_QUART; tz = x < c ? 2 : 3; }
    int bx = FW / 2 - SN_PW / 2, by = TOPH + 10;               /* the snap bar */
    if (sn_bar == 2 && !inr(x, y, bx - 16, TOPH, SN_PW + 32, SN_PH + 26)) sn_bar = 0;
    if (sn_bar < 2) sn_bar = (y < TOPH + 150 && x > FW / 2 - 260 && x < FW / 2 + 260) ? 1 : 0;
    if (sn_bar == 1 && inr(x, y, bx - 16, TOPH, SN_PW + 32, SN_PH + 10)) sn_bar = 2;   /* over the handle / where the bar drops */
    if (sn_bar == 2 && !tk) { int l, zi; if (sn_panel_hit(bx, by, x, y, &l, &zi)) { tk = 1; tl = l; tz = zi; tas = 1; } }
    if (tk && !sn_tk) { sn_pv[0] = x - 30; sn_pv[1] = y - 20; sn_pv[2] = 60; sn_pv[3] = 40; }   /* preview grows from the cursor */
    sn_tk = tk; sn_tl = tl; sn_tz = tz; sn_tas = tas;
}

static int snap_release(int a, int x, int y) {
    (void)x; (void)y;
    int was = sn_drag_on, tk = sn_tk;
    sn_drag_on = 0; sn_follow = 0; sn_bar = 0; sn_tk = 0;
    if (!was || !tk || !W[a].open) return 0;
    if (tk == 2) { if (!W[a].max) toggle_max(a); return 1; }   /* non-resizable apps: toggle_max centres them */
    sn_apply(a, SN_LAY[sn_tl][sn_tz]);
    if (sn_tas) sn_as_start(a, sn_tl, sn_tz);
    return 1;
}

static int snap_shortcut(int sc) {
    if (sc == SC_WIN_Z) {
        sn_as = 0;
        if (sn_fly) { sn_fly = 0; return 1; }
        int a = top_app(); if (a >= 0 && !sn_busy()) sn_fly_open(a, 2);
        return 1;
    }
    if (sc != SC_WIN_LEFT && sc != SC_WIN_RIGHT && sc != SC_WIN_UP && sc != SC_WIN_DOWN) return 0;
    sn_fly = 0; sn_as = 0;
    int a = top_app(); if (a < 0) return 1;
    Win *w = &W[a]; int s = sn_snapped(a); SnZone z = sn_z[a], n = z;
    int col = s && ((z.x0 == 0 && z.x1 == 6) || (z.x0 == 6 && z.x1 == 12));   /* a half-width column: halves, quarters */
    int full = z.y0 == 0 && z.y1 == 2, top = z.y0 == 0 && z.y1 == 1, bot = z.y0 == 1 && z.y1 == 2;
    if (sc == SC_WIN_LEFT || sc == SC_WIN_RIGHT) {
        int r = sc == SC_WIN_RIGHT;
        if (!s) { sn_apply(a, SN_LAY[0][r]); sn_as_start(a, 0, r); }           /* free or maximised -> half + assist */
        else if (!col) sn_apply(a, SN_LAY[0][r]);
        else if ((z.x0 == 6) != r) {                                            /* towards the other side */
            if (full) sn_unsnap(a); else { n.x0 = r ? 6 : 0; n.x1 = r ? 12 : 6; sn_apply(a, n); }
        }
    } else if (sc == SC_WIN_UP) {
        if (w->max) return 1;
        if (col && full) { n.y1 = 1; sn_apply(a, n); }                          /* half -> top quarter */
        else if (col && bot) { n.y0 = 0; sn_apply(a, n); }                      /* bottom quarter -> half */
        else toggle_max(a);
    } else {
        if (w->max) toggle_max(a);                                              /* restore */
        else if (!s) w->min = 1;
        else if (col && full) { n.y0 = 1; sn_apply(a, n); }                     /* half -> bottom quarter */
        else if (col && top) { n.y1 = 2; sn_apply(a, n); }                      /* top quarter -> half */
        else sn_unsnap(a);
    }
    return 1;
}

/* Esc closes the flyout / snap assist. The core's key loop does not call this yet: it would need one line,
 * `if (snap_key(c)) continue;`, before the focused app gets the key. Until then a click outside or Win+Z closes them. */
static __attribute__((unused)) int snap_key(char c) {
    if (c == 27 && (sn_fly || sn_as)) { sn_fly = 0; sn_as = 0; return 1; }
    return 0;
}
