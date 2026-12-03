/* Linux i386 program: the first 50 primes, printed with the write() system call. */
static int sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static void outn(unsigned v, char sep) { char b[12]; int i = 11; b[i] = sep; if (!v) b[--i] = '0'; while (v) { b[--i] = (char)('0' + v % 10); v /= 10; } sys3(4, 1, (int)(b + i), 12 - i); }
void _start(void) {
    sys3(4, 1, (int)"primes: ", 8);
    int found = 0;
    for (unsigned n = 2; found < 50; n++) { int p = 1; for (unsigned d = 2; d * d <= n; d++) if (n % d == 0) { p = 0; break; } if (p) { outn(n, found % 10 == 9 ? '\n' : ' '); found++; } }
    sys3(252, 0, 0, 0);
}
