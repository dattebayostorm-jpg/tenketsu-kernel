/* Tenketsu OS — Productivity pack B (habits, budget, journal, kanban, flashcards,
 * timetable, pwgen, grades, recipes, countdown). Included into the kernel. */

/* ================================================================== habits */
#define HAB_MAX 8
#define HAB_NAME 28

static char hab_name[HAB_MAX][HAB_NAME];
static int hab_days[HAB_MAX]; /* bit0=Mon .. bit6=Sun */
static int hab_n, hab_sel, hab_focus, hab_inn;
static char hab_in[HAB_NAME];

static void habits_save(void) {
    char buf[FMAX];
    int p = 0, i, d;
    buf[0] = 0;
    for (i = 0; i < hab_n; i++) {
        int k = 0;
        while (hab_name[i][k] && p < FMAX - 12) buf[p++] = hab_name[i][k++];
        if (p < FMAX - 2) buf[p++] = '|';
        for (d = 0; d < 7; d++)
            if (p < FMAX - 2) buf[p++] = (hab_days[i] & (1 << d)) ? '1' : '0';
        if (p < FMAX - 2) buf[p++] = '\n';
        buf[p] = 0;
    }
    fs_write(fs_create("habits.txt"), buf, (int)kstrlen(buf));
}

static void habits_add(const char *name, int days) {
    int k = 0;
    if (hab_n >= HAB_MAX || !name[0]) return;
    while (name[k] && k < HAB_NAME - 1) { hab_name[hab_n][k] = name[k]; k++; }
    hab_name[hab_n][k] = 0;
    hab_days[hab_n] = days & 0x7F;
    hab_n++;
}

static void habits_load(void) {
    int fi, i, lp, days, d;
    const char *data;
    char line[64], nm[HAB_NAME];
    hab_n = 0;
    fi = fs_find("habits.txt");
    if (fi < 0) {
        habits_add("Exercise", 0);
        habits_add("Read 20m", 0);
        habits_add("Water 8x", 0);
        habits_save();
        return;
    }
    data = FS[fi].data;
    i = 0;
    while (data[i] && hab_n < HAB_MAX) {
        lp = 0;
        while (data[i] && data[i] != '\n' && lp < 62) line[lp++] = data[i++];
        line[lp] = 0;
        if (data[i] == '\n') i++;
        if (!line[0]) continue;
        nm[0] = 0; days = 0;
        {
            int k = 0, n = 0;
            while (line[k] && line[k] != '|' && n < HAB_NAME - 1) nm[n++] = line[k++];
            nm[n] = 0;
            if (line[k] == '|') k++;
            for (d = 0; d < 7 && line[k]; d++, k++)
                if (line[k] == '1') days |= (1 << d);
        }
        habits_add(nm, days);
    }
}

static void habits_open(void) {
    hab_sel = 0; hab_focus = 0; hab_inn = 0; hab_in[0] = 0;
    habits_load();
}

static void habits_draw(int x, int y, int w, int h) {
    static const char *const DN[7] = { "M", "T", "W", "T", "F", "S", "S" };
    int pad = 16, i, d, row_h = 40;
    ftext(x + pad, y + 12, "Habits", C_TXT, &F_TITLE);
    ftr(x + w - pad, y + 18, "7-day ticks", C_DIM, &F_SM);
    rrect(x + pad, y + 48, w - 2 * pad - 90, 32, 10, C_PANEL, 230);
    if (hab_focus) rstroke(x + pad, y + 48, w - 2 * pad - 90, 32, 10, ACC, 200);
    if (hab_inn) ftext(x + pad + 12, y + 55, hab_in, C_TXT, &F_UI);
    else ftext(x + pad + 12, y + 55, "New habit...", C_FAINT, &F_UI);
    button(x + w - pad - 80, y + 50, 80, 28, "Add", 1);
    for (i = 0; i < hab_n; i++) {
        int ry = y + 96 + i * row_h;
        int streak = 0;
        if (i == hab_sel) rrect(x + pad, ry, w - 2 * pad, row_h - 6, 10, ACC, 50);
        else rrect(x + pad, ry, w - 2 * pad, row_h - 6, 10, C_PANEL, 220);
        ftext(x + pad + 12, ry + 8, hab_name[i], C_TXT, &F_UI);
        for (d = 0; d < 7; d++) {
            int cx = x + w - pad - 14 - (6 - d) * 28;
            int on = hab_days[i] & (1 << d);
            rrect(cx - 10, ry + 6, 22, 22, 6, on ? ACC : 0x0B1220, 230);
            ftc(cx + 1, ry + 9, DN[d], on ? C_TXT : C_FAINT, &F_SM);
            if (on) streak++;
        }
        {
            char s[8]; num_str((uint32_t)streak, s);
            ftext(x + pad + 160, ry + 10, s, C_DIM, &F_SM);
        }
    }
    if (!hab_n) ftc(x + w / 2, y + h / 2, "No habits yet", C_DIM, &F_UI);
    (void)h;
}

static void habits_mouse(int lx, int ly, int kind) {
    int pad = 16, i, d, row_h = 40, w = 480;
    if (kind != 1) return;
    if (inr(lx, ly, pad, 48, w - 2 * pad - 90, 32)) { hab_focus = 1; return; }
    hab_focus = 0;
    if (inr(lx, ly, w - pad - 80, 50, 80, 28)) {
        if (hab_inn) { hab_in[hab_inn] = 0; habits_add(hab_in, 0); habits_save();
            hab_inn = 0; hab_in[0] = 0; }
        return;
    }
    for (i = 0; i < hab_n; i++) {
        int ry = 96 + i * row_h;
        if (!inr(lx, ly, pad, ry, w - 2 * pad, row_h - 6)) continue;
        hab_sel = i;
        for (d = 0; d < 7; d++) {
            int cx = w - pad - 14 - (6 - d) * 28;
            if (inr(lx, ly, cx - 10, ry + 6, 22, 22)) {
                hab_days[i] ^= (1 << d);
                habits_save();
                return;
            }
        }
    }
}

static void habits_key(char c) {
    if (!hab_focus && c >= ' ' && c < 127) { hab_focus = 1; hab_inn = 0; }
    if (!hab_focus) return;
    if (c == '\n') {
        if (hab_inn) { hab_in[hab_inn] = 0; habits_add(hab_in, 0); habits_save();
            hab_inn = 0; hab_in[0] = 0; }
        return;
    }
    if (c == 27) { hab_focus = 0; return; }
    if (c == '\b') { if (hab_inn) hab_inn--; hab_in[hab_inn] = 0; return; }
    if (c >= ' ' && c < 127 && hab_inn < HAB_NAME - 1) {
        hab_in[hab_inn++] = c; hab_in[hab_inn] = 0;
    }
}

static void habits_tick(void) { }

/* ================================================================== budget */
#define BUD_MAX 40
#define BUD_CATS 5
#define BUD_NOTE 28

static const char *const bud_catn[BUD_CATS] = {
    "Food", "Transport", "Bills", "Fun", "Other"
};
static const uint32_t bud_catc[BUD_CATS] = {
    0xF59E0B, 0x38BDF8, 0xA78BFA, 0xF472B6, 0x94A3B8
};

static int bud_cat[BUD_MAX], bud_amt[BUD_MAX];
static char bud_note[BUD_MAX][BUD_NOTE];
static int bud_n, bud_sel_cat, bud_focus, bud_inn, bud_scroll;
static char bud_in[16];

