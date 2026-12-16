/*
 * Tenketsu OS - Task View and virtual desktops, Windows 11 style.
 *
 *  Task View (Win+Tab or the taskbar button): the desktop's windows as live preview cards over a dimmed,
 *  blurred backdrop, and a strip of desktops along the bottom. Hover a card for its close button, click it
 *  to bring that window forward, or drag it onto a desktop to move the window there. Hover a desktop to
 *  peek at its windows, click it to switch, x to close it, "New desktop" to add one. Arrows + Enter, Esc.
 *  Win+Ctrl+D new desktop, Win+Ctrl+Left/Right switch (the windows slide and the desktop's name shows),
 *  Win+Ctrl+F4 closes the desktop (its windows move to the neighbour). Up to VD_MAX desktops.
 *
 *  Every window has W[a].vd; vd_cur is the desktop on screen. vd_open: 1 = Task View, 2 = the short
 *  "Desktop N" indicator after a switch (clicks and keys pass straight through it).
 *  Previews: a window is drawn again into an off-screen, screen-sized buffer and area-averaged down; the
 *  results are cached in a second buffer at their on-screen places, refreshed when the layout changes and
 *  one by one (round robin) every frame so they stay live. Integer maths only.
 */
static void on_press(int x, int y);                  /* desktop.c, after this file */
static void panels_close(void);

#define VD_MAX 8
#define VD_P 8                                       /* card padding */
#define VD_TG 14                                     /* gap between desktop tiles */
#define VD_LBL 24                                    /* desktop label row */

typedef struct { int a, x, y, w, h, px, py, pw, ph, hh, row; } VdCard;
typedef struct { int x, y, w, h, k, tw, th; } VdStrip;
static VdCard vd_c[NMAX]; static int vd_nc, vd_g = 20;
static int vd_sig[NMAX][5], vd_dsig[VD_MAX][4];      /* what each cached preview shows, and where */
static int vd_n = 1, vd_sel = -1, vd_view;
static uint32_t *vd_tmp, *vd_lay;
static uint32_t vd_t0, vd_ind_t; static int vd_from = -1, vd_dir = 1; static char vd_msg[40];
static int vd_pc = -1, vd_px, vd_py, vd_drag, vd_rr;  /* pressed card: a click on release, or a drag */

static void vd_name(int d, char *o) { char b[8]; scpy(o, "Desktop ", 16); num_str((uint32_t)(d + 1), b); scat(o, b); }
static void vd_inval(void) { for (int i = 0; i < NMAX; i++) vd_sig[i][0] = -1; for (int d = 0; d < VD_MAX; d++) vd_dsig[d][0] = -9999; }
static void vd_close(void) { vd_open = 0; vd_pc = -1; vd_drag = 0; }
static void vd_flash(const char *m) { if (m) scpy(vd_msg, m, 40); else vd_msg[0] = 0; vd_open = 2; vd_ind_t = ticks; }
static void vd_goto(int d) {                         /* switch desktops (also called by raise_app) */
    if (d < 0 || d >= vd_n || d == vd_cur) return;
    vd_from = vd_cur; vd_dir = d > vd_cur ? 1 : -1; vd_cur = d; vd_sel = -1; vd_inval();
    if (vd_open != 1) vd_flash(0);
}
static void vd_remove(int d) {                       /* close desktop d: its windows go to the neighbour */
    if (vd_n <= 1 || d < 0 || d >= vd_n) return;
    int nb = d > 0 ? d - 1 : d + 1;
    for (int a = 0; a < NAPP; a++) { if (W[a].vd == d) W[a].vd = nb; if (W[a].vd > d) W[a].vd--; }
    if (vd_cur == d) vd_cur = d > 0 ? d - 1 : 0; else if (vd_cur > d) vd_cur--;
    vd_n--; vd_from = -1; vd_sel = -1; vd_inval();
}
static void vd_show(void) {
    panels_close(); launcher = 0;
    if (!vd_tmp || !vd_lay) {
        vd_tmp = kmalloc((uint32_t)(FW * FH * 4)); vd_lay = kmalloc((uint32_t)(FW * FH * 4));
        if (!vd_tmp || !vd_lay) { kfree(vd_tmp); kfree(vd_lay); vd_tmp = vd_lay = 0; }   /* plain previews then */
    }
    vd_open = 1; vd_t0 = ticks; vd_sel = -1; vd_pc = -1; vd_drag = 0; vd_inval();
}
static void vd_toggle(void) { if (vd_open == 1) vd_close(); else vd_show(); }

