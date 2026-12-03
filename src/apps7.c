/* Tenketsu OS — Disk Usage, Backup, Timer & Alarms (included into kernel). */

/* ================================================================== disk */
static const int disk_sin[60] = {
    0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,
    1024,1018,1002,974,935,887,828,761,685,602,512,416,316,213,107,
    0,-107,-213,-316,-416,-512,-602,-685,-761,-828,-887,-935,-974,-1002,-1018,
    -1024,-1018,-1002,-974,-935,-887,-828,-761,-685,-602,-512,-416,-316,-213,-107
};

static int disk_order[NFILE];
static int disk_n;
static int disk_sel;          /* index into disk_order, or -1 */
static int disk_scroll;
static char disk_prev[3][56];
static int disk_prev_n;
static int disk_list_y;       /* client-relative list top */
static int disk_open_y;

static int disk_cos(int i) { return disk_sin[(i + 15) % 60]; }

static int disk_ends(const char *s, const char *suf) {
    int n = (int)kstrlen(s), m = (int)kstrlen(suf), i;
    if (n < m) return 0;
    for (i = 0; i < m; i++) if (s[n - m + i] != suf[i]) return 0;
    return 1;
}

static uint32_t disk_ext_col(const char *name) {
    if (disk_ends(name, ".txt")) return 0x3B82F6;
    if (disk_ends(name, ".doc")) return 0x6366F1;
    if (disk_ends(name, ".slides")) return 0xF97316;
    return 0x64748B;
}

static void disk_rebuild(void) {
    int i, j, t;
    disk_n = 0;
    for (i = 0; i < NFILE; i++) {
        if (FS[i].used) disk_order[disk_n++] = i;
    }
    /* sort largest first (bubble) */
    for (i = 0; i < disk_n; i++) {
        for (j = i + 1; j < disk_n; j++) {
            if (FS[disk_order[j]].len > FS[disk_order[i]].len) {
                t = disk_order[i];
                disk_order[i] = disk_order[j];
                disk_order[j] = t;
            }
        }
    }
    if (disk_sel >= disk_n) disk_sel = disk_n ? 0 : -1;
}

static void disk_load_preview(int fi) {
    int i = 0, line = 0, col = 0;
    const char *d;
    disk_prev_n = 0;
    disk_prev[0][0] = disk_prev[1][0] = disk_prev[2][0] = 0;
    if (fi < 0 || !FS[fi].used) return;
    d = FS[fi].data;
    while (d[i] && line < 3) {
        if (d[i] == '\n') {
            disk_prev[line][col] = 0;
            line++;
            col = 0;
            i++;
            continue;
        }
        if (col < 54) disk_prev[line][col++] = d[i];
        i++;
    }
    if (line < 3) {
        disk_prev[line][col] = 0;
        line++;
    }
    disk_prev_n = line;
}

static void disk_open(void) {
    disk_sel = -1;
    disk_scroll = 0;
    disk_prev_n = 0;
    disk_prev[0][0] = disk_prev[1][0] = disk_prev[2][0] = 0;
    disk_rebuild();
}

static void disk_ring(int cx, int cy, int R, int used_seg) {
    int i, thick = 5;
    for (i = 0; i < 60; i++) {
        int xo = cx + (disk_sin[i] * R) / 1024;
        int yo = cy - (disk_cos(i) * R) / 1024;
        int xi = cx + (disk_sin[i] * (R - 14)) / 1024;
        int yi = cy - (disk_cos(i) * (R - 14)) / 1024;
        tline(xo, yo, xi, yi, thick, (i < used_seg) ? ACC : C_FAINT);
    }
    aadisc(cx, cy, R - 18, 0x12182A, 255);
}

static void disk_fmt_bytes(uint32_t n, char *out) {
    char a[12];
    if (n >= 1024u) {
        num_str(n / 1024u, a);
        scpy(out, a, 24);
        scat(out, " KB");
    } else {
        num_str(n, a);
        scpy(out, a, 24);
        scat(out, " B");
    }
}

