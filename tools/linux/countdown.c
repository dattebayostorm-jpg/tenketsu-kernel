/* Linux i386 program: counts down using nanosleep() between lines. */
static int sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
struct ts { int s, ns; };
void _start(void) {
    char line[] = "  3...\n"; struct ts t = { 0, 300000000 };
    for (char c = '3'; c >= '1'; c--) { line[2] = c; sys3(4, 1, (int)line, 7); sys3(162, (int)&t, 0, 0); }
    sys3(4, 1, (int)"  Liftoff! (a Linux binary, running on Tenketsu)\n", 50);
    sys3(1, 0, 0, 0);
}