/* ---------------------------------------------------------------- layout */
static void vd_strip(VdStrip *s) {                   /* the desktops bar: one tile per desktop + "New desktop" */
    s->k = vd_n + (vd_n < VD_MAX);
    int tw = (FW - 120 - (s->k - 1) * VD_TG) / s->k; if (tw > 150) tw = 150;
    s->tw = tw; s->th = tw * FH / FW;
    s->w = s->k * tw + (s->k - 1) * VD_TG + 32; s->h = 12 + VD_LBL + s->th + 14;
    s->x = (FW - s->w) / 2; s->y = FH - TBH - 16 - s->h;
}
static void vd_tile(const VdStrip *s, int i, int *tx, int *ty) { *tx = s->x + 16 + i * (s->tw + VD_TG); *ty = s->y + 12; }
static int vd_hit_desk(int x, int y, int *part) {    /* desktop under (x,y) (vd_n = "New desktop"), -1 none; part 1 = its x */
    VdStrip s; vd_strip(&s); *part = 0;
    for (int i = 0; i < s.k; i++) {
        int tx, ty; vd_tile(&s, i, &tx, &ty);
        if (!inr(x, y, tx - 5, ty - 4, s.tw + 10, VD_LBL + s.th + 10)) continue;
        if (i < vd_n && vd_n > 1 && inr(x, y, tx + s.tw - 23, ty - 3, 26, 26)) *part = 1;
        return i;
    }
    return -1;
}
static int vd_viewd(void) {                          /* whose windows the cards show: a hovered desktop, else this one */
    int p, d = vd_pc < 0 ? vd_hit_desk(mx, my, &p) : -1;
    return d >= 0 && d < vd_n ? d : vd_cur;
}
static int vd_list(int d, int *out) { int n = 0; for (int i = NZ - 1; i >= 0; i--) { int a = Z[i]; if (W[a].open && W[a].vd == d) out[n++] = a; } return n; }
static int vd_wh(int a) { return W[a].h > 0 ? W[a].h : 1; }
static int vd_row_ph(const int *l, int k, int hmax, int aw, int minw) {   /* preview height for one row (same for all its cards) */
    int ph = hmax;
    for (int i = 0; i < k; i++) { int c = vd_wh(l[i]) * 56 / 100; if (c < ph) ph = c; }   /* never above ~half size */
    for (; ph > 20; ph -= 3) {
        int tot = (k - 1) * vd_g;
        for (int i = 0; i < k; i++) { int pw = W[l[i]].w * ph / vd_wh(l[i]); if (pw < minw) pw = minw; tot += pw + 2 * VD_P; }
        if (tot <= aw) break;
    }
    return ph < 20 ? 20 : ph;
}
static void vd_layout(int d) {                       /* cards in centred rows; picks the row count with the biggest previews */
    int l[NMAX], n = vd_list(d, l); vd_nc = n; if (!n) return;
    VdStrip s; vd_strip(&s);
    int ax = 40, aw = FW - 80, ay = 28, ah = s.y - 20 - ay;
    int hh = n > 8 ? 30 : 38, minw = n > 8 ? 84 : 132; vd_g = n > 8 ? 12 : 20;
    int bestr = 1, maxr = n < 6 ? n : 6; long long besta = -1;
    for (int r = 1; r <= maxr; r++) {
        int per = (n + r - 1) / r; if ((r - 1) * per >= n) continue;
        int hmax = (ah - (r - 1) * vd_g) / r - hh - VD_P; if (hmax < 20) break;
        long long area = 0;
        for (int i = 0; i < n; i += per) {
            int k = n - i < per ? n - i : per, ph = vd_row_ph(l + i, k, hmax, aw, minw);
            for (int j = 0; j < k; j++) area += (long long)(W[l[i + j]].w * ph / vd_wh(l[i + j])) * ph;
        }
        if (area > besta) { besta = area; bestr = r; }
    }
    int per = (n + bestr - 1) / bestr, hmax = (ah - (bestr - 1) * vd_g) / bestr - hh - VD_P, phs[8], tot = 0, rows = 0;
    for (int i = 0; i < n && rows < 8; i += per, rows++) { int k = n - i < per ? n - i : per; phs[rows] = vd_row_ph(l + i, k, hmax, aw, minw); tot += phs[rows] + hh + VD_P; }
    tot += (rows - 1) * vd_g;
    int y = ay + (ah - tot) / 2; if (y < ay) y = ay;
    for (int i = 0, row = 0; i < n && row < rows; i += per, row++) {
        int k = n - i < per ? n - i : per, ph = phs[row], rw = (k - 1) * vd_g, pws[NMAX];
        for (int j = 0; j < k; j++) { pws[j] = W[l[i + j]].w * ph / vd_wh(l[i + j]); rw += (pws[j] < minw ? minw : pws[j]) + 2 * VD_P; }
        int x = ax + (aw - rw) / 2;
        for (int j = 0; j < k; j++) {
            VdCard *c = &vd_c[i + j]; int cw = (pws[j] < minw ? minw : pws[j]) + 2 * VD_P;
            c->a = l[i + j]; c->x = x; c->y = y; c->w = cw; c->h = hh + ph + VD_P; c->hh = hh; c->row = row;
            c->pw = pws[j]; c->ph = ph; c->px = x + (cw - pws[j]) / 2; c->py = y + hh;
            x += cw + vd_g;
        }
        y += hh + ph + VD_P + vd_g;
    }
}
static void vd_card_x(const VdCard *c, int *bx, int *by, int *bs) { *bs = c->hh > 32 ? 26 : 20; *bx = c->x + c->w - *bs - 6; *by = c->y + (c->hh - *bs) / 2 - 1; }
static int vd_hit_card(int x, int y) { for (int i = 0; i < vd_nc; i++) if (inr(x, y, vd_c[i].x, vd_c[i].y, vd_c[i].w, vd_c[i].h)) return i; return -1; }

