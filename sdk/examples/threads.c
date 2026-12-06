/* Tenketsu SDK example: threads. Four threads add to one counter with an atomic add; the total must be exact. */
#define TK_MAIN
#include "tenketsu.h"

static volatile int counter;
static void work(int id) {
    (void)id;
    for (int i = 0; i < 50000; i++) __atomic_add_fetch(&counter, 1, __ATOMIC_SEQ_CST);
}
int tk_main(int argc, char **argv) {
    (void)argc; (void)argv;
    tk_thread t[4];
    tk_u32 t0 = tk_ticks_ms();
    for (int i = 0; i < 4; i++) tk_thread_start(&t[i], work, i, 64 * 1024);
    for (int i = 0; i < 4; i++) tk_join(&t[i]);
    tk_print("  4 threads counted to "); tk_print_int(counter); tk_print(" in "); tk_print_int((int)(tk_ticks_ms() - t0)); tk_print(" ms\n");
    tk_print(counter == 200000 ? "SDK THREADS OK\n" : "SDK THREADS FAILED\n");
    return counter == 200000 ? 0 : 1;
}
