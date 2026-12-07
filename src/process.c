/*
 * Unix processes - written from scratch (7 Dec 2026).
 *   fork / vfork / clone without CLONE_VM : the child shares the program's pages read-only (copy-on-write)
 *   execve                                 : replace the program with a file from Tenketsu's disk or the USB stick
 *   wait4 / waitpid                        : a parent collects its children's exit codes (zombies wait for it)
 *   pipe / pipe2                           : 4 KB kernel buffers between programs (EOF when every writer closed)
 *   signals                                : handlers, masks, sigreturn, kill, Ctrl+C -> SIGINT, SIGCHLD, SIGPIPE
 *   process groups, getppid, setpgid, setsid
 *   keyboard input for programs            : a terminal "line discipline" - echo, backspace, Enter, Ctrl+C, Ctrl+D,
 *                                            raw mode for programs that switch it off (TCSETS)
 * Enough for BusyBox: its shell (ash) runs pipelines, redirections, background jobs and its 300+ commands.
 * Blocking calls (read on an empty pipe, wait4, sigsuspend) sleep a tick and run again (LBLOCK), or end with
 * EINTR when a signal is waiting - so a busy machine never gets stuck in the kernel.
 * Copy-on-write: fork shares pages until a write, which copies that page. The child's socket and pipe
 * descriptors take their own reference (fd_ref). Sockets live in net.c (kind 6). poll/select covers
 * pipes, the terminal and sockets. Not yet: job control (Ctrl+Z).
 */
static int gfx_sys(int n, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e);   /* gfx.c: windows for programs */
static char lpexe[NTASK][128];                       /* each program's own file (for /proc/self/exe) */
typedef struct { uint32_t handler, flags, restorer; uint64_t mask; } LSig;
static LSig lsa[NTASK][65];                          /* signal actions, per program */
static uint32_t forks, execs, sigs_delivered;
#define SA_RESTORER_ 0x04000000u
#define SA_NODEFER_ 0x40000000u
#define SA_RESETHAND_ 0x80000000u
static uint64_t sbit(int s) { return 1ull << (s - 1); }
static void lin_set_exe(int ti, const char *path) { scpy(lpexe[ti], path, 128); }
static void proc_init_slot(int ti) {
    for (int s = 0; s < 65; s++) { lsa[ti][s].handler = 0; lsa[ti][s].flags = 0; lsa[ti][s].restorer = 0; lsa[ti][s].mask = 0; }
}
/* writable pointer into another program's memory, without switching to its address space.
   A shared page is copied first, so the write does not change the other process. */
static uint8_t *vm_kptr(VSpace *s, uint32_t va) {
    if (va < VM_WIN_LO || va >= VM_WIN_HI) return 0;
    if (!vm_break_cow(s, va)) return 0;
    uint64_t *P2 = P2V(s->pd); uint32_t di = va >> 21;
    if (!(P2[di] & 1)) return 0;
    uint64_t *P1 = P2V(P2[di] & ~0xFFFull); uint64_t e = P1[(va >> 12) & 511];
    if (!(e & 1)) return 0;
    return (uint8_t *)P2V(e & ~0xFFFull) + (va & 0xFFF);
}