static void disk_draw(int x, int y, int w, int h) {
    int pad = 16;
    int i, used = 0, cap = NFILE * FMAX, nfiles, used_seg;
    int cx, cy, R = 52;
    int list_top, row_h = 28, max_vis, max_len = 1;
    int bar_max, preview_h = 78;
    char buf[48], a[12], b[12];

    disk_rebuild();
    nfiles = disk_n;
    for (i = 0; i < disk_n; i++) {
        used += FS[disk_order[i]].len;
        if (FS[disk_order[i]].len > max_len) max_len = FS[disk_order[i]].len;
    }

    /* header card */
    rrect(x + pad, y + 10, w - 2 * pad, 128, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 18, "Disk Usage", C_TXT, &F_TITLE);

    disk_fmt_bytes((uint32_t)used, a);
    disk_fmt_bytes((uint32_t)cap, b);
    scpy(buf, a, 48);
    scat(buf, " / ");
    scat(buf, b);
    ftext(x + pad + 14, y + 48, buf, C_DIM, &F_UI);

    num_str((uint32_t)nfiles, a);
    scpy(buf, a, 48);
    scat(buf, " files in memory");
    ftext(x + pad + 14, y + 70, buf, C_FAINT, &F_SM);

    cx = x + w - pad - 70;
    cy = y + 74;
    used_seg = cap ? (used * 60) / cap : 0;
    if (used > 0 && used_seg < 1) used_seg = 1;
    if (used_seg > 60) used_seg = 60;
    disk_ring(cx, cy, R, used_seg);
    {
        int pct = cap ? (used * 100) / cap : 0;
        char pbuf[8];
        num_str((uint32_t)pct, pbuf);
        scat(pbuf, "%");
        ftc(cx, cy - 8, pbuf, C_TXT, &F_UIB);
    }

    /* file list */
    list_top = 150;
    disk_list_y = list_top;
    max_vis = (h - list_top - preview_h - 48) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (disk_scroll > disk_n - max_vis) {
        disk_scroll = disk_n - max_vis;
        if (disk_scroll < 0) disk_scroll = 0;
    }
    bar_max = w - 2 * pad - 160;
    if (bar_max < 40) bar_max = 40;

    for (i = disk_scroll; i < disk_n && i < disk_scroll + max_vis; i++) {
        int fi = disk_order[i];
        int ry = y + list_top + (i - disk_scroll) * row_h;
        int bw = (FS[fi].len * bar_max) / max_len;
        uint32_t col = disk_ext_col(FS[fi].name);
        if (i == disk_sel) rrect(x + pad, ry, w - 2 * pad, row_h - 4, 8, ACC, 60);
        else rrect(x + pad, ry, w - 2 * pad, row_h - 4, 8, C_PANEL, 200);
        ftext(x + pad + 10, ry + 5, FS[fi].name, C_TXT, &F_SM);
        rrect(x + pad + 140, ry + 8, bw, 10, 4, col, 230);
        disk_fmt_bytes((uint32_t)FS[fi].len, a);
        ftr(x + w - pad - 8, ry + 5, a, C_DIM, &F_SM);
    }

    if (disk_n == 0)
        ftc(x + w / 2, y + list_top + 40, "No files yet", C_DIM, &F_UI);

    /* preview + Open */
    {
        int py = y + h - preview_h - 12;
        disk_open_y = py - y;
        rrect(x + pad, py, w - 2 * pad - 100, preview_h, 12, C_PANEL, 230);
        ftext(x + pad + 12, py + 8, "Preview", C_DIM, &F_SM);
        if (disk_sel >= 0 && disk_sel < disk_n && disk_prev_n > 0) {
            for (i = 0; i < disk_prev_n; i++)
                ftext(x + pad + 12, py + 28 + i * 14, disk_prev[i], C_TXT, &F_SM);
        } else {
            ftext(x + pad + 12, py + 36, "Select a file, then Open", C_FAINT, &F_SM);
        }
        button(x + w - pad - 88, py + preview_h / 2 - 14, 80, 28, "Open", 1);
    }
}