/* ---------------------------------------------------------------- previews */
static void vd_scale(const uint32_t *src, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {   /* area average, <= 3x3 samples */
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    for (int j = 0; j < dh; j++) {
        int py = dy + j; if ((unsigned)py >= (unsigned)FH) continue;
        int y0 = sy + j * sh / dh, y1 = sy + (j + 1) * sh / dh; if (y1 <= y0) y1 = y0 + 1;
        int ys = (y1 - y0 + 2) / 3; if (ys < 1) ys = 1;
        uint32_t *o = vd_lay + py * FW;
        for (int i = 0; i < dw; i++) {
            int px = dx + i; if ((unsigned)px >= (unsigned)FW) continue;
            int x0 = sx + i * sw / dw, x1 = sx + (i + 1) * sw / dw; if (x1 <= x0) x1 = x0 + 1;
            int xs = (x1 - x0 + 2) / 3; if (xs < 1) xs = 1;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; yy += ys) for (int xx = x0; xx < x1; xx += xs) {
                uint32_t p = ((unsigned)xx < (unsigned)FW && (unsigned)yy < (unsigned)FH) ? src[yy * FW + xx] : 0x1B1D22;
                r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; n++;
            }
            o[px] = ((r / n) << 16) | ((g / n) << 8) | (b / n);
        }
    }
}
static void vd_render_card(const VdCard *c) {        /* draw the window off screen, then shrink it into the cache */
    Win *w = &W[c->a]; uint32_t *ot = tgt; tgt = vd_tmp;
    fill(w->x, w->y, w->w, w->h, 0x1B1D22);
    draw_window(c->a);
    tgt = ot;
    vd_scale(vd_tmp, w->x, w->y, w->w, w->h, c->px, c->py, c->pw, c->ph);
}
static void vd_render_desk(int d, int x, int y, int w, int h) {
    if (d == vd_cur) { vd_scale(tgt, 0, 0, FW, FH, x, y, w, h); return; }   /* the frame drawn so far is this desktop */
    uint32_t *ot = tgt; tgt = vd_tmp;
    cpy32(vd_tmp, wallp, (uint32_t)(FW * FH));
    for (int i = 0; i < NZ; i++) { int a = Z[i]; if (W[a].open && !W[a].min && W[a].vd == d) draw_window(a); }
    tgt = ot;
    vd_scale(vd_tmp, 0, 0, FW, FH, x, y, w, h);
}
static void vd_blit(int x, int y, int w, int h, int r, unsigned al) {    /* a cached preview, rounded corners */
    if (r * 2 > w) r = w / 2; if (r * 2 > h) r = h / 2; if (r > MAXR) r = MAXR;
    for (int j = 0; j < h; j++) {
        int py = y + j; if ((unsigned)py >= (unsigned)FH) continue;
        uint32_t *d = tgt + py * FW; const uint32_t *s = vd_lay + py * FW; int edge = j < r || j >= h - r;
        for (int i = 0; i < w; i++) {
            int px = x + i; if ((unsigned)px >= (unsigned)FW) continue;
            unsigned cv = (edge || i < r || i >= w - r) ? rcov(i, j, w, h, r) : 255;
            if (cv) bl(d + px, s[px], al * cv / 255);
        }
    }
}
static void vd_shadow(int x, int y, int w, int h, int r, unsigned a) { for (int k = 1; k <= 6; k++) rstroke(x - k, y - k + 2, w + 2 * k, h + 2 * k, r + k, 0x000000, (7 - (unsigned)k) * a / 7); }
static void vd_xbtn(int x, int y, int s, int hot) {
    rrect(x, y, s, s, 5, hot ? 0xC42B1C : 0x2D3038, hot ? 255 : 235);
    int cx = x + s / 2, cy = y + s / 2, k = s / 5;
    tline(cx - k, cy - k, cx + k, cy + k, 1, 0xFFFFFF); tline(cx - k, cy + k, cx + k, cy - k, 1, 0xFFFFFF);
}
static void vd_fit(char *o, const char *s, int maxw, const Font *f) {   /* o: 48 bytes */
    scpy(o, s, 40); if (ftw(o, f) <= maxw) return;
    for (int n = (int)kstrlen(o); n > 0; n--) { char t[48]; scpy(t, o, n + 1); scat(t, "..."); if (ftw(t, f) <= maxw) { scpy(o, t, 48); return; } }
    o[0] = 0;
}

