/* Tenketsu OS — ExtE: Control Panel + first-run Setup wizard. */

/* ================================================================== shared helpers */
static void cpl_switch(int x, int y, int on) {
    rrect(x, y, 50, 26, 13, on ? ACC : 0x475569, 255);
    aadisc(on ? x + 37 : x + 13, y + 13, 10, 0xFFFFFF, 255);
}

static void cpl_bar(int x, int y, int w, int h, int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    rrect(x, y, w, h, h / 2, 0x0E1424, 230);
    if (pct > 0) rrect(x, y, pct * w / 100, h, h / 2, ACC, 255);
}

static int cpl_startup_find(int a) {
    int i;
    for (i = 0; i < n_startup && i < 8; i++)
        if (startup_apps[i] == a) return i;
    return -1;
}

static void cpl_startup_toggle(int a) {
    int idx = cpl_startup_find(a), j;
    if (idx >= 0) {
        for (j = idx; j < n_startup - 1; j++) startup_apps[j] = startup_apps[j + 1];
        if (n_startup > 0) n_startup--;
        return;
    }
    if (n_startup >= 8) return;
    startup_apps[n_startup++] = a;
}

/* ================================================================== Control Panel */
#define CPL_SW 168
#define CPL_NCAT 8

static int cpl_cat;
static int cpl_app_scroll;
static int cpl_cw, cpl_ch;

static const char *const CPL_CAT[CPL_NCAT] = {
    "System", "Display", "Network", "Storage",
    "Apps", "Privacy", "Power", "About"
};

static void cpl_open(void) {
    cpl_cat = 0;
    cpl_app_scroll = 0;
}

static void cpl_row_switch(int x, int y, int w, const char *lab, int on) {
    rrect(x, y, w, 40, 12, C_PANEL, 220);
    ftext(x + 14, y + 12, lab, C_TXT, &F_UI);
    cpl_switch(x + w - 64, y + 7, on);
}

static void cpl_draw_system(int x, int y, int w, int h) {
    char b[48], t[16];
    uint32_t used_kb, tot_kb, up;
    int pct;
    (void)h;

    rrect(x, y, w, 120, 14, C_PANEL, 230);
    blit(&IMG_LOGO40, x + 18, y + 24, 255);
    ftext(x + 72, y + 22, "Tenketsu OS 0.3 Aurora", C_TXT, &F_TITLE);
    ftext(x + 72, y + 54, "From-scratch x86 operating system", C_DIM, &F_SM);
    scpy(b, cpu_name, 40);
    ftext(x + 72, y + 76, b, C_TXT, &F_UI);

    used_kb = (heap - heap_start) / 1024u;
    tot_kb = mem_total_kb ? mem_total_kb : 1u;
    pct = (int)(used_kb * 100u / tot_kb);
    if (pct > 100) pct = 100;

    rrect(x, y + 136, w, 88, 14, C_PANEL, 230);
    ftext(x + 16, y + 148, "Memory", C_DIM, &F_SM);
    num_str(used_kb, b); scat(b, " KB used  /  ");
    num_str(tot_kb / 1024u, t); scat(b, t); scat(b, " MB total");
    ftext(x + 16, y + 168, b, C_TXT, &F_UIB);
    cpl_bar(x + 16, y + 196, w - 32, 10, pct);

    rrect(x, y + 240, (w - 12) / 2, 72, 14, C_PANEL, 230);
    ftext(x + 16, y + 252, "Display", C_DIM, &F_SM);
    num_str((uint32_t)FW, b); scat(b, " x ");
    num_str((uint32_t)FH, t); scat(b, t);
    ftext(x + 16, y + 274, b, C_TXT, &F_UIB);

    rrect(x + (w - 12) / 2 + 12, y + 240, (w - 12) / 2, 72, 14, C_PANEL, 230);
    ftext(x + (w - 12) / 2 + 28, y + 252, "FPS", C_DIM, &F_SM);
    num_str(fps, b); scat(b, " frames / s");
    ftext(x + (w - 12) / 2 + 28, y + 274, b, C_TXT, &F_UIB);

    up = ticks / 100u;
    rrect(x, y + 328, w, 56, 14, C_PANEL, 230);
    ftext(x + 16, y + 340, "Uptime", C_DIM, &F_SM);
    num_str(up / 60u, b); scat(b, " min  ");
    num_str(up % 60u, t); scat(b, t); scat(b, " s");
    ftext(x + 16, y + 360, b, C_TXT, &F_UIB);
}

