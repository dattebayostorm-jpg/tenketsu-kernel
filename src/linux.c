/*
 * Linux compatibility, milestone 1 - written from scratch.
 * Runs real i386 Linux ELF executables in user mode (ring 3) and answers their Linux system calls (int 0x80).
 * Supported now: exit, exit_group, read, write, writev, getpid, getuid, brk, uname, time, nanosleep, ioctl,
 * set_thread_area, set_tid_address, and threads: clone (CLONE_VM), gettid, sched_yield, futex. Unknown calls return -ENOSYS (and are logged).
 * No paging yet: programs run at their linked address in the free memory above the kernel heap.
 */
uint64_t user_saved_rsp;                       /* used by user_run/user_return in isr.s */
extern int user_run(uint32_t entry, uint32_t stack);
extern void user_return(int code);
extern const uint8_t _binary_hello_start[], _binary_hello_end[], _binary_primes_start[], _binary_primes_end[],
    _binary_countdown_start[], _binary_countdown_end[], _binary_poke_start[], _binary_poke_end[],
    _binary_threads_start[], _binary_threads_end[];
typedef struct { const char *name, *desc; const uint8_t *start, *end; } LinBin;
static const LinBin LBIN[] = {
    { "hello", "hello world + uname, getpid, brk, time", _binary_hello_start, _binary_hello_end },
    { "primes", "the first 50 primes (pure computation + write)", _binary_primes_start, _binary_primes_end },
    { "countdown", "nanosleep between lines", _binary_countdown_start, _binary_countdown_end },
    { "poke", "memory protection test: tries to overwrite the kernel", _binary_poke_start, _binary_poke_end },
    { "threads", "4 threads share one counter (clone, gettid, sched_yield)", _binary_threads_start, _binary_threads_end },
};
#define NLBIN 5
/* a user pointer is only trusted if the whole range is inside the program's own memory window */
static int uptr(uint32_t a, uint32_t n) { return a >= VM_WIN_LO && a + n <= VM_WIN_HI && a + n >= a; }
static uint32_t lin_brk0, lin_brk, lin_runs, lin_unknown;
static char lin_err[80];

