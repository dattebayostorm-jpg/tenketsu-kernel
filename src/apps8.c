/* Tenketsu OS — Contacts, Convert, Sci Calc, World Clock, Characters, Reader. */

/* ================================================================== contacts */
#define CONTACTS_MAX 24
#define CONTACTS_NAME 40
#define CONTACTS_PHONE 24
#define CONTACTS_EMAIL 40

static char contacts_name[CONTACTS_MAX][CONTACTS_NAME];
static char contacts_phone[CONTACTS_MAX][CONTACTS_PHONE];
static char contacts_email[CONTACTS_MAX][CONTACTS_EMAIL];
static int contacts_n;
static int contacts_sel;
static int contacts_scroll;
static int contacts_mode;       /* 0 view, 1 new, 2 edit */
static int contacts_field;      /* 0 name, 1 phone, 2 email */
static char contacts_en[CONTACTS_NAME];
static char contacts_ep[CONTACTS_PHONE];
static char contacts_ee[CONTACTS_EMAIL];
static int contacts_en_n, contacts_ep_n, contacts_ee_n;

static void contacts_clear_edit(void) {
    contacts_en[0] = contacts_ep[0] = contacts_ee[0] = 0;
    contacts_en_n = contacts_ep_n = contacts_ee_n = 0;
    contacts_field = 0;
}

static void contacts_save(void) {
    char buf[FMAX];
    int p = 0, i, k;
    buf[0] = 0;
    for (i = 0; i < contacts_n; i++) {
        k = 0;
        while (contacts_name[i][k] && p < FMAX - 4) buf[p++] = contacts_name[i][k++];
        if (p < FMAX - 2) buf[p++] = '|';
        k = 0;
        while (contacts_phone[i][k] && p < FMAX - 4) buf[p++] = contacts_phone[i][k++];
        if (p < FMAX - 2) buf[p++] = '|';
        k = 0;
        while (contacts_email[i][k] && p < FMAX - 3) buf[p++] = contacts_email[i][k++];
        if (p < FMAX - 2) buf[p++] = '\n';
        buf[p] = 0;
    }
    fs_write(fs_create("contacts.txt"), buf, (int)kstrlen(buf));
}

static void contacts_add_raw(const char *name, const char *phone, const char *email) {
    int n, k;
    if (contacts_n >= CONTACTS_MAX) return;
    n = contacts_n;
    k = 0; while (name[k] && k < CONTACTS_NAME - 1) { contacts_name[n][k] = name[k]; k++; } contacts_name[n][k] = 0;
    k = 0; while (phone[k] && k < CONTACTS_PHONE - 1) { contacts_phone[n][k] = phone[k]; k++; } contacts_phone[n][k] = 0;
    k = 0; while (email[k] && k < CONTACTS_EMAIL - 1) { contacts_email[n][k] = email[k]; k++; } contacts_email[n][k] = 0;
    contacts_n++;
}

static void contacts_load(void) {
    int fi, i, f, lp;
    const char *d;
    char line[120];
    char parts[3][CONTACTS_EMAIL];
    contacts_n = 0;
    fi = fs_find("contacts.txt");
    if (fi < 0) {
        contacts_add_raw("Ada Lovelace", "+44 20 7946 0018", "ada@analytical.eng");
        contacts_add_raw("Alan Turing", "+44 161 496 0101", "alan@bletchley.uk");
        contacts_save();
        return;
    }
    d = FS[fi].data;
    i = 0;
    while (d[i] && contacts_n < CONTACTS_MAX) {
        lp = 0;
        while (d[i] && d[i] != '\n' && lp < 118) line[lp++] = d[i++];
        line[lp] = 0;
        if (d[i] == '\n') i++;
        if (!line[0]) continue;
        parts[0][0] = parts[1][0] = parts[2][0] = 0;
        f = 0; lp = 0;
        {
            int k = 0;
            while (line[k] && f < 3) {
                if (line[k] == '|') {
                    parts[f][lp] = 0;
                    f++;
                    lp = 0;
                    k++;
                    continue;
                }
                if (lp < CONTACTS_EMAIL - 1) parts[f][lp++] = line[k];
                k++;
            }
            parts[f][lp] = 0;
        }
        contacts_add_raw(parts[0], parts[1], parts[2]);
    }
    if (contacts_n == 0) {
        contacts_add_raw("Ada Lovelace", "+44 20 7946 0018", "ada@analytical.eng");
        contacts_add_raw("Alan Turing", "+44 161 496 0101", "alan@bletchley.uk");
        contacts_save();
    }
}

static void contacts_open(void) {
    contacts_sel = 0;
    contacts_scroll = 0;
    contacts_mode = 0;
    contacts_clear_edit();
    contacts_load();
    if (contacts_sel >= contacts_n) contacts_sel = contacts_n ? 0 : -1;
}

static void contacts_draw_phone_icon(int x, int y, uint32_t c) {
    rrect(x, y, 12, 16, 3, c, 220);
    fill(x + 4, y + 12, 4, 2, 0x0E1424);
}

static void contacts_draw_mail_icon(int x, int y, uint32_t c) {
    rrect(x, y, 14, 10, 2, c, 220);
    tline(x + 1, y + 1, x + 7, y + 6, 1, 0x0E1424);
    tline(x + 13, y + 1, x + 7, y + 6, 1, 0x0E1424);
}

