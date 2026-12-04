/* Memory-protection test: a Linux program that tries to overwrite the kernel. Tenketsu must stop it, not crash. */
static int sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void out(const char *s) { sys3(4, 1, (int)s, len(s)); }
void _start(void) {
    out("poke: asking the kernel to print its own memory... ");
    int r = sys3(4, 1, 0x00100000, 64);            /* a kernel address: must be refused */
    out(r < 0 ? "refused (good)\n" : "NOT refused (bad)\n");
    out("poke: now writing straight into kernel memory at 0x00100000...\n");
    *(volatile int *)0x00100000 = 0x0BADC0DE;      /* must be stopped by the CPU (page fault) */
    out("poke: the write went through - protection FAILED\n");
    sys3(1, 1, 0, 0);
}