/* ---------------------------------------------------------------- "Desktop N" indicator + slide after a switch */
static void vd_slide(uint32_t t) {                   /* the old desktop's windows slide out, the new one's slide in */
    const int S = 24; if ((int)t >= S) return;
    int u = 1000 - (int)t * 1000 / S, p = 1000 - u * u / 1000 * u / 1000, off = FW * p / 1000;   /* ease-out */
    cpy32(tgt, wallp, (uint32_t)(FW * FH));
    for (int pass = 0; pass < 2; pass++) {
        int d = pass ? vd_cur : vd_from, dx = pass ? vd_dir * (FW - off) : -vd_dir * off;
        for (int i = 0; i < NZ; i++) { int a = Z[i]; if (!W[a].open || W[a].min || W[a].vd != d) continue; int ox = W[a].x; W[a].x = ox + dx; draw_window(a); W[a].x = ox; }
    }
}
static void vd_draw_switch(void) {
    uint32_t t = ticks - vd_ind_t;
    if (t >= 100) { vd_open = 0; return; }
    if (vd_from >= 0 && vd_from < vd_n && vd_from != vd_cur) vd_slide(t);
    char nm[48]; if (vd_msg[0]) scpy(nm, vd_msg, 48); else vd_name(vd_cur, nm);
    unsigned al = t < 6 ? 70 + t * 30 : t > 80 ? (100 - t) * 255 / 20 : 255;
    int w = ftw(nm, &F_MID) + 88, h = 100; if (w < 248) w = 248;
    int x = (FW - w) / 2, y = (FH - TBH - h) / 2;
    vd_shadow(x, y, w, h, 14, 70 * al / 255);
    glass(x, y, w, h, 14, 0x1C1F26, 200, al);
    rstroke(x, y, w, h, 14, 0xFFFFFF, 46 * al / 255);
    ftc(FW / 2, y + 22, nm, blend(0x23262D, C_TXT, al), &F_MID);
    int n = vd_n, dw = 24 + (n - 1) * 14, dx = FW / 2 - dw / 2, dy = y + h - 28;   /* where we are: one dot per desktop */
    for (int i = 0; i < n; i++) {
        if (i == vd_cur) { rrect(dx, dy, 24, 6, 3, ACC, al); dx += 32; }
        else { rrect(dx, dy, 6, 6, 3, 0xFFFFFF, 100 * al / 255); dx += 14; }
    }
}