static void disk_mouse(int lx, int ly, int kind) {
    int pad = 16, row_h = 28, max_vis, i;
    int cw = 520;
    if (kind != 1) return;

    max_vis = (420 - disk_list_y - 78 - 48) / row_h;
    if (max_vis < 1) max_vis = 1;

    for (i = disk_scroll; i < disk_n && i < disk_scroll + max_vis; i++) {
        int ry = disk_list_y + (i - disk_scroll) * row_h;
        if (inr(lx, ly, pad, ry, cw - 2 * pad, row_h - 4)) {
            disk_sel = i;
            disk_load_preview(disk_order[i]);
            return;
        }
    }

    if (inr(lx, ly, cw - pad - 88, disk_open_y + 25, 80, 28)) {
        if (disk_sel >= 0 && disk_sel < disk_n)
            disk_load_preview(disk_order[disk_sel]);
    }
}

static void disk_key(char c) {
    if (c == K_UP) {
        if (disk_sel > 0) {
            disk_sel--;
            if (disk_sel < disk_scroll) disk_scroll = disk_sel;
            disk_load_preview(disk_order[disk_sel]);
        }
    } else if (c == K_DOWN) {
        if (disk_sel + 1 < disk_n) {
            disk_sel++;
            disk_load_preview(disk_order[disk_sel]);
        } else if (disk_sel < 0 && disk_n) {
            disk_sel = 0;
            disk_load_preview(disk_order[0]);
        }
    }
}

static void disk_tick(void) { }

/* ================================================================== backup */
#define BACKUP_SLOTS 5

static File *backup_snap[BACKUP_SLOTS];
static int backup_used[BACKUP_SLOTS];
static int backup_hh[BACKUP_SLOTS], backup_mm[BACKUP_SLOTS], backup_ss[BACKUP_SLOTS];
static int backup_nfiles[BACKUP_SLOTS];
static int backup_bytes[BACKUP_SLOTS];
static int backup_sel;
static int backup_confirm;          /* 1 = waiting second click to restore */
static uint32_t backup_confirm_until;
static int backup_create_y;
static int backup_row0;

static void backup_open(void) {
    backup_sel = -1;
    backup_confirm = 0;
    backup_confirm_until = 0;
}

static void backup_make(void) {
    int s, i, n = 0, bytes = 0;
    int hh, mm, ss, d, mo, yr;
    for (s = 0; s < BACKUP_SLOTS; s++) if (!backup_used[s]) break;
    if (s >= BACKUP_SLOTS) return;
    if (!backup_snap[s]) {
        backup_snap[s] = (File *)kmalloc((uint32_t)(NFILE * (int)sizeof(File)));
        if (!backup_snap[s]) return;
    }
    for (i = 0; i < NFILE; i++) {
        backup_snap[s][i] = FS[i];
        if (FS[i].used) {
            n++;
            bytes += FS[i].len;
        }
    }
    rtc_read(&hh, &mm, &ss, &d, &mo, &yr);
    (void)d; (void)mo; (void)yr;
    backup_hh[s] = hh;
    backup_mm[s] = mm;
    backup_ss[s] = ss;
    backup_nfiles[s] = n;
    backup_bytes[s] = bytes;
    backup_used[s] = 1;
    backup_sel = s;
    backup_confirm = 0;
}

static void backup_restore(int s) {
    int i;
    if (s < 0 || s >= BACKUP_SLOTS || !backup_used[s] || !backup_snap[s]) return;
    for (i = 0; i < NFILE; i++) FS[i] = backup_snap[s][i];
}

static void backup_delete(int s) {
    if (s < 0 || s >= BACKUP_SLOTS) return;
    backup_used[s] = 0;
    if (backup_sel == s) backup_sel = -1;
    backup_confirm = 0;
}

