/* Tenketsu OS — ExtF: Recycle Bin + screensaver (included into kernel). */

/* ================================================================== Recycle Bin */
#define RB_PREFIX ".bin:"
#define RB_PFXLEN 5
#define RB_ROW 44
#define RB_BTN_H 32

static int rb_sel;            /* FS index, or -1 */
static int rb_scroll;
static int rb_confirm;        /* 0 none, 1 delete forever, 2 empty bin */
static uint32_t rb_confirm_t;

static int rb_is_bin(const char *n) {
    return kstarts(n, RB_PREFIX);
}

static void rb_disp_name(const char *n, char *out, int cap) {
    if (rb_is_bin(n)) scpy(out, n + RB_PFXLEN, cap);
    else scpy(out, n, cap);
}

static int rb_count(void) {
    int i, c = 0;
    for (i = 0; i < NFILE; i++)
        if (FS[i].used && rb_is_bin(FS[i].name)) c++;
    return c;
}

static int rb_total_size(void) {
    int i, s = 0;
    for (i = 0; i < NFILE; i++)
        if (FS[i].used && rb_is_bin(FS[i].name)) s += FS[i].len;
    return s;
}

static void rb_clear_confirm(void) {
    rb_confirm = 0;
    rb_confirm_t = 0;
}

static void rb_tick_confirm(void) {
    if (rb_confirm && ticks - rb_confirm_t > 300u)
        rb_clear_confirm();
}

/* Build restore name: strip .bin:, or insert " (restored)" before extension if taken. */
static void rb_restore_name(const char *bin_name, char *out) {
    char base[28], ext[16];
    int i, dot = -1, bl, el;

    rb_disp_name(bin_name, base, 28);
    if (fs_find(base) < 0) {
        scpy(out, base, 28);
        return;
    }

    for (i = 0; base[i]; i++)
        if (base[i] == '.') dot = i;

    if (dot > 0) {
        bl = 0;
        while (bl < dot && bl < 27) { out[bl] = base[bl]; bl++; }
        out[bl] = 0;
        el = 0;
        while (base[dot + el] && el < 15) { ext[el] = base[dot + el]; el++; }
        ext[el] = 0;
    } else {
        scpy(out, base, 28);
        ext[0] = 0;
    }

    /* append " (restored)" then extension, truncated to 27 chars */
    {
        const char *ins = " (restored)";
        int n = (int)kstrlen(out);
        for (i = 0; ins[i] && n < 27; i++) out[n++] = ins[i];
        for (i = 0; ext[i] && n < 27; i++) out[n++] = ext[i];
        out[n] = 0;
    }
}

static void rb_do_restore(int fi) {
    char dest[28];
    if (fi < 0 || !FS[fi].used || !rb_is_bin(FS[fi].name)) return;
    rb_restore_name(FS[fi].name, dest);
    if (fs_find(dest) >= 0) return;   /* still colliding after (restored) — leave it */
    scpy(FS[fi].name, dest, 28);
    rb_sel = -1;
    rb_clear_confirm();
}

static void rb_do_delete(int fi) {
    if (fi < 0 || !FS[fi].used || !rb_is_bin(FS[fi].name)) return;
    FS[fi].used = 0;
    rb_sel = -1;
    rb_clear_confirm();
}

static void rb_do_empty(void) {
    int i;
    for (i = 0; i < NFILE; i++)
        if (FS[i].used && rb_is_bin(FS[i].name)) FS[i].used = 0;
    rb_sel = -1;
    rb_scroll = 0;
    rb_clear_confirm();
}

static void rb_draw_icon(int x, int y) {
    /* small document card */
    rrect(x, y, 28, 32, 6, 0x334155, 255);
    rrect(x + 2, y + 2, 24, 28, 4, 0x1E293B, 255);
    fill(x + 6, y + 8, 16, 2, C_DIM);
    fill(x + 6, y + 13, 12, 2, C_FAINT);
    fill(x + 6, y + 18, 14, 2, C_FAINT);
}

static void rb_draw_empty_bin(int cx, int cy) {
    int bx = cx - 36, by = cy - 50;
    /* lid */
    rrect(bx - 6, by, 84, 10, 4, 0x64748B, 255);
    aadisc(bx + 36, by + 2, 4, 0x94A3B8, 255);
    /* body */
    rrect(bx + 4, by + 14, 64, 70, 8, 0x475569, 255);
    rrect(bx + 10, by + 20, 52, 58, 6, 0x1E293B, 230);
    /* ribs */
    fill(bx + 22, by + 28, 3, 42, 0x334155);
    fill(bx + 34, by + 28, 3, 42, 0x334155);
    fill(bx + 46, by + 28, 3, 42, 0x334155);
}

static void rb_open(void) {
    rb_sel = -1;
    rb_scroll = 0;
    rb_clear_confirm();
}