static int unix_time(void) {
    int h, m, s, d, mo, y; rtc_read(&h, &m, &s, &d, &mo, &y);
    static const int cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    int days = (y - 1970) * 365 + (y - 1969) / 4 + cum[(mo - 1) % 12] + d - 1;
    if (mo > 2 && y % 4 == 0) days++;
    return days * 86400 + h * 3600 + m * 60 + s - 19800;   /* RTC is local time (IST, UTC+5:30) */
}
static void win_syscall(struct regs *r);
static int lin_sys2(struct regs *r, int n, int *ret);              /* linuxfs.c: files, mmap, TLS, clocks, ... */
static void lin_fds_init(int ti, const char *cwd);
static void sig_on_return(struct regs *r);                        /* process.c: run a caught signal's handler */
static void syscall_handler(struct regs *r) {
    if ((r->rax & 0xFF000000u) == 0x57000000u) { win_syscall(r); return; }      /* calls from Windows programs */
    int n = (int)r->rax; uint32_t a = r->rbx, b = r->rcx, c = r->rdx; int ret = -38;   /* -ENOSYS */
    T[tcur].in_block = 0;
    if (lin_sys2(r, n, &ret)) goto done;
    switch (n) {
    case 1:                                                                    /* exit: this thread (the main thread takes the program) */
        if (T[tcur].clear_tid && uptr(T[tcur].clear_tid, 4)) *(volatile uint32_t *)(uintptr_t)T[tcur].clear_tid = 0;
        if (T[tcur].owner == tcur) task_exit_group((int)a); else task_exit((int)a);
        break;
    case 252: task_exit_group((int)a); break;                                 /* exit_group: every thread */
    case 224: ret = T[tcur].pid; break;                                        /* gettid */
    case 158: need_resched = 1; ret = 0; break;                                /* sched_yield */
    case 240: {                                                                /* futex: WAIT sleeps one tick if *uaddr == val (wakeups may be early: allowed) */
        int op = (int)(b & 127);
        if (op == 0) { if (!uptr(a, 4)) { ret = -14; break; } if (*(volatile int *)(uintptr_t)a != (int)c) { ret = -11; break; } task_sleep(1); ret = 0; }
        else if (op == 1) ret = 0;
        break; }
    case 3: ret = 0; break;                                                    /* read: end of input */
    case 4: if (!uptr(b, c)) { ret = -14; break; } if (a == 1 || a == 2) { const char *p = (const char *)b; for (uint32_t i = 0; i < c; i++) { putc(p[i]); ser_putc(p[i]); } ret = (int)c; }   /* also to serial: CI reads it */ else ret = -9; break;
    case 146: if (!uptr(b, c * 8)) { ret = -14; break; } if (a == 1 || a == 2) { const uint32_t *iov = (const uint32_t *)b; ret = 0; for (uint32_t i = 0; i < c; i++) { const char *p = (const char *)iov[i * 2]; for (uint32_t k = 0; k < iov[i * 2 + 1]; k++) putc(p[k]); ret += (int)iov[i * 2 + 1]; } } else ret = -9; break;
    case 20: ret = T[T[tcur].owner].pid; break;                               /* getpid: the program, not the thread */
    case 24: case 49: ret = (int)login_uid; break;                             /* getuid / geteuid: whoever is signed in */
    case 47: case 50: ret = 1000; break;                                       /* getgid / getegid */
    case 45: { Task *t = &T[T[tcur].owner]; if (a >= t->brk0 && a < t->brk0 + 32 * 1024 * 1024 && vm_map_range(t->brk, a)) t->brk = a; ret = (int)t->brk; break; }   /* brk: real pages */
    case 122: if (!uptr(a, 390)) { ret = -14; break; } {                                                                /* uname */
        char *u = (char *)a; for (int i = 0; i < 65 * 6; i++) u[i] = 0;
        scpy(u, "Tenketsu", 65); scpy(u + 65, "tenketsu", 65); scpy(u + 130, "6.1.0-tenketsu", 65);
        scpy(u + 195, "Tenketsu OS (from scratch)", 65); scpy(u + 260, "i686", 65); ret = 0; break; }
    case 13: ret = unix_time(); if (a) *(int *)a = ret; break;                 /* time */
    case 162: {                                                                /* nanosleep */
        if (!uptr(a, 8)) { ret = -14; break; }
        const int *ts = (const int *)(uintptr_t)a; task_sleep((uint32_t)(ts[0] * 100 + ts[1] / 10000000)); ret = 0; break; }   /* no CPU while asleep */
    case 54: ret = -25; break;                                                 /* ioctl: not a terminal device */
    case 243: ret = 0; break;                                                  /* set_thread_area */
    case 258: T[tcur].clear_tid = a; ret = T[tcur].pid; break;                /* set_tid_address */
    default: lin_unknown++; dbgn("linux: unknown system call ", (uint32_t)n); break;
    }
done:
    if (ret == LBLOCK) { r->rax = (uint32_t)n; r->rip -= 2; return; }   /* back onto "int 0x80": the call runs again after the sleep */
    if (ret != LNORET) r->rax = (uint32_t)ret;
    sig_on_return(r);
}
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t lin_push_str(uint32_t *sp, const char *str) { uint32_t L = (uint32_t)kstrlen(str) + 1; *sp -= L; kmemcpy((void *)(uintptr_t)*sp, str, L); return *sp; }
/* Build a Linux program's memory in task slot ti: load the ELF segments, the stack with argv/envp/auxv.
   On success the CPU is left in the NEW address space (CR3) and *entry/*spp/*brkp are filled in.
   On failure the space is freed, the CPU is back in the kernel's view and lin_err says why.
   ac/av: arguments (kernel copies); ec < 0 means "the default environment". Used by the terminal and by execve. */