static void backup_draw(int x, int y, int w, int h) {
    int pad = 16;
    int i, row_h = 56, cy, full = 1;
    char buf[64], a[12], b[12], tbuf[16];
    const char *rbtn;

    (void)h;
    rrect(x + pad, y + 10, w - 2 * pad, 56, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 18, "Backup", C_TXT, &F_TITLE);
    ftext(x + pad + 14, y + 44, "Snapshots of every file in memory", C_DIM, &F_SM);

    for (i = 0; i < BACKUP_SLOTS; i++) if (!backup_used[i]) { full = 0; break; }
    backup_create_y = 78;
    button(x + pad, y + 78, 140, 28, full ? "Slots full" : "Create snapshot", full ? 0 : 1);

    if (backup_confirm && (int)(ticks - backup_confirm_until) >= 0)
        backup_confirm = 0;

    backup_row0 = 118;
    cy = y + 118;
    for (i = 0; i < BACKUP_SLOTS; i++) {
        rrect(x + pad, cy, w - 2 * pad, row_h - 6, 12, C_PANEL, 230);
        if (backup_used[i]) {
            if (i == backup_sel) rstroke(x + pad, cy, w - 2 * pad, row_h - 6, 12, ACC, 200);
            tbuf[0] = (char)('0' + (backup_hh[i] / 10) % 10);
            tbuf[1] = (char)('0' + backup_hh[i] % 10);
            tbuf[2] = ':';
            tbuf[3] = (char)('0' + (backup_mm[i] / 10) % 10);
            tbuf[4] = (char)('0' + backup_mm[i] % 10);
            tbuf[5] = ':';
            tbuf[6] = (char)('0' + (backup_ss[i] / 10) % 10);
            tbuf[7] = (char)('0' + backup_ss[i] % 10);
            tbuf[8] = 0;
            ftext(x + pad + 14, cy + 8, tbuf, C_TXT, &F_UIB);

            num_str((uint32_t)backup_nfiles[i], a);
            scpy(buf, a, 64);
            scat(buf, " files · ");
            if (backup_bytes[i] >= 1024) {
                num_str((uint32_t)(backup_bytes[i] / 1024), b);
                scat(buf, b);
                scat(buf, " KB");
            } else {
                num_str((uint32_t)backup_bytes[i], b);
                scat(buf, b);
                scat(buf, " B");
            }
            ftext(x + pad + 14, cy + 28, buf, C_DIM, &F_SM);

            if (backup_confirm && backup_sel == i)
                rbtn = "Click again";
            else
                rbtn = "Restore";
            button(x + w - pad - 168, cy + 12, backup_confirm && backup_sel == i ? 100 : 80, 26,
                   rbtn, backup_confirm && backup_sel == i ? 2 : 0);
            button(x + w - pad - 76, cy + 12, 64, 26, "Delete", 2);
        } else {
            ftext(x + pad + 14, cy + 16, "Empty slot", C_FAINT, &F_UI);
        }
        cy += row_h;
    }

    ftext(x + pad, y + h - 28,
          "Snapshots live in memory too — they protect you from mistakes, not from power-off.",
          C_FAINT, &F_SM);
}

static void backup_mouse(int lx, int ly, int kind) {
    int pad = 16, row_h = 56, i, cw = 520;
    int full = 1;
    if (kind != 1) return;

    if (backup_confirm && (int)(ticks - backup_confirm_until) >= 0)
        backup_confirm = 0;

    for (i = 0; i < BACKUP_SLOTS; i++) if (!backup_used[i]) { full = 0; break; }
    if (!full && inr(lx, ly, pad, backup_create_y, 140, 28)) {
        backup_make();
        return;
    }

    for (i = 0; i < BACKUP_SLOTS; i++) {
        int ry = backup_row0 + i * row_h;
        if (!backup_used[i]) {
            if (inr(lx, ly, pad, ry, cw - 2 * pad, row_h - 6)) backup_sel = i;
            continue;
        }
        if (inr(lx, ly, pad, ry, cw - 2 * pad, row_h - 6)) backup_sel = i;

        {
            int rw = (backup_confirm && backup_sel == i) ? 100 : 80;
            if (inr(lx, ly, cw - pad - 168, ry + 12, rw, 26)) {
                if (!backup_confirm || backup_sel != i) {
                    backup_sel = i;
                    backup_confirm = 1;
                    backup_confirm_until = ticks + 300;
                } else {
                    backup_restore(i);
                    backup_confirm = 0;
                }
                return;
            }
        }
        if (inr(lx, ly, cw - pad - 76, ry + 12, 64, 26)) {
            backup_delete(i);
            return;
        }
    }
}

