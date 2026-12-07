/*
 * Multitasking - written from scratch.
 * Task 0 is the desktop (the kernel's main loop). Every Linux or Windows program is a task with its own kernel stack
 * and its own address space (vm.c). Switching happens in the interrupt path: isr_handler returns the register frame
 * of the task to resume, and isr_common restores it.
 *  - programs are pre-empted by the timer (every 10 ms) so a busy program can never freeze the desktop
 *  - the desktop hands the CPU over after every frame it draws (task_yield -> int 0x81)
 *  - sleeping programs use no CPU; exited or crashed programs become zombies until the desktop cleans them up
 *  - threads: a program can start more tasks that share its address space (Linux clone with CLONE_VM);
 *    exit_group, a crash or kill stops every thread of the program, and the memory is freed once
 */
enum { T_FREE, T_READY, T_SLEEP, T_ZOMBIE };
typedef struct {
    int state, pid, kind, fg, code;                  /* kind: 1 Linux, 2 Windows */
    char name[32];
    uint64_t rsp, kstop; uint8_t *kstack;           /* saved register frame, kernel stack */
    uint16_t fs; uint32_t wake, t0, brk0, brk, cpu_ticks;
    int owner;                                       /* slot whose address space this task runs in (itself, or its process for a thread) */
    uint32_t clear_tid;                              /* Linux CLONE_CHILD_CLEARTID / set_tid_address: zeroed when the thread exits */
    uint32_t tls_base; uint16_t gs;                  /* Linux thread-local storage: GDT slot 8 (selector 0x43) gets this base */
    uint32_t mmap_top;                               /* Linux mmap: next free address in the program's mmap area */
    /* Unix processes (process.c): parent, process group, signals */
    int ppid, pgid, child, sig, memfree, in_block, exited;   /* child: made by fork (exits quietly); sig: killed by this signal */
    uint64_t sig_pending, sig_mask, sus_old; int sus_valid;  /* pending: per process (main slot); mask: per thread */
} Task;
#define LBLOCK (-10000)                              /* a system call result: "not yet" - sleep a tick, then run the same call again */
#define LNORET (-10001)                              /* the call already set the registers (execve, sigreturn) */
#define LNONE  (-10002)                              /* process.c didn't handle this call */
static void proc_exit_hook(int o);                   /* process.c */
static void sig_sched(void);
static void sig_switch_in(int n, struct regs *f);
static void tty_reset(void);
static Task T[NTASK];
/* FPU / SSE registers: every task has its own copy (fxsave/fxrstor on each switch), so programs using floating
   point or SSE (glibc's memcpy, printf("%f")) never see another program's values */
static uint8_t fpu_area[NTASK][512] __attribute__((aligned(16)));
static void fpu_reset(int i) {
    for (int k = 0; k < 512; k++) fpu_area[i][k] = 0;
    fpu_area[i][0] = 0x7F; fpu_area[i][1] = 0x03;                       /* FCW 0x037F: the state after fninit */
    fpu_area[i][24] = 0x80; fpu_area[i][25] = 0x1F;                     /* MXCSR 0x1F80: SSE exceptions masked */
}
static int next_pid = 100;
static uint32_t ctx_switches;
static uint32_t slice_t0;                            /* when the running program got the CPU */
#define SLICE 3                                      /* ticks (30 ms) a program may run before the desktop's turn */
static void sched_tick(void) { if (tcur) T[tcur].cpu_ticks++; }
static int slice_over(void) { return (int32_t)(ticks - slice_t0) >= SLICE; }
static void task_init(void) { T[0].state = T_READY; T[0].pid = 1; scpy(T[0].name, "desktop", 32); }
static int task_alloc(void) {
    for (int i = 1; i < NTASK; i++) if (T[i].state == T_FREE) return i;
    return -1;
}
/* make task i runnable: its first "return from interrupt" jumps into the program in user mode */
static int task_start(int i, uint32_t entry, uint32_t sp, uint16_t fs, const char *name, int kind) {
    T[i].kstack = kmalloc(65536);
    if (!T[i].kstack) return -1;
    uint64_t top = ((uint64_t)(uintptr_t)T[i].kstack + 65536) & ~15ull;
    struct regs *f = (struct regs *)(uintptr_t)(top - sizeof(struct regs));
    for (uint32_t k = 0; k < sizeof(struct regs); k++) ((uint8_t *)f)[k] = 0;
    f->rip = entry; f->cs = 0x1B; f->rflags = 0x202; f->rsp = sp; f->ss = 0x23;
    T[i].rsp = (uint64_t)(uintptr_t)f; T[i].kstop = top; T[i].fs = fs; T[i].kind = kind;
    T[i].pid = next_pid++; T[i].t0 = ticks; T[i].code = 0; T[i].fg = 0; T[i].cpu_ticks = 0;
    T[i].owner = i; T[i].clear_tid = 0; T[i].tls_base = 0; T[i].gs = 0; T[i].mmap_top = 0x20000000u;
    T[i].ppid = 1; T[i].pgid = T[i].pid; T[i].child = 0; T[i].sig = 0; T[i].memfree = 0; T[i].in_block = 0; T[i].exited = 0;
    T[i].sig_pending = T[i].sig_mask = T[i].sus_old = 0; T[i].sus_valid = 0;
    fpu_reset(i);
    scpy(T[i].name, name, 32);
    T[i].state = T_READY;
    return T[i].pid;
}
static void task_exit(int code) { if (tcur) { T[tcur].code = code; T[tcur].state = T_ZOMBIE; need_resched = 1; } }
static uint32_t threads_started;
/* the whole program: every thread that shares this task's address space */
static void task_exit_group(int code) {
    if (!tcur) return;
    int o = T[tcur].owner;
    for (int k = 1; k < NTASK; k++) if (k != tcur && T[k].owner == o && (T[k].state == T_READY || T[k].state == T_SLEEP)) { T[k].code = code; T[k].state = T_ZOMBIE; }
    T[o].code = code;
    task_exit(code);
    proc_exit_hook(o);
}
/* Linux clone() with CLONE_VM: a new thread in the same address space. The child resumes right after the
   system call with eax = 0 on its own stack; the parent gets the new thread id. */