static void rb_draw(int x, int y, int w, int h) {
    char b[48], name[28], t[12];
    int pad = 16, list_top, list_h, row, visible, n, i, ry;
    int btn_y, bw1 = 100, bw2 = 130, bw3 = 110;
    int total, cnt;

    rb_tick_confirm();

    cnt = rb_count();
    total = rb_total_size();

    /* header */
    ftext(x + pad, y + 14, "Recycle Bin", C_TXT, &F_TITLE);
    num_str((uint32_t)cnt, b);
    scat(b, cnt == 1 ? " item" : " items");
    ftext(x + pad, y + 44, b, C_DIM, &F_SM);

    btn_y = y + h - 52;
    list_top = y + 68;
    list_h = btn_y - list_top - 12;
    if (list_h < 40) list_h = 40;
    visible = list_h / RB_ROW;
    if (visible < 1) visible = 1;

    if (rb_scroll > cnt - visible) rb_scroll = cnt - visible;
    if (rb_scroll < 0) rb_scroll = 0;

    if (cnt == 0) {
        rb_draw_empty_bin(x + w / 2, y + h / 2 - 20);
        ftc(x + w / 2, y + h / 2 + 50, "The Recycle Bin is empty", C_DIM, &F_UI);
    } else {
        rrect(x + pad, list_top, w - 2 * pad, list_h, 12, C_PANEL, 200);
        row = 0;
        n = 0;
        for (i = 0; i < NFILE; i++) {
            if (!FS[i].used || !rb_is_bin(FS[i].name)) continue;
            if (n++ < rb_scroll) continue;
            if (row >= visible) break;
            ry = list_top + 6 + row * RB_ROW;
            if (i == rb_sel) rrect(x + pad + 6, ry, w - 2 * pad - 12, RB_ROW - 6, 10, ACC, 70);
            else if (inr(mx, my, x + pad + 6, ry, w - 2 * pad - 12, RB_ROW - 6))
                rrect(x + pad + 6, ry, w - 2 * pad - 12, RB_ROW - 6, 10, 0xFFFFFF, 18);

            rb_draw_icon(x + pad + 14, ry + 4);
            rb_disp_name(FS[i].name, name, 28);
            ftext(x + pad + 52, ry + 10, name, C_TXT, &F_UI);
            num_str((uint32_t)FS[i].len, b);
            scat(b, " B");
            ftr(x + w - pad - 18, ry + 10, b, C_DIM, &F_SM);
            row++;
        }
    }

    /* action buttons */
    button(x + pad, btn_y, bw1, RB_BTN_H, "Restore", rb_sel >= 0 ? 1 : 0);
    if (rb_confirm == 1)
        button(x + pad + bw1 + 10, btn_y, bw2, RB_BTN_H, "Click again", 2);
    else
        button(x + pad + bw1 + 10, btn_y, bw2, RB_BTN_H, "Delete forever", 2);
    if (rb_confirm == 2)
        button(x + pad + bw1 + bw2 + 20, btn_y, bw3, RB_BTN_H, "Click again", 2);
    else
        button(x + pad + bw1 + bw2 + 20, btn_y, bw3, RB_BTN_H, "Empty bin", 0);

    /* footer total size */
    scpy(b, "Total: ", 48);
    num_str((uint32_t)total, t);
    scat(b, t);
    scat(b, " B");
    ftr(x + w - pad, y + h - 18, b, C_FAINT, &F_SM);
}

static void rb_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 560, h = 420;
    int btn_y, list_top, list_h, visible, row, n, i, ry;
    int bw1 = 100, bw2 = 130, bw3 = 110;
    int cnt;

    if (kind != 1) return;
    rb_tick_confirm();

    btn_y = h - 52;
    list_top = 68;
    list_h = btn_y - list_top - 12;
    if (list_h < 40) list_h = 40;
    visible = list_h / RB_ROW;
    if (visible < 1) visible = 1;
    cnt = rb_count();

    /* Restore */
    if (inr(lx, ly, pad, btn_y, bw1, RB_BTN_H)) {
        if (rb_sel >= 0) rb_do_restore(rb_sel);
        return;
    }
    /* Delete forever */
    if (inr(lx, ly, pad + bw1 + 10, btn_y, bw2, RB_BTN_H)) {
        if (rb_sel < 0) return;
        if (rb_confirm == 1) rb_do_delete(rb_sel);
        else { rb_confirm = 1; rb_confirm_t = ticks; }
        return;
    }
    /* Empty bin */
    if (inr(lx, ly, pad + bw1 + bw2 + 20, btn_y, bw3, RB_BTN_H)) {
        if (cnt == 0) return;
        if (rb_confirm == 2) rb_do_empty();
        else { rb_confirm = 2; rb_confirm_t = ticks; }
        return;
    }

    /* row select */
    row = 0;
    n = 0;
    for (i = 0; i < NFILE; i++) {
        if (!FS[i].used || !rb_is_bin(FS[i].name)) continue;
        if (n++ < rb_scroll) continue;
        if (row >= visible) break;
        ry = list_top + 6 + row * RB_ROW;
        if (inr(lx, ly, pad + 6, ry, w - 2 * pad - 12, RB_ROW - 6)) {
            rb_sel = i;
            rb_clear_confirm();
            return;
        }
        row++;
    }
    rb_sel = -1;
}