static void budget_save(void) {
    char buf[FMAX], a[12];
    int p = 0, i, k;
    buf[0] = 0;
    for (i = 0; i < bud_n; i++) {
        if (p + BUD_NOTE + 20 >= FMAX) break;
        k = 0; while (bud_catn[bud_cat[i]][k]) buf[p++] = bud_catn[bud_cat[i]][k++];
        buf[p++] = '|';
        k = 0; while (bud_note[i][k] && p < FMAX - 8) buf[p++] = bud_note[i][k++];
        buf[p++] = '|';
        num_str((uint32_t)bud_amt[i], a);
        k = 0; while (a[k]) buf[p++] = a[k++];
        buf[p++] = '\n'; buf[p] = 0;
    }
    fs_write(fs_create("budget.txt"), buf, (int)kstrlen(buf));
}

static int budget_cat_id(const char *s) {
    int i;
    for (i = 0; i < BUD_CATS; i++) if (kstreq(s, bud_catn[i])) return i;
    return BUD_CATS - 1;
}

static void budget_add(int cat, int amt, const char *note) {
    int k = 0;
    if (bud_n >= BUD_MAX || amt <= 0) return;
    bud_cat[bud_n] = cat;
    bud_amt[bud_n] = amt;
    while (note[k] && k < BUD_NOTE - 1) { bud_note[bud_n][k] = note[k]; k++; }
    bud_note[bud_n][k] = 0;
    bud_n++;
}

static void budget_load(void) {
    int fi, i, lp, f, amt;
    const char *data;
    char line[80], parts[3][40];
    bud_n = 0;
    fi = fs_find("budget.txt");
    if (fi < 0) return;
    data = FS[fi].data; i = 0;
    while (data[i] && bud_n < BUD_MAX) {
        lp = 0;
        while (data[i] && data[i] != '\n' && lp < 78) line[lp++] = data[i++];
        line[lp] = 0; if (data[i] == '\n') i++;
        if (!line[0]) continue;
        parts[0][0] = parts[1][0] = parts[2][0] = 0;
        f = 0; lp = 0;
        {
            int k = 0;
            while (line[k] && f < 3) {
                if (line[k] == '|') { parts[f][lp] = 0; f++; lp = 0; k++; continue; }
                if (lp < 38) parts[f][lp++] = line[k];
                k++;
            }
            parts[f][lp] = 0;
        }
        amt = 0;
        {
            int k = 0;
            while (parts[2][k] >= '0' && parts[2][k] <= '9') {
                amt = amt * 10 + (parts[2][k] - '0');
                k++;
            }
        }
        budget_add(budget_cat_id(parts[0]), amt, parts[1][0] ? parts[1] : parts[0]);
    }
}

static int budget_parse_amt(void) {
    int a = 0, i = 0;
    while (bud_in[i] >= '0' && bud_in[i] <= '9' && a < 1000000) {
        a = a * 10 + (bud_in[i] - '0'); i++;
    }
    return a;
}

static void budget_open(void) {
    bud_sel_cat = 0; bud_focus = 0; bud_inn = 0; bud_in[0] = 0; bud_scroll = 0;
    budget_load();
}

static void budget_draw(int x, int y, int w, int h) {
    int pad = 16, i, totals[BUD_CATS], grand = 0, row_h = 30, max_vis;
    char t[24], a[12];
    for (i = 0; i < BUD_CATS; i++) totals[i] = 0;
    for (i = 0; i < bud_n; i++) {
        totals[bud_cat[i]] += bud_amt[i];
        grand += bud_amt[i];
    }
    ftext(x + pad, y + 12, "Budget", C_TXT, &F_TITLE);
    num_str((uint32_t)grand, a);
    scpy(t, "Total ", 24); scat(t, a);
    ftr(x + w - pad, y + 18, t, ACC, &F_UIB);

    for (i = 0; i < BUD_CATS; i++) {
        int bx = x + pad + i * ((w - 2 * pad) / BUD_CATS);
        int bw = (w - 2 * pad) / BUD_CATS - 6;
        rrect(bx, y + 48, bw, 54, 10, C_PANEL, bud_sel_cat == i ? 240 : 200);
        if (bud_sel_cat == i) rstroke(bx, y + 48, bw, 54, 10, ACC, 220);
        ftc(bx + bw / 2, y + 54, bud_catn[i], bud_catc[i], &F_SM);
        num_str((uint32_t)totals[i], a);
        ftc(bx + bw / 2, y + 74, a, C_TXT, &F_UIB);
    }

    rrect(x + pad, y + 116, 140, 32, 10, C_PANEL, 230);
    if (bud_focus) rstroke(x + pad, y + 116, 140, 32, 10, ACC, 200);
    if (bud_inn) ftext(x + pad + 10, y + 123, bud_in, C_TXT, &F_UI);
    else ftext(x + pad + 10, y + 123, "Amount", C_FAINT, &F_UI);
    button(x + pad + 150, y + 118, 90, 28, "Add", 1);

    max_vis = (h - 170) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (bud_scroll > bud_n - max_vis) {
        bud_scroll = bud_n - max_vis; if (bud_scroll < 0) bud_scroll = 0;
    }
    for (i = bud_scroll; i < bud_n && i < bud_scroll + max_vis; i++) {
        int ry = y + 160 + (i - bud_scroll) * row_h;
        int rev = bud_n - 1 - i;
        rrect(x + pad, ry, w - 2 * pad, row_h - 4, 8, C_PANEL, 210);
        aadisc(x + pad + 14, ry + 12, 5, bud_catc[bud_cat[rev]], 255);
        ftext(x + pad + 28, ry + 6, bud_note[rev], C_TXT, &F_SM);
        ftext(x + pad + 200, ry + 6, bud_catn[bud_cat[rev]], C_DIM, &F_SM);
        num_str((uint32_t)bud_amt[rev], a);
        ftr(x + w - pad - 12, ry + 6, a, C_TXT, &F_UIB);
    }
    if (!bud_n) ftc(x + w / 2, y + h / 2 + 40, "No expenses yet", C_DIM, &F_UI);
}

static void budget_mouse(int lx, int ly, int kind) {
    int pad = 16, i, w = 520;
    if (kind != 1) return;
    for (i = 0; i < BUD_CATS; i++) {
        int bx = pad + i * ((w - 2 * pad) / BUD_CATS);
        int bw = (w - 2 * pad) / BUD_CATS - 6;
        if (inr(lx, ly, bx, 48, bw, 54)) { bud_sel_cat = i; return; }
    }
    if (inr(lx, ly, pad, 116, 140, 32)) { bud_focus = 1; return; }
    bud_focus = 0;
    if (inr(lx, ly, pad + 150, 118, 90, 28)) {
        int amt = budget_parse_amt();
        if (amt > 0) {
            budget_add(bud_sel_cat, amt, bud_catn[bud_sel_cat]);
            budget_save();
            bud_inn = 0; bud_in[0] = 0;
        }
    }
}

static void budget_key(char c) {
    if (!bud_focus && c >= '0' && c <= '9') { bud_focus = 1; bud_inn = 0; }
    if (!bud_focus) return;
    if (c == '\n') {
        int amt = budget_parse_amt();
        if (amt > 0) {
            budget_add(bud_sel_cat, amt, bud_catn[bud_sel_cat]);
            budget_save();
            bud_inn = 0; bud_in[0] = 0;
        }
        return;
    }
    if (c == 27) { bud_focus = 0; return; }
    if (c == '\b') { if (bud_inn) bud_inn--; bud_in[bud_inn] = 0; return; }
    if (c >= '0' && c <= '9' && bud_inn < 10) {
        bud_in[bud_inn++] = c; bud_in[bud_inn] = 0;
    }
}

static void budget_tick(void) { }

/* ================================================================== journal */
#define JRN_MAX 24
#define JRN_TEXT 200
#define JRN_DATE 12