static void cpl_draw_display(int x, int y, int w, int h) {
    int i, tw = 120, th = 90, gap = 8, nshow, wy;
    (void)h;

    rrect(x, y, w, 44, 12, C_PANEL, 230);
    ftext(x + 14, y + 6, "Display & Personalisation", C_TXT, &F_UIB);
    ftext(x + 14, y + 24, "Wallpaper, accent and comfort options", C_DIM, &F_SM);

    ftext(x, y + 56, "Wallpaper", C_DIM, &F_SM);
    nshow = nwall;
    if (nshow > 4) nshow = 4;
    for (i = 0; i < nshow; i++) {
        int cx = x + i * (tw + gap);
        int cy = y + 74;
        if (!WALL_THUMB[i]) continue;
        blit(WALL_THUMB[i], cx, cy, 255);
        rstroke(cx - 2, cy - 2, tw + 4, th + 4, 8, i == wall_idx ? ACC : 0xFFFFFF, i == wall_idx ? 255 : 40);
        ftc(cx + tw / 2, cy + th + 2, WALL_NAME[i], i == wall_idx ? C_TXT : C_DIM, &F_SM);
    }
    if (nwall > 4 && WALL_THUMB[4]) {
        int cx = x + 4 * (tw + gap);
        if (cx + tw <= x + w) {
            blit(WALL_THUMB[4], cx, y + 74, 255);
            rstroke(cx - 2, y + 72, tw + 4, th + 4, 8, wall_idx == 4 ? ACC : 0xFFFFFF, wall_idx == 4 ? 255 : 40);
        }
    }

    wy = y + 74 + th + 22;
    ftext(x, wy, "Accent colour", C_DIM, &F_SM);
    for (i = 0; i < 6; i++) {
        int cx = x + 18 + i * 40, cy = wy + 26;
        aadisc(cx, cy, 13, ACCENTS[i], 255);
        if (ACC == ACCENTS[i]) rstroke(cx - 17, cy - 17, 34, 34, 17, 0xFFFFFF, 220);
    }
    button(x + w - 150, wy + 12, 150, 28, "Match wallpaper", 0);

    cpl_row_switch(x, wy + 52, w, "Night light", night_light);
    cpl_row_switch(x, wy + 96, w, "Automatic after 7 pm", night_auto);
    cpl_row_switch(x, wy + 140, w, "Large pointer", cursor_big);
    cpl_row_switch(x, wy + 184, w, "Dock magnification", dock_mag);
}

