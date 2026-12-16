/*
 * Tenketsu OS - Widgets board (Win+W and the weather button at the left of the taskbar), the Run box
 * (Win+R) and the Win+X power-user menu.
 * Hooks called by the core: wg_draw, wg_click, wg_key, wg_shortcut, wg_close_all, wg_any_open,
 * wg_taskbar_draw / wg_taskbar_w / wg_taskbar_click. Stubs for now (taskbar width 0 = no button).
 */
static void wg_draw(void) { }
static int wg_click(int x, int y) { (void)x; (void)y; return 0; }
static int wg_key(char c) { (void)c; return 0; }
static int wg_shortcut(int sc) { (void)sc; return 0; }
static void wg_close_all(void) { }
static int wg_any_open(void) { return 0; }
static void wg_taskbar_draw(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
static int wg_taskbar_w(void) { return 0; }
static void wg_taskbar_click(void) { }