static char jrn_date[JRN_MAX][JRN_DATE];
static char jrn_text[JRN_MAX][JRN_TEXT];
static int jrn_n, jrn_sel, jrn_focus, jrn_inn, jrn_scroll;
static char jrn_in[JRN_TEXT];

static void journal_save(void) {
    char buf[FMAX];
    int p = 0, i, k;
    buf[0] = 0;
    for (i = 0; i < jrn_n; i++) {
        if (p + JRN_TEXT + 16 >= FMAX) break;
        k = 0; while (jrn_date[i][k]) buf[p++] = jrn_date[i][k++];
        buf[p++] = '|';
        k = 0; while (jrn_text[i][k] && p < FMAX - 3) {
            char c = jrn_text[i][k++];
            if (c == '\n') c = ' ';
            buf[p++] = c;
        }
        buf[p++] = '\n'; buf[p] = 0;
    }
    fs_write(fs_create("journal.txt"), buf, (int)kstrlen(buf));
}

static void journal_today(char *out) {
    int h, m, s, day, month, year;
    char a[8], b[8], c[8];
    rtc_read(&h, &m, &s, &day, &month, &year);
    (void)h; (void)m; (void)s;
    num_str((uint32_t)year, a);
    two(b, month); two(c, day);
    scpy(out, a, JRN_DATE); scat(out, "-"); scat(out, b); scat(out, "-"); scat(out, c);
}

static void journal_add(const char *date, const char *text) {
    int k = 0;
    if (jrn_n >= JRN_MAX || !text[0]) return;
    scpy(jrn_date[jrn_n], date, JRN_DATE);
    while (text[k] && k < JRN_TEXT - 1) { jrn_text[jrn_n][k] = text[k]; k++; }
    jrn_text[jrn_n][k] = 0;
    jrn_n++;
}

static void journal_load(void) {
    int fi, i, lp;
    const char *data;
    char line[220], dt[JRN_DATE], tx[JRN_TEXT];
    jrn_n = 0;
    fi = fs_find("journal.txt");
    if (fi < 0) return;
    data = FS[fi].data; i = 0;
    while (data[i] && jrn_n < JRN_MAX) {
        lp = 0;
        while (data[i] && data[i] != '\n' && lp < 218) line[lp++] = data[i++];
        line[lp] = 0; if (data[i] == '\n') i++;
        if (!line[0]) continue;
        dt[0] = 0; tx[0] = 0; lp = 0;
        {
            int k = 0;
            while (line[k] && line[k] != '|' && lp < JRN_DATE - 1) dt[lp++] = line[k++];
            dt[lp] = 0;
            if (line[k] == '|') k++;
            lp = 0;
            while (line[k] && lp < JRN_TEXT - 1) tx[lp++] = line[k++];
            tx[lp] = 0;
        }
        journal_add(dt, tx);
    }
}

static void journal_open(void) {
    jrn_sel = -1; jrn_focus = 1; jrn_inn = 0; jrn_in[0] = 0; jrn_scroll = 0;
    journal_load();
    if (jrn_n) jrn_sel = jrn_n - 1;
}

static void journal_draw(int x, int y, int w, int h) {
    int pad = 16, list_w = 150, i, row_h = 36, max_vis;
    int rx = x + pad + list_w + 12, rw = w - list_w - pad * 2 - 12;
    ftext(x + pad, y + 10, "Journal", C_TXT, &F_TITLE);
    rrect(x + pad, y + 44, list_w, h - 100, 12, C_PANEL, 230);
    max_vis = (h - 120) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (jrn_scroll > jrn_n - max_vis) {
        jrn_scroll = jrn_n - max_vis; if (jrn_scroll < 0) jrn_scroll = 0;
    }
    for (i = jrn_scroll; i < jrn_n && i < jrn_scroll + max_vis; i++) {
        int idx = jrn_n - 1 - i;
        int ry = y + 56 + (i - jrn_scroll) * row_h;
        if (idx == jrn_sel) rrect(x + pad + 6, ry, list_w - 12, row_h - 4, 8, ACC, 70);
        ftext(x + pad + 14, ry + 8, jrn_date[idx], C_TXT, &F_SM);
    }
    if (!jrn_n) ftext(x + pad + 14, y + 60, "No entries", C_DIM, &F_SM);

    rrect(rx, y + 44, rw, h - 160, 12, C_PANEL, 230);
    if (jrn_sel >= 0 && jrn_sel < jrn_n) {
        ftext(rx + 14, y + 56, jrn_date[jrn_sel], ACC, &F_UIB);
        ftext(rx + 14, y + 84, jrn_text[jrn_sel], C_TXT, &F_UI);
    } else {
        ftc(rx + rw / 2, y + 120, "Select or write an entry", C_DIM, &F_UI);
    }

    rrect(x + pad, y + h - 100, w - 2 * pad, 52, 10, C_PANEL, 230);
    if (jrn_focus) rstroke(x + pad, y + h - 100, w - 2 * pad, 52, 10, ACC, 200);
    if (jrn_inn) ftext(x + pad + 12, y + h - 84, jrn_in, C_TXT, &F_UI);
    else ftext(x + pad + 12, y + h - 84, "Write today's thoughts...", C_FAINT, &F_UI);
    button(x + w - pad - 90, y + h - 40, 90, 28, "Save", 1);
}

static void journal_mouse(int lx, int ly, int kind) {
    int pad = 16, list_w = 150, row_h = 36, max_vis, i, h = 460, w = 520;
    if (kind != 1) return;
    if (inr(lx, ly, pad, h - 100, w - 2 * pad, 52)) { jrn_focus = 1; return; }
    jrn_focus = 0;
    if (inr(lx, ly, w - pad - 90, h - 40, 90, 28)) {
        if (jrn_inn) {
            char dt[JRN_DATE];
            journal_today(dt);
            jrn_in[jrn_inn] = 0;
            journal_add(dt, jrn_in);
            journal_save();
            jrn_sel = jrn_n - 1;
            jrn_inn = 0; jrn_in[0] = 0;
        }
        return;
    }
    max_vis = (h - 120) / row_h;
    if (max_vis < 1) max_vis = 1;
    for (i = jrn_scroll; i < jrn_n && i < jrn_scroll + max_vis; i++) {
        int idx = jrn_n - 1 - i;
        int ry = 56 + (i - jrn_scroll) * row_h;
        if (inr(lx, ly, pad + 6, ry, list_w - 12, row_h - 4)) {
            jrn_sel = idx; return;
        }
    }
}

static void journal_key(char c) {
    if (!jrn_focus && c >= ' ' && c < 127) { jrn_focus = 1; }
    if (!jrn_focus) return;
    if (c == '\n') {
        if (jrn_inn) {
            char dt[JRN_DATE];
            journal_today(dt);
            jrn_in[jrn_inn] = 0;
            journal_add(dt, jrn_in);
            journal_save();
            jrn_sel = jrn_n - 1;
            jrn_inn = 0; jrn_in[0] = 0;
        }
        return;
    }
    if (c == 27) { jrn_focus = 0; return; }
    if (c == '\b') { if (jrn_inn) jrn_inn--; jrn_in[jrn_inn] = 0; return; }
    if (c >= ' ' && c < 127 && jrn_inn < JRN_TEXT - 1) {
        jrn_in[jrn_inn++] = c; jrn_in[jrn_inn] = 0;
    }
}

static void journal_tick(void) { }

/* ================================================================== kanban */
#define KB_MAX 18
#define KB_TEXT 36

static char kb_text[KB_MAX][KB_TEXT];
static int kb_col[KB_MAX]; /* 0 todo, 1 doing, 2 done */
static int kb_n, kb_sel, kb_focus, kb_inn;
static char kb_in[KB_TEXT];

