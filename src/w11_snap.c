/*
 * Tenketsu OS - Snap: snap layouts flyout (hover the maximise button or Win+Z), drag a window to an
 * edge or corner to snap it, Win+arrows, snap assist. Written from scratch.
 * Hooks called by the core (desktop.c): snap_draw, snap_click, snap_drag, snap_release, snap_shortcut.
 * Stubs for now - return 0 means "not handled", so the core's old behaviour stays.
 */
static void snap_draw(void) { }
static int snap_click(int x, int y) { (void)x; (void)y; return 0; }
static void snap_drag(int a, int x, int y) { (void)a; (void)x; (void)y; }
static int snap_release(int a, int x, int y) { (void)a; (void)x; (void)y; return 0; }
static int snap_shortcut(int sc) { (void)sc; return 0; }