/* ---------------------------------------------------------------- pipes */
#define NPIPE 32
#define PIPESZ 4096u
typedef struct { uint8_t buf[PIPESZ]; uint32_t r, w; int readers, writers, used; } Pipe;
static Pipe pipes[NPIPE];
static uint32_t pipes_made;
static uint32_t pipe_avail(LFd *f) { Pipe *p = &pipes[f->ino % NPIPE]; return p->w - p->r; }
static void fd_ref(LFd *f) {
    if (f->kind == 5) { Pipe *p = &pipes[f->ino % NPIPE]; if ((f->acc & 3) == 1) p->writers++; else p->readers++; }
    if (f->kind == 6) sock_hold((int)f->ino);
}
static void fd_unref(LFd *f) {
    if (f->kind == 6) { sock_release((int)f->ino); return; }
    if (f->kind != 5) return;
    Pipe *p = &pipes[f->ino % NPIPE];
    if ((f->acc & 3) == 1) { if (p->writers > 0) p->writers--; } else if (p->readers > 0) p->readers--;
    if (!p->readers && !p->writers) p->used = 0;
    wake_blocked();                                  /* a reader may now see end-of-file, a writer "broken pipe" */
}
static void sig_send(int o, int s);
static int pipe_read(LFd *f, uint32_t buf, uint32_t n) {
    Pipe *p = &pipes[f->ino % NPIPE];
    uint32_t have = p->w - p->r;
    if (!have) {
        if (!p->writers) return 0;                   /* every writer closed: end of file */
        if (f->flags & 0x800) return -11;            /* O_NONBLOCK: EAGAIN */
        if (sig_interrupt()) return -4;              /* EINTR */
        return lblock();
    }
    if (n > have) n = have;
    uint8_t *d = (uint8_t *)(uintptr_t)buf;
    for (uint32_t i = 0; i < n; i++) d[i] = p->buf[(p->r + i) % PIPESZ];
    p->r += n; wake_blocked();
    return (int)n;
}
static int pipe_write(LFd *f, uint32_t buf, uint32_t n) {
    Pipe *p = &pipes[f->ino % NPIPE];
    if (!p->readers) { sig_send(T[tcur].owner, 13); return -32; }   /* nobody will ever read it: SIGPIPE + EPIPE */
    uint32_t room = PIPESZ - (p->w - p->r);
    if (!room) {
        if (f->flags & 0x800) return -11;
        if (sig_interrupt()) return -4;
        return lblock();
    }
    if (n > room) n = room;                          /* a partial write; the program writes the rest next */
    const uint8_t *s = (const uint8_t *)(uintptr_t)buf;
    for (uint32_t i = 0; i < n; i++) p->buf[(p->w + i) % PIPESZ] = s[i];
    p->w += n; wake_blocked();
    return (int)n;
}
static int pipe_events(LFd *f) {                     /* poll: 1 readable, 4 writable, 8 error, 16 hangup */
    Pipe *p = &pipes[f->ino % NPIPE];
    if ((f->acc & 3) == 1) {                         /* the write end */
        if (!p->readers) return 0x18;
        if (p->w - p->r < PIPESZ) return 0x4;
        return 0;
    }
    int ev = 0;
    if (p->w != p->r || !p->writers) ev |= 0x1;      /* bytes waiting, or end of file */
    if (!p->writers) ev |= 0x10;
    return ev;
}
static int l_pipe(uint32_t ua, uint32_t flags) {
    if (!uok(ua, 8)) return -14;
    int k = -1; for (int i = 0; i < NPIPE; i++) if (!pipes[i].used) { k = i; break; }
    if (k < 0) return -23;                           /* ENFILE */
    int o = T[tcur].owner;
    int r = fd_new(0); if (r < 0) return r;
    lfd[o][r].kind = 5;                              /* reserve it so the second fd_new picks another number */
    int w = fd_new(0); if (w < 0) { lfd[o][r].kind = 0; return w; }
    Pipe *p = &pipes[k]; p->r = p->w = 0; p->readers = 1; p->writers = 1; p->used = 1;
    uint32_t extra = flags & (O_CLOEXEC_ | 0x800u);
    LFd *R = &lfd[o][r], *W = &lfd[o][w];
    R->kind = W->kind = 5; R->dir = W->dir = 0; R->ino = W->ino = (uint32_t)k; R->pos = W->pos = 0; R->size = W->size = 0; R->clus = W->clus = 0;
    R->acc = 4; R->flags = extra; W->acc = 1; W->flags = 1 | extra;
    uint32_t *u = (uint32_t *)(uintptr_t)ua; u[0] = (uint32_t)r; u[1] = (uint32_t)w;
    pipes_made++;
    return 0;
}