static void kanban_open(void) {
    kb_n = 0; kb_sel = -1; kb_focus = 0; kb_inn = 0; kb_in[0] = 0;
    scpy(kb_text[0], "Plan the week", KB_TEXT); kb_col[0] = 0;
    scpy(kb_text[1], "Ship feature", KB_TEXT); kb_col[1] = 1;
    scpy(kb_text[2], "Write docs", KB_TEXT); kb_col[2] = 0;
    scpy(kb_text[3], "Review PRs", KB_TEXT); kb_col[3] = 2;
    kb_n = 4;
}

static void kanban_draw(int x, int y, int w, int h) {
    static const char *const COLS[3] = { "To do", "Doing", "Done" };
    static const uint32_t COLC[3] = { 0x38BDF8, 0xFBBF24, 0x34D399 };
    int pad = 14, cw = (w - pad * 4) / 3, i, c, row;
    ftext(x + pad, y + 10, "Kanban", C_TXT, &F_TITLE);
    rrect(x + pad, y + h - 44, w - 2 * pad - 100, 30, 10, C_PANEL, 230);
    if (kb_focus) rstroke(x + pad, y + h - 44, w - 2 * pad - 100, 30, 10, ACC, 200);
    if (kb_inn) ftext(x + pad + 10, y + h - 37, kb_in, C_TXT, &F_UI);
    else ftext(x + pad + 10, y + h - 37, "New card...", C_FAINT, &F_UI);
    button(x + w - pad - 90, y + h - 42, 90, 28, "Add", 1);

    for (c = 0; c < 3; c++) {
        int cx = x + pad + c * (cw + pad);
        int cy = y + 44;
        rrect(cx, cy, cw, h - 100, 12, C_PANEL, 220);
        aadisc(cx + 14, cy + 16, 5, COLC[c], 255);
        ftext(cx + 26, cy + 10, COLS[c], C_TXT, &F_UIB);
        row = 0;
        for (i = 0; i < kb_n; i++) {
            int ry;
            if (kb_col[i] != c) continue;
            ry = cy + 40 + row * 56;
            if (ry + 50 > cy + h - 100) break;
            rrect(cx + 8, ry, cw - 16, 50, 10, kb_sel == i ? ACC : 0x0B1220, kb_sel == i ? 90 : 220);
            ftext(cx + 16, ry + 8, kb_text[i], C_TXT, &F_SM);
            if (c > 0) button(cx + 16, ry + 28, 36, 18, "<", 0);
            if (c < 2) button(cx + cw - 52, ry + 28, 36, 18, ">", 0);
            row++;
        }
    }
}

static void kanban_mouse(int lx, int ly, int kind) {
    int pad = 14, w = 700, h = 440, cw = (w - pad * 4) / 3, c, i, row;
    if (kind != 1) return;
    if (inr(lx, ly, pad, h - 44, w - 2 * pad - 100, 30)) { kb_focus = 1; return; }
    kb_focus = 0;
    if (inr(lx, ly, w - pad - 90, h - 42, 90, 28)) {
        if (kb_inn && kb_n < KB_MAX) {
            kb_in[kb_inn] = 0;
            scpy(kb_text[kb_n], kb_in, KB_TEXT);
            kb_col[kb_n] = 0; kb_n++;
            kb_inn = 0; kb_in[0] = 0;
        }
        return;
    }
    for (c = 0; c < 3; c++) {
        int cx = pad + c * (cw + pad), cy = 44;
        row = 0;
        for (i = 0; i < kb_n; i++) {
            int ry;
            if (kb_col[i] != c) continue;
            ry = cy + 40 + row * 56;
            if (ry + 50 > cy + h - 100) break;
            if (inr(lx, ly, cx + 8, ry, cw - 16, 50)) {
                kb_sel = i;
                if (c > 0 && inr(lx, ly, cx + 16, ry + 28, 36, 18)) {
                    kb_col[i]--; return;
                }
                if (c < 2 && inr(lx, ly, cx + cw - 52, ry + 28, 36, 18)) {
                    kb_col[i]++; return;
                }
                return;
            }
            row++;
        }
    }
}

static void kanban_key(char c) {
    if (!kb_focus && c >= ' ' && c < 127) kb_focus = 1;
    if (!kb_focus) return;
    if (c == '\n') {
        if (kb_inn && kb_n < KB_MAX) {
            kb_in[kb_inn] = 0;
            scpy(kb_text[kb_n], kb_in, KB_TEXT);
            kb_col[kb_n] = 0; kb_n++;
            kb_inn = 0; kb_in[0] = 0;
        }
        return;
    }
    if (c == 27) { kb_focus = 0; return; }
    if (c == '\b') { if (kb_inn) kb_inn--; kb_in[kb_inn] = 0; return; }
    if (c >= ' ' && c < 127 && kb_inn < KB_TEXT - 1) {
        kb_in[kb_inn++] = c; kb_in[kb_inn] = 0;
    }
}

static void kanban_tick(void) { }

/* ================================================================== flashcards */
#define FC_MAX 12

static const char *const fc_q[FC_MAX] = {
    "Capital of France?", "2 + 2?", "HTTP port?", "Largest planet?",
    "H2O is?", "Binary of 5?", "Who wrote Hamlet?", "Pi approx?",
    "CPU means?", "RGB red?", "Year of Apollo 11?", "OS in this PC?"
};
static const char *const fc_a[FC_MAX] = {
    "Paris", "4", "80", "Jupiter",
    "Water", "101", "Shakespeare", "3.14",
    "Central Processing Unit", "0xFF0000", "1969", "Tenketsu OS"
};
static int fc_i, fc_flip, fc_n;

static void flashcards_open(void) {
    fc_i = 0; fc_flip = 0; fc_n = FC_MAX;
}

static void flashcards_draw(int x, int y, int w, int h) {
    char prog[24], a[8], b[8];
    int pad = 20;
    ftext(x + pad, y + 12, "Flashcards", C_TXT, &F_TITLE);
    num_str((uint32_t)(fc_i + 1), a);
    num_str((uint32_t)fc_n, b);
    scpy(prog, a, 24); scat(prog, " / "); scat(prog, b);
    ftr(x + w - pad, y + 18, prog, C_DIM, &F_SM);

    rrect(x + pad, y + 56, w - 2 * pad, h - 140, 16, C_PANEL, 235);
    rstroke(x + pad, y + 56, w - 2 * pad, h - 140, 16, ACC, 80);
    ftc(x + w / 2, y + 80, fc_flip ? "Answer" : "Question", ACC, &F_SM);
    ftc(x + w / 2, y + h / 2 - 10, fc_flip ? fc_a[fc_i] : fc_q[fc_i], C_TXT, &F_TITLE);
    ftc(x + w / 2, y + h - 100, "Click card to flip", C_FAINT, &F_SM);

    button(x + pad, y + h - 44, 100, 30, "Prev", 0);
    button(x + w / 2 - 50, y + h - 44, 100, 30, "Flip", 1);
    button(x + w - pad - 100, y + h - 44, 100, 30, "Next", 0);
}

static void flashcards_mouse(int lx, int ly, int kind) {
    int pad = 20, w = 480, h = 400;
    if (kind != 1) return;
    if (inr(lx, ly, pad, 56, w - 2 * pad, h - 140)) { fc_flip = !fc_flip; return; }
    if (inr(lx, ly, pad, h - 44, 100, 30)) {
        if (fc_i > 0) { fc_i--; fc_flip = 0; }
        return;
    }
    if (inr(lx, ly, w / 2 - 50, h - 44, 100, 30)) { fc_flip = !fc_flip; return; }
    if (inr(lx, ly, w - pad - 100, h - 44, 100, 30)) {
        if (fc_i + 1 < fc_n) { fc_i++; fc_flip = 0; }
        else { fc_i = 0; fc_flip = 0; }
    }
}