static void contacts_draw(int x, int y, int w, int h) {
    int pad = 16;
    int list_w = 200;
    int row_h = 34;
    int max_vis, i;
    int rx = x + pad + list_w + 12;
    int rw = w - list_w - pad * 2 - 12;
    char letter[2];

    rrect(x + pad, y + 10, list_w, h - 70, 12, C_PANEL, 230);
    ftext(x + pad + 12, y + 18, "Contacts", C_TXT, &F_UIB);

    max_vis = (h - 70 - 36) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (contacts_scroll > contacts_n - max_vis) {
        contacts_scroll = contacts_n - max_vis;
        if (contacts_scroll < 0) contacts_scroll = 0;
    }

    for (i = contacts_scroll; i < contacts_n && i < contacts_scroll + max_vis; i++) {
        int ry = y + 44 + (i - contacts_scroll) * row_h;
        if (i == contacts_sel) rrect(x + pad + 6, ry, list_w - 12, row_h - 4, 8, ACC, 70);
        ftext(x + pad + 14, ry + 8, contacts_name[i], C_TXT, &F_SM);
    }
    if (contacts_n == 0)
        ftext(x + pad + 14, y + 56, "No contacts", C_DIM, &F_SM);

    button(x + pad, y + h - 44, 64, 28, "+ New", 1);
    button(x + pad + 72, y + h - 44, 56, 28, "Edit", 0);
    button(x + pad + 136, y + h - 44, 64, 28, "Delete", 2);

    rrect(rx, y + 10, rw, h - 26, 12, C_PANEL, 230);

    if (contacts_mode) {
        const char *title = contacts_mode == 1 ? "New contact" : "Edit contact";
        ftext(rx + 16, y + 22, title, C_TXT, &F_TITLE);
        ftext(rx + 16, y + 58, "Name", C_DIM, &F_SM);
        rrect(rx + 16, y + 76, rw - 32, 32, 8, contacts_field == 0 ? ACC : 0x0E1424, contacts_field == 0 ? 40 : 180);
        if (contacts_field == 0) rstroke(rx + 16, y + 76, rw - 32, 32, 8, ACC, 200);
        ftext(rx + 26, y + 84, contacts_en[0] ? contacts_en : "Full name", contacts_en[0] ? C_TXT : C_FAINT, &F_UI);

        ftext(rx + 16, y + 120, "Phone", C_DIM, &F_SM);
        rrect(rx + 16, y + 138, rw - 32, 32, 8, contacts_field == 1 ? ACC : 0x0E1424, contacts_field == 1 ? 40 : 180);
        if (contacts_field == 1) rstroke(rx + 16, y + 138, rw - 32, 32, 8, ACC, 200);
        ftext(rx + 26, y + 146, contacts_ep[0] ? contacts_ep : "Phone number", contacts_ep[0] ? C_TXT : C_FAINT, &F_UI);

        ftext(rx + 16, y + 182, "Email", C_DIM, &F_SM);
        rrect(rx + 16, y + 200, rw - 32, 32, 8, contacts_field == 2 ? ACC : 0x0E1424, contacts_field == 2 ? 40 : 180);
        if (contacts_field == 2) rstroke(rx + 16, y + 200, rw - 32, 32, 8, ACC, 200);
        ftext(rx + 26, y + 208, contacts_ee[0] ? contacts_ee : "Email address", contacts_ee[0] ? C_TXT : C_FAINT, &F_UI);

        button(rx + 16, y + h - 56, 80, 28, "Save", 1);
        button(rx + 104, y + h - 56, 80, 28, "Cancel", 0);
    } else if (contacts_sel >= 0 && contacts_sel < contacts_n) {
        letter[0] = contacts_name[contacts_sel][0] ? contacts_name[contacts_sel][0] : '?';
        if (letter[0] >= 'a' && letter[0] <= 'z') letter[0] = (char)(letter[0] - 32);
        letter[1] = 0;
        aadisc(rx + 40, y + 56, 28, ACC, 230);
        ftc(rx + 40, y + 56 - F_TITLE.h / 2, letter, 0x06121A, &F_TITLE);
        ftext(rx + 80, y + 40, contacts_name[contacts_sel], C_TXT, &F_TITLE);

        contacts_draw_phone_icon(rx + 80, y + 90, C_DIM);
        ftext(rx + 100, y + 88, contacts_phone[contacts_sel][0] ? contacts_phone[contacts_sel] : "—", C_TXT, &F_UI);
        contacts_draw_mail_icon(rx + 80, y + 122, C_DIM);
        ftext(rx + 100, y + 118, contacts_email[contacts_sel][0] ? contacts_email[contacts_sel] : "—", C_TXT, &F_UI);
    } else {
        ftc(rx + rw / 2, y + h / 2 - 20, "Select a contact", C_DIM, &F_UI);
    }
}

static void contacts_commit(void) {
    if (!contacts_en[0]) return;
    if (contacts_mode == 1) {
        contacts_add_raw(contacts_en, contacts_ep, contacts_ee);
        contacts_sel = contacts_n - 1;
    } else if (contacts_mode == 2 && contacts_sel >= 0 && contacts_sel < contacts_n) {
        scpy(contacts_name[contacts_sel], contacts_en, CONTACTS_NAME);
        scpy(contacts_phone[contacts_sel], contacts_ep, CONTACTS_PHONE);
        scpy(contacts_email[contacts_sel], contacts_ee, CONTACTS_EMAIL);
    }
    contacts_mode = 0;
    contacts_clear_edit();
    contacts_save();
}

static void contacts_delete(void) {
    int i;
    if (contacts_sel < 0 || contacts_sel >= contacts_n) return;
    for (i = contacts_sel; i < contacts_n - 1; i++) {
        scpy(contacts_name[i], contacts_name[i + 1], CONTACTS_NAME);
        scpy(contacts_phone[i], contacts_phone[i + 1], CONTACTS_PHONE);
        scpy(contacts_email[i], contacts_email[i + 1], CONTACTS_EMAIL);
    }
    contacts_n--;
    if (contacts_sel >= contacts_n) contacts_sel = contacts_n - 1;
    contacts_save();
}

static void contacts_mouse(int lx, int ly, int kind) {
    int pad = 16, list_w = 200, row_h = 34, max_vis, i;
    int rx = pad + list_w + 12;
    int rw = 520 - list_w - pad * 2 - 12;
    int h = 440;
    if (kind != 1) return;

    if (inr(lx, ly, pad, h - 44, 64, 28)) {
        contacts_mode = 1;
        contacts_clear_edit();
        return;
    }
    if (inr(lx, ly, pad + 72, h - 44, 56, 28)) {
        if (contacts_sel >= 0 && contacts_sel < contacts_n) {
            contacts_mode = 2;
            scpy(contacts_en, contacts_name[contacts_sel], CONTACTS_NAME);
            scpy(contacts_ep, contacts_phone[contacts_sel], CONTACTS_PHONE);
            scpy(contacts_ee, contacts_email[contacts_sel], CONTACTS_EMAIL);
            contacts_en_n = (int)kstrlen(contacts_en);
            contacts_ep_n = (int)kstrlen(contacts_ep);
            contacts_ee_n = (int)kstrlen(contacts_ee);
            contacts_field = 0;
        }
        return;
    }
    if (inr(lx, ly, pad + 136, h - 44, 64, 28)) {
        contacts_mode = 0;
        contacts_delete();
        return;
    }

    max_vis = (h - 70 - 36) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (!contacts_mode) {
        for (i = contacts_scroll; i < contacts_n && i < contacts_scroll + max_vis; i++) {
            int ry = 44 + (i - contacts_scroll) * row_h;
            if (inr(lx, ly, pad + 6, ry, list_w - 12, row_h - 4)) {
                contacts_sel = i;
                return;
            }
        }
    }

    if (contacts_mode) {
        if (inr(lx, ly, rx + 16, 76, rw - 32, 32)) { contacts_field = 0; return; }
        if (inr(lx, ly, rx + 16, 138, rw - 32, 32)) { contacts_field = 1; return; }
        if (inr(lx, ly, rx + 16, 200, rw - 32, 32)) { contacts_field = 2; return; }
        if (inr(lx, ly, rx + 16, h - 56, 80, 28)) { contacts_commit(); return; }
        if (inr(lx, ly, rx + 104, h - 56, 80, 28)) {
            contacts_mode = 0;
            contacts_clear_edit();
            return;
        }
    }
}