static void rb_key(char c) {
    int cnt = rb_count();
    int visible = 6;
    if (c == K_UP) {
        if (rb_scroll > 0) rb_scroll--;
        return;
    }
    if (c == K_DOWN) {
        if (rb_scroll < cnt - visible) rb_scroll++;
        return;
    }
    if (c == 27) rb_clear_confirm();
}

static void rb_tick(void) {
    rb_tick_confirm();
}

/* ================================================================== Screensaver */
static int ss_px, ss_py, ss_vx, ss_vy, ss_ready;
static uint32_t ss_last;

static void ss_ensure(void) {
    if (ss_ready) return;
    ss_px = FW / 3;
    ss_py = FH / 3;
    ss_vx = 2;
    ss_vy = 1;
    ss_ready = 1;
    ss_last = ticks;
}

static void ss_draw(void) {
    int lw = 132, lh = 120;
    int max_x, max_y, cx, cy, i, glow, pulse;
    int hh, mm, ss, day, month, year;
    char tbuf[8];
    unsigned ga;

    ss_ensure();

    /* advance position from ticks (integer bounce) */
    while (ss_last != ticks) {
        ss_last++;
        if ((ss_last & 1u) == 0u) {   /* move every other tick ~50 Hz */
            ss_px += ss_vx;
            ss_py += ss_vy;
            max_x = FW - lw;
            max_y = FH - lh - 100;
            if (max_x < 1) max_x = 1;
            if (max_y < 1) max_y = 1;
            if (ss_px <= 0) { ss_px = 0; ss_vx = 2; }
            if (ss_px >= max_x) { ss_px = max_x; ss_vx = -2; }
            if (ss_py <= 0) { ss_py = 0; ss_vy = 1; }
            if (ss_py >= max_y) { ss_py = max_y; ss_vy = -1; }
        }
    }

    fill(0, 0, FW, FH, 0x02060F);

    cx = ss_px + lw / 2;
    cy = ss_py + lh / 2;

    /* soft glow ring */
    pulse = (int)(ticks % 80);
    if (pulse > 40) pulse = 80 - pulse;
    glow = 70 + pulse / 2;
    ga = 28u + (unsigned)pulse;
    aadisc(cx, cy, glow + 36, 0x1E3A8A, ga / 2);
    aadisc(cx, cy, glow + 12, 0x22D3EE, ga);
    aadisc(cx, cy, 58, 0x02060F, 220);
    rstroke(cx - glow, cy - glow, glow * 2, glow * 2, glow, 0x38BDF8, 50u + (unsigned)(pulse / 2));

    blit(&IMG_LOGO120, ss_px + (lw - 132) / 2, ss_py + (lh - 120) / 2, 255);

    /* ~60 twinkling stars */
    for (i = 0; i < 60; i++) {
        int sx = (i * 97 + 41) % (FW > 8 ? FW - 4 : 1) + 2;
        int sy = (i * 53 + 17) % (FH > 120 ? FH - 110 : 1) + 2;
        int tw = (int)((ticks / 8 + (uint32_t)(i * 13)) % 40u);
        unsigned a;
        if (tw > 20) tw = 40 - tw;
        a = 60u + (unsigned)(tw * 8);
        if (a > 255) a = 255;
        /* skip stars too close to logo */
        if (sx > cx - glow - 20 && sx < cx + glow + 20 && sy > cy - glow - 20 && sy < cy + glow + 20)
            continue;
        aadisc(sx, sy, (i & 3) == 0 ? 2 : 1, 0xE2E8F0, a);
    }

    /* time near bottom */
    rtc_read(&hh, &mm, &ss, &day, &month, &year);
    (void)ss; (void)day; (void)month; (void)year;
    tbuf[0] = (char)('0' + (hh / 10) % 10);
    tbuf[1] = (char)('0' + hh % 10);
    tbuf[2] = ':';
    tbuf[3] = (char)('0' + (mm / 10) % 10);
    tbuf[4] = (char)('0' + mm % 10);
    tbuf[5] = 0;
    ftc(FW / 2, FH - 110, tbuf, C_TXT, &F_BIG);
    ftc(FW / 2, FH - 36, "Move the mouse to wake", C_DIM, &F_SM);
}

/* ================================================================== EXT_F registration */
static const ExtApp EXT_F[1] = {
    { "Recycle Bin", "recycle", "Restore or permanently delete files", 560, 420, 0, 0x94A3B8, 0x334155, "Bin",
      rb_open, rb_draw, rb_mouse, rb_key, rb_tick }
};
