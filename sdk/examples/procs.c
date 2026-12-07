/* Tenketsu SDK example: procs. Processes the Unix way: start programs, wait for them, connect them with a pipe,
   catch Ctrl+C. Run it, or run it and press Ctrl+C during the countdown. */
#define TK_MAIN
#include "tenketsu.h"

static volatile int stop;
static void on_ctrl_c(int s) { (void)s; stop = 1; }

int tk_main(int argc, char **argv) {
    if (argc > 1 && tk_streq(argv[1], "worker")) {                /* the child part: count words on its input */
        char b[512]; int n, words = 0, inw = 0;
        while ((n = tk_read(0, b, sizeof(b))) > 0) for (int i = 0; i < n; i++) { int sp = tk_isspace(b[i]); if (!sp && !inw) words++; inw = !sp; }
        tk_printf("worker %d counted %d words\n", tk_pid(), words);
        return words;
    }
    tk_printf("I am process %d (my parent is %d)\n", tk_pid(), tk_parent_pid());

    /* 1. start 3 copies of myself at the same time, then wait for each */
    int pids[3];
    for (int i = 0; i < 3; i++) {
        int pid = tk_fork();
        if (pid == 0) { tk_sleep_ms(100 * (3 - i)); tk_exit(10 + i); }    /* children finish in reverse order */
        pids[i] = pid;
    }
    for (int i = 0; i < 3; i++) tk_printf("child %d finished with code %d\n", pids[i], tk_wait_pid(pids[i]));

    /* 2. a pipe: I write text, a worker program counts the words */
    int p[2]; tk_pipe(p);
    int pid = tk_fork();
    if (pid == 0) { tk_close(p[1]); tk_dup2(p[0], 0); tk_close(p[0]); char *a[] = { "procs", "worker", 0 }; tk_exec("/proc/self/exe", a, 0); tk_exit(127); }
    tk_close(p[0]);
    const char *text = "Tenketsu OS runs real programs with fork exec wait and pipes\n";
    tk_write(p[1], text, tk_strlen(text)); tk_close(p[1]);
    tk_printf("the worker said there are %d words\n", tk_wait_pid(pid));

    /* 3. Ctrl+C */
    tk_on_signal(TK_SIGINT, on_ctrl_c);
    tk_print("counting down - press Ctrl+C to stop early\n");
    for (int i = 5; i > 0 && !stop; i--) { tk_printf("  %d\n", i); tk_sleep_ms(500); }
    tk_print(stop ? "stopped by Ctrl+C (caught it!)\n" : "done\n");
    tk_print("SDK PROCS OK\n");
    return 0;
}