static void cpl_draw_network(int x, int y, int w, int h) {
    char b[40], ip[24];
    (void)h;

    rrect(x, y, w, 56, 14, C_PANEL, 230);
    ftext(x + 16, y + 10, "Network & Internet", C_TXT, &F_UIB);
    ftext(x + 16, y + 32, "Wired Ethernet connection", C_DIM, &F_SM);

    cpl_row_switch(x, y + 72, w, "Ethernet", net_up);

    rrect(x, y + 128, w, 160, 14, C_PANEL, 230);
    ftext(x + 16, y + 140, "Status", C_DIM, &F_SM);
    if (!net_found) ftext(x + 16, y + 162, "No network card detected", C_TXT, &F_UIB);
    else ftext(x + 16, y + 162, net_up ? "Connected" : "Disconnected", C_TXT, &F_UIB);

    ftext(x + 16, y + 192, "IP address", C_DIM, &F_SM);
    if (net_up) { ip_str(myip, ip); ftext(x + 120, y + 192, ip, C_TXT, &F_UI); }
    else ftext(x + 120, y + 192, "-", C_FAINT, &F_UI);

    ftext(x + 16, y + 216, "Gateway", C_DIM, &F_SM);
    if (net_up) { ip_str(gwip, ip); ftext(x + 120, y + 216, ip, C_TXT, &F_UI); }
    else ftext(x + 120, y + 216, "-", C_FAINT, &F_UI);

    ftext(x + 16, y + 240, "DNS", C_DIM, &F_SM);
    if (net_up) { ip_str(dnsip, ip); ftext(x + 120, y + 240, ip, C_TXT, &F_UI); }
    else ftext(x + 120, y + 240, "-", C_FAINT, &F_UI);

    num_str(net_rx, b); scat(b, " packets in  ·  ");
    { char o[12]; num_str(net_tx, o); scat(b, o); scat(b, " out"); }
    ftext(x + 16, y + 264, b, C_FAINT, &F_SM);

    rrect(x, y + 308, w, 64, 14, C_PANEL, 210);
    ftext(x + 16, y + 320, "Wi-Fi: no Wi-Fi driver yet - Tenketsu OS", C_TXT, &F_UI);
    ftext(x + 16, y + 342, "uses wired Ethernet", C_DIM, &F_SM);
}

static void cpl_draw_storage(int x, int y, int w, int h) {
    char b[64], n[12];
    int files, pct;
    (void)h;

    rrect(x, y, w, 56, 14, C_PANEL, 230);
    ftext(x + 16, y + 10, "Storage", C_TXT, &F_UIB);
    ftext(x + 16, y + 32, stor_status, C_DIM, &F_SM);

    files = fs_count();
    pct = files * 100 / NFILE;

    rrect(x, y + 72, w, 120, 14, C_PANEL, 230);
    ftext(x + 16, y + 86, "Files on disk", C_DIM, &F_SM);
    num_str((uint32_t)files, b); scat(b, " / ");
    num_str((uint32_t)NFILE, n); scat(b, n); scat(b, " slots used");
    ftext(x + 16, y + 108, b, C_TXT, &F_UIB);
    cpl_bar(x + 16, y + 140, w - 32, 12, pct);
    num_str(stor_saves, b); scat(b, " saves written");
    ftext(x + 16, y + 164, b, C_FAINT, &F_SM);

    button(x + 16, y + 212, 120, 32, "Save now", 1);
    ftext(x + 150, y + 220, stor_ok ? "Disk ready" : "No disk attached", C_DIM, &F_SM);
}

static void cpl_draw_apps(int x, int y, int w, int h) {
    int row_h = 44, top = 52, vis, i, nshow, gy, max_scroll;
    char sub[32];

    ftext(x, y + 8, "Installed apps", C_TXT, &F_UIB);
    num_str((uint32_t)n_startup, sub); scat(sub, "/8 startup");
    ftr(x + w, y + 10, sub, C_DIM, &F_SM);

    {
        int up_hov = inr(mx, my, x + w - 52, y + 36, 18, 18);
        int dn_hov = inr(mx, my, x + w - 30, y + 36, 18, 18);
        rrect(x + w - 52, y + 36, 18, 18, 6, up_hov ? 0x2A3350 : 0x222A40, 220);
        rrect(x + w - 30, y + 36, 18, 18, 6, dn_hov ? 0x2A3350 : 0x222A40, 220);
        ftc(x + w - 43, y + 37, "^", C_TXT, &F_SM);
        ftc(x + w - 21, y + 37, "v", C_TXT, &F_SM);
    }

    vis = (h - top - 8) / row_h;
    if (vis < 1) vis = 1;
    max_scroll = napp - vis;
    if (max_scroll < 0) max_scroll = 0;
    if (cpl_app_scroll > max_scroll) cpl_app_scroll = max_scroll;
    if (cpl_app_scroll < 0) cpl_app_scroll = 0;

    gy = y + top;
    nshow = 0;
    for (i = cpl_app_scroll; i < napp && nshow < vis; i++) {
        int on = cpl_startup_find(i) >= 0;
        int hov = inr(mx, my, x, gy, w, row_h - 4);
        rrect(x, gy, w, row_h - 4, 12, hov ? 0x2A3350 : C_PANEL, hov ? 230 : 210);
        aicon(i, 0, x + 12, gy + 9, 255);
        ftext(x + 42, gy + 12, AI[i].name, C_TXT, &F_UI);
        button(x + w - 190, gy + 7, 64, 26, "Open", 1);
        ftext(x + w - 116, gy + 12, "Startup", C_DIM, &F_SM);
        cpl_switch(x + w - 58, gy + 7, on);
        gy += row_h;
        nshow++;
    }
}

