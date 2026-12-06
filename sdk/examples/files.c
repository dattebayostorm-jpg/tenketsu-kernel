/* Tenketsu SDK example: files. Writes a note to the disk, reads it back, then lists what it did. */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_mkdir("/home");
    tk_mkdir("/home/sdk");
    const char *text = "Written by a Tenketsu SDK program.\n";
    int w = tk_write_file("/home/sdk/note.txt", text, tk_strlen(text));
    tk_print("  wrote "); tk_print_int(w); tk_print(" bytes to /home/sdk/note.txt\n");
    char buf[128]; tk_memset(buf, 0, sizeof buf);
    int r = tk_read_file("/home/sdk/note.txt", buf, sizeof buf - 1);
    tk_print("  read back "); tk_print_int(r); tk_print(" bytes: "); tk_print(buf);
    int ok = r == w && tk_streq(buf, text);
    tk_print(ok ? "SDK FILES OK\n" : "SDK FILES FAILED\n");
    return ok ? 0 : 1;
}
