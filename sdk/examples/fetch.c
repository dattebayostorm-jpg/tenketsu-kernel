/* Tenketsu SDK example: fetch. Downloads a web page with one call and prints the start of it.
     /usb/fetch                         (example.com)
     /usb/fetch https://wttr.in/Hyderabad?format=3
     /usb/fetch http://example.com /home/page.html     (also saves it) */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    const char *url = argc > 1 ? argv[1] : "http://example.com";
    static char page[1024 * 1024];
    tk_printf("downloading %s ...\n", url);
    tk_u32 t0 = tk_ticks_ms();
    int n = tk_http_get(url, page, sizeof(page));
    if (n < 0) { tk_printf("could not download it: %s\n", tk_error_text(n)); return 1; }
    tk_printf("got %d bytes in %u ms\n", n, tk_ticks_ms() - t0);
    char *title = tk_strstr(page, "<title>");
    if (title) { char *end = tk_strstr(title, "</title>"); if (end) { *end = 0; tk_printf("page title: %s\n", title + 7); *end = '<'; } }
    tk_printf("---\n%.400s\n---\n", page);
    if (argc > 2) { int r = tk_write_file(argv[2], page, n); tk_printf(r == n ? "saved to %s\n" : "could not save to %s\n", argv[2]); }
    tk_print("SDK FETCH OK\n");
    return 0;
}