/* ---------------------------------------------------------------- keyboard input (terminal line discipline) */
static uint8_t tty_tio[36];                          /* struct termios: iflag, oflag, cflag, lflag, line, cc[19] */
static char tty_q[2048]; static uint32_t tty_qr, tty_qw;
static char tty_ln[256]; static int tty_ll, tty_eof, tty_active;
static void tty_tio_default(void) {
    for (int i = 0; i < 36; i++) tty_tio[i] = 0;
    lput32(tty_tio + 0, 0x0500); lput32(tty_tio + 4, 0x0005); lput32(tty_tio + 8, 0x00BF); lput32(tty_tio + 12, 0x8A3B);
    uint8_t *cc = tty_tio + 17; cc[0] = 3; cc[1] = 0x1C; cc[2] = 0x7F; cc[3] = 0x15; cc[4] = 4; cc[5] = 0; cc[6] = 1;
}
static int tty_canon(void) { return tty_tio[12] & 2; }
static int tty_echo(void) { return tty_tio[12] & 8; }
static int tty_isig(void) { return tty_tio[12] & 1; }
static int tty_inited;
static void tty_chk(void) { if (!tty_inited) { tty_inited = 1; tty_tio_default(); } }
static void tty_reset(void) { tty_inited = 1; tty_qr = tty_qw = 0; tty_ll = 0; tty_eof = 0; tty_active = 0; tty_tio_default(); }
static void tty_push(char c) { if (tty_qw - tty_qr < sizeof(tty_q)) tty_q[tty_qw++ % sizeof(tty_q)] = c; }
static void sig_send_group(int pgid, int s);
/* a key typed while a program runs in the Terminal. Returns 1 if the program side took it. */
static int tty_key(char c) {
    tty_chk();
    int fi = task_find(term_fg_pid);
    if (fi <= 0 || T[fi].kind != 1) return 0;        /* Windows programs: the old behaviour */
    if (c == 0x16 && tty_isig()) {                   /* Ctrl+C: SIGINT to every program in the foreground group */
        puts("^C"); putc(10);
        tty_ll = 0; tty_qr = tty_qw = 0;
        sig_send_group(T[fi].pgid, 2);
        return 1;
    }
    if (!tty_active) return 0;                       /* the program hasn't asked for input: keep the type-ahead */
    if (!tty_canon()) {                              /* raw mode: every key straight to the program */
        tty_push(c == '\n' ? '\r' : c == '\b' ? 0x7F : c);
        if (tty_echo()) { if (c == '\n') term_newline(); else if (c >= ' ') term_putc(c); }
        wake_blocked(); return 1;
    }
    if (c == '\b' || c == 0x7F) { if (tty_ll) { tty_ll--; if (tty_echo()) term_putc('\b'); } return 1; }
    if (c == 0x04) {                                 /* Ctrl+D: end of input (or send the half-typed line) */
        if (!tty_ll) tty_eof = 1; else { for (int i = 0; i < tty_ll; i++) tty_push(tty_ln[i]); tty_ll = 0; }
        wake_blocked(); return 1;
    }
    if (c == '\n') {
        if (tty_echo()) term_newline();
        for (int i = 0; i < tty_ll; i++) tty_push(tty_ln[i]);
        tty_push('\n'); tty_ll = 0; wake_blocked(); return 1;
    }
    if (c >= ' ' && c < 127 && tty_ll < 255) { tty_ln[tty_ll++] = c; if (tty_echo()) term_putc(c); }
    return 1;
}
static int tty_read(uint32_t buf, uint32_t n) {
    tty_chk();
    int fi = task_find(term_fg_pid);
    int o = T[tcur].owner;
    if (fi <= 0 || T[fi].pgid != T[o].pgid) return 0;   /* not the Terminal's foreground program: end of file */
    if (!tty_active) {                               /* first read: keys typed so far become the program's input */
        tty_active = 1;
        char q[128]; int k = term_tqn; for (int i = 0; i < k; i++) q[i] = term_tq[i];
        term_tqn = 0;
        for (int i = 0; i < k; i++) tty_key(q[i]);
    }
    uint32_t have = tty_qw - tty_qr;
    if (have) {
        uint8_t *d = (uint8_t *)(uintptr_t)buf; uint32_t k = 0;
        while (k < n && tty_qr != tty_qw) { char ch = tty_q[tty_qr++ % sizeof(tty_q)]; d[k++] = (uint8_t)ch; if (ch == '\n' && tty_canon()) break; }
        return (int)k;
    }
    if (tty_eof) { tty_eof = 0; return 0; }
    if (sig_interrupt()) return -4;
    return lblock();
}
/* glibc 2.42+ asks "is this a terminal?" with TCGETS2 (termios2), not the old TCGETS.
   The number is _IOR/_IOW('T', nr, struct termios2): type 'T', nr 0x2A..0x2D, size in bits 16..29.
   termios2 is the old 36-byte termios plus input and output speed. isatty only cares that the call succeeds;
   if it fails, ash decides it is not interactive and SIGINT kills the shell instead of returning to the prompt. */
static int tty_termios2(uint32_t req, uint32_t arg) {
    if (((req >> 8) & 0xFF) != (uint32_t)'T') return -25;
    uint32_t nr = req & 0xFF, sz = (req >> 16) & 0x3FFF, dir = req >> 30;
    if (nr < 0x2A || nr > 0x2D || sz < 36 || sz > 256) return -25;
    if (!uok(arg, sz)) return -14;
    uint8_t *b = (uint8_t *)(uintptr_t)arg;
    if (dir == 2 && nr == 0x2A) {                    /* TCGETS2 */
        kmemcpy(b, tty_tio, 36);
        for (uint32_t i = 36; i < sz; i++) b[i] = 0;
        if (sz >= 44) { b[36] = 15; b[40] = 15; }    /* B38400, a normal terminal speed */
        return 0;
    }
    if (dir == 1 && nr >= 0x2B) {                    /* TCSETS2 / TCSETSW2 / TCSETSF2 */
        kmemcpy(tty_tio, b, 36);
        return 0;
    }
    return -25;
}
static int tty_ioctl(uint32_t req, uint32_t arg) {
    tty_chk();
    if (req == 0x5401) { if (!uok(arg, 36)) return -14; kmemcpy((void *)(uintptr_t)arg, tty_tio, 36); return 0; }                 /* TCGETS */
    if (req == 0x5402 || req == 0x5403 || req == 0x5404) { if (!uok(arg, 36)) return -14; kmemcpy(tty_tio, (const void *)(uintptr_t)arg, 36); return 0; }   /* TCSETS(W/F) */
    if (req == 0x541B) { if (!uok(arg, 4)) return -14; *(uint32_t *)(uintptr_t)arg = tty_qw - tty_qr; return 0; }                /* FIONREAD */
    if (req == 0x540F || req == 0x5410) return -25;  /* TIOCGPGRP / TIOCSPGRP: no job control yet (shells turn it off) */
    return tty_termios2(req, arg);
}
static int tty_events(void) {
    tty_chk();
    int ev = 0x4;                                    /* the screen always accepts output */
    if (tty_qw != tty_qr || tty_eof) ev |= 0x1;
    return ev;
}