static void cpl_draw_privacy(int x, int y, int w, int h) {
    (void)h;
    rrect(x, y, w, 56, 14, C_PANEL, 230);
    ftext(x + 16, y + 10, "Privacy", C_TXT, &F_UIB);
    ftext(x + 16, y + 32, "You stay in control of this computer", C_DIM, &F_SM);

    cpl_row_switch(x, y + 72, w, "Do not disturb", dnd);

    rrect(x, y + 132, w, 120, 14, C_PANEL, 230);
    ftext(x + 16, y + 148, "Local by design", C_TXT, &F_UIB);
    ftext(x + 16, y + 176, "Tenketsu OS keeps your files, settings and", C_DIM, &F_UI);
    ftext(x + 16, y + 196, "activity on this computer. There is no cloud", C_DIM, &F_UI);
    ftext(x + 16, y + 216, "account and nothing is sent for tracking.", C_DIM, &F_UI);
}

static void cpl_draw_power(int x, int y, int w, int h) {
    (void)h;
    rrect(x, y, w, 56, 14, C_PANEL, 230);
    ftext(x + 16, y + 10, "Power", C_TXT, &F_UIB);
    ftext(x + 16, y + 32, "Lock the session or leave the machine", C_DIM, &F_SM);

    button(x + 16, y + 88, 140, 40, "Lock", 0);
    button(x + 168, y + 88, 140, 40, "Restart", 0);
    button(x + 320, y + 88, 140, 40, "Shut down", 2);

    rrect(x, y + 152, w, 56, 14, C_PANEL, 220);
    ftext(x + 16, y + 170, "Battery: not detected (desktop / virtual machine)", C_DIM, &F_UI);
}

static void cpl_draw_about(int x, int y, int w, int h) {
    (void)h;
    rrect(x, y, w, 200, 14, C_PANEL, 230);
    blit(&IMG_LOGO120, x + w / 2 - 66, y + 16, 255);
    ftc(x + w / 2, y + 150, "Tenketsu OS 0.3 Aurora", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 180, "Built entirely from scratch", ACC, &F_SM);

    rrect(x, y + 220, w, 120, 14, C_PANEL, 230);
    ftext(x + 16, y + 236, "Kernel, drivers, graphics, network stack,", C_TXT, &F_UI);
    ftext(x + 16, y + 258, "TLS and apps written from scratch.", C_TXT, &F_UI);
    ftext(x + 16, y + 288, "No Linux. No Windows. No libc.", C_DIM, &F_SM);
    ftext(x + 16, y + 312, FONT_CREDIT, C_FAINT, &F_SM);
}