static void backup_key(char c) { (void)c; }

static void backup_tick(void) {
    if (backup_confirm && (int)(ticks - backup_confirm_until) >= 0)
        backup_confirm = 0;
}

/* ================================================================== timer */
static const int timer_sin[60] = {
    0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,
    1024,1018,1002,974,935,887,828,761,685,602,512,416,316,213,107,
    0,-107,-213,-316,-416,-512,-602,-685,-761,-828,-887,-935,-974,-1002,-1018,
    -1024,-1018,-1002,-974,-935,-887,-828,-761,-685,-602,-512,-416,-316,-213,-107
};

static int timer_tab;                 /* 0 Timer, 1 Alarm, 2 Focus */

/* countdown timer */
static int timer_remain;              /* ticks left */
static int timer_total;               /* initial ticks for ring */
static int timer_running;
static int timer_flash;
static uint32_t timer_beep_until;
static int timer_mins;                /* editable minutes when idle */

/* alarm */
static int alarm_hh, alarm_mm;
static int alarm_on;
static int alarm_fired_m;             /* last minute index we fired (hh*60+mm), or -1 */
static uint32_t alarm_beep_until;
static int alarm_beep_phase;

/* focus */
static int focus_remain;
static int focus_total;
static int focus_running;
static int focus_done_today;
static int focus_day;                 /* rtc day stamp */

static const int timer_presets[5] = { 1, 3, 5, 10, 25 };

static int timer_cos(int i) { return timer_sin[(i + 15) % 60]; }

static void timer_ring(int cx, int cy, int R, int filled_seg, uint32_t col) {
    int i;
    for (i = 0; i < 60; i++) {
        int xo = cx + (timer_sin[i] * R) / 1024;
        int yo = cy - (timer_cos(i) * R) / 1024;
        int xi = cx + (timer_sin[i] * (R - 12)) / 1024;
        int yi = cy - (timer_cos(i) * (R - 12)) / 1024;
        tline(xo, yo, xi, yi, 4, (i < filled_seg) ? col : C_FAINT);
    }
    aadisc(cx, cy, R - 16, 0x12182A, 255);
}

static void timer_fmt_mmss(int secs, char *out) {
    int m, s;
    if (secs < 0) secs = 0;
    m = secs / 60;
    s = secs % 60;
    if (m > 99) m = 99;
    out[0] = (char)('0' + (m / 10) % 10);
    out[1] = (char)('0' + m % 10);
    out[2] = ':';
    out[3] = (char)('0' + (s / 10) % 10);
    out[4] = (char)('0' + s % 10);
    out[5] = 0;
}

static void timer_set_mins(int m) {
    if (m < 1) m = 1;
    if (m > 99) m = 99;
    timer_mins = m;
    if (!timer_running) {
        timer_remain = m * 60 * 100;
        timer_total = timer_remain;
        timer_flash = 0;
    }
}

static void timer_open(void) {
    int hh, mm, ss, d, mo, yr;
    timer_tab = 0;
    if (!timer_total) {
        timer_mins = 5;
        timer_remain = 5 * 60 * 100;
        timer_total = timer_remain;
    }
    timer_flash = 0;
    rtc_read(&hh, &mm, &ss, &d, &mo, &yr);
    (void)ss; (void)mo; (void)yr;
    if (!alarm_hh && !alarm_mm && !alarm_on) {
        alarm_hh = hh;
        alarm_mm = (mm + 5) % 60;
        if (mm + 5 >= 60) alarm_hh = (hh + 1) % 24;
    }
    if (focus_day != d) {
        focus_day = d;
        focus_done_today = 0;
    }
    if (!focus_total) {
        focus_total = 25 * 60 * 100;
        focus_remain = focus_total;
    }
}