/* ---------------------------------------------------------------- signals */
static int sig_default_ignore(int s) { return s == 17 || s == 18 || s == 23 || s == 28 || (s >= 19 && s <= 22) || s >= 32; }
static void sig_send(int o, int s) {
    if (s <= 0 || s > 64 || o <= 0) return;
    o = T[o].owner;
    if (T[o].state == T_FREE || T[o].state == T_ZOMBIE) return;
    if (T[o].kind != 1) { if (s == 9 || s == 2 || s == 15) task_kill(o, 128 + s); return; }
    uint32_t h = lsa[o][s].handler;
    if (s != 9) { if (h == 1) return; if (h == 0 && sig_default_ignore(s)) return; }   /* ignored: dropped */
    T[o].sig_pending |= sbit(s);
    for (int k = 1; k < NTASK; k++) if (T[k].owner == o && T[k].state == T_SLEEP) T[k].state = T_READY;
}
static void sig_send_group(int pgid, int s) {
    for (int k = 1; k < NTASK; k++) if (T[k].owner == k && T[k].kind == 1 && T[k].pgid == pgid && T[k].state != T_FREE && T[k].state != T_ZOMBIE) sig_send(k, s);
}
static void sig_kill_proc(int o, int s) {
    if (T[o].state == T_FREE || T[o].state == T_ZOMBIE) return;
    T[o].sig = s;
    task_kill(o, 128 + s);
    dbg("signal: "); dbg(T[o].name); dbgn(" stopped, pid ", (uint32_t)T[o].pid); dbgn("  by signal ", (uint32_t)s);
}
/* the lowest pending signal this task may take now (0 = none) */
static int sig_pick(int i, uint64_t mask) {
    uint64_t p = T[T[i].owner].sig_pending & ~(mask & ~sbit(9));
    for (int s = 1; s <= 64; s++) if (p & sbit(s)) return s;
    return 0;
}
/* scheduler: programs killed by a signal stop now; ones with a handler to run are woken */
static void sig_sched(void) {
    for (int i = 1; i < NTASK; i++) {
        if (T[i].owner != i || T[i].kind != 1 || !T[i].sig_pending) continue;
        if (T[i].state != T_READY && T[i].state != T_SLEEP) continue;
        int s = sig_pick(i, T[i].sig_mask);
        if (!s) continue;
        if (s == 9 || lsa[i][s].handler == 0) { T[i].sig_pending &= ~sbit(s); sig_kill_proc(i, s); continue; }
        if (T[i].state == T_SLEEP) T[i].state = T_READY;
    }
}
/* run handler: build a signal frame on the program's stack. Layout (base):
   [0] return address = the program's restorer (glibc's __restore_rt -> rt_sigreturn), [1] signo, [2] &info, [3] &saved,
   info: 128 bytes (si_signo), saved: magic, eax ebx ecx edx esi edi ebp eip esp eflags, mask lo/hi */