static void cpl_draw(int x, int y, int w, int h) {
    int i, cx, cy, cw, ch;
    cpl_cw = w; cpl_ch = h;

    rrect(x + 10, y + 10, CPL_SW, h - 20, 14, C_PANEL, 235);
    ftext(x + 24, y + 22, "Control Panel", C_TXT, &F_UIB);
    shade(x + 22, y + 48, CPL_SW - 24, 1, 0xFFFFFF, 28);

    for (i = 0; i < CPL_NCAT; i++) {
        int ry = y + 60 + i * 42;
        int sel = (cpl_cat == i);
        int hov = inr(mx, my, x + 18, ry, CPL_SW - 16, 36);
        if (sel) rrect(x + 18, ry, CPL_SW - 16, 36, 10, ACC, 60);
        else if (hov) rrect(x + 18, ry, CPL_SW - 16, 36, 10, 0x2A3350, 200);
        ftext(x + 32, ry + 10, CPL_CAT[i], sel ? C_TXT : C_DIM, &F_UI);
    }

    cx = x + CPL_SW + 24;
    cy = y + 14;
    cw = w - CPL_SW - 36;
    ch = h - 28;
    if (cw < 200) cw = 200;

    switch (cpl_cat) {
    case 0: cpl_draw_system(cx, cy, cw, ch); break;
    case 1: cpl_draw_display(cx, cy, cw, ch); break;
    case 2: cpl_draw_network(cx, cy, cw, ch); break;
    case 3: cpl_draw_storage(cx, cy, cw, ch); break;
    case 4: cpl_draw_apps(cx, cy, cw, ch); break;
    case 5: cpl_draw_privacy(cx, cy, cw, ch); break;
    case 6: cpl_draw_power(cx, cy, cw, ch); break;
    default: cpl_draw_about(cx, cy, cw, ch); break;
    }
}

static void cpl_mouse_display(int lx, int ly, int w) {
    int i, tw = 120, th = 90, gap = 8, nshow, wy;
    nshow = nwall;
    if (nshow > 4) nshow = 4;
    for (i = 0; i < nshow; i++)
        if (inr(lx, ly, i * (tw + gap), 74, tw, th)) { set_wallpaper(i); return; }
    if (nwall > 4 && inr(lx, ly, 4 * (tw + gap), 74, tw, th)) { set_wallpaper(4); return; }
    wy = 74 + th + 22;
    for (i = 0; i < 6; i++)
        if (inr(lx, ly, 18 + i * 40 - 17, wy + 26 - 17, 34, 34)) { ACC = ACCENTS[i]; return; }
    if (inr(lx, ly, w - 150, wy + 12, 150, 28)) { accent_from_wallpaper(); return; }
    if (inr(lx, ly, w - 64, wy + 52 + 7, 50, 26)) { night_light = !night_light; night_auto = 0; return; }
    if (inr(lx, ly, w - 64, wy + 96 + 7, 50, 26)) { night_auto = !night_auto; return; }
    if (inr(lx, ly, w - 64, wy + 140 + 7, 50, 26)) { cursor_big = !cursor_big; return; }
    if (inr(lx, ly, w - 64, wy + 184 + 7, 50, 26)) { dock_mag = !dock_mag; return; }
}

static void cpl_mouse_apps(int lx, int ly, int w, int h) {
    int row_h = 44, top = 52, vis, i, nshow, gy, max_scroll;
    vis = (h - top - 8) / row_h;
    if (vis < 1) vis = 1;
    max_scroll = napp - vis;
    if (max_scroll < 0) max_scroll = 0;

    if (inr(lx, ly, w - 52, 36, 18, 18)) {
        if (cpl_app_scroll > 0) cpl_app_scroll--;
        return;
    }
    if (inr(lx, ly, w - 30, 36, 18, 18)) {
        if (cpl_app_scroll < max_scroll) cpl_app_scroll++;
        return;
    }

    gy = top;
    nshow = 0;
    for (i = cpl_app_scroll; i < napp && nshow < vis; i++) {
        if (inr(lx, ly, w - 190, gy + 7, 64, 26)) { open_app(i); return; }
        if (inr(lx, ly, w - 58, gy + 7, 50, 26)) { cpl_startup_toggle(i); return; }
        gy += row_h;
        nshow++;
    }
}