static void timer_draw_tabs(int x, int y, int w) {
    static const char *const labs[3] = { "Timer", "Alarm", "Focus" };
    int i, tx = x + 16, tw;
    for (i = 0; i < 3; i++) {
        tw = ftw(labs[i], &F_UIB) + 24;
        if (i == timer_tab) {
            rrect(tx, y + 10, tw, 28, 10, ACC, 230);
            ftc(tx + tw / 2, y + 16, labs[i], C_TXT, &F_UIB);
        } else {
            rrect(tx, y + 10, tw, 28, 10, C_PANEL, 200);
            ftc(tx + tw / 2, y + 16, labs[i], C_DIM, &F_UI);
        }
        tx += tw + 8;
    }
    (void)w;
}

static void timer_draw_timer(int x, int y, int w, int h) {
    int pad = 16;
    int i, cx, cy, R = 78, seg, secs;
    int chip_x, chip_w;
    char buf[8], lab[8];
    uint32_t card_a = timer_flash ? (((ticks / 8) & 1) ? 200u : 120u) : 230u;
    uint32_t card_c = timer_flash ? ACC : C_PANEL;

    rrect(x + pad, y + 48, w - 2 * pad, h - 60, 12, card_c, card_a);

    /* presets */
    chip_x = x + pad + 12;
    for (i = 0; i < 5; i++) {
        num_str((uint32_t)timer_presets[i], lab);
        scat(lab, "m");
        chip_w = ftw(lab, &F_SM) + 16;
        if (!timer_running && timer_mins == timer_presets[i]) {
            rrect(chip_x, y + 60, chip_w, 22, 8, ACC, 230);
            ftc(chip_x + chip_w / 2, y + 64, lab, C_TXT, &F_SM);
        } else {
            rrect(chip_x, y + 60, chip_w, 22, 8, 0x0E1424, 220);
            ftc(chip_x + chip_w / 2, y + 64, lab, C_DIM, &F_SM);
        }
        chip_x += chip_w + 6;
    }

    button(x + w - pad - 84, y + 58, 32, 26, "-", 0);
    button(x + w - pad - 44, y + 58, 32, 26, "+", 0);

    cx = x + w / 2;
    cy = y + 200;
    secs = (timer_remain + 99) / 100; /* ceil to whole seconds display */
    if (timer_remain <= 0) secs = 0;
    seg = timer_total ? ((timer_total - timer_remain) * 60) / timer_total : 0;
    if (seg < 0) seg = 0;
    if (seg > 60) seg = 60;
    timer_ring(cx, cy, R, seg, ACC);

    timer_fmt_mmss(secs, buf);
    ftc(cx, cy - F_BIG.h / 2, buf, C_TXT, &F_BIG);

    button(x + w / 2 - 110, y + h - 52, 100, 30, timer_running ? "Pause" : "Start", 1);
    button(x + w / 2 + 10, y + h - 52, 100, 30, "Reset", 0);
}

static void timer_draw_alarm(int x, int y, int w, int h) {
    int pad = 16;
    int cx = x + w / 2;
    char buf[8];
    int ringing = alarm_beep_until && (int)(ticks - alarm_beep_until) < 0;

    rrect(x + pad, y + 48, w - 2 * pad, h - 60, 12, ringing ? ACC : C_PANEL, ringing ? 180 : 230);

    ftc(cx, y + 70, "Wake time", C_DIM, &F_SM);

    button(x + pad + 40, y + 120, 40, 32, "-", 0);
    button(x + pad + 40, y + 200, 40, 32, "+", 0);
    ftc(x + pad + 60, y + 160, "H", C_FAINT, &F_SM);

    button(x + w - pad - 80, y + 120, 40, 32, "-", 0);
    button(x + w - pad - 80, y + 200, 40, 32, "+", 0);
    ftc(x + w - pad - 60, y + 160, "M", C_FAINT, &F_SM);

    buf[0] = (char)('0' + (alarm_hh / 10) % 10);
    buf[1] = (char)('0' + alarm_hh % 10);
    buf[2] = ':';
    buf[3] = (char)('0' + (alarm_mm / 10) % 10);
    buf[4] = (char)('0' + alarm_mm % 10);
    buf[5] = 0;
    ftc(cx, y + 140, buf, C_TXT, &F_BIG);

    /* On/Off switch */
    {
        int sx = cx - 40, sy = y + 270;
        rrect(sx, sy, 80, 30, 15, alarm_on ? ACC : C_PANEL, 230);
        aadisc(alarm_on ? sx + 62 : sx + 18, sy + 15, 11, C_TXT, 255);
        ftc(cx, sy + 6, alarm_on ? "On" : "Off", alarm_on ? C_TXT : C_DIM, &F_SM);
    }

    if (ringing)
        ftc(cx, y + h - 56, "Alarm!", C_TXT, &F_TITLE);
    else
        ftc(cx, y + h - 56, alarm_on ? "Armed" : "Alarm off", C_DIM, &F_UI);
}