#define SIGF_SIZE 196u
#define SIGF_MAGIC 0x54534947u
static void sig_deliver(int i, struct regs *f, int s) {
    int o = T[i].owner; LSig *a = &lsa[o][s];
    T[o].sig_pending &= ~sbit(s);
    uint32_t handler = a->handler;
    if (!(a->flags & SA_RESTORER_) || !a->restorer) { sig_kill_proc(o, s); return; }
    uint32_t base = (((uint32_t)f->rsp - 128u - SIGF_SIZE) & ~15u) - 4u;    /* handler entry: (esp + 4) % 16 == 0 */
    if (!uok(base, SIGF_SIZE)) { sig_kill_proc(o, 11); return; }
    uint32_t *w = (uint32_t *)(uintptr_t)base;
    uint32_t info = base + 16, save = base + 16 + 128;
    bzero_((uint8_t *)(uintptr_t)base, SIGF_SIZE);
    w[0] = a->restorer; w[1] = (uint32_t)s; w[2] = info; w[3] = save;
    *(uint32_t *)(uintptr_t)info = (uint32_t)s;
    uint32_t *sv = (uint32_t *)(uintptr_t)save;
    sv[0] = SIGF_MAGIC; sv[1] = (uint32_t)f->rax; sv[2] = (uint32_t)f->rbx; sv[3] = (uint32_t)f->rcx; sv[4] = (uint32_t)f->rdx;
    sv[5] = (uint32_t)f->rsi; sv[6] = (uint32_t)f->rdi; sv[7] = (uint32_t)f->rbp; sv[8] = (uint32_t)f->rip; sv[9] = (uint32_t)f->rsp;
    sv[10] = (uint32_t)f->rflags;
    uint64_t old = T[i].sus_valid ? T[i].sus_old : T[i].sig_mask; T[i].sus_valid = 0;
    sv[11] = (uint32_t)old; sv[12] = (uint32_t)(old >> 32);
    T[i].sig_mask |= a->mask; if (!(a->flags & SA_NODEFER_)) T[i].sig_mask |= sbit(s);
    if (a->flags & SA_RESETHAND_) a->handler = 0;
    f->rip = handler; f->rsp = base; f->rax = (uint32_t)s; f->rdx = info; f->rcx = save;
    f->rflags &= ~0x400ull;                          /* direction flag clear, like Linux */
    sigs_delivered++;
    dbg("signal: handler for "); dbgn("signal ", (uint32_t)s); dbgn("  in pid ", (uint32_t)T[o].pid);
}
/* the scheduler is about to resume program n (its address space is active) */
static void sig_switch_in(int n, struct regs *f) {
    if (T[n].kind != 1 || T[n].in_block || (f->cs & 3) != 3) return;   /* inside a blocking call: it ends with EINTR first */
    if (!T[T[n].owner].sig_pending) return;
    int s = sig_pick(n, T[n].sig_mask);
    if (s && lsa[T[n].owner][s].handler > 1) sig_deliver(n, f, s);
}
/* at the end of every system call */
static void sig_on_return(struct regs *r) {
    if (!tcur || T[tcur].kind != 1 || T[tcur].state != T_READY) return;
    int o = T[tcur].owner;
    if (!T[o].sig_pending) return;
    int s = sig_pick(tcur, T[tcur].sig_mask);
    if (!s) return;
    if (s == 9 || lsa[o][s].handler == 0) { T[o].sig_pending &= ~sbit(s); sig_kill_proc(o, s); return; }
    if (lsa[o][s].handler == 1) { T[o].sig_pending &= ~sbit(s); return; }
    sig_deliver(tcur, r, s);
}
static int l_sigreturn(struct regs *r, int rt) {
    uint32_t base = (uint32_t)r->rsp - (rt ? 4u : 8u), save = base + 16 + 128;
    if (!uok(save, 52)) { sig_kill_proc(T[tcur].owner, 11); return LNORET; }
    uint32_t *sv = (uint32_t *)(uintptr_t)save;
    if (sv[0] != SIGF_MAGIC) { sig_kill_proc(T[tcur].owner, 11); return LNORET; }
    r->rax = sv[1]; r->rbx = sv[2]; r->rcx = sv[3]; r->rdx = sv[4]; r->rsi = sv[5]; r->rdi = sv[6]; r->rbp = sv[7];
    r->rip = sv[8]; r->rsp = sv[9]; r->rflags = (sv[10] & 0xCD5u) | 0x202u;   /* only the arithmetic flags + DF: never IOPL */
    r->cs = 0x1B; r->ss = 0x23;
    T[tcur].sig_mask = (((uint64_t)sv[12] << 32) | sv[11]) & ~sbit(9);
    return LNORET;
}
static int l_sigaction(int s, uint32_t act, uint32_t oact, int old) {
    if (s < 1 || s > 64) return -22;
    int o = T[tcur].owner; LSig *a = &lsa[o][s];
    if (oact) {
        if (!uok(oact, old ? 16 : 20)) return -14;
        uint32_t *w = (uint32_t *)(uintptr_t)oact;
        if (old) { w[0] = a->handler; w[1] = (uint32_t)a->mask; w[2] = a->flags; w[3] = a->restorer; }
        else { w[0] = a->handler; w[1] = a->flags; w[2] = a->restorer; w[3] = (uint32_t)a->mask; w[4] = (uint32_t)(a->mask >> 32); }
    }
    if (act) {
        if (s == 9 || s == 19) return -22;
        if (!uok(act, old ? 16 : 20)) return -14;
        const uint32_t *w = (const uint32_t *)(uintptr_t)act;
        if (old) { a->handler = w[0]; a->mask = w[1]; a->flags = w[2]; a->restorer = w[3]; }
        else { a->handler = w[0]; a->flags = w[1]; a->restorer = w[2]; a->mask = ((uint64_t)w[4] << 32) | w[3]; }
        if (a->handler == 1 || (a->handler == 0 && sig_default_ignore(s))) T[o].sig_pending &= ~sbit(s);
    }
    return 0;
}
static int l_sigprocmask(int how, uint32_t set, uint32_t oset, int wide) {
    uint64_t m = T[tcur].sig_mask;
    if (oset) { if (!uok(oset, wide ? 8 : 4)) return -14; uint32_t *w = (uint32_t *)(uintptr_t)oset; w[0] = (uint32_t)m; if (wide) w[1] = (uint32_t)(m >> 32); }
    if (set) {
        if (!uok(set, wide ? 8 : 4)) return -14;
        const uint32_t *w = (const uint32_t *)(uintptr_t)set; uint64_t v = w[0] | (wide ? (uint64_t)w[1] << 32 : 0);
        if (how == 0) m |= v; else if (how == 1) m &= ~v; else if (how == 2) m = v; else return -22;
        T[tcur].sig_mask = m & ~sbit(9);
    }
    return 0;
}
/* sigsuspend: wait with a temporary mask until a signal is handled (then EINTR, and the old mask comes back) */
static int l_sigsuspend(uint64_t tmp) {
    if (sig_pick(tcur, tmp)) {
        T[tcur].sus_old = T[tcur].sig_mask; T[tcur].sus_valid = 1; T[tcur].sig_mask = tmp & ~sbit(9);
        return -4;
    }
    return lblock();
}
static int l_kill(int pid, int s, int thread) {
    if (s < 0 || s > 64) return -22;
    int found = 0;
    for (int k = 1; k < NTASK; k++) {
        if (T[k].state == T_FREE || T[k].state == T_ZOMBIE) continue;
        int hit;
        if (thread) hit = T[k].pid == pid;
        else if (pid > 0) hit = T[k].owner == k && T[k].pid == pid;
        else if (pid == 0) hit = T[k].owner == k && T[k].pgid == T[T[tcur].owner].pgid;
        else if (pid == -1) hit = T[k].owner == k && k != T[tcur].owner && T[k].kind == 1;
        else hit = T[k].owner == k && T[k].pgid == -pid;
        if (!hit) continue;
        found = 1;
        if (s) sig_send(T[k].owner, s);
    }
    return found ? 0 : -3;                           /* ESRCH */
}