static int task_clone(struct regs *r, uint32_t flags, uint32_t stack, uint32_t ctid, const uint32_t *tls_desc) {
    if (!(flags & 0x100)) return -38;                       /* no CLONE_VM = fork: not supported yet */
    int i = task_alloc(); if (i < 0) return -11;            /* EAGAIN: no free task slot */
    T[i].kstack = kmalloc(65536); if (!T[i].kstack) return -12;
    uint64_t top = ((uint64_t)(uintptr_t)T[i].kstack + 65536) & ~15ull;
    struct regs *f = (struct regs *)(uintptr_t)(top - sizeof(struct regs));
    for (uint32_t k = 0; k < sizeof(struct regs); k++) ((uint8_t *)f)[k] = ((uint8_t *)r)[k];
    f->rax = 0; if (stack) f->rsp = stack;
    T[i].rsp = (uint64_t)(uintptr_t)f; T[i].kstop = top; T[i].fs = T[tcur].fs; T[i].kind = T[tcur].kind;
    T[i].pid = next_pid++; T[i].t0 = ticks; T[i].code = 0; T[i].fg = 0; T[i].cpu_ticks = 0;
    T[i].owner = T[tcur].owner; T[i].clear_tid = (flags & 0x200000) ? ctid : 0;
    T[i].tls_base = T[tcur].tls_base; T[i].gs = T[tcur].gs;
    T[i].ppid = T[tcur].ppid; T[i].pgid = T[tcur].pgid; T[i].child = T[tcur].child; T[i].sig = 0; T[i].memfree = 0; T[i].in_block = 0; T[i].exited = 0;
    T[i].sig_pending = 0; T[i].sig_mask = T[tcur].sig_mask; T[i].sus_valid = 0;
    if ((flags & 0x80000) && tls_desc) { T[i].tls_base = tls_desc[1]; T[i].gs = 0x43; }   /* CLONE_SETTLS: the new thread's own TLS */
    __asm__ volatile("fxsave %0" : "=m"(fpu_area[i]));                 /* the thread starts with the caller's FPU state */
    scpy(T[i].name, T[tcur].name, 24); scat(T[i].name, " thread");
    T[i].state = T_READY; threads_started++;
    return T[i].pid;
}
static void task_sleep(uint32_t t) { if (tcur) { T[tcur].wake = ticks + t; T[tcur].state = T_SLEEP; need_resched = 1; } }
/* a blocking system call that can't finish yet: sleep one tick (or until woken) and run the call again */
static int lblock(void) { T[tcur].in_block = 1; task_sleep(1); return LBLOCK; }
/* wake every task waiting in a blocking call (new pipe data, a key, a child exited) */
static void wake_blocked(void) { for (int i = 1; i < NTASK; i++) if (T[i].state == T_SLEEP && T[i].in_block) T[i].state = T_READY; }
/* is a signal waiting that should interrupt the current task's blocking call? */
static int sig_interrupt(void) { return (T[T[tcur].owner].sig_pending & ~T[tcur].sig_mask) != 0; }
static int tasks_alive(void) { int n = 0; for (int i = 1; i < NTASK; i++) if (T[i].state == T_READY || T[i].state == T_SLEEP) n++; return n; }
static void task_yield(void) { for (int i = 1; i < NTASK; i++) if (T[i].state != T_FREE) { __asm__ volatile("int $0x81"); return; } }
/* pick the next task and switch to it (called from the interrupt path) */
static struct regs *sched_switch(struct regs *r) {
    T[tcur].rsp = (uint64_t)(uintptr_t)r;
    for (int i = 1; i < NTASK; i++) if (T[i].state == T_SLEEP && (int32_t)(ticks - T[i].wake) >= 0) T[i].state = T_READY;
    sig_sched();                                                 /* signals: stop killed programs, wake ones with a handler to run */
    static int last_user;
    int n = 0;                                                   /* after a program: always back to the desktop */
    if (tcur == 0)                                               /* from the desktop: next program, round robin */
        for (int k = 1; k <= NTASK; k++) { int j = (last_user + k) % NTASK; if (j && T[j].state == T_READY) { n = j; break; } }
    if (n) last_user = n;
    if (n != tcur) {
        ctx_switches++;
        __asm__ volatile("fxsave %0" : "=m"(fpu_area[tcur]));
        __asm__ volatile("fxrstor %0" : : "m"(fpu_area[n]));
    }
    tcur = n; slice_t0 = ticks;
    if (n == 0) { vm_kernel(); vsp = 0; }
    else {
        vsp = &vspaces[T[n].owner]; write_cr3(vsp->pml4);
        tss.rsp0 = T[n].kstop;                                   /* where the CPU puts this program's interrupts */
        __asm__ volatile("mov %0, %%ds; mov %0, %%es" : : "r"((uint16_t)0x23));
        if (T[n].gs == 0x43) gdt_set(8, T[n].tls_base, 0xFFFFF, 0xF2, 0xCF);   /* this thread's TLS block */
        __asm__ volatile("mov %0, %%gs" : : "r"(T[n].gs ? T[n].gs : (uint16_t)0x23));
        __asm__ volatile("mov %0, %%fs" : : "r"(T[n].fs));
        sig_switch_in(n, (struct regs *)(uintptr_t)T[n].rsp);   /* a caught signal: run its handler first */
    }
    return (struct regs *)(uintptr_t)T[n].rsp;
}
static int task_find(int pid) { for (int i = 1; i < NTASK; i++) if (T[i].state != T_FREE && T[i].pid == pid) return i; return -1; }
static void term_prompt(void);
/* desktop side: clean up finished programs and report them in the terminal */
static void tasks_reap(void) {
    for (int i = 1; i < NTASK; i++) {
        if (T[i].state != T_ZOMBIE) continue;
        if (T[i].owner != i) {                                  /* a thread: its program goes on (or is being reaped too) */
            dbg("task: thread "); dbgn("exited, id ", (uint32_t)T[i].pid);
            kfree(T[i].kstack); T[i].kstack = 0; T[i].state = T_FREE; T[i].owner = i; continue;
        }
        int busy = 0; for (int k = 1; k < NTASK; k++) if (k != i && T[k].owner == i && T[k].state != T_FREE && T[k].state != T_ZOMBIE) busy = 1;
        if (busy) continue;                                     /* threads still use its memory */
        if (T[i].child && T[i].ppid > 1) {                      /* made by fork: its parent collects the exit code (wait4) */
            int p = task_find(T[i].ppid);
            if (p > 0 && T[p].state != T_ZOMBIE) {
                if (!T[i].memfree) { vm_free(&vspaces[i]); if (T[i].kstack) kfree(T[i].kstack); T[i].kstack = 0; T[i].memfree = 1; }
                continue;
            }
        }
        if (T[i].child) {                                       /* an orphan child: clean up quietly */
            if (!T[i].memfree) { vm_free(&vspaces[i]); if (T[i].kstack) kfree(T[i].kstack); }
            T[i].kstack = 0; T[i].state = T_FREE; continue;
        }
        if (T[i].fg) {
            puts("  [exited with code "); if (T[i].code < 0) { putc('-'); putu((uint32_t)-T[i].code); } else putu((uint32_t)T[i].code);
            puts(" after "); putu((ticks - T[i].t0) * 10); puts(" ms]\n");
            if (term_fg_pid == T[i].pid) { term_fg_pid = 0; tty_reset(); term_prompt(); term_replay(); }
        } else { puts("  [background "); puts(T[i].name); puts(" finished, code "); if (T[i].code < 0) putc('-'); putu((uint32_t)(T[i].code < 0 ? -T[i].code : T[i].code)); puts("]"); putc(10); }
        dbg("task: "); dbg(T[i].name); dbgn(" exited, pages freed: ", (uint32_t)vspaces[i].nframes);
        vm_free(&vspaces[i]); kfree(T[i].kstack); T[i].kstack = 0; T[i].state = T_FREE;
    }
}
static void task_kill(int i, int code);
static void term_stop_fg(void) { int i = task_find(term_fg_pid); if (i > 0) { puts("^C"); putc(10); task_kill(i, -9); } }
static void task_kill(int i, int code) {
    if (i <= 0 || T[i].state == T_FREE || T[i].state == T_ZOMBIE) return;
    T[i].code = code; T[i].state = T_ZOMBIE;
    if (T[i].owner == i) for (int k = 1; k < NTASK; k++) if (k != i && T[k].owner == i && T[k].state != T_FREE) { T[k].code = code; T[k].state = T_ZOMBIE; }
    if (T[i].owner == i) proc_exit_hook(i);
    if (i == tcur || T[tcur].owner == i) need_resched = 1;
}
/* "prog &" runs in the background; otherwise the terminal waits for it (the rest of the desktop keeps running) */
static int bg_strip(char *line) {
    int L = (int)kstrlen(line); if (L < 2 || line[L - 1] != '&') return 0;
    line[--L] = 0; while (L && line[L - 1] == ' ') line[--L] = 0;
    return 1;
}
static void task_launched(int pid, int bg) {
    if (bg) { puts("  [started in the background, pid "); putu((uint32_t)pid); puts("]"); putc(10); return; }
    int i = task_find(pid); if (i > 0) { T[i].fg = 1; term_fg_pid = pid; }
}
static void task_foreground(int pid) { int i = task_find(pid); if (i > 0) { T[i].fg = 1; term_fg_pid = pid; } }
static int tasks_cmd(char *line) {
    if (kstreq(line, "tasks") || kstreq(line, "top") || kstreq(line, "procs")) {
        puts("  PID   STATE     PAGES  SHARED  CPU ms  NAME\n");
        for (int i = 0; i < NTASK; i++) {
            if (T[i].state == T_FREE) continue;
            puts("  "); putu((uint32_t)T[i].pid); puts(T[i].pid < 10 ? "     " : T[i].pid < 100 ? "    " : "   ");
            puts(T[i].state == T_READY ? "running   " : T[i].state == T_SLEEP ? "sleeping  " : "finished  ");
            uint32_t pg = (i && T[i].owner == i) ? (uint32_t)vspaces[i].nframes : 0;
            uint32_t sh = (i && T[i].owner == i) ? (uint32_t)vm_shared_pages(&vspaces[i]) : 0;
            putu(pg); puts(pg < 10 ? "      " : pg < 100 ? "     " : "    ");
            putu(sh); puts(sh < 10 ? "       " : sh < 100 ? "      " : "     ");
            putu(T[i].cpu_ticks * 10); puts("     "); puts(T[i].name); putc(10);
        }
        puts("  task switches so far: "); putu(ctx_switches); puts("   threads started: "); putu(threads_started); putc(10);
        puts("  copy-on-write: "); putu(vm_cow_shared); puts(" pages shared, ");
        putu(pmm_shared_now); puts(" still shared, "); putu(vm_cow_copies); puts(" copied on write\n");
        dbgn("task: copy-on-write pages shared ", vm_cow_shared);
        dbgn("task: copy-on-write still shared ", pmm_shared_now);
        dbgn("task: copy-on-write copied ", vm_cow_copies);
        return 1;
    }
    if (kstarts(line, "kill ")) {
        int pid = 0; for (const char *p = line + 5; *p >= '0' && *p <= '9'; p++) pid = pid * 10 + (*p - '0');
        int i = task_find(pid);
        if (i <= 0) puts("  no such program\n"); else { task_kill(i, -9); puts("  stopped "); puts(T[i].name); putc(10); }
        return 1;
    }
    return 0;
}
