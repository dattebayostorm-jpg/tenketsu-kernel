/* Tenketsu SDK example: create, append, rename and delete files on the FAT32 disk at /usb.
   CI runs it from that disk and then checks the image with fsck.fat. */
#define TK_MAIN
#include "tenketsu.h"

static int pass, total;
static void check(const char *name, int ok) {
    total++; if (ok) pass++;
    tk_printf("  %s %s\n", ok ? "PASS" : "FAIL", name);
}

enum { BIG = 8192 };
static char big[BIG], back[BIG];
static int saw_long;
static int long_cb(const char *name, int is_dir, void *ctx) {
    (void)ctx; (void)is_dir;
    if (tk_streq(name, "A Long File Name.txt")) saw_long = 1;
    return 0;
}

int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    int w = tk_write_file("/usb/hello.txt", "hello usb", 9);
    check("write hello.txt", w == 9);
    int a = tk_append_file("/usb/hello.txt", "!", 1);
    check("append hello.txt", a == 1);

    check("mkdir /usb/newdir", tk_mkdir("/usb/newdir") == 0);
    for (int i = 0; i < BIG; i++) big[i] = (char)(32 + (i % 95));
    const char *longp = "/usb/newdir/A Long File Name.txt";
    int lw = tk_write_file(longp, big, BIG);
    check("write long name (> 4 KB)", lw == BIG);

    int rn = tk_rename("/usb/hello.txt", "/usb/renamed.txt");
    check("rename hello.txt to renamed.txt", rn == 0 && !tk_exists("/usb/hello.txt"));

    int tw = tk_write_file("/usb/temp.bin", "temp", 4);
    int td = tk_remove("/usb/temp.bin");
    check("create and delete temp.bin", tw == 4 && td == 0 && !tk_exists("/usb/temp.bin"));

    char b[32]; int r = tk_read_file("/usb/renamed.txt", b, 31);
    if (r < 0) r = 0; if (r > 31) r = 31; b[r] = 0;
    check("read renamed.txt", r == 10 && tk_streq(b, "hello usb!"));

    int lr = tk_read_file(longp, back, BIG);
    int same = lr == BIG && tk_file_size(longp) == BIG;
    if (same) for (int i = 0; i < BIG; i++) if (back[i] != big[i]) same = 0;
    check("read long file back", same);

    saw_long = 0;
    int listed = tk_list_dir("/usb/newdir", long_cb, 0);
    check("long name is listed", listed >= 1 && saw_long);

    tk_printf("USB WRITE TEST %s %d/%d\n", pass == total ? "PASSED" : "FAILED", pass, total);
    return pass == total ? 0 : 1;
}