static int lin_build(int ti, const uint8_t *img, uint32_t size, int ac, char *const *av_in, int ec, char *const *ev_in,
                     uint32_t *entryp, uint32_t *spp, uint32_t *brkp) {
    lin_err[0] = 0;
    if (size < 52 || img[0] != 0x7F || img[1] != 'E' || img[2] != 'L' || img[3] != 'F') { scpy(lin_err, "not an ELF file", 80); return 0; }
    if (img[4] != 1 || (img[18] | (img[19] << 8)) != 3) { scpy(lin_err, "not a 32-bit x86 (i386) program", 80); return 0; }
    uint32_t entry = rd32(img + 24), phoff = rd32(img + 28);
    int phent = img[42] | (img[43] << 8), phnum = img[44] | (img[45] << 8);
    if (phoff >= size || (uint64_t)phoff + (uint64_t)phent * (uint64_t)phnum > size) { scpy(lin_err, "broken ELF file", 80); return 0; }
    uint32_t lo = 0xFFFFFFFFu, hi = 0;
    for (int i = 0; i < phnum; i++) {                              /* check every loadable segment fits the program window */
        const uint8_t *ph = img + phoff + (uint32_t)i * (uint32_t)phent;
        if (rd32(ph) != 1) continue;
        uint32_t va = rd32(ph + 8), msz = rd32(ph + 20), off = rd32(ph + 4), fsz = rd32(ph + 16);
        if (off > size || fsz > size - off || fsz > msz) { scpy(lin_err, "broken ELF file", 80); return 0; }
        if (va < lo) lo = va; if (va + msz > hi) hi = va + msz;
    }
    if (lo < VM_WIN_LO || hi + 0x2000000 > 0x3F000000u) { scpy(lin_err, "program is outside the program memory window", 80); return 0; }
    vsp = &vspaces[ti];
    if (!vm_new()) { vm_free(vsp); vsp = 0; scpy(lin_err, "out of memory", 80); return 0; }
    vm_enter();                                                   /* from here on, addresses are the program's own */
    int ok = 1;
    for (int i = 0; i < phnum && ok; i++) {
        const uint8_t *ph = img + phoff + (uint32_t)i * (uint32_t)phent;
        if (rd32(ph) != 1) continue;
        uint32_t off = rd32(ph + 4), va = rd32(ph + 8), fsz = rd32(ph + 16), msz = rd32(ph + 20);
        ok = vm_map_range(va, va + msz);
        if (ok) kmemcpy((void *)(uintptr_t)va, img + off, fsz);  /* the rest of the pages is already zero */
    }
    *brkp = (hi + 0xFFF) & ~0xFFFu;
    uint32_t top = 0x3FF00000u, sp = top;                         /* stack: 64 KB now, up to 8 MB on demand */
    ok = ok && vm_map_range(top - 0x10000, top);
    vm_lazy(top - 0x800000, top);
    vm_lazy(0x20000000u, 0x3E000000u);                            /* mmap area: pages arrive on first touch */
    if (!ok) { vm_leave(); vsp = 0; scpy(lin_err, "out of memory", 80); return 0; }
    /* where the program headers are in memory (glibc finds its TLS template through them) */
    uint32_t phdr_va = 0;
    for (int i = 0; i < phnum; i++) {
        const uint8_t *ph = img + phoff + (uint32_t)i * (uint32_t)phent;
        uint32_t off = rd32(ph + 4), fsz = rd32(ph + 16);
        if (rd32(ph) == 1 && phoff >= off && phoff + (uint32_t)(phent * phnum) <= off + fsz) { phdr_va = rd32(ph + 8) + (phoff - off); break; }
    }
    /* the start-up stack, like Linux: argc, argv[], NULL, envp[], NULL, auxv pairs, AT_NULL; the strings above it */
    char env_home[80], env_user[48];
    const char *who = acct_name[0] ? acct_name : "Tenketsu";
    scpy(env_home, "HOME=/home/", 80); scat(env_home, who);
    scpy(env_user, "USER=", 48); scat(env_user, who);
    const char *envs[6] = { env_home, "PATH=/usb:/home:/bin:/", "TERM=dumb", "LANG=C", env_user, "SHELL=/usb/busybox" };
    static uint32_t av[97], ev[65];
    if (ac > 96) ac = 96;
    if (ec > 64) ec = 64;
    for (int i = 0; i < ac; i++) av[i] = lin_push_str(&sp, av_in[i]);
    int ne = ec < 0 ? 6 : ec;
    for (int i = 0; i < ne; i++) ev[i] = lin_push_str(&sp, ec < 0 ? envs[i] : ev_in[i]);
    uint32_t plat = lin_push_str(&sp, "i686");
    sp -= 16; uint32_t rnd = sp;
    for (int i = 0; i < 16; i++) { uint32_t lo_, hi_; __asm__ volatile("rdtsc" : "=a"(lo_), "=d"(hi_)); ((uint8_t *)(uintptr_t)rnd)[i] = (uint8_t)(lo_ ^ (lo_ >> 8) ^ (uint32_t)i * 37u); }
    uint32_t cpu_d; { uint32_t a_, b_, c_; __asm__ volatile("cpuid" : "=a"(a_), "=b"(b_), "=c"(c_), "=d"(cpu_d) : "a"(1)); (void)a_; (void)b_; (void)c_; }
    uint32_t aux[] = { 3, phdr_va, 4, (uint32_t)phent, 5, (uint32_t)phnum, 6, 4096, 7, 0, 8, 0, 9, entry, 11, login_uid, 12, login_uid, 13, 1000, 14, 1000,
                       15, plat, 16, cpu_d, 17, 100, 23, 0, 25, rnd, 31, ac ? av[0] : plat, 0, 0 };
    uint32_t nw = 1 + (uint32_t)ac + 1 + (uint32_t)ne + 1 + (uint32_t)(sizeof(aux) / 4);
    sp = (sp - nw * 4) & ~15u;
    { uint32_t *w = (uint32_t *)(uintptr_t)sp; int k = 0;
      w[k++] = (uint32_t)ac; for (int i = 0; i < ac; i++) w[k++] = av[i];
      w[k++] = 0;
      for (int i = 0; i < ne; i++) w[k++] = ev[i];
      w[k++] = 0;
      for (uint32_t i = 0; i < sizeof(aux) / 4; i++) w[k++] = aux[i]; }
    *entryp = entry; *spp = sp;
    return 1;
}
static void lin_set_exe(int ti, const char *path);                 /* process.c: remembered for /proc/self/exe */
static void proc_init_slot(int ti);
static int linux_exec_args(const uint8_t *img, uint32_t size, const char *argv0, const char *args) {
    int ti = task_alloc(); if (ti < 0) { scpy(lin_err, "too many programs running (close one first)", 80); return -1; }
    static char words[17][128]; char *av[17]; int ac = 0;
    scpy(words[0], argv0, 128); av[ac] = words[ac]; ac++;
    { const char *q = args ? args : "";
      while (*q && ac < 17) { while (*q == ' ') q++; if (!*q) break; int k = 0; while (*q && *q != ' ' && k < 127) words[ac][k++] = *q++; words[ac][k] = 0; av[ac] = words[ac]; ac++; } }
    uint32_t entry, sp, brk;
    if (!lin_build(ti, img, size, ac, av, -1, 0, &entry, &sp, &brk)) return -1;
    lin_runs++;
    dbg("linux: running "); dbg(argv0); dbg("\n");
    vm_kernel();                                                  /* back to the desktop's view; the program runs as a task */
    int pid = task_start(ti, entry, sp, 0x23, argv0, 1);
    if (pid < 0) { vm_free(&vspaces[ti]); scpy(lin_err, "out of memory", 80); return -1; }
    T[ti].brk0 = T[ti].brk = brk;
    lin_fds_init(ti, 0);                                          /* standard in/out/error + the shell's current folder */
    proc_init_slot(ti); lin_set_exe(ti, argv0);
    return pid;
}
static int linux_exec(const uint8_t *img, uint32_t size, const char *argv0) { return linux_exec_args(img, size, argv0, ""); }
static int linux_cmd(char *line) {
    if (kstreq(line, "linux") || kstreq(line, "bins")) {
        puts("  Real Linux i386 programs (ELF) that Tenketsu can run in user mode:\n");
        for (int i = 0; i < NLBIN; i++) { puts("    ./"); puts(LBIN[i].name); puts("   "); putu((uint32_t)(LBIN[i].end - LBIN[i].start)); puts(" bytes - "); puts(LBIN[i].desc); putc(10); }
        puts("  Also any i386 Linux program file (static, e.g. gcc -m32 -static): /usb/prog args  or  ./prog\n");
        puts("  About 100 system calls: files, folders, mmap, threads + TLS, clocks, sleep (no fork/pipes/sockets yet)\n");
        return 1;
    }
    if (line[0] == '.' && line[1] == '/') {
        int bg = bg_strip(line);
        for (int i = 0; i < NLBIN; i++) if (kstreq(line + 2, LBIN[i].name)) {
            int pid = linux_exec(LBIN[i].start, (uint32_t)(LBIN[i].end - LBIN[i].start), LBIN[i].name);
            if (pid < 0) { puts("  "); puts(lin_err); putc(10); return 1; }
            task_launched(pid, bg);
            return 1;
        }
        puts("  no such program (type linux)\n"); return 1;
    }
    return 0;
}