/* ---------------------------------------------------------------- fork / exec / wait */
static int proc_fork(struct regs *r, uint32_t flags, uint32_t ctid) {
    int p = T[tcur].owner;
    int c = task_alloc(); if (c < 0) return -11;     /* EAGAIN: no free slot */
    VSpace *keep = vsp;
    vsp = &vspaces[c];
    uint32_t shared_before = vm_cow_shared;
    if (!vm_new() || !vm_share_from(&vspaces[p])) { vm_free(vsp); vsp = keep; return -12; }
    vsp = keep;
    T[c].kstack = kmalloc(65536);
    if (!T[c].kstack) { vm_free(&vspaces[c]); return -12; }
    uint64_t top = ((uint64_t)(uintptr_t)T[c].kstack + 65536) & ~15ull;
    struct regs *f = (struct regs *)(uintptr_t)(top - sizeof(struct regs));
    kmemcpy(f, r, sizeof(struct regs));
    f->rax = 0;                                      /* fork() returns 0 in the child */
    T[c].rsp = (uint64_t)(uintptr_t)f; T[c].kstop = top;
    T[c].fs = T[tcur].fs; T[c].gs = T[tcur].gs; T[c].tls_base = T[tcur].tls_base; T[c].kind = T[p].kind;
    T[c].pid = next_pid++; T[c].t0 = ticks; T[c].code = 0; T[c].fg = 0; T[c].cpu_ticks = 0; T[c].owner = c;
    T[c].brk0 = T[p].brk0; T[c].brk = T[p].brk; T[c].mmap_top = T[p].mmap_top;
    T[c].clear_tid = (flags & 0x200000) ? ctid : 0;
    T[c].ppid = T[p].pid; T[c].pgid = T[p].pgid; T[c].child = 1; T[c].sig = 0; T[c].memfree = 0; T[c].in_block = 0; T[c].exited = 0;
    T[c].sig_pending = 0; T[c].sig_mask = T[tcur].sig_mask; T[c].sus_valid = 0;
    scpy(T[c].name, T[p].name, 32);
    __asm__ volatile("fxsave %0" : "=m"(fpu_area[c]));
    for (int k = 0; k < LFDN; k++) { lfd[c][k] = lfd[p][k]; if (lfd[c][k].kind) fd_ref(&lfd[c][k]); }
    scpy(lcwd[c], lcwd[p], 128); scpy(lpexe[c], lpexe[p], 128);
    for (int s = 0; s < 65; s++) lsa[c][s] = lsa[p][s];
    if (flags & 0x01000000) { uint8_t *q = vm_kptr(&vspaces[c], ctid); if (q && ((ctid & 0xFFF) <= 0xFFC)) *(uint32_t *)q = (uint32_t)T[c].pid; }   /* CLONE_CHILD_SETTID */
    T[c].state = T_READY;
    forks++;
    dbgn("fork: pages shared ", vm_cow_shared - shared_before);
    return T[c].pid;
}
static char ex_buf[16384];
static char *ex_av[97], *ex_ev[65];
static int proc_execve(struct regs *r, uint32_t upath, uint32_t uargv, uint32_t uenvp) {
    int o = T[tcur].owner;
    char path[256], t[256];
    if (!ustr(upath, t, 256)) return -14;
    if (kstreq(t, "/proc/self/exe")) scpy(path, lpexe[o], 256); else if (!lpath(upath, path)) return -14;
    /* copy the arguments + environment into the kernel before the old memory goes away */
    int used = 0, ac = 0, ec = 0;
    for (int pass = 0; pass < 2; pass++) {
        uint32_t base = pass ? uenvp : uargv; if (!base) continue;
        for (int i = 0; i < (pass ? 64 : 96); i++) {
            if (!uok(base + 4u * (uint32_t)i, 4)) return -14;
            uint32_t sp_ = *(const uint32_t *)(uintptr_t)(base + 4u * (uint32_t)i);
            if (!sp_) break;
            if (used > (int)sizeof(ex_buf) - 2) return -7;                    /* E2BIG */
            if (!ustr(sp_, ex_buf + used, (int)sizeof(ex_buf) - used)) return -14;
            char *s = ex_buf + used; used += (int)kstrlen(s) + 1;
            if (pass) ex_ev[ec++] = s; else ex_av[ac++] = s;
        }
    }
    if (!ac) { scpy(ex_buf + used, path, 256); ex_av[ac++] = ex_buf + used; }
    uint8_t *img; uint32_t size; int dir;
    int k = run_file_load(path, &img, &size, &dir);
    if (k == 0) return -2;                           /* ENOENT */
    if (dir) return -13;                             /* EACCES */
    if (k < 0) return -12;
    if (size < 4 || img[0] != 0x7F || img[1] != 'E' || img[2] != 'L' || img[3] != 'F') { kfree(img); return -8; }   /* ENOEXEC: shells run scripts themselves */
    int j = task_alloc(); if (j < 0) { kfree(img); return -11; }
    uint32_t entry, sp, brk;
    int ok = lin_build(j, img, size, ac, ex_av, ec, ex_ev, &entry, &sp, &brk);
    kfree(img);
    if (!ok) { vsp = &vspaces[o]; write_cr3(vsp->pml4); return -8; }
    /* the new program is built (and its address space is active): drop the old one, move the new into this slot */
    vm_free(&vspaces[o]);
    kmemcpy(&vspaces[o], &vspaces[j], sizeof(VSpace));
    vspaces[j].nframes = 0; vspaces[j].nlazy = 0; vspaces[j].active = 0;
    vsp = &vspaces[o]; vsp->active = 1;
    for (int q = 1; q < NTASK; q++) if (q != tcur && T[q].owner == o && T[q].state != T_FREE && T[q].state != T_ZOMBIE) { T[q].state = T_ZOMBIE; T[q].code = 0; }   /* other threads end */
    for (uint32_t q = 0; q < sizeof(struct regs); q++) ((uint8_t *)r)[q] = 0;
    r->rip = entry; r->rsp = sp; r->rflags = 0x202; r->cs = 0x1B; r->ss = 0x23;
    T[o].brk0 = T[o].brk = brk; T[o].mmap_top = 0x20000000u;
    T[tcur].tls_base = 0; T[tcur].gs = 0; T[tcur].clear_tid = 0;
    __asm__ volatile("mov %0, %%gs" : : "r"((uint16_t)0x23));
    const char *nm = path; for (const char *s = path; *s; s++) if (*s == '/') nm = s + 1;
    scpy(T[o].name, nm, 32); scpy(lpexe[o], path, 128);
    for (int s = 1; s < 65; s++) if (lsa[o][s].handler > 1) { lsa[o][s].handler = 0; lsa[o][s].flags = 0; }   /* caught -> default; ignored stays ignored */
    for (int q = 0; q < LFDN; q++) if (lfd[o][q].kind && (lfd[o][q].flags & O_CLOEXEC_)) { fd_unref(&lfd[o][q]); lfd[o][q].kind = 0; }
    __asm__ volatile("fninit");
    execs++;
    dbg("exec: "); dbg(path); dbg("\n");
    return LNORET;
}
static int l_wait4(int pid, uint32_t ustatus, uint32_t options, uint32_t urusage) {
    int me = T[tcur].owner, mypid = T[me].pid, any = 0;
    if (ustatus && !uok(ustatus, 4)) return -14;
    if (urusage && !uok(urusage, 72)) return -14;
    for (int i = 1; i < NTASK; i++) {
        if (T[i].owner != i || T[i].state == T_FREE || T[i].ppid != mypid || !T[i].child) continue;
        int match = pid == -1 || (pid > 0 && T[i].pid == pid) || (pid == 0 && T[i].pgid == T[me].pgid) || (pid < -1 && T[i].pgid == -pid);
        if (!match) continue;
        any = 1;
        if (T[i].state != T_ZOMBIE) continue;
        int busy = 0; for (int k = 1; k < NTASK; k++) if (k != i && T[k].owner == i && T[k].state != T_FREE && T[k].state != T_ZOMBIE) busy = 1;
        if (busy) continue;
        uint32_t st = T[i].sig ? (uint32_t)(T[i].sig & 0x7F) : (uint32_t)((T[i].code & 0xFF) << 8);
        if (ustatus) *(uint32_t *)(uintptr_t)ustatus = st;
        if (urusage) bzero_((uint8_t *)(uintptr_t)urusage, 72);
        int cp = T[i].pid;
        if (!T[i].memfree) { vm_free(&vspaces[i]); if (T[i].kstack) kfree(T[i].kstack); }
        for (int k = 1; k < NTASK; k++) if (k != i && T[k].owner == i && T[k].state == T_ZOMBIE) { if (T[k].kstack) kfree(T[k].kstack); T[k].kstack = 0; T[k].state = T_FREE; T[k].owner = k; }
        T[i].kstack = 0; T[i].state = T_FREE;
        return cp;
    }
    if (!any) return -10;                            /* ECHILD */
    if (options & 1) return 0;                       /* WNOHANG */
    if (sig_interrupt()) return -4;
    return lblock();
}
/* a program ended (exit, crash, signal): close its files (pipes see end-of-file), its children get the desktop as
   parent, and its own parent gets SIGCHLD */