static void cpl_mouse(int lx, int ly, int kind) {
    int i, cx, cw, ch;
    if (kind != 1) return;

    for (i = 0; i < CPL_NCAT; i++) {
        int ry = 60 + i * 42;
        if (inr(lx, ly, 18, ry, CPL_SW - 16, 36)) { cpl_cat = i; return; }
    }

    cx = CPL_SW + 24;
    cw = cpl_cw - CPL_SW - 36;
    ch = cpl_ch - 28;
    if (cw < 200) cw = 200;
    lx -= cx;
    ly -= 14;
    if (lx < 0 || ly < 0) return;

    if (cpl_cat == 1) { cpl_mouse_display(lx, ly, cw); return; }
    if (cpl_cat == 2) {
        if (inr(lx, ly, cw - 64, 72 + 7, 50, 26)) {
            if (net_up) net_off();
            else net_init();
        }
        return;
    }
    if (cpl_cat == 3) {
        if (inr(lx, ly, 16, 212, 120, 32)) {
            if (stor_save()) notify("Storage", "Saved to disk");
            else notify("Storage", "No disk available");
        }
        return;
    }
    if (cpl_cat == 4) { cpl_mouse_apps(lx, ly, cw, ch); return; }
    if (cpl_cat == 5) {
        if (inr(lx, ly, cw - 64, 72 + 7, 50, 26)) dnd = !dnd;
        return;
    }
    if (cpl_cat == 6) {
        if (inr(lx, ly, 16, 88, 140, 40)) { lock_now(); return; }
        if (inr(lx, ly, 168, 88, 140, 40)) { do_restart(); return; }
        if (inr(lx, ly, 320, 88, 140, 40)) { do_shutdown(); return; }
    }
}

static void cpl_key(char c) { (void)c; }
static void cpl_tick(void) { }

/* ================================================================== Setup wizard (OOBE) */
static int oobe_page;
static char oobe_name[32];
static int oobe_nn;
static int oobe_cw, oobe_ch;

static void oobe_open(void) {
    oobe_page = 0;
    oobe_name[0] = 0;
    oobe_nn = 0;
}

static void oobe_dots(int cx, int y, int n, int cur) {
    int i, span = (n - 1) * 18;
    int x0 = cx - span / 2;
    for (i = 0; i < n; i++)
        aadisc(x0 + i * 18, y, i == cur ? 5 : 4, i == cur ? ACC : 0x64748B, 255);
}

static void oobe_nav(int x, int y, int w, int h, int show_back) {
    oobe_dots(x + w / 2, y + h - 28, 5, oobe_page);
    if (show_back) button(x + 20, y + h - 48, 90, 32, "Back", 0);
    if (oobe_page < 4) button(x + w - 110, y + h - 48, 90, 32, "Next", 1);
}

static void oobe_draw_welcome(int x, int y, int w, int h) {
    blit(&IMG_LOGO120, x + w / 2 - 66, y + 40, 255);
    ftc(x + w / 2, y + 190, "Welcome to Tenketsu OS", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 228, "A few quick choices and you are ready.", C_DIM, &F_UI);
    oobe_nav(x, y, w, h, 0);
}

static void oobe_draw_name(int x, int y, int w, int h) {
    int box_x = x + 60, box_y = y + 150, box_w = w - 120;
    int caret = ((ticks / 50u) & 1u) && oobe_nn < 31;
    ftc(x + w / 2, y + 48, "What should we call you?", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 84, "This stays on your computer only.", C_DIM, &F_SM);

    rrect(box_x, box_y, box_w, 44, 12, C_PANEL, 240);
    rstroke(box_x, box_y, box_w, 44, 12, ACC, 160);
    if (oobe_nn)
        ftext(box_x + 16, box_y + 14, oobe_name, C_TXT, &F_UI);
    else
        ftext(box_x + 16, box_y + 14, "Your name", C_FAINT, &F_UI);
    if (caret) {
        int tw = oobe_nn ? ftw(oobe_name, &F_UI) : 0;
        fill(box_x + 16 + tw + 1, box_y + 12, 2, 20, ACC);
    }
    oobe_nav(x, y, w, h, 1);
}