static void flashcards_key(char c) {
    if (c == ' ' || c == '\n') fc_flip = !fc_flip;
    else if (c == K_LEFT || c == K_UP) {
        if (fc_i > 0) { fc_i--; fc_flip = 0; }
    } else if (c == K_RIGHT || c == K_DOWN) {
        if (fc_i + 1 < fc_n) { fc_i++; fc_flip = 0; }
        else { fc_i = 0; fc_flip = 0; }
    }
}

static void flashcards_tick(void) { }

/* ================================================================== timetable */
#define TT_DAYS 5
#define TT_SLOTS 6
#define TT_TEXT 18

static const char *const tt_day[TT_DAYS] = { "Mon", "Tue", "Wed", "Thu", "Fri" };
static const char *const tt_slot[TT_SLOTS] = {
    "08:00", "09:00", "10:00", "11:00", "13:00", "14:00"
};
static char tt_cell[TT_DAYS][TT_SLOTS][TT_TEXT];
static int tt_sd, tt_ss, tt_focus, tt_inn;
static char tt_in[TT_TEXT];

static void timetable_open(void) {
    int d, s;
    for (d = 0; d < TT_DAYS; d++)
        for (s = 0; s < TT_SLOTS; s++) tt_cell[d][s][0] = 0;
    scpy(tt_cell[0][0], "Maths", TT_TEXT);
    scpy(tt_cell[0][1], "Physics", TT_TEXT);
    scpy(tt_cell[1][0], "English", TT_TEXT);
    scpy(tt_cell[2][2], "Chemistry", TT_TEXT);
    scpy(tt_cell[3][4], "History", TT_TEXT);
    scpy(tt_cell[4][5], "PE", TT_TEXT);
    tt_sd = 0; tt_ss = 0; tt_focus = 0; tt_inn = 0; tt_in[0] = 0;
}

static void timetable_draw(int x, int y, int w, int h) {
    int pad = 14, left = 64, top = 56;
    int cw = (w - pad * 2 - left) / TT_DAYS;
    int ch = (h - top - pad - 50) / TT_SLOTS;
    int d, s;
    ftext(x + pad, y + 10, "Timetable", C_TXT, &F_TITLE);
    ftr(x + w - pad, y + 16, "Click a cell to edit", C_DIM, &F_SM);

    for (d = 0; d < TT_DAYS; d++)
        ftc(x + pad + left + d * cw + cw / 2, y + top - 22, tt_day[d], C_DIM, &F_SM);
    for (s = 0; s < TT_SLOTS; s++) {
        ftext(x + pad, y + top + s * ch + ch / 2 - 6, tt_slot[s], C_FAINT, &F_SM);
        for (d = 0; d < TT_DAYS; d++) {
            int cx = x + pad + left + d * cw;
            int cy = y + top + s * ch;
            int sel = (d == tt_sd && s == tt_ss);
            rrect(cx + 2, cy + 2, cw - 4, ch - 4, 8, sel ? ACC : C_PANEL, sel ? 90 : 220);
            if (tt_cell[d][s][0])
                ftc(cx + cw / 2, cy + ch / 2 - 6, tt_cell[d][s], C_TXT, &F_SM);
        }
    }

    rrect(x + pad, y + h - 40, w - 2 * pad - 100, 30, 10, C_PANEL, 230);
    if (tt_focus) rstroke(x + pad, y + h - 40, w - 2 * pad - 100, 30, 10, ACC, 200);
    if (tt_inn) ftext(x + pad + 10, y + h - 33, tt_in, C_TXT, &F_UI);
    else ftext(x + pad + 10, y + h - 33, "Cell text...", C_FAINT, &F_UI);
    button(x + w - pad - 90, y + h - 38, 90, 28, "Set", 1);
}

static void timetable_apply(void) {
    if (tt_sd < 0) return;
    tt_in[tt_inn] = 0;
    scpy(tt_cell[tt_sd][tt_ss], tt_in, TT_TEXT);
}

static void timetable_mouse(int lx, int ly, int kind) {
    int pad = 14, left = 64, top = 56, w = 700, h = 420;
    int cw = (w - pad * 2 - left) / TT_DAYS;
    int ch = (h - top - pad - 50) / TT_SLOTS;
    int d, s;
    if (kind != 1) return;
    if (inr(lx, ly, pad, h - 40, w - 2 * pad - 100, 30)) { tt_focus = 1; return; }
    tt_focus = 0;
    if (inr(lx, ly, w - pad - 90, h - 38, 90, 28)) { timetable_apply(); return; }
    for (s = 0; s < TT_SLOTS; s++)
        for (d = 0; d < TT_DAYS; d++) {
            int cx = pad + left + d * cw;
            int cy = top + s * ch;
            if (inr(lx, ly, cx + 2, cy + 2, cw - 4, ch - 4)) {
                tt_sd = d; tt_ss = s; tt_focus = 1;
                scpy(tt_in, tt_cell[d][s], TT_TEXT);
                tt_inn = (int)kstrlen(tt_in);
                return;
            }
        }
}

static void timetable_key(char c) {
    if (!tt_focus && c >= ' ' && c < 127) tt_focus = 1;
    if (!tt_focus) return;
    if (c == '\n') { timetable_apply(); return; }
    if (c == 27) { tt_focus = 0; return; }
    if (c == '\b') { if (tt_inn) tt_inn--; tt_in[tt_inn] = 0; return; }
    if (c >= ' ' && c < 127 && tt_inn < TT_TEXT - 1) {
        tt_in[tt_inn++] = c; tt_in[tt_inn] = 0;
    }
}

static void timetable_tick(void) { }

/* ================================================================== pwgen */
static int pw_len = 12, pw_digits = 1, pw_symbols = 1;
static char pw_out[48];
static uint32_t pw_rng;
static int pw_drag;

static uint32_t pw_rnd(void) {
    uint32_t x = pw_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    pw_rng = x ? x : 1u;
    return pw_rng;
}

static void pwgen_make(void) {
    static const char *L = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ";
    static const char *D = "23456789";
    static const char *S = "!@#$%&*?+-=";
    char pool[96];
    int n = 0, i, plen;
    plen = (int)kstrlen(L);
    for (i = 0; i < plen && n < 90; i++) pool[n++] = L[i];
    if (pw_digits) {
        plen = (int)kstrlen(D);
        for (i = 0; i < plen && n < 90; i++) pool[n++] = D[i];
    }
    if (pw_symbols) {
        plen = (int)kstrlen(S);
        for (i = 0; i < plen && n < 90; i++) pool[n++] = S[i];
    }
    if (n < 1) { pw_out[0] = 0; return; }
    if (pw_len < 4) pw_len = 4;
    if (pw_len > 32) pw_len = 32;
    for (i = 0; i < pw_len; i++) pw_out[i] = pool[pw_rnd() % (uint32_t)n];
    pw_out[pw_len] = 0;
}

static int pwgen_strength(void) {
    int s = pw_len * 3;
    if (pw_digits) s += 12;
    if (pw_symbols) s += 18;
    if (s > 100) s = 100;
    return s;
}

static void pwgen_open(void) {
    pw_rng = ticks ? ticks : 1u;
    pw_len = 12; pw_digits = 1; pw_symbols = 1; pw_drag = 0;
    pwgen_make();
}

