/* __NAME__ - a Tenketsu OS terminal program (made with: make console NAME=__NAME__)
   Build: make APP=__NAME__      Run on Tenketsu: /usb/__NAME__ one two   (also runs on Linux) */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    tk_printf("__NAME__: %d argument(s)\n", argc - 1);
    for (int i = 1; i < argc; i++) tk_printf("  %d: %s\n", i, argv[i]);
    tk_date d; tk_now(&d);
    tk_printf("today is %04d-%02d-%02d, %02d:%02d\n", d.year, d.month, d.day, d.hour, d.minute);
    return 0;
}