static void oobe_draw_look(int x, int y, int w, int h) {
    int i, tw = 120, th = 90, gap = 10, nshow;
    ftc(x + w / 2, y + 20, "Make it yours", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 50, "Pick an accent and a wallpaper", C_DIM, &F_SM);

    ftext(x + 36, y + 78, "Accent", C_DIM, &F_SM);
    for (i = 0; i < 6; i++) {
        int cx = x + 52 + i * 40, cy = y + 108;
        aadisc(cx, cy, 13, ACCENTS[i], 255);
        if (ACC == ACCENTS[i]) rstroke(cx - 17, cy - 17, 34, 34, 17, 0xFFFFFF, 220);
    }

    ftext(x + 36, y + 140, "Wallpaper", C_DIM, &F_SM);
    nshow = nwall;
    if (nshow > 4) nshow = 4;
    for (i = 0; i < nshow; i++) {
        int cx = x + 36 + i * (tw + gap);
        int cy = y + 158;
        if (cx + tw > x + w - 16) break;
        if (!WALL_THUMB[i]) continue;
        blit(WALL_THUMB[i], cx, cy, 255);
        rstroke(cx - 2, cy - 2, tw + 4, th + 4, 8, i == wall_idx ? ACC : 0xFFFFFF, i == wall_idx ? 255 : 40);
    }

    rrect(x + 36, y + 268, w - 72, 52, 12, C_PANEL, 230);
    rrect(x + 48, y + 278, 32, 32, 8, ACC, 255);
    ftext(x + 92, y + 278, "Live preview", C_TXT, &F_UIB);
    ftext(x + 92, y + 298, WALL_NAME[wall_idx % (nwall > 0 ? nwall : 1)], C_DIM, &F_SM);

    oobe_nav(x, y, w, h, 1);
}

static void oobe_draw_privacy(int x, int y, int w, int h) {
    ftc(x + w / 2, y + 28, "Privacy first", C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 60, "No accounts. No telemetry. No tracking.", C_DIM, &F_SM);

    cpl_row_switch(x + 40, y + 110, w - 80, "Night light automatic", night_auto);
    cpl_row_switch(x + 40, y + 166, w - 80, "Do not disturb", dnd);

    rrect(x + 40, y + 230, w - 80, 80, 14, C_PANEL, 220);
    ftext(x + 56, y + 248, "Everything you do stays on this machine.", C_TXT, &F_UI);
    ftext(x + 56, y + 272, "There is no phone-home code in Tenketsu OS.", C_DIM, &F_SM);

    oobe_nav(x, y, w, h, 1);
}

static void oobe_draw_done(int x, int y, int w, int h) {
    char msg[64];
    blit(&IMG_LOGO40, x + w / 2 - 22, y + 48, 255);
    scpy(msg, "You're all set", 64);
    if (oobe_nn) {
        scat(msg, ", ");
        scat(msg, oobe_name);
        scat(msg, "!");
    } else
        scat(msg, "!");
    ftc(x + w / 2, y + 110, msg, C_TXT, &F_TITLE);
    ftc(x + w / 2, y + 150, "Your desktop is ready whenever you are.", C_DIM, &F_UI);
    button(x + w / 2 - 110, y + 210, 220, 40, "Start using Tenketsu OS", 1);
    oobe_dots(x + w / 2, y + h - 28, 5, oobe_page);
    button(x + 20, y + h - 48, 90, 32, "Back", 0);
}