static void contacts_key(char c) {
    char *buf;
    int *n;
    int max;
    int max_vis;

    if (c == K_UP) {
        if (contacts_sel > 0) {
            contacts_sel--;
            if (contacts_sel < contacts_scroll) contacts_scroll = contacts_sel;
        }
        return;
    }
    if (c == K_DOWN) {
        if (contacts_sel + 1 < contacts_n) {
            contacts_sel++;
            max_vis = (440 - 70 - 36) / 34;
            if (max_vis < 1) max_vis = 1;
            if (contacts_sel >= contacts_scroll + max_vis)
                contacts_scroll = contacts_sel - max_vis + 1;
        }
        return;
    }

    if (!contacts_mode) return;
    if (contacts_field == 0) { buf = contacts_en; n = &contacts_en_n; max = CONTACTS_NAME; }
    else if (contacts_field == 1) { buf = contacts_ep; n = &contacts_ep_n; max = CONTACTS_PHONE; }
    else { buf = contacts_ee; n = &contacts_ee_n; max = CONTACTS_EMAIL; }

    if (c == '\n') { contacts_commit(); return; }
    if (c == 27) { contacts_mode = 0; contacts_clear_edit(); return; }
    if (c == '\b') {
        if (*n > 0) { (*n)--; buf[*n] = 0; }
        return;
    }
    if (c >= 32 && c < 127 && *n < max - 1) {
        buf[*n] = c;
        (*n)++;
        buf[*n] = 0;
    }
}

static void contacts_tick(void) { }

/* ================================================================== convert */
static int convert_tab;          /* 0 Length 1 Weight 2 Temp 3 Data */
static int convert_from_u;
static int convert_to_u;
static int convert_val;          /* fixed *1000 */
static int convert_dot;          /* 0 none, else digits after decimal entered + 1 */
static int convert_fresh;

static const char *const convert_tabs[4] = { "Length", "Weight", "Temp", "Data" };

static const char *const convert_len_u[6] = { "mm", "cm", "m", "km", "in", "ft" };
/* factor: micrometers per unit */
static const int convert_len_f[6] = { 1000, 10000, 1000000, 1000000000, 25400, 304800 };

static const char *const convert_wt_u[5] = { "mg", "g", "kg", "oz", "lb" };
/* factor: micrograms per unit */
static const int convert_wt_f[5] = { 1000, 1000000, 1000000000, 28349523, 453592370 };

static const char *const convert_tmp_u[3] = { "C", "F", "K" };

static const char *const convert_dat_u[4] = { "B", "KB", "MB", "GB" };
/* factor relative to bytes; GB handled carefully */
static const int convert_dat_f[4] = { 1, 1024, 1048576, 1073741824 };

static int convert_nunits(void) {
    if (convert_tab == 0) return 6;
    if (convert_tab == 1) return 5;
    if (convert_tab == 2) return 3;
    return 4;
}

static const char *convert_uname(int i) {
    if (convert_tab == 0) return convert_len_u[i];
    if (convert_tab == 1) return convert_wt_u[i];
    if (convert_tab == 2) return convert_tmp_u[i];
    return convert_dat_u[i];
}

static void convert_open(void) {
    convert_tab = 0;
    convert_from_u = 2; /* m */
    convert_to_u = 0;   /* mm */
    convert_val = 1000; /* 1.000 */
    convert_dot = 0;
    convert_fresh = 1;
}

/* format fixed*1000 with up to 2 decimals */
static void convert_fmt(int v, char *out) {
    int neg = 0, ip, frac, c = 0;
    char tmp[16];
    int n = 0;
    if (v < 0) { neg = 1; v = -v; }
    ip = v / 1000;
    frac = v % 1000;
    frac = (frac + 5) / 10; /* 0..100, hundredths */
    if (frac >= 100) { ip++; frac = 0; }
    if (!ip) tmp[n++] = '0';
    while (ip > 0 && n < 14) { tmp[n++] = (char)('0' + ip % 10); ip /= 10; }
    if (neg) out[c++] = '-';
    while (n) out[c++] = tmp[--n];
    if (frac) {
        out[c++] = '.';
        out[c++] = (char)('0' + (frac / 10) % 10);
        if (frac % 10) out[c++] = (char)('0' + frac % 10);
    }
    out[c] = 0;
}

static int convert_temp_to_c(int v, int u) {
    if (u == 0) return v;
    if (u == 1) return ((v - 32000) * 5) / 9;
    return v - 273150;
}

static int convert_temp_from_c(int c, int u) {
    if (u == 0) return c;
    if (u == 1) return (c * 9) / 5 + 32000;
    return c + 273150;
}

/* result = val * ff / tf with 32-bit-safe scaling */
static int convert_scale(int val, int ff, int tf) {
    int a = ff, b = tf;
    if (!b) return 0;
    while (a && b && ((a % 10) == 0) && ((b % 10) == 0)) { a /= 10; b /= 10; }
    while (a > 100000 && b > 10) { a /= 10; b /= 10; }
    while (b > 100000 && a > 10) { a /= 10; b /= 10; }
    if (!b) return 0;
    if (val > 1000000 || a > 10000)
        return (val / 100) * a / b * 100;
    return val * a / b;
}

static int convert_do(void) {
    int nu = convert_nunits();
    int fu = convert_from_u, tu = convert_to_u;
    int ff, tf;
    if (fu < 0 || fu >= nu) fu = 0;
    if (tu < 0 || tu >= nu) tu = 0;

    if (convert_tab == 2)
        return convert_temp_from_c(convert_temp_to_c(convert_val, fu), tu);

    if (convert_tab == 0) { ff = convert_len_f[fu]; tf = convert_len_f[tu]; }
    else if (convert_tab == 1) { ff = convert_wt_f[fu]; tf = convert_wt_f[tu]; }
    else { ff = convert_dat_f[fu]; tf = convert_dat_f[tu]; }
    return convert_scale(convert_val, ff, tf);
}

