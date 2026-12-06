/* Linux i386 program: starts 4 threads with clone(CLONE_VM | ...), each adds 1 to a shared counter 100000 times
   (with an atomic lock add), then exits. The main thread waits until the kernel clears each thread's id word
   (CLONE_CHILD_CLEARTID) and prints the total: it must be exactly 400000. */
static int sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static void out(const char *s) { int n = 0; while (s[n]) n++; sys3(4, 1, (int)s, n); }
static void outn(unsigned v) { char b[12]; int i = 11; b[i] = 0; do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v); out(b + i); }
static volatile unsigned counter;
static volatile int done_id[4];
static char stacks[4][16384] __attribute__((aligned(16)));
static void worker(int id) {
    for (int k = 0; k < 100000; k++) __asm__ volatile("lock addl $1, %0" : "+m"(counter));
    static const char tpl[] = "  thread 0 finished (id    )\n";
    char msg[32]; int n = 0; while (tpl[n]) { msg[n] = tpl[n]; n++; } msg[n] = 0;   /* own copy: threads run at once */
    msg[9] = (char)('1' + id);
    int tid = sys3(224, 0, 0, 0);
    for (int i = 0; i < 4; i++) { msg[26 - i] = (char)('0' + tid % 10); tid /= 10; }
    out(msg);
}
/* clone: the child pops the function, calls it with its argument, then exits only itself */
static int thread_start(void (*fn)(int), int arg, char *stack_top, volatile int *ctid) {
    int *sp = (int *)stack_top; *--sp = arg; *--sp = (int)fn;
    int flags = 0x100 | 0x200 | 0x400 | 0x800 | 0x10000 | 0x200000;   /* VM FS FILES SIGHAND THREAD CHILD_CLEARTID */
    int r;
    __asm__ volatile(
        "int $0x80\n\t"
        "test %%eax, %%eax\n\t"
        "jnz 1f\n\t"
        "pop %%eax\n\t"
        "call *%%eax\n\t"
        "mov $1, %%eax\n\t"
        "xor %%ebx, %%ebx\n\t"
        "int $0x80\n\t"
        "1:\n\t"
        : "=a"(r) : "a"(120), "b"(flags), "c"(sp), "d"(0), "S"(0), "D"(ctid) : "memory");
    return r;
}
void _start(void) {
    out("  starting 4 threads that share one counter...\n");
    for (int i = 0; i < 4; i++) {
        done_id[i] = 1;
        int t = thread_start(worker, i, stacks[i] + sizeof(stacks[i]), &done_id[i]);
        if (t <= 0) { out("  clone failed\n"); sys3(252, 1, 0, 0); }
    }
    for (;;) {                                                       /* join: wait for the kernel to clear every id */
        int left = 0; for (int i = 0; i < 4; i++) left += done_id[i] != 0;
        if (!left) break;
        sys3(158, 0, 0, 0);                                          /* sched_yield */
    }
    out("  all threads done, counter = "); outn(counter); out(counter == 400000 ? "  (correct: threads OK)\n" : "  (WRONG)\n");
    sys3(252, 0, 0, 0);
}