/* ---------------------------------------------------------------- Task View */
static void vd_draw(void) {
    if (vd_open == 2) { vd_draw_switch(); return; }
    if (vd_pc >= 0) {                                /* a pressed card: click on release, or drag it to a desktop */
        if (mbtn & 1) { int dx = mx - vd_px, dy = my - vd_py; if (dx > 8 || dx < -8 || dy > 8 || dy < -8) vd_drag = 1; }
        else {
            int a = vd_pc, dragged = vd_drag; vd_pc = -1; vd_drag = 0;
            if (W[a].open && dragged) {
                int p, d = vd_hit_desk(mx, my, &p);
                if (d == vd_n && vd_n < VD_MAX) vd_n++;
                if (d >= 0 && d < vd_n && d != W[a].vd) { W[a].vd = d; vd_inval(); }
            } else if (W[a].open) { vd_close(); raise_app(a); return; }
        }
    }
    int view = vd_viewd(); if (view != vd_view) { vd_view = view; if (vd_sel > 0) vd_sel = 0; }
    vd_layout(view); if (vd_sel >= vd_nc) vd_sel = vd_nc - 1;
    VdStrip s; vd_strip(&s);
    int live = vd_tmp && vd_lay;
    if (live) {                                      /* previews: whatever moved or changed now, plus one more per frame */
        for (int i = 0; i < vd_nc; i++) { VdCard *c = &vd_c[i]; int *g = vd_sig[i];
            if (g[0] != c->a || g[1] != c->px || g[2] != c->py || g[3] != c->pw || g[4] != c->ph) { vd_render_card(c); g[0] = c->a; g[1] = c->px; g[2] = c->py; g[3] = c->pw; g[4] = c->ph; } }
        for (int d = 0; d < vd_n; d++) { int tx, ty, *g = vd_dsig[d]; vd_tile(&s, d, &tx, &ty); ty += VD_LBL;
            if (d == vd_cur || g[0] != tx || g[1] != ty || g[2] != s.tw) { vd_render_desk(d, tx, ty, s.tw, s.th); g[0] = tx; g[1] = ty; g[2] = s.tw; } }
        int tot = vd_nc + vd_n; vd_rr = (vd_rr + 1) % tot;
        if (vd_rr < vd_nc) vd_render_card(&vd_c[vd_rr]);
        else if (vd_rr - vd_nc != vd_cur) { int d = vd_rr - vd_nc, tx, ty; vd_tile(&s, d, &tx, &ty); vd_render_desk(d, tx, ty + VD_LBL, s.tw, s.th); }
    }
    uint32_t t = ticks - vd_t0; unsigned al = t >= 10 ? 255 : 120 + t * 135 / 10;
    glass(0, 0, FW, FH - TBH, 0, 0x0B0D12, 150, al);                /* the dimmed, blurred backdrop */

    int hp, hd = vd_hit_desk(mx, my, &hp), inst = inr(mx, my, s.x, s.y, s.w, s.h);
    int hc = (!inst && !vd_drag) ? vd_hit_card(mx, my) : -1;
    if (!vd_nc) ftc(FW / 2, (28 + s.y) / 2 - 12, view == vd_cur ? "No open windows on this desktop" : "No windows on this desktop", C_DIM, &F_UI);
    for (int i = 0; i < vd_nc; i++) {                /* window cards */
        VdCard *c = &vd_c[i]; int hov = i == hc, faded = vd_drag && c->a == vd_pc;
        if (hov) { rrect(c->x, c->y, c->w, c->h, 8, 0xFFFFFF, 24); rstroke(c->x, c->y, c->w, c->h, 8, 0xFFFFFF, 30); }
        if (i == vd_sel) { rstroke(c->x - 3, c->y - 3, c->w + 6, c->h + 6, 11, 0xFFFFFF, 235); rstroke(c->x - 2, c->y - 2, c->w + 4, c->h + 4, 10, 0xFFFFFF, 235); }
        const Font *f = c->hh > 32 ? &F_UI : &F_SM; int bx, by, bs; vd_card_x(c, &bx, &by, &bs);
        aicon(c->a, 0, c->x + 8, c->y + (c->hh - 22) / 2 - 1, faded ? 120 : 255);
        char nm[48]; vd_fit(nm, AI[c->a].name, c->w - 38 - (hov ? bs + 10 : 8), f);
        ftext(c->x + 37, c->y + (c->hh - f->h) / 2 - 1, nm, C_TXT, f);
        if (hov) vd_xbtn(bx, by, bs, inr(mx, my, bx, by, bs, bs));
        vd_shadow(c->px, c->py, c->pw, c->ph, 6, faded ? 20 : 60);
        if (live) vd_blit(c->px, c->py, c->pw, c->ph, 6, faded ? 80 : 255);
        else { rrect(c->px, c->py, c->pw, c->ph, 6, 0x1B1D22, 255); if (c->pw > 60 && c->ph > 60) aicon(c->a, 1, c->px + c->pw / 2 - 25, c->py + c->ph / 2 - 25, 255); }
        rstroke(c->px, c->py, c->pw, c->ph, 6, 0xFFFFFF, 26);
    }

    vd_shadow(s.x, s.y, s.w, s.h, 14, 60);           /* the desktops bar */
    rrect(s.x, s.y, s.w, s.h, 14, 0x1D2027, 222); rstroke(s.x, s.y, s.w, s.h, 14, 0xFFFFFF, 28);
    for (int i = 0; i < s.k; i++) {
        int tx, ty; vd_tile(&s, i, &tx, &ty); int thy = ty + VD_LBL, hov = i == hd, ly = ty + (VD_LBL - F_SM.h) / 2 - 3;
        if (hov) rrect(tx - 5, ty - 4, s.tw + 10, VD_LBL + s.th + 10, 8, 0xFFFFFF, vd_drag ? 40 : 20);
        if (i == vd_n) {                             /* + New desktop */
            ftext(tx + 2, ly, "New desktop", hov ? C_TXT : C_DIM, &F_SM);
            rrect(tx, thy, s.tw, s.th, 6, 0xFFFFFF, hov ? 26 : 12); rstroke(tx, thy, s.tw, s.th, 6, 0xFFFFFF, hov ? 80 : 44);
            int cx = tx + s.tw / 2, cy = thy + s.th / 2;
            aadisc(cx, cy, 17, 0xFFFFFF, hov ? 40 : 22); fill(cx - 8, cy - 1, 17, 2, C_TXT); fill(cx - 1, cy - 8, 2, 17, C_TXT);
            continue;
        }
        char nm[16]; vd_name(i, nm);
        ftext(tx + 2, ly, nm, i == vd_cur ? C_TXT : C_DIM, &F_SM);
        if (hov && vd_n > 1 && !vd_drag) vd_xbtn(tx + s.tw - 20, ty - 1, 20, hp == 1);
        vd_shadow(tx, thy, s.tw, s.th, 6, 50);
        if (live) vd_blit(tx, thy, s.tw, s.th, 6, 255); else glass(tx, thy, s.tw, s.th, 6, 0x000000, 40, 255);
        if (i == vd_cur) { rstroke(tx - 3, thy - 3, s.tw + 6, s.th + 6, 9, ACC, 255); rstroke(tx - 2, thy - 2, s.tw + 4, s.th + 4, 8, ACC, 255); }
        else rstroke(tx, thy, s.tw, s.th, 6, 0xFFFFFF, hov ? 110 : 34);
    }

    if (vd_drag && vd_pc >= 0 && live) {             /* the card being dragged follows the pointer */
        for (int i = 0; i < vd_nc; i++) {
            VdCard *c = &vd_c[i]; if (c->a != vd_pc) continue;
            int gw = c->pw > 180 ? 180 : c->pw, gh = c->ph * gw / (c->pw ? c->pw : 1), gx = mx - gw / 2, gy = my - gh / 2;
            vd_shadow(gx, gy, gw, gh, 6, 90);
            for (int j = 0; j < gh; j++) for (int k = 0; k < gw; k++) {
                int sx = c->px + k * c->pw / gw, sy = c->py + j * c->ph / gh;
                if ((unsigned)sx < (unsigned)FW && (unsigned)sy < (unsigned)FH) pbl(gx + k, gy + j, vd_lay[sy * FW + sx], 235);
            }
            rstroke(gx, gy, gw, gh, 6, 0xFFFFFF, 90);
            break;
        }
    }
}