static void convert_press_digit(int d) {
    if (convert_fresh) { convert_val = 0; convert_dot = 0; convert_fresh = 0; }
    if (!convert_dot) {
        if (convert_val < 999999000)
            convert_val = convert_val * 10 + d * 1000;
    } else if (convert_dot <= 3) {
        int p = 1000;
        int i;
        for (i = 1; i < convert_dot; i++) p /= 10;
        convert_val += d * (p / 10);
        convert_dot++;
    }
}

static void convert_draw(int x, int y, int w, int h) {
    int pad = 14;
    int i, tw, bx, by, bw, bh;
    int res;
    char a[24], b[24];
    const char *const keys[12] = { "7", "8", "9", "4", "5", "6", "1", "2", "3", "C", "0", "." };

    (void)h;
    /* tabs */
    tw = (w - 2 * pad - 3 * 6) / 4;
    for (i = 0; i < 4; i++) {
        int tx = x + pad + i * (tw + 6);
        rrect(tx, y + 12, tw, 30, 8, convert_tab == i ? ACC : C_PANEL, convert_tab == i ? 200 : 230);
        ftc(tx + tw / 2, y + 18, convert_tabs[i], convert_tab == i ? 0x06121A : C_TXT, &F_SM);
    }

    /* from card */
    rrect(x + pad, y + 56, w - 2 * pad, 70, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 64, "From", C_DIM, &F_SM);
    convert_fmt(convert_val, a);
    ftext(x + pad + 14, y + 84, a, C_TXT, &F_TITLE);
    rrect(x + w - pad - 72, y + 76, 58, 28, 8, 0x0E1424, 200);
    ftc(x + w - pad - 43, y + 82, convert_uname(convert_from_u), ACC, &F_UIB);

    /* to card */
    res = convert_do();
    convert_fmt(res, b);
    rrect(x + pad, y + 136, w - 2 * pad, 70, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 144, "To", C_DIM, &F_SM);
    ftext(x + pad + 14, y + 164, b, C_TXT, &F_TITLE);
    rrect(x + w - pad - 72, y + 156, 58, 28, 8, 0x0E1424, 200);
    ftc(x + w - pad - 43, y + 162, convert_uname(convert_to_u), ACC, &F_UIB);

    /* keypad */
    bw = (w - 2 * pad - 2 * 8) / 3;
    bh = 36;
    for (i = 0; i < 12; i++) {
        bx = x + pad + (i % 3) * (bw + 8);
        by = y + 220 + (i / 3) * (bh + 8);
        rrect(bx, by, bw, bh, 10, (i == 9) ? 0x475569 : 0x1E293B, inr(mx, my, bx, by, bw, bh) ? 255 : 220);
        ftc(bx + bw / 2, by + (bh - F_UIB.h) / 2, keys[i], C_TXT, &F_UIB);
    }
}

static void convert_mouse(int lx, int ly, int kind) {
    int pad = 14, w = 440, i, tw, bw, bh, bx, by;
    if (kind != 1) return;

    tw = (w - 2 * pad - 3 * 6) / 4;
    for (i = 0; i < 4; i++) {
        if (inr(lx, ly, pad + i * (tw + 6), 12, tw, 30)) {
            convert_tab = i;
            convert_from_u = 0;
            convert_to_u = convert_nunits() > 1 ? 1 : 0;
            convert_val = 1000;
            convert_dot = 0;
            convert_fresh = 1;
            return;
        }
    }

    if (inr(lx, ly, w - pad - 72, 76, 58, 28)) {
        convert_from_u = (convert_from_u + 1) % convert_nunits();
        return;
    }
    if (inr(lx, ly, w - pad - 72, 156, 58, 28)) {
        convert_to_u = (convert_to_u + 1) % convert_nunits();
        return;
    }

    bw = (w - 2 * pad - 2 * 8) / 3;
    bh = 36;
    for (i = 0; i < 12; i++) {
        bx = pad + (i % 3) * (bw + 8);
        by = 220 + (i / 3) * (bh + 8);
        if (!inr(lx, ly, bx, by, bw, bh)) continue;
        if (i == 9) { /* C */
            convert_val = 0;
            convert_dot = 0;
            convert_fresh = 1;
        } else if (i == 11) { /* . */
            if (convert_fresh) { convert_val = 0; convert_fresh = 0; }
            if (!convert_dot) convert_dot = 1;
        } else {
            static const int map[12] = { 7, 8, 9, 4, 5, 6, 1, 2, 3, -1, 0, -2 };
            if (map[i] >= 0) convert_press_digit(map[i]);
        }
        return;
    }
}

static void convert_key(char c) {
    if (c >= '0' && c <= '9') convert_press_digit(c - '0');
    else if (c == '.') {
        if (convert_fresh) { convert_val = 0; convert_fresh = 0; }
        if (!convert_dot) convert_dot = 1;
    } else if (c == 'c' || c == 'C' || c == 27) {
        convert_val = 0; convert_dot = 0; convert_fresh = 1;
    } else if (c == '\b') {
        if (!convert_fresh) {
            convert_val = (convert_val / 10000) * 1000;
            convert_dot = 0;
            if (!convert_val) convert_fresh = 1;
        }
    } else if (c == K_LEFT || c == K_RIGHT) {
        if (c == K_LEFT) convert_from_u = (convert_from_u + 1) % convert_nunits();
        else convert_to_u = (convert_to_u + 1) % convert_nunits();
    }
}

static void convert_tick(void) { }

/* ================================================================== calcsci */
#define SCIS 10000
#define SCI_HIST 3

static int sci_acc, sci_val, sci_mem;
static char sci_op;
static int sci_fresh, sci_err, sci_dot;
static char sci_expr[40];
static int sci_hist[SCI_HIST];
static int sci_hist_n;

static void sci_fmt(int v, char *o) {
    int neg = 0, ip, fr, c = 0, n = 0, e, k;
    char b[16], f[5];
    unsigned u;
    if (v < 0) { neg = 1; v = -v; }
    u = (unsigned)v;
    ip = (int)(u / (unsigned)SCIS);
    fr = (int)(u % (unsigned)SCIS);
    if (!ip) b[n++] = '0';
    while (ip > 0 && n < 14) { b[n++] = (char)('0' + ip % 10); ip /= 10; }
    if (neg) o[c++] = '-';
    while (n) o[c++] = b[--n];
    if (fr) {
        o[c++] = '.';
        for (k = 3; k >= 0; k--) { f[k] = (char)('0' + fr % 10); fr /= 10; }
        e = 3;
        while (e >= 0 && f[e] == '0') e--;
        for (k = 0; k <= e; k++) o[c++] = f[k];
    }
    o[c] = 0;
}