static void pwgen_draw(int x, int y, int w, int h) {
    int pad = 18, str, bar_w, col;
    char lab[24], a[8];
    uint32_t sc;
    ftext(x + pad, y + 12, "Password Gen", C_TXT, &F_TITLE);
    rrect(x + pad, y + 56, w - 2 * pad, 56, 12, C_PANEL, 235);
    ftc(x + w / 2, y + 72, pw_out, C_TXT, &F_MONO);

    num_str((uint32_t)pw_len, a);
    scpy(lab, "Length  ", 24); scat(lab, a);
    ftext(x + pad, y + 132, lab, C_DIM, &F_UI);
    rrect(x + pad, y + 160, w - 2 * pad, 10, 5, 0x0B1220, 230);
    bar_w = (w - 2 * pad) * (pw_len - 4) / 28;
    if (bar_w < 8) bar_w = 8;
    rrect(x + pad, y + 160, bar_w, 10, 5, ACC, 255);
    aadisc(x + pad + bar_w, y + 165, 8, C_TXT, 255);

    rrect(x + pad, y + 196, 120, 32, 10, pw_digits ? ACC : C_PANEL, pw_digits ? 200 : 220);
    ftc(x + pad + 60, y + 203, "Digits", C_TXT, &F_UI);
    rrect(x + pad + 136, y + 196, 120, 32, 10, pw_symbols ? ACC : C_PANEL, pw_symbols ? 200 : 220);
    ftc(x + pad + 196, y + 203, "Symbols", C_TXT, &F_UI);

    str = pwgen_strength();
    sc = str < 40 ? 0xEF4444 : (str < 70 ? 0xFBBF24 : 0x34D399);
    ftext(x + pad, y + 250, "Strength", C_DIM, &F_SM);
    rrect(x + pad, y + 272, w - 2 * pad, 12, 6, 0x0B1220, 230);
    col = (w - 2 * pad) * str / 100;
    rrect(x + pad, y + 272, col, 12, 6, sc, 255);
    ftext(x + pad, y + 294, str < 40 ? "Weak" : (str < 70 ? "Okay" : "Strong"), sc, &F_UIB);

    button(x + w / 2 - 60, y + h - 48, 120, 32, "Generate", 1);
}

static void pwgen_mouse(int lx, int ly, int kind) {
    int pad = 18, w = 440, h = 400, track = w - 2 * pad;
    if (kind == 3) { pw_drag = 0; return; }
    if (kind == 2 && pw_drag) {
        int v = lx - pad;
        if (v < 0) v = 0;
        if (v > track) v = track;
        pw_len = 4 + v * 28 / track;
        if (pw_len > 32) pw_len = 32;
        pwgen_make();
        return;
    }
    if (kind != 1) return;
    if (inr(lx, ly, pad, 150, track, 30)) {
        int v = lx - pad;
        pw_drag = 1;
        pw_len = 4 + v * 28 / track;
        if (pw_len < 4) pw_len = 4;
        if (pw_len > 32) pw_len = 32;
        pw_rng ^= ticks << 1;
        pwgen_make();
        return;
    }
    if (inr(lx, ly, pad, 196, 120, 32)) { pw_digits = !pw_digits; pwgen_make(); return; }
    if (inr(lx, ly, pad + 136, 196, 120, 32)) { pw_symbols = !pw_symbols; pwgen_make(); return; }
    if (inr(lx, ly, w / 2 - 60, h - 48, 120, 32)) {
        pw_rng ^= ticks << 3; if (!pw_rng) pw_rng = 1;
        pwgen_make();
    }
}

static void pwgen_key(char c) {
    if (c == '\n' || c == ' ') {
        pw_rng ^= ticks << 2; pwgen_make();
    } else if (c == K_LEFT && pw_len > 4) { pw_len--; pwgen_make(); }
    else if (c == K_RIGHT && pw_len < 32) { pw_len++; pwgen_make(); }
}

static void pwgen_tick(void) { }

/* ================================================================== grades */
#define GR_MAX 10
#define GR_NAME 24

static char gr_name[GR_MAX][GR_NAME];
static int gr_mark[GR_MAX], gr_max[GR_MAX];
static int gr_n, gr_focus, gr_field, gr_inn;
static char gr_in[16];

static void grades_open(void) {
    gr_n = 0; gr_focus = 0; gr_field = 0; gr_inn = 0; gr_in[0] = 0;
    scpy(gr_name[0], "Maths", GR_NAME); gr_mark[0] = 85; gr_max[0] = 100;
    scpy(gr_name[1], "Science", GR_NAME); gr_mark[1] = 78; gr_max[1] = 100;
    scpy(gr_name[2], "English", GR_NAME); gr_mark[2] = 92; gr_max[2] = 100;
    gr_n = 3;
}

static char grades_letter(int pct) {
    if (pct >= 90) return 'A';
    if (pct >= 80) return 'B';
    if (pct >= 70) return 'C';
    if (pct >= 60) return 'D';
    return 'F';
}

static void grades_draw(int x, int y, int w, int h) {
    int pad = 16, i, sum = 0, tmax = 0, pct = 0, row_h = 34;
    char a[12], b[12], line[40], g[2];
    ftext(x + pad, y + 12, "Grades", C_TXT, &F_TITLE);

    for (i = 0; i < gr_n; i++) {
        int ry = y + 52 + i * row_h;
        rrect(x + pad, ry, w - 2 * pad, row_h - 4, 8, C_PANEL, 220);
        ftext(x + pad + 12, ry + 6, gr_name[i], C_TXT, &F_UI);
        num_str((uint32_t)gr_mark[i], a);
        num_str((uint32_t)gr_max[i], b);
        scpy(line, a, 40); scat(line, " / "); scat(line, b);
        ftr(x + w - pad - 12, ry + 6, line, C_DIM, &F_UI);
        sum += gr_mark[i]; tmax += gr_max[i];
    }

    if (tmax > 0) pct = (sum * 100) / tmax;
    rrect(x + pad, y + 52 + gr_n * row_h + 8, w - 2 * pad, 72, 12, C_PANEL, 235);
    num_str((uint32_t)pct, a);
    scpy(line, a, 40); scat(line, "%");
    ftext(x + pad + 16, y + 52 + gr_n * row_h + 20, line, C_TXT, &F_TITLE);
    g[0] = grades_letter(pct); g[1] = 0;
    ftext(x + pad + 120, y + 52 + gr_n * row_h + 28, "Grade", C_DIM, &F_SM);
    ftext(x + pad + 120, y + 52 + gr_n * row_h + 46, g, ACC, &F_TITLE);

    rrect(x + pad, y + h - 86, 160, 30, 10, C_PANEL, 230);
    if (gr_focus && gr_field == 0) rstroke(x + pad, y + h - 86, 160, 30, 10, ACC, 200);
    ftext(x + pad + 10, y + h - 79, gr_focus && gr_field == 0 && gr_inn ? gr_in : "Subject", 
          gr_focus && gr_field == 0 && gr_inn ? C_TXT : C_FAINT, &F_UI);
    rrect(x + pad + 170, y + h - 86, 80, 30, 10, C_PANEL, 230);
    if (gr_focus && gr_field == 1) rstroke(x + pad + 170, y + h - 86, 80, 30, 10, ACC, 200);
    ftext(x + pad + 180, y + h - 79, gr_focus && gr_field == 1 && gr_inn ? gr_in : "Marks",
          gr_focus && gr_field == 1 && gr_inn ? C_TXT : C_FAINT, &F_UI);
    button(x + w - pad - 90, y + h - 84, 90, 28, "Add", 1);
    ftext(x + pad, y + h - 44, "Max assumed 100. Edit via Add.", C_FAINT, &F_SM);
}

