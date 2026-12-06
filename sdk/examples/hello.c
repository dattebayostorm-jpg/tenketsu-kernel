/* Tenketsu SDK example: hello. Prints its arguments and the time. */
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    tk_print("Hello from a Tenketsu SDK program!\n");
    for (int i = 0; i < argc; i++) { tk_print("  argument "); tk_print_int(i); tk_print(": "); tk_print(argv[i]); tk_print("\n"); }
    tk_print("  seconds since 1970: "); tk_print_int(tk_time()); tk_print("\n");
    tk_print("  my process id: "); tk_print_int(tk_pid()); tk_print("\n");
    tk_print("SDK HELLO OK\n");
    return 0;
}