static int sci_isqrt(int n) {
    int x, y;
    if (n <= 0) return 0;
    x = n;
    y = (x + 1) / 2;
    while (y < x) {
        x = y;
        y = (x + n / x) / 2;
    }
    return x;
}

static int sci_mul(int a, int b) {
    int a_i = a / SCIS, a_f = a % SCIS;
    int b_i = b / SCIS, b_f = b % SCIS;
    int r;
    if (a_i > 20000 || a_i < -20000 || b_i > 20000 || b_i < -20000) {
        sci_err = 1;
        return 0;
    }
    r = a_i * b_i * SCIS + a_i * b_f + a_f * b_i + (a_f * b_f) / SCIS;
    return r;
}

/* fixed / fixed -> fixed  (== a * SCIS / b) without 64-bit ops */
static int sci_div(int a, int b) {
    int neg = 0, aa, bb, q, rem, frac, scale, d;
    if (!b) { sci_err = 1; return 0; }
    aa = a; bb = b;
    if (aa < 0) { neg = 1 - neg; aa = -aa; }
    if (bb < 0) { neg = 1 - neg; bb = -bb; }
    q = aa / bb;
    rem = aa % bb;
    frac = 0;
    scale = SCIS;
    while (scale > 1) {
        rem *= 10;
        d = rem / bb;
        rem %= bb;
        scale /= 10;
        frac = frac * 10 + d;
    }
    q = q * SCIS + frac;
    return neg ? -q : q;
}

static int sci_do(int a, int b, char op) {
    if (op == '+') return a + b;
    if (op == '-') return a - b;
    if (op == '*') return sci_mul(a, b);
    if (op == '/') return sci_div(a, b);
    return b;
}

static void sci_push_hist(int v) {
    int i;
    if (sci_hist_n < SCI_HIST) {
        sci_hist[sci_hist_n++] = v;
    } else {
        for (i = 0; i < SCI_HIST - 1; i++) sci_hist[i] = sci_hist[i + 1];
        sci_hist[SCI_HIST - 1] = v;
    }
}

static void sci_open(void) {
    sci_acc = sci_val = sci_mem = 0;
    sci_op = 0;
    sci_fresh = 1;
    sci_err = 0;
    sci_dot = 0;
    sci_expr[0] = 0;
    sci_hist_n = 0;
}

static void sci_press(const char *k) {
    char c = k[0];
    int d, p, i;
    if (sci_err && c != 'C' && !(k[0] == 'M' && k[1] == 'C')) return;

    if (c >= '0' && c <= '9') {
        if (sci_fresh) { sci_val = 0; sci_dot = 0; sci_fresh = 0; }
        d = c - '0';
        if (!sci_dot) {
            if (sci_val <= 20000000 && sci_val >= -20000000)
                sci_val = sci_val * 10 + (sci_val < 0 ? -d : d) * SCIS;
        } else if (sci_dot < 5) {
            p = SCIS;
            for (i = 0; i < sci_dot; i++) p /= 10;
            sci_val += (sci_val < 0 ? -d : d) * p;
            sci_dot++;
        }
        return;
    }
    if (c == '.') {
        if (sci_fresh) { sci_val = 0; sci_fresh = 0; }
        if (!sci_dot) sci_dot = 1;
        return;
    }
    if (c == 'C') { sci_open(); return; }
    if (k[0] == '+' && k[1] == '/') { sci_val = -sci_val; return; }
    if (c == '%') { sci_val /= 100; return; }

    if (k[0] == 'x' && k[1] == '^') {
        sci_val = sci_mul(sci_val, sci_val);
        sci_fresh = 1;
        sci_push_hist(sci_val);
        return;
    }
    if (k[0] == 's' && k[1] == 'q') {
        if (sci_val < 0) { sci_err = 1; return; }
        sci_val = sci_isqrt(sci_val) * 100;
        sci_fresh = 1;
        sci_push_hist(sci_val);
        return;
    }
    if (k[0] == 'M') {
        if (k[1] == '+') { sci_mem += sci_val; return; }
        if (k[1] == 'R') { sci_val = sci_mem; sci_fresh = 1; return; }
        if (k[1] == 'C') { sci_mem = 0; return; }
    }
    if (c == '=') {
        if (sci_op) {
            char aa[24], bb[24];
            sci_fmt(sci_acc, aa);
            sci_fmt(sci_val, bb);
            scpy(sci_expr, aa, 40);
            { char o[4] = { ' ', sci_op, ' ', 0 }; scat(sci_expr, o); }
            scat(sci_expr, bb);
            scat(sci_expr, " =");
            sci_val = sci_do(sci_acc, sci_val, sci_op);
            sci_op = 0;
            sci_push_hist(sci_val);
        }
        sci_fresh = 1;
        return;
    }
    if (c == '+' || c == '-' || c == '*' || c == '/') {
        if (sci_op && !sci_fresh) sci_val = sci_do(sci_acc, sci_val, sci_op);
        sci_acc = sci_val;
        sci_op = c;
        sci_fresh = 1;
        {
            char aa[24];
            sci_fmt(sci_acc, aa);
            scpy(sci_expr, aa, 40);
            { char o[3] = { ' ', c, 0 }; scat(sci_expr, o); }
        }
    }
}

static void sci_inv(void) {
    int q;
    if (sci_err) return;
    if (!sci_val) { sci_err = 1; return; }
    /* 1.0 / x  =>  sci_div(SCIS, sci_val) */
    q = sci_div(SCIS, sci_val);
    if (sci_err) return;
    sci_val = q;
    sci_fresh = 1;
    sci_push_hist(sci_val);
}

static const char *const SCIKEYS[25] = {
    "MC", "MR", "M+", "C",
    "x^2", "sqrt", "1/x", "%",
    "7", "8", "9", "/",
    "4", "5", "6", "*",
    "1", "2", "3", "-",
    "+/-", "0", ".", "+",
    "="
};

static void sci_press_key(const char *k) {
    if (k[0] == '1' && k[1] == '/') { sci_inv(); return; }
    sci_press(k);
}

static void calcsci_open(void) { sci_open(); }