static void timer_draw_focus(int x, int y, int w, int h) {
    int pad = 16;
    int cx = x + w / 2, cy = y + 190, R = 90;
    int seg, secs;
    char buf[8], cnt[40], a[8];

    rrect(x + pad, y + 48, w - 2 * pad, h - 60, 12, C_PANEL, 230);

    secs = (focus_remain + 99) / 100;
    if (focus_remain <= 0) secs = 0;
    seg = focus_total ? ((focus_total - focus_remain) * 60) / focus_total : 0;
    if (seg < 0) seg = 0;
    if (seg > 60) seg = 60;
    timer_ring(cx, cy, R, seg, 0x22C55E);

    timer_fmt_mmss(secs, buf);
    ftc(cx, cy - F_BIG.h / 2, buf, C_TXT, &F_BIG);
    ftc(cx, cy + 40, "Stay focused", C_DIM, &F_UI);

    num_str((uint32_t)focus_done_today, a);
    scpy(cnt, a, 40);
    scat(cnt, " sessions today");
    ftc(cx, y + h - 88, cnt, C_FAINT, &F_SM);

    button(x + w / 2 - 110, y + h - 52, 100, 30, focus_running ? "Pause" : "Start", 1);
    button(x + w / 2 + 10, y + h - 52, 100, 30, "Reset", 0);
}

static void timer_draw(int x, int y, int w, int h) {
    timer_draw_tabs(x, y, w);
    if (timer_tab == 0) timer_draw_timer(x, y, w, h);
    else if (timer_tab == 1) timer_draw_alarm(x, y, w, h);
    else timer_draw_focus(x, y, w, h);
}

static void timer_mouse_tabs(int lx, int ly) {
    static const char *const labs[3] = { "Timer", "Alarm", "Focus" };
    int i, tx = 16, tw;
    for (i = 0; i < 3; i++) {
        tw = ftw(labs[i], &F_UIB) + 24;
        if (inr(lx, ly, tx, 10, tw, 28)) {
            timer_tab = i;
            return;
        }
        tx += tw + 8;
    }
}

