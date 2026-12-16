/*
 * Tenketsu OS - Task View and virtual desktops (Win+Tab, the Task View taskbar button, Win+Ctrl+D,
 * Win+Ctrl+Left/Right, Win+Ctrl+F4). Every window has W[a].vd; vd_cur is the desktop on screen.
 * Hooks called by the core: vd_draw, vd_click, vd_key, vd_shortcut, vd_toggle, vd_close. Stubs for now.
 */
static void vd_draw(void) { }
static int vd_click(int x, int y) { (void)x; (void)y; vd_open = 0; return 1; }
static int vd_key(char c) { if (c == 27) { vd_open = 0; return 1; } return 0; }
static int vd_shortcut(int sc) { (void)sc; return 0; }
static void vd_toggle(void) { vd_open = 0; }
static void vd_close(void) { vd_open = 0; }