static void calcsci_draw(int x, int y, int w, int h) {
    int i, bw, bh, bx, by, cols = 4;
    char v[32], hs[24];
    int hist_y;
    int gap = 6;
    int top = 126, avail;

    rrect(x + 12, y + 8, w - 24, 108, 14, 0x070A12, 170);

    hist_y = y + 12;
    for (i = 0; i < sci_hist_n; i++) {
        sci_fmt(sci_hist[i], hs);
        ftr(x + w - 26, hist_y + i * 14, hs, C_FAINT, &F_SM);
    }

    ftr(x + w - 26, y + 54, sci_expr, C_DIM, &F_SM);
    if (sci_err) scpy(v, "Error", 32);
    else sci_fmt(sci_val, v);
    ftr(x + w - 26, y + 74, v, C_TXT, &F_TITLE);
    if (sci_mem) ftext(x + 22, y + 96, "M", ACC, &F_SM);

    bw = (w - 24 - 3 * gap) / cols;
    avail = h - top - 8;
    bh = (avail - 6 * gap) / 7;
    if (bh < 24) bh = 24;

    for (i = 0; i < 24; i++) {
        int r = i / cols, c = i % cols;
        uint32_t col;
        const char *lab = SCIKEYS[i];
        bx = x + 12 + c * (bw + gap);
        by = y + top + r * (bh + gap);
        col = (c == 3) ? 0xF59E0B : (r < 2) ? 0x475569 : 0x1E293B;
        rrect(bx, by, bw, bh, 12, col, inr(mx, my, bx, by, bw, bh) ? 255 : 225);
        if (lab[0] == '*') lab = "x";
        ftc(bx + bw / 2, by + (bh - F_UIB.h) / 2, lab, 0xFFFFFF, &F_UIB);
    }
    /* full-width equals */
    bx = x + 12;
    by = y + top + 6 * (bh + gap);
    rrect(bx, by, w - 24, bh, 12, ACC, inr(mx, my, bx, by, w - 24, bh) ? 255 : 230);
    ftc(bx + (w - 24) / 2, by + (bh - F_UIB.h) / 2, "=", 0x06121A, &F_UIB);
}

static void calcsci_mouse(int lx, int ly, int kind) {
    int w = 360, h = 500, cols = 4;
    int bw, bh, i, bx, by, gap = 6, top = 126, avail;
    if (kind != 1) return;
    bw = (w - 24 - 3 * gap) / cols;
    avail = h - top - 8;
    bh = (avail - 6 * gap) / 7;
    if (bh < 24) bh = 24;
    by = top + 6 * (bh + gap);
    if (inr(lx, ly, 12, by, w - 24, bh)) { sci_press("="); return; }
    for (i = 0; i < 24; i++) {
        bx = 12 + (i % cols) * (bw + gap);
        by = top + (i / cols) * (bh + gap);
        if (inr(lx, ly, bx, by, bw, bh)) {
            sci_press_key(SCIKEYS[i]);
            return;
        }
    }
}