static void oobe_draw(int x, int y, int w, int h) {
    oobe_cw = w;
    oobe_ch = h;
    rrect(x + 12, y + 12, w - 24, h - 24, 16, C_PANEL, 200);
    x += 12; y += 12; w -= 24; h -= 24;

    switch (oobe_page) {
    case 0: oobe_draw_welcome(x, y, w, h); break;
    case 1: oobe_draw_name(x, y, w, h); break;
    case 2: oobe_draw_look(x, y, w, h); break;
    case 3: oobe_draw_privacy(x, y, w, h); break;
    default: oobe_draw_done(x, y, w, h); break;
    }
}

static void oobe_finish(void) {
    char hello[48];
    int i;
    scpy(hello, "Hello ", 48);
    if (oobe_nn) scat(hello, oobe_name);
    else scat(hello, "friend");
    notify(hello, "Welcome to Tenketsu OS");
    for (i = 0; i < napp; i++)
        if (kstreq(AI[i].cmd, "setup")) { close_app(i); return; }
}

static void oobe_mouse(int lx, int ly, int kind) {
    int x = 12, y = 12, w, h;
    if (kind != 1) return;
    w = oobe_cw - 24;
    h = oobe_ch - 24;
    lx -= x;
    ly -= y;
    if (lx < 0 || ly < 0) return;

    if (oobe_page > 0 && inr(lx, ly, 20, h - 48, 90, 32)) {
        oobe_page--;
        return;
    }
    if (oobe_page < 4 && inr(lx, ly, w - 110, h - 48, 90, 32)) {
        oobe_page++;
        return;
    }

    if (oobe_page == 2) {
        int i, tw = 120, th = 90, gap = 10, nshow;
        for (i = 0; i < 6; i++)
            if (inr(lx, ly, 52 + i * 40 - 17, 108 - 17, 34, 34)) { ACC = ACCENTS[i]; return; }
        nshow = nwall;
        if (nshow > 4) nshow = 4;
        for (i = 0; i < nshow; i++)
            if (inr(lx, ly, 36 + i * (tw + gap), 158, tw, th)) { set_wallpaper(i); return; }
        return;
    }
    if (oobe_page == 3) {
        if (inr(lx, ly, 40 + (w - 80) - 64, 110 + 7, 50, 26)) { night_auto = !night_auto; return; }
        if (inr(lx, ly, 40 + (w - 80) - 64, 166 + 7, 50, 26)) { dnd = !dnd; return; }
        return;
    }
    if (oobe_page == 4) {
        if (inr(lx, ly, w / 2 - 110, 210, 220, 40)) oobe_finish();
    }
}

static void oobe_key(char c) {
    if (oobe_page != 1) {
        if (c == K_RIGHT || c == '\n') { if (oobe_page < 4) oobe_page++; }
        else if (c == K_LEFT || c == 27) { if (oobe_page > 0) oobe_page--; }
        return;
    }
    if (c == '\b') {
        if (oobe_nn > 0) { oobe_nn--; oobe_name[oobe_nn] = 0; }
        return;
    }
    if (c == '\n') { if (oobe_page < 4) oobe_page++; return; }
    if (c >= 32 && c < 127 && oobe_nn < 31) {
        oobe_name[oobe_nn++] = c;
        oobe_name[oobe_nn] = 0;
    }
}

static void oobe_tick(void) { }

/* ================================================================== EXT_E registration */
static const ExtApp EXT_E[2] = {
    { "Control Panel", "control", "System settings and preferences", 760, 520, 0, 0x60A5FA, 0x1E3A8A, "CP",
      cpl_open, cpl_draw, cpl_mouse, cpl_key, cpl_tick },
    { "Setup", "setup", "First-run welcome wizard", 620, 460, 0, 0x22D3EE, 0x7C3AED, "Hi",
      oobe_open, oobe_draw, oobe_mouse, oobe_key, oobe_tick }
};