static void timer_mouse(int lx, int ly, int kind) {
    int pad = 16, cw = 440, ch = 420;
    int i, chip_x, chip_w;
    char lab[8];

    if (kind != 1) return;
    timer_mouse_tabs(lx, ly);

    if (timer_tab == 0) {
        chip_x = pad + 12;
        for (i = 0; i < 5; i++) {
            num_str((uint32_t)timer_presets[i], lab);
            scat(lab, "m");
            chip_w = ftw(lab, &F_SM) + 16;
            if (!timer_running && inr(lx, ly, chip_x, 60, chip_w, 22)) {
                timer_set_mins(timer_presets[i]);
                return;
            }
            chip_x += chip_w + 6;
        }
        if (!timer_running && inr(lx, ly, cw - pad - 84, 58, 32, 26)) {
            timer_set_mins(timer_mins - 1);
            return;
        }
        if (!timer_running && inr(lx, ly, cw - pad - 44, 58, 32, 26)) {
            timer_set_mins(timer_mins + 1);
            return;
        }
        if (inr(lx, ly, cw / 2 - 110, ch - 52, 100, 30)) {
            if (timer_remain <= 0) {
                timer_remain = timer_mins * 60 * 100;
                timer_total = timer_remain;
                timer_flash = 0;
            }
            timer_running = !timer_running;
            return;
        }
        if (inr(lx, ly, cw / 2 + 10, ch - 52, 100, 30)) {
            timer_running = 0;
            timer_flash = 0;
            timer_remain = timer_mins * 60 * 100;
            timer_total = timer_remain;
            if (timer_beep_until) { beep_off(); timer_beep_until = 0; }
            return;
        }
    } else if (timer_tab == 1) {
        if (inr(lx, ly, pad + 40, 120, 40, 32)) {
            alarm_hh = (alarm_hh + 23) % 24;
            alarm_fired_m = -1;
            return;
        }
        if (inr(lx, ly, pad + 40, 200, 40, 32)) {
            alarm_hh = (alarm_hh + 1) % 24;
            alarm_fired_m = -1;
            return;
        }
        if (inr(lx, ly, cw - pad - 80, 120, 40, 32)) {
            alarm_mm = (alarm_mm + 59) % 60;
            alarm_fired_m = -1;
            return;
        }
        if (inr(lx, ly, cw - pad - 80, 200, 40, 32)) {
            alarm_mm = (alarm_mm + 1) % 60;
            alarm_fired_m = -1;
            return;
        }
        if (inr(lx, ly, cw / 2 - 40, 270, 80, 30)) {
            alarm_on = !alarm_on;
            if (!alarm_on) {
                alarm_beep_until = 0;
                alarm_beep_phase = 0;
                beep_off();
            }
            alarm_fired_m = -1;
            return;
        }
    } else {
        if (inr(lx, ly, cw / 2 - 110, ch - 52, 100, 30)) {
            if (focus_remain <= 0) {
                focus_remain = 25 * 60 * 100;
                focus_total = focus_remain;
            }
            focus_running = !focus_running;
            return;
        }
        if (inr(lx, ly, cw / 2 + 10, ch - 52, 100, 30)) {
            focus_running = 0;
            focus_remain = 25 * 60 * 100;
            focus_total = focus_remain;
            return;
        }
    }
}

static void timer_key(char c) {
    if (c == K_LEFT && timer_tab > 0) timer_tab--;
    else if (c == K_RIGHT && timer_tab < 2) timer_tab++;
}

static void timer_tick(void) {
    int hh, mm, ss, d, mo, yr;
    int now_m;

    rtc_read(&hh, &mm, &ss, &d, &mo, &yr);
    (void)mo; (void)yr;

    if (focus_day != d) {
        focus_day = d;
        focus_done_today = 0;
    }

    /* countdown timer */
    if (timer_running && timer_remain > 0) {
        timer_remain--;
        if (timer_remain <= 0) {
            timer_remain = 0;
            timer_running = 0;
            timer_flash = 1;
            beep_on(880);
            timer_beep_until = ticks + 100; /* ~1 s */
        }
    }
    if (timer_beep_until) {
        if ((int)(ticks - timer_beep_until) >= 0) {
            beep_off();
            timer_beep_until = 0;
            timer_flash = 0;
        }
    }

    /* alarm */
    now_m = hh * 60 + mm;
    if (alarm_on && !alarm_beep_until && ss < 2) {
        if (hh == alarm_hh && mm == alarm_mm && alarm_fired_m != now_m) {
            alarm_fired_m = now_m;
            alarm_beep_until = ticks + 300; /* 3 s */
            alarm_beep_phase = 0;
            beep_on(880);
        }
    }
    if (alarm_beep_until) {
        if ((int)(ticks - alarm_beep_until) >= 0) {
            beep_off();
            alarm_beep_until = 0;
            alarm_beep_phase = 0;
        } else {
            /* beep pattern: 20 on / 10 off */
            alarm_beep_phase++;
            if ((alarm_beep_phase % 30) == 0) beep_on(988);
            else if ((alarm_beep_phase % 30) == 20) beep_off();
        }
    }

    /* focus */
    if (focus_running && focus_remain > 0) {
        focus_remain--;
        if (focus_remain <= 0) {
            focus_remain = 0;
            focus_running = 0;
            focus_done_today++;
            if (!timer_beep_until && !alarm_beep_until) {
                beep_on(660);
                timer_beep_until = ticks + 80;
            }
        }
    }
}