static void calcsci_key(char c) {
    char k[2] = { c, 0 };
    if ((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' || c == '%')
        sci_press(k);
    else if (c == '\n' || c == '=') sci_press("=");
    else if (c == 'c' || c == 'C' || c == 27) sci_press("C");
    else if (c == '\b') {
        if (!sci_fresh) {
            sci_val = (sci_val / 10 / SCIS) * SCIS;
            if (!sci_val) sci_fresh = 1;
        }
    }
}

static void calcsci_tick(void) { }

/* ================================================================== worldclock */
static const int wc_sin[60] = {
    0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,
    1024,1018,1002,974,935,887,828,761,685,602,512,416,316,213,107,
    0,-107,-213,-316,-416,-512,-602,-685,-761,-828,-887,-935,-974,-1002,-1018,
    -1024,-1018,-1002,-974,-935,-887,-828,-761,-685,-602,-512,-416,-316,-213,-107
};

/* minute offsets from UTC; RTC treated as local — cities relative to New Delhi (IST +330) */
static const char *const wc_city[6] = {
    "New Delhi", "London", "New York", "Tokyo", "Sydney", "Dubai"
};
static const int wc_utc_min[6] = { 330, 0, -300, 540, 600, 240 };
static const int wc_local_utc = 330; /* assume local is IST */

static int wc_cos(int i) { return wc_sin[(i + 15) % 60]; }

static void worldclock_open(void) { }

static void wc_hand(int cx, int cy, int idx, int len, int thick, uint32_t col) {
    int x1 = cx + (wc_sin[idx] * len) / 1024;
    int y1 = cy - (wc_cos(idx) * len) / 1024;
    tline(cx, cy, x1, y1, thick, col);
}

static void wc_mini(int cx, int cy, int R, int hh, int mm, int ss) {
    int i, hidx, midx, sidx;
    aadisc(cx, cy, R + 2, 0x0E1424, 255);
    aadisc(cx, cy, R, 0x1C2438, 255);
    for (i = 0; i < 60; i += 5) {
        int xo = cx + (wc_sin[i] * (R - 2)) / 1024;
        int yo = cy - (wc_cos(i) * (R - 2)) / 1024;
        int xi = cx + (wc_sin[i] * (R - 7)) / 1024;
        int yi = cy - (wc_cos(i) * (R - 7)) / 1024;
        tline(xo, yo, xi, yi, 1, C_FAINT);
    }
    hidx = ((hh % 12) * 5 + mm / 12) % 60;
    midx = mm % 60;
    sidx = ss % 60;
    wc_hand(cx, cy, hidx, R * 50 / 100, 2, C_TXT);
    wc_hand(cx, cy, midx, R * 68 / 100, 2, C_DIM);
    wc_hand(cx, cy, sidx, R * 75 / 100, 1, ACC);
    aadisc(cx, cy, 3, ACC, 255);
}

static void wc_city_time(int off_min, int *hh, int *mm, int *ss) {
    int h, m, s, d, mo, yr;
    int total, daymin;
    rtc_read(&h, &m, &s, &d, &mo, &yr);
    (void)d; (void)mo; (void)yr;
    /* local -> utc -> city */
    total = h * 60 + m - wc_local_utc + off_min;
    daymin = total % (24 * 60);
    if (daymin < 0) daymin += 24 * 60;
    *hh = daymin / 60;
    *mm = daymin % 60;
    *ss = s;
}

static void worldclock_draw(int x, int y, int w, int h) {
    int pad = 14;
    int hh, mm, ss, d, mo, yr;
    int i, cw, ch, col, row;
    char buf[16];
    int cx, cy;

    rtc_read(&hh, &mm, &ss, &d, &mo, &yr);
    (void)d; (void)mo; (void)yr;

    rrect(x + pad, y + 8, w - 2 * pad, 64, 12, C_PANEL, 230);
    ftext(x + pad + 14, y + 16, "Local", C_DIM, &F_SM);
    buf[0] = (char)('0' + (hh / 10) % 10);
    buf[1] = (char)('0' + hh % 10);
    buf[2] = ':';
    buf[3] = (char)('0' + (mm / 10) % 10);
    buf[4] = (char)('0' + mm % 10);
    buf[5] = ':';
    buf[6] = (char)('0' + (ss / 10) % 10);
    buf[7] = (char)('0' + ss % 10);
    buf[8] = 0;
    ftext(x + pad + 14, y + 34, buf, C_TXT, &F_TITLE);

    cw = (w - 2 * pad - 8) / 2;
    ch = (h - 88 - 8) / 3;
    for (i = 0; i < 6; i++) {
        int chh, cmm, css;
        col = i % 2;
        row = i / 2;
        cx = x + pad + col * (cw + 8);
        cy = y + 82 + row * (ch + 4);
        rrect(cx, cy, cw, ch - 2, 12, C_PANEL, 230);
        wc_city_time(wc_utc_min[i], &chh, &cmm, &css);
        wc_mini(cx + 36, cy + ch / 2 - 2, 22, chh, cmm, css);
        ftext(cx + 70, cy + 12, wc_city[i], C_TXT, &F_UIB);
        buf[0] = (char)('0' + (chh / 10) % 10);
        buf[1] = (char)('0' + chh % 10);
        buf[2] = ':';
        buf[3] = (char)('0' + (cmm / 10) % 10);
        buf[4] = (char)('0' + cmm % 10);
        buf[5] = 0;
        ftext(cx + 70, cy + 36, buf, ACC, &F_MID);
    }
}

static void worldclock_mouse(int lx, int ly, int kind) { (void)lx; (void)ly; (void)kind; }
static void worldclock_key(char c) { (void)c; }
static void worldclock_tick(void) { }

/* ================================================================== emoji (Characters) */
#define EMOJI_N 42
#define EMOJI_BUF 64

static const char *const chars_items[EMOJI_N] = {
    ":)", ":(", ":D", ":P", ";)", ":|", ":/", ":O",
    "^_^", "o_o", "-_-", "x_x", ">:(", ":'(", "<3", "</3",
    "(y)", "(n)", "*_*", "$_$", "->", "<-", "=>", "<=",
    "<<", ">>", "!=", "==", "++", "--", "**", "//",
    "#", "@", "*", "~", "^", "|", "_", "+",
    "+-", "..."
};
/* a few box-drawing as extra shown in a strip — include in grid via string literals */
static const char *const chars_box[6] = {
    "+", "-", "|", "=", "[", "]"
};

static char chars_buf[EMOJI_BUF];
static int chars_len;

static void chars_open(void) {
    chars_buf[0] = 0;
    chars_len = 0;
}

static void chars_draw(int x, int y, int w, int h) {
    int pad = 14;
    int i, cols = 7, cw, ch, bx, by;
    int grid_top = 86;

    (void)h;
    rrect(x + pad, y + 10, w - 2 * pad - 80, 56, 12, C_PANEL, 230);
    ftext(x + pad + 12, y + 18, "Copied", C_DIM, &F_SM);
    ftext(x + pad + 12, y + 38, chars_buf[0] ? chars_buf : "(click a character)", chars_buf[0] ? C_TXT : C_FAINT, &F_UI);
    button(x + w - pad - 72, y + 24, 72, 28, "Clear", 0);

    ftext(x + pad, y + 72, "Faces & symbols", C_DIM, &F_SM);

    cw = (w - 2 * pad - (cols - 1) * 6) / cols;
    ch = 32;
    for (i = 0; i < EMOJI_N; i++) {
        bx = x + pad + (i % cols) * (cw + 6);
        by = y + grid_top + (i / cols) * (ch + 6);
        rrect(bx, by, cw, ch, 8, C_PANEL, inr(mx, my, bx, by, cw, ch) ? 255 : 220);
        ftc(bx + cw / 2, by + (ch - F_UI.h) / 2, chars_items[i], C_TXT, &F_UI);
    }

    {
        int by0 = y + grid_top + ((EMOJI_N + cols - 1) / cols) * (ch + 6) + 8;
        ftext(x + pad, by0, "Box / marks", C_DIM, &F_SM);
        for (i = 0; i < 6; i++) {
            bx = x + pad + i * (cw + 6);
            by = by0 + 20;
            rrect(bx, by, cw, ch, 8, C_PANEL, 220);
            ftc(bx + cw / 2, by + (ch - F_UI.h) / 2, chars_box[i], C_TXT, &F_UI);
        }
    }
}

static void chars_append(const char *s) {
    int i = 0;
    while (s[i] && chars_len < EMOJI_BUF - 1) {
        chars_buf[chars_len++] = s[i++];
    }
    chars_buf[chars_len] = 0;
}

static void chars_mouse(int lx, int ly, int kind) {
    int pad = 14, w = 480, cols = 7, cw, ch, i, bx, by;
    int grid_top = 86;
    if (kind != 1) return;

    if (inr(lx, ly, w - pad - 72, 24, 72, 28)) {
        chars_buf[0] = 0;
        chars_len = 0;
        return;
    }

    cw = (w - 2 * pad - (cols - 1) * 6) / cols;
    ch = 32;
    for (i = 0; i < EMOJI_N; i++) {
        bx = pad + (i % cols) * (cw + 6);
        by = grid_top + (i / cols) * (ch + 6);
        if (inr(lx, ly, bx, by, cw, ch)) {
            chars_append(chars_items[i]);
            return;
        }
    }
    {
        int by0 = grid_top + ((EMOJI_N + cols - 1) / cols) * (ch + 6) + 8;
        for (i = 0; i < 6; i++) {
            bx = pad + i * (cw + 6);
            by = by0 + 20;
            if (inr(lx, ly, bx, by, cw, ch)) {
                chars_append(chars_box[i]);
                return;
            }
        }
    }
}

static void chars_key(char c) {
    if (c == '\b' && chars_len > 0) {
        chars_len--;
        chars_buf[chars_len] = 0;
    } else if (c == 27) {
        chars_buf[0] = 0;
        chars_len = 0;
    }
}

static void chars_tick(void) { }

/* ================================================================== reader */
#define READER_MAXFILES 32
#define READER_COLS 80

static int reader_files[READER_MAXFILES];
static int reader_nf;
static int reader_sel;
static int reader_list_scroll;
static int reader_scroll;
static int reader_doc_h;

static int reader_ends(const char *s, const char *suf) {
    int n = (int)kstrlen(s), m = (int)kstrlen(suf), i;
    if (n < m) return 0;
    for (i = 0; i < m; i++) if (s[n - m + i] != suf[i]) return 0;
    return 1;
}

static int reader_ok_name(const char *name) {
    return reader_ends(name, ".txt") || reader_ends(name, ".doc") || reader_ends(name, ".md");
}

static void reader_rebuild(void) {
    int i;
    reader_nf = 0;
    for (i = 0; i < NFILE; i++) {
        if (FS[i].used && reader_ok_name(FS[i].name) && reader_nf < READER_MAXFILES)
            reader_files[reader_nf++] = i;
    }
    if (reader_sel >= reader_nf) reader_sel = reader_nf ? 0 : -1;
}

static void reader_open(void) {
    reader_sel = -1;
    reader_list_scroll = 0;
    reader_scroll = 0;
    reader_doc_h = 0;
    reader_rebuild();
    if (reader_nf) reader_sel = 0;
}

static void reader_draw_body(int x, int y, int w, int h, int fi) {
    const char *d;
    int i = 0, cy, lineh = F_UI.h + 6;
    int top = y + 4, bot = y + h - 6;
    int bullet;

    if (fi < 0 || !FS[fi].used) {
        ftc(x + w / 2, y + h / 2, "Select a document", C_DIM, &F_UI);
        return;
    }
    d = FS[fi].data;
    cy = y + 12 - reader_scroll;

    while (d[i]) {
        char line[READER_COLS];
        int lp = 0;
        const Font *font = &F_UI;
        uint32_t col = C_TXT;
        int indent = 0;
        int gap = 0;

        while (d[i] && d[i] != '\n' && lp < READER_COLS - 1) line[lp++] = d[i++];
        line[lp] = 0;
        if (d[i] == '\n') i++;

        if (!line[0]) {
            gap = 10;
            if (cy + gap >= top && cy < bot) { /* paragraph gap */ }
            cy += gap;
            continue;
        }

        bullet = 0;
        if (line[0] == '#' && line[1] == '#' && line[2] == ' ') {
            font = &F_UIB;
            scpy(line, line + 3, READER_COLS);
        } else if (line[0] == '#' && line[1] == ' ') {
            font = &F_TITLE;
            scpy(line, line + 2, READER_COLS);
        } else if (line[0] == '-' && line[1] == ' ') {
            bullet = 1;
            scpy(line, line + 2, READER_COLS);
            indent = 14;
        }

        lineh = font->h + 6;
        if (cy + lineh >= top && cy < bot) {
            if (bullet) {
                aadisc(x + 10, cy + font->h / 2, 3, ACC, 220);
                ftext(x + 10 + indent, cy, line, col, font);
            } else {
                ftext(x + 10 + indent, cy, line, col, font);
            }
        }
        cy += lineh;
    }
    reader_doc_h = cy + lineh + reader_scroll - (y + 12);
    if (reader_doc_h < h) reader_doc_h = h;

    if (reader_doc_h > h) {
        int th = h * h / reader_doc_h;
        int ty;
        if (th < 24) th = 24;
        ty = y + (h - th) * reader_scroll / (reader_doc_h - h > 0 ? reader_doc_h - h : 1);
        rrect(x + w - 8, ty, 5, th, 3, 0x94A3B8, 200);
    }
}

static void reader_draw(int x, int y, int w, int h) {
    int pad = 12;
    int list_w = 170;
    int row_h = 28;
    int max_vis, i;
    int rx = x + pad + list_w + 10;
    int rw = w - list_w - pad * 2 - 10;

    reader_rebuild();

    rrect(x + pad, y + 10, list_w, h - 20, 12, C_PANEL, 230);
    ftext(x + pad + 10, y + 18, "Documents", C_TXT, &F_UIB);

    max_vis = (h - 56) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (reader_list_scroll > reader_nf - max_vis) {
        reader_list_scroll = reader_nf - max_vis;
        if (reader_list_scroll < 0) reader_list_scroll = 0;
    }

    for (i = reader_list_scroll; i < reader_nf && i < reader_list_scroll + max_vis; i++) {
        int fi = reader_files[i];
        int ry = y + 46 + (i - reader_list_scroll) * row_h;
        if (i == reader_sel) rrect(x + pad + 6, ry, list_w - 12, row_h - 4, 8, ACC, 60);
        ftext(x + pad + 12, ry + 6, FS[fi].name, C_TXT, &F_SM);
    }
    if (reader_nf == 0)
        ftext(x + pad + 12, y + 56, "No .txt/.doc/.md", C_DIM, &F_SM);

    rrect(rx, y + 10, rw, h - 20, 12, C_PANEL, 230);
    if (reader_sel >= 0 && reader_sel < reader_nf)
        reader_draw_body(rx, y + 10, rw, h - 20, reader_files[reader_sel]);
    else
        reader_draw_body(rx, y + 10, rw, h - 20, -1);
}

static void reader_scroll_by(int d, int vh) {
    reader_scroll += d;
    if (reader_scroll > reader_doc_h - vh) reader_scroll = reader_doc_h - vh;
    if (reader_scroll < 0) reader_scroll = 0;
}

static void reader_mouse(int lx, int ly, int kind) {
    int pad = 12, list_w = 170, row_h = 28, max_vis, i;
    int h = 460;

    if (kind == 4) {
        reader_scroll_by(-40, h - 20);
        return;
    }
    if (kind != 1) return;

    max_vis = (h - 56) / row_h;
    if (max_vis < 1) max_vis = 1;
    for (i = reader_list_scroll; i < reader_nf && i < reader_list_scroll + max_vis; i++) {
        int ry = 46 + (i - reader_list_scroll) * row_h;
        if (inr(lx, ly, pad + 6, ry, list_w - 12, row_h - 4)) {
            reader_sel = i;
            reader_scroll = 0;
            return;
        }
    }
}

static void reader_key(char c) {
    int max_vis;
    if (c == K_UP) {
        if (reader_sel > 0) {
            reader_sel--;
            reader_scroll = 0;
            if (reader_sel < reader_list_scroll) reader_list_scroll = reader_sel;
        } else {
            reader_scroll_by(-24, 440);
        }
    } else if (c == K_DOWN) {
        if (reader_sel + 1 < reader_nf) {
            reader_sel++;
            reader_scroll = 0;
            max_vis = (460 - 56) / 28;
            if (max_vis < 1) max_vis = 1;
            if (reader_sel >= reader_list_scroll + max_vis)
                reader_list_scroll = reader_sel - max_vis + 1;
        } else {
            reader_scroll_by(24, 440);
        }
    } else if (c == K_LEFT) {
        reader_scroll_by(-80, 440);
    } else if (c == K_RIGHT) {
        reader_scroll_by(80, 440);
    }
}

static void reader_tick(void) { }