static int vd_click(int x, int y) {
    if (vd_open == 2) { vd_open = 0; on_press(x, y); return 1; }      /* the indicator never blocks a click */
    int part, d = vd_hit_desk(x, y, &part);
    if (d >= 0) {
        if (d == vd_n) { if (vd_n < VD_MAX) { vd_n++; vd_inval(); } }   /* New desktop: Task View stays open */
        else if (part == 1) vd_remove(d);
        else { vd_from = -1; vd_cur = d; vd_close(); }                  /* switch and leave Task View */
        return 1;
    }
    VdStrip s; vd_strip(&s);
    if (inr(x, y, s.x, s.y, s.w, s.h)) return 1;
    vd_layout(vd_cur);
    int i = vd_hit_card(x, y);
    if (i >= 0) {
        int bx, by, bs; vd_card_x(&vd_c[i], &bx, &by, &bs);
        if (inr(x, y, bx, by, bs, bs)) { close_app(vd_c[i].a); return 1; }
        vd_pc = vd_c[i].a; vd_px = x; vd_py = y; vd_drag = 0;          /* acted on at release (vd_draw) */
        return 1;
    }
    vd_close();                                                        /* empty space closes Task View */
    return 1;
}
static int vd_key(char c) {
    if (vd_open != 1) return 0;
    if (c == 27) { vd_close(); return 1; }
    vd_layout(vd_viewd()); int n = vd_nc;
    if (!n) { if (c == '\n') vd_close(); return 1; }
    int nav = c == K_LEFT || c == K_RIGHT || c == K_UP || c == K_DOWN || c == '\t';
    if (vd_sel < 0 || vd_sel >= n) { if (nav) { vd_sel = 0; return 1; } }
    if (c == K_RIGHT || c == '\t') vd_sel = (vd_sel + 1) % n;
    else if (c == K_LEFT) vd_sel = (vd_sel + n - 1) % n;
    else if (c == K_UP || c == K_DOWN) {
        int r = vd_c[vd_sel].row + (c == K_UP ? -1 : 1), cx = vd_c[vd_sel].x + vd_c[vd_sel].w / 2, best = -1, bd = 1 << 30;
        for (int i = 0; i < n; i++) { if (vd_c[i].row != r) continue; int e = vd_c[i].x + vd_c[i].w / 2 - cx; if (e < 0) e = -e; if (e < bd) { bd = e; best = i; } }
        if (best >= 0) vd_sel = best;
    } else if (c == '\n' || c == ' ') { int a = vd_c[vd_sel >= 0 && vd_sel < n ? vd_sel : 0].a; vd_close(); raise_app(a); }
    return 1;                                                          /* nothing reaches the apps behind */
}
static int vd_shortcut(int sc) {
    switch (sc) {
    case SC_WIN_TAB: vd_toggle(); if (vd_open == 1) vd_sel = 0; return 1;
    case SC_WIN_CTRL_D:
        if (vd_n >= VD_MAX) { if (vd_open != 1) { vd_from = -1; vd_flash("8 desktops is the most"); } return 1; }
        vd_n++; vd_inval(); vd_goto(vd_n - 1); return 1;
    case SC_WIN_CTRL_LEFT: case SC_WIN_CTRL_RIGHT: {
        int d = vd_cur + (sc == SC_WIN_CTRL_LEFT ? -1 : 1);
        if (d >= 0 && d < vd_n) vd_goto(d); else if (vd_open != 1) { vd_from = -1; vd_flash(0); }
        return 1; }
    case SC_WIN_CTRL_F4:
        if (vd_n > 1) { vd_remove(vd_cur); if (vd_open != 1) vd_flash(0); }
        return 1;
    default: return 0;
    }
}