static void grades_commit(void) {
    int marks = 0, i = 0;
    if (gr_n >= GR_MAX) return;
    if (gr_field != 1) return;
    while (gr_in[i] >= '0' && gr_in[i] <= '9') {
        marks = marks * 10 + (gr_in[i] - '0'); i++;
    }
    if (!gr_name[gr_n][0] || marks < 0) return;
    if (marks > 100) marks = 100;
    gr_mark[gr_n] = marks;
    gr_max[gr_n] = 100;
    gr_n++;
    gr_inn = 0; gr_in[0] = 0; gr_field = 0; gr_focus = 0;
}

static void grades_mouse(int lx, int ly, int kind) {
    int pad = 16, w = 480, h = 440;
    if (kind != 1) return;
    if (inr(lx, ly, pad, h - 86, 160, 30)) {
        gr_focus = 1; gr_field = 0; gr_inn = 0; gr_in[0] = 0; return;
    }
    if (inr(lx, ly, pad + 170, h - 86, 80, 30)) {
        gr_focus = 1; gr_field = 1; gr_inn = 0; gr_in[0] = 0; return;
    }
    if (inr(lx, ly, w - pad - 90, h - 84, 90, 28)) {
        if (gr_field == 0 && gr_inn) {
            gr_in[gr_inn] = 0;
            scpy(gr_name[gr_n], gr_in, GR_NAME);
            gr_field = 1; gr_inn = 0; gr_in[0] = 0;
        } else if (gr_field == 1) {
            grades_commit();
        }
    }
}

static void grades_key(char c) {
    if (!gr_focus && c >= ' ' && c < 127) { gr_focus = 1; gr_field = 0; }
    if (!gr_focus) return;
    if (c == '\n') {
        if (gr_field == 0 && gr_inn) {
            gr_in[gr_inn] = 0;
            scpy(gr_name[gr_n], gr_in, GR_NAME);
            gr_field = 1; gr_inn = 0; gr_in[0] = 0;
        } else if (gr_field == 1) grades_commit();
        return;
    }
    if (c == 27) { gr_focus = 0; return; }
    if (c == '\b') { if (gr_inn) gr_inn--; gr_in[gr_inn] = 0; return; }
    if (gr_field == 0 && c >= ' ' && c < 127 && gr_inn < GR_NAME - 1) {
        gr_in[gr_inn++] = c; gr_in[gr_inn] = 0;
    } else if (gr_field == 1 && c >= '0' && c <= '9' && gr_inn < 3) {
        gr_in[gr_inn++] = c; gr_in[gr_inn] = 0;
    }
}

static void grades_tick(void) { }

/* ================================================================== recipes */
#define RC_N 6

static const char *const rc_name[RC_N] = {
    "Tomato Pasta", "Veg Stir Fry", "Omelette",
    "Banana Smoothie", "Grilled Cheese", "Rice Bowl"
};
static const char *const rc_time[RC_N] = {
    "25 min", "20 min", "10 min", "5 min", "12 min", "30 min"
};
static const char *const rc_ing[RC_N] = {
    "Pasta, tomato, garlic, oil, salt",
    "Mixed veg, soy, garlic, oil",
    "Eggs, butter, cheese, salt",
    "Banana, milk, honey, ice",
    "Bread, cheese, butter",
    "Rice, egg, veg, soy sauce"
};
static const char *const rc_steps[RC_N] = {
    "Boil pasta. Simmer sauce. Toss together.",
    "Hot pan, stir veg, add sauce, serve.",
    "Beat eggs, cook soft, fold cheese.",
    "Blend all until smooth. Drink cold.",
    "Butter bread, melt cheese in pan.",
    "Cook rice, fry toppings, assemble bowl."
};
static int rc_sel;

static void recipes_open(void) { rc_sel = 0; }

static void recipes_draw(int x, int y, int w, int h) {
    int pad = 16, list_w = 180, i, row_h = 36;
    int rx = x + pad + list_w + 12, rw = w - list_w - pad * 2 - 12;
    ftext(x + pad, y + 10, "Recipes", C_TXT, &F_TITLE);
    rrect(x + pad, y + 44, list_w, h - 60, 12, C_PANEL, 230);
    for (i = 0; i < RC_N; i++) {
        int ry = y + 56 + i * row_h;
        if (i == rc_sel) rrect(x + pad + 6, ry, list_w - 12, row_h - 4, 8, ACC, 70);
        ftext(x + pad + 14, ry + 8, rc_name[i], C_TXT, &F_SM);
    }
    rrect(rx, y + 44, rw, h - 60, 12, C_PANEL, 230);
    ftext(rx + 18, y + 60, rc_name[rc_sel], C_TXT, &F_TITLE);
    ftext(rx + 18, y + 96, rc_time[rc_sel], ACC, &F_UIB);
    ftext(rx + 18, y + 130, "Ingredients", C_DIM, &F_SM);
    ftext(rx + 18, y + 152, rc_ing[rc_sel], C_TXT, &F_UI);
    ftext(rx + 18, y + 200, "Steps", C_DIM, &F_SM);
    ftext(rx + 18, y + 222, rc_steps[rc_sel], C_TXT, &F_UI);
}

static void recipes_mouse(int lx, int ly, int kind) {
    int pad = 16, list_w = 180, row_h = 36, i;
    if (kind != 1) return;
    for (i = 0; i < RC_N; i++) {
        int ry = 56 + i * row_h;
        if (inr(lx, ly, pad + 6, ry, list_w - 12, row_h - 4)) { rc_sel = i; return; }
    }
}

static void recipes_key(char c) {
    if (c == K_UP && rc_sel > 0) rc_sel--;
    else if (c == K_DOWN && rc_sel + 1 < RC_N) rc_sel++;
}

static void recipes_tick(void) { }

/* ================================================================== countdown */
static int cd_d = 1, cd_m = 1, cd_y = 2027;
static int cd_field; /* 0 day 1 month 2 year */
static int cd_left_days, cd_left_hours;

static int cd_leap(int y) {
    return ((y & 3) == 0 && (y % 100 != 0 || y % 400 == 0));
}

static int cd_dim(int m, int y) {
    static const int md[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m < 1 || m > 12) return 30;
    if (m == 2 && cd_leap(y)) return 29;
    return md[m - 1];
}

static int cd_to_days(int y, int m, int d) {
    int i, n = 0;
    if (y < 1970) y = 1970;
    if (y > 2090) y = 2090;
    for (i = 1970; i < y; i++) n += cd_leap(i) ? 366 : 365;
    for (i = 1; i < m; i++) n += cd_dim(i, y);
    if (d < 1) d = 1;
    if (d > cd_dim(m, y)) d = cd_dim(m, y);
    n += d - 1;
    return n;
}

static void countdown_recalc(void) {
    int h, mi, s, day, month, year;
    int now, tgt, diff;
    rtc_read(&h, &mi, &s, &day, &month, &year);
    (void)mi; (void)s;
    if (cd_m < 1) cd_m = 1; if (cd_m > 12) cd_m = 12;
    if (cd_d < 1) cd_d = 1;
    if (cd_d > cd_dim(cd_m, cd_y)) cd_d = cd_dim(cd_m, cd_y);
    if (cd_y < 1970) cd_y = 1970;
    if (cd_y > 2090) cd_y = 2090;
    now = cd_to_days(year, month, day);
    tgt = cd_to_days(cd_y, cd_m, cd_d);
    diff = tgt - now;
    if (diff < 0) {
        cd_left_days = 0;
        cd_left_hours = 0;
    } else {
        cd_left_days = diff;
        cd_left_hours = diff * 24 + (24 - h);
        if (cd_left_hours < 0) cd_left_hours = 0;
    }
}