static void proc_exit_hook(int o) {
    if (o <= 0 || T[o].exited) return;
    T[o].exited = 1;
    if (T[o].kind != 1) return;
    for (int k = 0; k < LFDN; k++) if (lfd[o][k].kind) { fd_unref(&lfd[o][k]); lfd[o][k].kind = 0; }
    for (int k = 1; k < NTASK; k++) if (k != o && T[k].owner == k && T[k].ppid == T[o].pid && T[k].state != T_FREE) T[k].ppid = 1;
    if (T[o].ppid > 1) { int p = task_find(T[o].ppid); if (p > 0 && T[p].kind == 1) sig_send(p, 17); }
    wake_blocked();
}

/* ---------------------------------------------------------------- the system calls */
static int proc_sys(struct regs *r, int n) {
    uint32_t a = (uint32_t)r->rbx, b = (uint32_t)r->rcx, c = (uint32_t)r->rdx, d = (uint32_t)r->rsi, e = (uint32_t)r->rdi;
    int o = T[tcur].owner;
    switch (n) {
    case 2: case 190: return proc_fork(r, 0, 0);                         /* fork, vfork (copy-on-write either way) */
    case 120:                                                            /* clone without CLONE_VM = fork (glibc's fork) */
        if (a & 0x100) return LNONE;                                     /* threads: linuxfs.c */
        { int pid = proc_fork(r, a, e);
          if (pid > 0 && (a & 0x100000) && uok(c, 4)) *(uint32_t *)(uintptr_t)c = (uint32_t)pid;   /* CLONE_PARENT_SETTID */
          return pid; }
    case 11: return proc_execve(r, a, b, c);
    case 7: return l_wait4((int)a, b, c, 0);                             /* waitpid */
    case 114: return l_wait4((int)a, b, c, d);                           /* wait4 */
    case 42: return l_pipe(a, 0);
    case 331: return l_pipe(a, b);                                       /* pipe2 */
    case 67: return l_sigaction((int)a, b, c, 1);                        /* sigaction (old) */
    case 174: return l_sigaction((int)a, b, c, 0);                       /* rt_sigaction */
    case 126: return l_sigprocmask((int)a, b, c, 0);
    case 175: return l_sigprocmask((int)a, b, c, 1);
    case 73: case 176: {                                                 /* sigpending, rt_sigpending */
        if (!uok(a, n == 176 ? 8 : 4)) return -14;
        uint64_t p = T[o].sig_pending & T[tcur].sig_mask; uint32_t *w = (uint32_t *)(uintptr_t)a;
        w[0] = (uint32_t)p; if (n == 176) w[1] = (uint32_t)(p >> 32); return 0; }
    case 72: return l_sigsuspend(c);                                     /* sigsuspend(0, 0, mask) */
    case 179: { if (!uok(a, 8)) return -14; const uint32_t *w = (const uint32_t *)(uintptr_t)a; return l_sigsuspend(w[0] | ((uint64_t)w[1] << 32)); }
    case 29: if (sig_interrupt()) return -4; return lblock();            /* pause */
    case 119: return l_sigreturn(r, 0);
    case 173: return l_sigreturn(r, 1);
    case 37: return l_kill((int)a, (int)b, 0);
    case 238: return l_kill((int)a, (int)b, 1);                          /* tkill */
    case 270: return l_kill((int)b, (int)c, 1);                          /* tgkill */
    case 27: return 0;                                                   /* alarm: not yet */
    case 172: if (a == 15) { char t[17]; if (ustr(b, t, 17)) scpy(T[o].name, t, 32); } return 0;   /* prctl: PR_SET_NAME; others accepted */
    case 187: case 239: return -38;                                      /* sendfile: programs fall back to read + write */
    case 64: return T[o].ppid;                                           /* getppid */
    case 57: {                                                           /* setpgid */
        int k = a ? task_find((int)a) : o; if (k <= 0) return -3;
        T[k].pgid = b ? (int)b : T[k].pid; return 0; }
    case 65: return T[o].pgid;                                           /* getpgrp */
    case 132: { if (!a) return T[o].pgid; int k = task_find((int)a); return k > 0 ? T[k].pgid : -3; }
    case 66: T[o].pgid = T[o].pid; return T[o].pid;                      /* setsid */
    case 147: return T[o].pgid;                                          /* getsid */
    case 85: case 305: {                                                 /* readlink(at): only /proc/self/exe */
        uint32_t up = n == 85 ? a : b, ub = n == 85 ? b : c, sz = n == 85 ? c : d;
        char t[64]; if (!ustr(up, t, 64)) return -14;
        if (!kstreq(t, "/proc/self/exe")) return LNONE;          /* a real symlink is answered in linuxfs.c */
        uint32_t L = (uint32_t)kstrlen(lpexe[o]); if (L > sz) L = sz;
        if (!uok(ub, L)) return -14;
        kmemcpy((void *)(uintptr_t)ub, lpexe[o], L); return (int)L; }
    case 205: case 80: return 0;                                         /* getgroups: none */
    case 206: case 81: case 213: case 214: case 23: case 46: case 203: case 204: case 208: case 210: return 0;   /* set*id: fine */
    case 43: { if (a && uok(a, 16)) { uint32_t *w = (uint32_t *)(uintptr_t)a; w[0] = T[o].cpu_ticks; w[1] = 0; w[2] = 0; w[3] = 0; } return (int)ticks; }   /* times */
    default: if (n >= 1000 && n < 1020) return gfx_sys(n, a, b, c, d, e); return LNONE;
    }
}
