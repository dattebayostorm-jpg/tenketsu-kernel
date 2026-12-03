/* A real Linux i386 program (static ELF, no libc): talks to the kernel only through Linux system calls (int 0x80).
   The same binary runs on real Linux. */
static int sys3(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void out(const char *s) { sys3(4, 1, (int)s, len(s)); }
static void num(unsigned v) { char b[12]; int i = 11; b[i] = 0; if (!v) b[--i] = '0'; while (v) { b[--i] = (char)('0' + v % 10); v /= 10; } out(b + i); }
struct uts { char sysname[65], nodename[65], release[65], version[65], machine[65], domain[65]; };
void _start(void) {
    struct uts u;
    out("Hello from a real Linux program!\n");
    if (sys3(122, (int)&u, 0, 0) == 0) { out("uname: "); out(u.sysname); out(" "); out(u.release); out(" "); out(u.machine); out("\n"); }
    out("my pid: "); num((unsigned)sys3(20, 0, 0, 0)); out("\n");
    char *b0 = (char *)sys3(45, 0, 0, 0), *b1 = (char *)sys3(45, (int)(b0 + 65536), 0, 0);
    out("heap grew by "); num((unsigned)(b1 - b0)); out(" bytes via brk\n");
    out("unix time: "); num((unsigned)sys3(13, 0, 0, 0)); out("\n");
    sys3(1, 0, 0, 0);
}