static void countdown_open(void) {
    int h, mi, s, day, month, year;
    rtc_read(&h, &mi, &s, &day, &month, &year);
    (void)h; (void)mi; (void)s;
    cd_d = day; cd_m = month; cd_y = year + 1;
    cd_field = 0;
    countdown_recalc();
}

static void countdown_draw(int x, int y, int w, int h) {
    int pad = 18;
    char a[12], b[12], c[12], line[48];
    ftext(x + pad, y + 12, "Countdown", C_TXT, &F_TITLE);
    ftr(x + w - pad, y + 18, "Target date", C_DIM, &F_SM);

    rrect(x + pad, y + 56, (w - 2 * pad - 20) / 3, 64, 12, C_PANEL, cd_field == 0 ? 240 : 210);
    if (cd_field == 0) rstroke(x + pad, y + 56, (w - 2 * pad - 20) / 3, 64, 12, ACC, 220);
    ftc(x + pad + (w - 2 * pad - 20) / 6, y + 64, "Day", C_DIM, &F_SM);
    two(a, cd_d);
    ftc(x + pad + (w - 2 * pad - 20) / 6, y + 86, a, C_TXT, &F_TITLE);

    rrect(x + pad + (w - 2 * pad - 20) / 3 + 10, y + 56, (w - 2 * pad - 20) / 3, 64, 12,
          C_PANEL, cd_field == 1 ? 240 : 210);
    if (cd_field == 1)
        rstroke(x + pad + (w - 2 * pad - 20) / 3 + 10, y + 56, (w - 2 * pad - 20) / 3, 64, 12, ACC, 220);
    ftc(x + pad + (w - 2 * pad - 20) / 2 + 5, y + 64, "Month", C_DIM, &F_SM);
    two(b, cd_m);
    ftc(x + pad + (w - 2 * pad - 20) / 2 + 5, y + 86, b, C_TXT, &F_TITLE);

    rrect(x + pad + 2 * ((w - 2 * pad - 20) / 3 + 10), y + 56, (w - 2 * pad - 20) / 3, 64, 12,
          C_PANEL, cd_field == 2 ? 240 : 210);
    if (cd_field == 2)
        rstroke(x + pad + 2 * ((w - 2 * pad - 20) / 3 + 10), y + 56, (w - 2 * pad - 20) / 3, 64, 12, ACC, 220);
    ftc(x + w - pad - (w - 2 * pad - 20) / 6, y + 64, "Year", C_DIM, &F_SM);
    num_str((uint32_t)cd_y, c);
    ftc(x + w - pad - (w - 2 * pad - 20) / 6, y + 86, c, C_TXT, &F_TITLE);

    button(x + pad, y + 136, 100, 28, "-1", 0);
    button(x + pad + 110, y + 136, 100, 28, "+1", 1);

    rrect(x + pad, y + 184, w - 2 * pad, 120, 14, C_PANEL, 235);
    num_str((uint32_t)cd_left_days, a);
    scpy(line, a, 48); scat(line, " days");
    ftc(x + w / 2, y + 208, line, C_TXT, &F_TITLE);
    num_str((uint32_t)cd_left_hours, a);
    scpy(line, a, 48); scat(line, " hours left");
    ftc(x + w / 2, y + 250, line, ACC, &F_UIB);
    if (cd_left_days == 0 && cd_left_hours == 0)
        ftc(x + w / 2, y + 280, "Date reached or passed", C_DIM, &F_SM);
    (void)h;
}

static void countdown_bump(int dir) {
    if (cd_field == 0) {
        cd_d += dir;
        if (cd_d < 1) cd_d = cd_dim(cd_m, cd_y);
        if (cd_d > cd_dim(cd_m, cd_y)) cd_d = 1;
    } else if (cd_field == 1) {
        cd_m += dir;
        if (cd_m < 1) cd_m = 12;
        if (cd_m > 12) cd_m = 1;
        if (cd_d > cd_dim(cd_m, cd_y)) cd_d = cd_dim(cd_m, cd_y);
    } else {
        cd_y += dir;
        if (cd_y < 1970) cd_y = 1970;
        if (cd_y > 2090) cd_y = 2090;
        if (cd_d > cd_dim(cd_m, cd_y)) cd_d = cd_dim(cd_m, cd_y);
    }
    countdown_recalc();
}

static void countdown_mouse(int lx, int ly, int kind) {
    int pad = 18, w = 420, bw = (w - 2 * pad - 20) / 3;
    if (kind != 1) return;
    if (inr(lx, ly, pad, 56, bw, 64)) { cd_field = 0; return; }
    if (inr(lx, ly, pad + bw + 10, 56, bw, 64)) { cd_field = 1; return; }
    if (inr(lx, ly, pad + 2 * (bw + 10), 56, bw, 64)) { cd_field = 2; return; }
    if (inr(lx, ly, pad, 136, 100, 28)) { countdown_bump(-1); return; }
    if (inr(lx, ly, pad + 110, 136, 100, 28)) { countdown_bump(1); return; }
}

static void countdown_key(char c) {
    if (c == K_LEFT) { if (cd_field > 0) cd_field--; }
    else if (c == K_RIGHT) { if (cd_field < 2) cd_field++; }
    else if (c == K_UP || c == '+') countdown_bump(1);
    else if (c == K_DOWN || c == '-') countdown_bump(-1);
}

static void countdown_tick(void) {
    if ((ticks % 100u) == 0u) countdown_recalc();
}

/* ================================================================== EXT_B */
static const ExtApp EXT_B[10] = {
    { "Habits", "habits", "7-day habit tracker", 480, 420, 0, 0x34D399, 0x059669, "H",
      habits_open, habits_draw, habits_mouse, habits_key, habits_tick },
    { "Budget", "budget", "Expense tracker by category", 520, 440, 0, 0xF59E0B, 0xB45309, "$",
      budget_open, budget_draw, budget_mouse, budget_key, budget_tick },
    { "Journal", "journal", "Dated diary entries", 520, 460, 0, 0xA78BFA, 0x6D28D9, "J",
      journal_open, journal_draw, journal_mouse, journal_key, journal_tick },
    { "Kanban", "kanban", "To do / Doing / Done board", 700, 440, 0, 0x38BDF8, 0x0369A1, "K",
      kanban_open, kanban_draw, kanban_mouse, kanban_key, kanban_tick },
    { "Flashcards", "flashcards", "Study decks with flip cards", 480, 400, 0, 0xF472B6, 0xBE185D, "Aa",
      flashcards_open, flashcards_draw, flashcards_mouse, flashcards_key, flashcards_tick },
    { "Timetable", "timetable", "Weekly school timetable", 700, 420, 0, 0x22D3EE, 0x0E7490, "TT",
      timetable_open, timetable_draw, timetable_mouse, timetable_key, timetable_tick },
    { "Pw Gen", "pwgen", "Password generator + strength", 440, 400, 0, 0xFBBF24, 0xD97706, "#",
      pwgen_open, pwgen_draw, pwgen_mouse, pwgen_key, pwgen_tick },
    { "Grades", "grades", "Marks to percentage + grade", 480, 440, 0, 0x4ADE80, 0x15803D, "%",
      grades_open, grades_draw, grades_mouse, grades_key, grades_tick },
    { "Recipes", "recipes", "Six built-in recipe cards", 560, 460, 0, 0xFB7185, 0xE11D48, "R",
      recipes_open, recipes_draw, recipes_mouse, recipes_key, recipes_tick },
    { "Countdown", "countdown", "Days and hours to a date", 420, 380, 0, 0x818CF8, 0x4338CA, "CD",
      countdown_open, countdown_draw, countdown_mouse, countdown_key, countdown_tick },
};
