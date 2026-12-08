/*
 * Linux compatibility, milestone 2 - written from scratch.
 * The system calls a normal C program built with glibc (gcc -m32 -static) needs:
 *  - files: open/openat/close/read/write/readv/writev/pread/pwrite/lseek/_llseek, stat64/fstat64/fstatat64/statx,
 *    getdents64, mkdir, unlink, rmdir, rename, access, getcwd, chdir, dup/dup2/dup3, fcntl, ioctl (terminal size)
 *    Files live on Tenketsu's own disk (TKFS2) or on a FAT32 USB stick under /usb.
 *  - memory: mmap2/mmap (anonymous and private file maps; pages arrive on first touch), munmap, mprotect, madvise
 *  - thread-local storage: set_thread_area gives each thread its own GS segment (GDT slot 8); clone CLONE_SETTLS
 *  - time: clock_gettime(64), clock_getres, gettimeofday, clock_nanosleep(64)
 *  - the rest of glibc's start-up: rt_sigaction/rt_sigprocmask (accepted, no signal delivery yet), set_robust_list,
 *    rseq (not supported - glibc copes), prlimit64, getrandom, sched_getaffinity, sysinfo, uid/gid calls
 * Sockets (TCP clients, UDP, DNS): kind 6. Small virtual files such as /etc/hosts: kind 7.
 * A call that has to wait sleeps one tick and runs again. Fork, pipes, and signals are in process.c.
 * munmap forgets the pages (the frames are released when the program exits). mprotect is accepted and does nothing:
 * every page is left writable, which is what the dynamic linker needs when it fills in a library.
 */
#define LFDN 32
typedef struct { uint8_t kind, dir; uint16_t acc; uint32_t flags, ino, clus, size, pos; } LFd;   /* kind: 0 free, 1 terminal, 2 TKFS, 3 FAT (/usb), 4 /dev/null, 5 pipe (ino = pipe number), 6 socket (ino = socket number), 7 a small virtual file (/etc/hosts and friends) */
/* process.c: keyboard input, pipes, the process system calls */
static int tty_read(uint32_t buf, uint32_t n);
static int pipe_read(LFd *f, uint32_t buf, uint32_t n);
static int pipe_write(LFd *f, uint32_t buf, uint32_t n);
static uint32_t pipe_avail(LFd *f);
static void fd_ref(LFd *f);
static void fd_unref(LFd *f);
static int tty_ioctl(uint32_t req, uint32_t arg);
static int proc_sys(struct regs *r, int n);
static int pipe_events(LFd *f);                    /* process.c: poll bits for a pipe */
static int tty_events(void);
static void sig_send(int o, int s);
static int etc_text(int id, char *buf, int cap);   /* net.c: /etc/hosts, resolv.conf, ... */
static int l_sock_read(LFd *f, uint32_t buf, uint32_t n);
static int l_sock_write(LFd *f, uint32_t buf, uint32_t n);
static int l_etc_read(LFd *f, uint32_t buf, uint32_t n);
#define O_CLOEXEC_ 0x80000u
static LFd lfd[NTASK][LFDN];                       /* one table per program (its main task's slot) */
static uint8_t poll_on[NTASK];                     /* a poll() that is waiting: so a retry keeps the same deadline */
static uint32_t poll_dead[NTASK], poll_ufds[NTASK], poll_nfds[NTASK];
static int poll_to[NTASK];
static char lcwd[NTASK][128];                      /* each program's own current folder */
static uint32_t lin_files_opened, lin_mmaps, lin_rt0, lin_rng;

static int vm_present(uint32_t va) {
    uint64_t *P2 = P2V(vsp->pd); uint32_t di = va >> 21;
    if (!(P2[di] & 1)) return 0;
    uint64_t *P1 = P2V(P2[di] & ~0xFFFull);
    return (P1[(va >> 12) & 511] & 1) != 0;
}
/* is [a, a+n) the program's own memory? pages in a lazy range (stack, mmap) are given memory now */
static int uok(uint32_t a, uint32_t n) {
    if (!vsp || !uptr(a, n)) return 0;
    if (!n) return 1;
    for (uint32_t pg = a & ~0xFFFu; pg < a + n && pg >= (a & ~0xFFFu); pg += 4096) {
        if (vm_present(pg)) continue;
        int lz = 0; for (int i = 0; i < vsp->nlazy; i++) if (pg >= vsp->lazy_lo[i] && pg < vsp->lazy_hi[i]) lz = 1;
        if (!lz || !vm_map(pg)) return 0;
    }
    return 1;
}
/* copy a NUL-terminated string from the program */
static int ustr(uint32_t a, char *out, int max) {
    for (int i = 0; i < max; i++) {
        if ((i == 0 || ((a + i) & 0xFFF) == 0) && !uok(a + (uint32_t)i, 1)) return 0;
        out[i] = *(const char *)(uintptr_t)(a + (uint32_t)i);
        if (!out[i]) return 1;
    }
    out[max - 1] = 0; return 1;
}
/* "/a/./b/../c" -> "/a/c" */
static void pnorm(char *p) {
    char out[256]; int o = 0; const char *s = p;
    out[o++] = '/';
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *e = s; while (*e && *e != '/') e++;
        int L = (int)(e - s);
        if (L == 1 && s[0] == '.') { s = e; continue; }
        if (L == 2 && s[0] == '.' && s[1] == '.') { if (o > 1) { o--; while (o > 1 && out[o - 1] != '/') o--; } s = e; continue; }
        if (o > 1 && out[o - 1] != '/') out[o++] = '/';
        for (int i = 0; i < L && o < 254; i++) out[o++] = s[i];
        s = e;
    }
    if (o > 1 && out[o - 1] == '/') o--;
    out[o] = 0; scpy(p, out, 256);
}
/* program path -> absolute, normalised path (relative paths start in the program's own folder) */
static int lpath(uint32_t ua, char *p) {
    char t[256]; if (!ustr(ua, t, 256)) return 0;
    if (t[0] == '/') scpy(p, t, 256);
    else { scpy(p, lcwd[T[tcur].owner], 256); scat(p, "/"); int L = (int)kstrlen(p); scpy(p + L, t, 256 - L); }
    pnorm(p); return 1;
}
static int is_usb(const char *p) { return p[0] == '/' && p[1] == 'u' && p[2] == 's' && p[3] == 'b' && (p[4] == 0 || p[4] == '/'); }
/* what is at this path?  1 TKFS, 3 FAT, 4 /dev/null, 1x terminal; 0 = missing */
typedef struct { int kind, dir, lnk; uint32_t ino, clus, size, mtime, uid, mode; } LObj;   /* mode bit 16 set means the permission bits are real; lnk = the path itself is a symlink */
static int etc_id(const char *p) {
    if (kstreq(p, "/etc/hosts")) return 1;
    if (kstreq(p, "/etc/resolv.conf")) return 2;
    if (kstreq(p, "/etc/nsswitch.conf")) return 3;
    if (kstreq(p, "/etc/services")) return 4;
    if (kstreq(p, "/etc/host.conf")) return 5;
    if (kstreq(p, "/etc/protocols")) return 6;
    if (kstreq(p, "/etc/gai.conf")) return 7;             /* which address family getaddrinfo tries first */
    return 0;
}
static int lfind_do(const char *p, LObj *o, int follow) {
    o->kind = 0; o->dir = 0; o->lnk = 0; o->ino = o->clus = o->size = o->mtime = o->uid = o->mode = 0;
    int eid = etc_id(p);
    if (eid) { char tmp[480]; int n = etc_text(eid, tmp, 480); o->kind = 7; o->ino = (uint32_t)eid; o->size = n > 0 ? (uint32_t)n : 0; return 1; }
    if (kstreq(p, "/dev/null")) { o->kind = 4; return 1; }
    if (kstreq(p, "/dev/tty") || kstreq(p, "/dev/stdout") || kstreq(p, "/dev/stderr") || kstreq(p, "/dev/stdin")) { o->kind = 1; return 1; }
    if (is_usb(p)) {
        uint32_t c, sz, loc; int d;
        if (!fat_lookup2(p, &c, &sz, &d, &loc)) return 0;
        o->kind = 3; o->dir = d; o->clus = c; o->size = sz; o->ino = loc; return 1;
    }
    if (!vfs_ok) return 0;
    uint32_t ino = follow ? vfs_lookup(p) : vfs_lookup_nofollow(p); if (!ino) return 0;
    Inode n; iget(ino, &n);
    o->kind = 2; o->dir = n.type == IT_DIR; o->lnk = n.type == IT_LNK; o->ino = ino; o->size = n.size; o->mtime = n.mtime;
    o->uid = n.uid;
    { uint32_t perm = (n.mode & 0x8000u) ? (n.mode & 07777u) : (n.type == IT_DIR ? 0755u : n.type == IT_LNK ? 0777u : 0644u); o->mode = 0x10000u | perm; }
    return 1;
}
static int lfind(const char *p, LObj *o) { return lfind_do(p, o, 1); }
static LFd *fdp(int fd) { if (fd < 0 || fd >= LFDN) return 0; LFd *f = &lfd[T[tcur].owner][fd]; return f->kind ? f : 0; }
static int fd_new(int from) { LFd *t = lfd[T[tcur].owner]; for (int i = from; i < LFDN; i++) if (!t[i].kind) return i; return -24; }   /* EMFILE */
static void lin_fds_init(int ti, const char *cwd) {
    for (int i = 0; i < LFDN; i++) lfd[ti][i].kind = 0;
    poll_on[ti] = 0;
    for (int i = 0; i < 3; i++) { lfd[ti][i].kind = 1; lfd[ti][i].acc = 2; lfd[ti][i].dir = 0; lfd[ti][i].pos = 0; lfd[ti][i].flags = 2; }
    if (!cwd) cwd = cwd_path;
    scpy(lcwd[ti], cwd[0] == '/' ? cwd : "/", 128);
}
static void lput64(uint8_t *b, uint64_t v) { for (int i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i)); }
static void lput32(uint8_t *b, uint32_t v) { for (int i = 0; i < 4; i++) b[i] = (uint8_t)(v >> (8 * i)); }
static void bzero_(uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) b[i] = 0; }
static uint32_t luid(const LObj *o) { return o->kind == 2 ? (o->uid ? o->uid : users_admin_uid()) : 1000; }   /* a missing owner is the admin */
static uint32_t lmode(const LObj *o) {
    if (o->kind == 6) return 0140666;                                   /* socket */
    if (o->kind == 5) return 0010600;                                   /* pipe */
    if (o->kind == 1 || o->kind == 4) return 0020666;
    if (o->kind == 7) return 0100644;                                   /* virtual /etc file */
    if (o->kind == 2) {
        uint32_t perm = (o->mode & 0x10000u) ? (o->mode & 07777u) : (o->dir ? 0755u : o->lnk ? 0777u : 0644u);
        if (o->lnk) return 0120000u | perm;                             /* S_IFLNK */
        return (o->dir ? 0040000u : 0100000u) | perm;
    }
    return o->dir ? 0040755 : 0100644;
}
/* struct stat64 (i386, 96 bytes) */
static int fill_stat64(uint32_t ua, const LObj *o) {
    if (!uok(ua, 96)) return -14;
    uint8_t *b = (uint8_t *)(uintptr_t)ua; bzero_(b, 96);
    uint32_t ino = o->kind == 2 ? o->ino : o->kind == 3 ? o->clus : 1;
    lput64(b + 0, (uint64_t)o->kind); lput32(b + 12, ino); lput32(b + 16, lmode(o)); lput32(b + 20, 1);
    lput32(b + 24, luid(o)); lput32(b + 28, 1000); lput64(b + 44, o->size); lput32(b + 52, 4096); lput64(b + 56, (o->size + 511) / 512);
    lput32(b + 64, o->mtime); lput32(b + 72, o->mtime); lput32(b + 80, o->mtime); lput64(b + 88, ino);
    return 0;
}
/* struct statx (256 bytes) */
static int fill_statx(uint32_t ua, const LObj *o) {
    if (!uok(ua, 256)) return -14;
    uint8_t *b = (uint8_t *)(uintptr_t)ua; bzero_(b, 256);
    uint32_t ino = o->kind == 2 ? o->ino : o->kind == 3 ? o->clus : 1;
    lput32(b + 0, 0x7FF); lput32(b + 4, 4096); lput32(b + 16, 1); lput32(b + 20, luid(o)); lput32(b + 24, 1000);
    b[28] = (uint8_t)lmode(o); b[29] = (uint8_t)(lmode(o) >> 8);
    lput64(b + 32, ino); lput64(b + 40, o->size); lput64(b + 48, (o->size + 511) / 512);
    lput64(b + 64, o->mtime); lput64(b + 80, o->mtime); lput64(b + 96, o->mtime); lput64(b + 112, o->mtime);
    lput32(b + 136, 0); lput32(b + 140, (uint32_t)o->kind);
    return 0;
}
static void fd_obj(const LFd *f, LObj *o) {
    o->kind = f->kind; o->dir = f->dir; o->lnk = 0; o->ino = f->ino; o->clus = f->clus; o->size = f->size; o->mtime = 0; o->uid = 0; o->mode = 0;
    if (f->kind == 2) {
        Inode n; iget(f->ino, &n); o->size = n.size; o->mtime = n.mtime; o->uid = n.uid; o->dir = n.type == IT_DIR;
        uint32_t perm = (n.mode & 0x8000u) ? (n.mode & 07777u) : (n.type == IT_DIR ? 0755u : 0644u);
        o->mode = 0x10000u | perm;
    }
    if (f->kind == 5) o->size = pipe_avail((LFd *)f);
}
static void term_write(const char *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) { putc(p[i]); ser_putc(p[i]); } }
static int l_read(int fd, uint32_t buf, uint32_t n) {
    LFd *f = fdp(fd); if (!f) return -9;
    if ((f->acc & 3) == 1) return -9;
    if (f->dir) return -21;
    if (!uok(buf, n)) return -14;
    if (f->kind == 1) return tty_read(buf, n);                         /* the keyboard (process.c line discipline) */
    if (f->kind == 4) return 0;
    if (f->kind == 5) return pipe_read(f, buf, n);
    if (f->kind == 6) return l_sock_read(f, buf, n);
    if (f->kind == 7) return l_etc_read(f, buf, n);
    int r = 0;
    if (f->kind == 2) r = vfs_read(f->ino, f->pos, (void *)(uintptr_t)buf, n);
    else if (f->kind == 3) r = fat_read(f->clus, f->size, f->pos, (uint8_t *)(uintptr_t)buf, n);
    if (r > 0) f->pos += (uint32_t)r;
    return r;
}
static int l_write(int fd, uint32_t buf, uint32_t n) {
    LFd *f = fdp(fd); if (!f) return -9;
    if ((f->acc & 3) == 0) return -9;
    if (!uok(buf, n)) return -14;
    if (f->kind == 1) { term_write((const char *)(uintptr_t)buf, n); return (int)n; }
    if (f->kind == 4) return (int)n;
    if (f->kind == 5) return pipe_write(f, buf, n);
    if (f->kind == 6) return l_sock_write(f, buf, n);
    if (f->kind == 7) return -30;                                     /* virtual /etc files are read-only */
    if (f->kind == 3) {                                               /* FAT32 on /usb */
        if (f->flags & 0x400) f->pos = f->size;                       /* O_APPEND */
        int r = fat_write(&f->clus, &f->size, f->ino, f->pos, (const uint8_t *)(uintptr_t)buf, n);
        if (r > 0) f->pos += (uint32_t)r;
        return r;
    }
    if (f->kind != 2) return -30;                                     /* EROFS */
    if (f->flags & 0x400) f->pos = vfs_size(f->ino);                   /* O_APPEND */
    int r = vfs_write(f->ino, f->pos, (const void *)(uintptr_t)buf, n);
    if (r > 0) f->pos += (uint32_t)r;
    return r < 0 ? -28 : r;
}
/* search (x) on every folder above the last name. 1 = allowed, 0 = EACCES */
static int path_may_search(const char *path) {
    if (login_admin || !vfs_ok || is_usb(path)) return 1;
    char tmp[256]; scpy(tmp, path, 256);
    int L = (int)kstrlen(tmp);
    while (L > 1 && tmp[L - 1] == '/') tmp[--L] = 0;
    while (L > 1 && tmp[L - 1] != '/') L--;
    tmp[L] = 0;
    { Inode n; iget(1, &n); if (!cred_may(n.uid, n.mode, 1, 1)) return 0; }
    if (!tmp[0] || (tmp[0] == '/' && !tmp[1])) return 1;
    uint32_t cur = 1; const char *s = tmp;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        char part[58]; int k = 0; while (*s && *s != '/' && k < 57) part[k++] = *s++;
        part[k] = 0;
        uint32_t nxt = dir_find(cur, part);
        if (!nxt) return 1;                                            /* missing: the caller reports "no such file" */
        Inode n; iget(nxt, &n);
        if (!cred_may(n.uid, n.mode, n.type == IT_DIR, 1)) return 0;
        cur = nxt;
    }
    return 1;
}
/* 0 = the folder may be changed, -13 = EACCES, -2 = the folder is not there */
static int parent_may_write(const char *path) {
    if (login_admin || !vfs_ok || is_usb(path)) return 0;
    char last[58]; uint32_t dir = vfs_parent(path, last);
    if (!dir || !last[0]) return -2;
    return vfs_may(dir, 3) ? 0 : -13;
}
static int ino_perm(uint32_t ino, int need) { return vfs_may(ino, need); }
static int l_open(uint32_t upath, uint32_t flags) {
    char p[256]; if (!lpath(upath, p)) return -14;
    int acc = (int)(flags & 3), creat = (flags & 0x40) != 0, excl = (flags & 0x80) != 0, trunc = (flags & 0x200) != 0, wantdir = (flags & 0x10000) != 0;
    LObj o; int have = lfind(p, &o);
    if (!path_may_search(p)) return -13;                               /* EACCES: a folder on the way cannot be searched */
    if (have && creat && excl) return -17;                             /* EEXIST */
    if (!have) {
        if (!creat) return -2;                                         /* ENOENT */
        if (is_usb(p)) {
            uint32_t c, loc; int cr = fat_create(p, 0, &c, &loc);
            (void)c; (void)loc;
            if (cr < 0) return cr;
            if (!lfind(p, &o)) return -5;
        } else {
            if (!vfs_ok) return -30;
            int pe = parent_may_write(p); if (pe) return pe;
            uint32_t ino = vfs_create(p, IT_FILE); if (!ino) return -2;
            if (!lfind(p, &o)) return -2;
        }
    }
    if (wantdir && !o.dir) return -20;                                  /* ENOTDIR */
    if (o.dir && acc) return -21;                                       /* EISDIR */
    if (o.kind == 3 && trunc && acc && !o.dir) { int tr = fat_truncate(&o.clus, &o.size, o.ino); if (tr < 0) return tr; }
    if (o.kind == 2) {
        int need = o.dir ? 4 : (acc == 0 ? 4 : acc == 1 ? 2 : 6);       /* read, write, or both */
        if (trunc && !o.dir) need |= 2;
        if (!ino_perm(o.ino, need)) return -13;                        /* EACCES */
    }
    if (o.kind == 2 && trunc && acc && !o.dir) { vfs_truncate(o.ino); o.size = 0; }
    int fd = fd_new(0); if (fd < 0) return fd;
    LFd *f = &lfd[T[tcur].owner][fd];
    f->kind = (uint8_t)o.kind; f->dir = (uint8_t)o.dir;
    f->acc = (uint16_t)(acc == 0 ? 4 : acc == 1 ? 1 : 2);               /* 4 = read-only ((acc & 3) == 0 blocks writes), 1 = write-only */
    f->flags = flags; f->ino = o.ino; f->clus = o.clus; f->size = o.size; f->pos = 0;
    lin_files_opened++;
    return fd;
}
/* getdents64: struct linux_dirent64 { u64 ino; i64 off; u16 reclen; u8 type; char name[]; } */
typedef struct { uint8_t *buf; uint32_t cap, used, skip, idx; int full; } DentCtx;
static int dent_put(DentCtx *c, const char *name, uint32_t ino, int dir) {
    uint32_t L = (uint32_t)kstrlen(name), rl = (19 + L + 1 + 7) & ~7u;
    if (c->used + rl > c->cap) { c->full = 1; return 0; }
    uint8_t *b = c->buf + c->used; bzero_(b, rl);
    lput64(b, ino ? ino : 1); lput64(b + 8, c->idx + 1); b[16] = (uint8_t)rl; b[17] = (uint8_t)(rl >> 8); b[18] = dir ? 4 : 8;
    kmemcpy(b + 19, name, L); c->used += rl; return 1;
}
static int dent_fat_cb(const char *name, uint32_t clus, uint32_t size, int dir, void *ctx) {
    (void)size; DentCtx *c = ctx;
    if (c->idx < c->skip) { c->idx++; return 0; }
    if (!dent_put(c, name, clus, dir)) return 1;
    c->idx++; return 0;
}
static int l_getdents64(int fd, uint32_t ua, uint32_t n) {
    LFd *f = fdp(fd); if (!f) return -9;
    if (!f->dir) return -20;
    if (!uok(ua, n)) return -14;
    DentCtx c = { (uint8_t *)(uintptr_t)ua, n, 0, f->pos, 0, 0 };
    if (f->kind == 3) { fat_walk(f->clus, dent_fat_cb, &c); f->pos = c.idx; }
    else if (f->kind == 2) {
        Inode d; iget(f->ino, &d); Dirent e; uint32_t i = 0;
        for (uint32_t off = 0; off < d.size; off += sizeof(Dirent)) {
            vfs_read(f->ino, off, &e, sizeof(e)); if (!e.ino) continue;
            if (i++ < f->pos) continue;
            c.idx = i - 1;
            if (!dent_put(&c, e.name, e.ino, e.type == IT_DIR)) break;
            f->pos = i;
        }
    }
    if (c.full && !c.used) return -22;                                  /* EINVAL: buffer too small */
    return (int)c.used;
}
static uint32_t lin_now_ticks(void) { return ticks; }
static uint64_t rt_secs(void) { if (!lin_rt0) lin_rt0 = (uint32_t)unix_time() - ticks / 100; return (uint64_t)lin_rt0 + ticks / 100; }
static int l_clock(int clk, uint32_t ua, int wide) {
    if (!uok(ua, wide ? 16 : 8)) return -14;
    uint64_t s; uint32_t ns;
    uint32_t t = lin_now_ticks();
    if (clk == 0 || clk == 5 || clk == 8 || clk == 11) { s = rt_secs(); ns = (t % 100) * 10000000u; }        /* wall clock */
    else if (clk == 2 || clk == 3) { uint32_t c = T[tcur].cpu_ticks; s = c / 100; ns = (c % 100) * 10000000u; } /* CPU time */
    else { s = t / 100; ns = (t % 100) * 10000000u; }                                                          /* monotonic, boot time */
    uint8_t *b = (uint8_t *)(uintptr_t)ua;
    if (wide) { lput64(b, s); lput64(b + 8, ns); } else { lput32(b, (uint32_t)s); lput32(b + 4, ns); }
    return 0;
}
static int l_sleep(uint64_t s, uint32_t ns, int absolute, int clk) {
    uint64_t want = s * 100 + (ns + 9999999u) / 10000000u;             /* in 10 ms ticks, rounded up */
    if (absolute) {
        uint64_t now = (clk == 0 || clk == 5) ? rt_secs() * 100 + ticks % 100 : ticks;
        want = want > now ? want - now : 0;
    }
    if (want > 360000) want = 360000;
    if (want) task_sleep((uint32_t)want);
    return 0;
}
static uint32_t lin_rand(void) {
    if (!lin_rng) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); lin_rng = lo ^ (hi << 7) ^ 0x9E3779B9u; if (!lin_rng) lin_rng = 1; }
    lin_rng ^= lin_rng << 13; lin_rng ^= lin_rng >> 17; lin_rng ^= lin_rng << 5; return lin_rng;
}
#define LMMAP_LO 0x20000000u
#define LMMAP_HI 0x3E000000u
static int l_mmap(uint32_t addr, uint32_t len, uint32_t prot, uint32_t flags, int fd, uint32_t off) {
    (void)prot;
    if (!len) return -22;
    uint32_t L = (len + 0xFFF) & ~0xFFFu;
    Task *o = &T[T[tcur].owner];
    LFd *f = 0;
    if (!(flags & 0x20)) { f = fdp(fd); if (!f || f->dir || (f->kind != 2 && f->kind != 3 && f->kind != 7)) return -9; }
    uint32_t a;
    if (flags & 0x10) {                                                 /* MAP_FIXED: exactly there, fresh zero pages */
        if ((addr & 0xFFF) || !uptr(addr, L)) return -22;
        if (!vm_map_range(addr, addr + L)) return -12;
        a = addr; bzero_((uint8_t *)(uintptr_t)a, L);
    } else {
        if (o->mmap_top < LMMAP_LO) o->mmap_top = LMMAP_LO;
        if (o->mmap_top + L > LMMAP_HI || o->mmap_top + L < o->mmap_top) return -12;
        a = o->mmap_top; o->mmap_top += L;                              /* new pages arrive zeroed on first touch */
    }
    if (f) {                                                            /* private file map: a copy of the file */
        if (!uok(a, L)) return -12;
        if (f->kind == 2) vfs_read(f->ino, off, (void *)(uintptr_t)a, L);
        else if (f->kind == 7) {
            char tmp[480]; int n = etc_text((int)f->ino, tmp, 480);
            if (n > 0 && off < (uint32_t)n) { uint32_t k = (uint32_t)n - off; if (k > L) k = L; kmemcpy((void *)(uintptr_t)a, tmp + off, k); }
        }
        else fat_read(f->clus, f->size, off, (uint8_t *)(uintptr_t)a, L);
    }
    lin_mmaps++;
    return (int)a;
}
/* munmap: the dynamic linker reserves a span, maps the real segments over it, then releases the spare ends */
static int l_munmap(uint32_t addr, uint32_t len) {
    if (!len || (addr & 0xFFF)) return -22;
    uint32_t L = (len + 0xFFFu) & ~0xFFFu;
    if (!uptr(addr, L)) return -22;
    vm_unmap(addr, addr + L);
    return 0;
}
static int l_rlimit(int res, uint32_t ua, int wide) {
    if (!ua) return 0;
    if (!uok(ua, wide ? 16 : 8)) return -14;
    uint64_t cur = ~0ull, max = ~0ull;
    if (res == 3) cur = 8 * 1024 * 1024;                               /* RLIMIT_STACK */
    if (res == 7) cur = max = LFDN;                                     /* RLIMIT_NOFILE */
    uint8_t *b = (uint8_t *)(uintptr_t)ua;
    if (wide) { lput64(b, cur); lput64(b + 8, max); } else { lput32(b, cur > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)cur); lput32(b + 4, max > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)max); }
    return 0;
}
static int l_set_tls(uint32_t ua) {
    if (!uok(ua, 16)) return -14;
    uint32_t *d = (uint32_t *)(uintptr_t)ua;
    if (d[0] != 0xFFFFFFFFu && d[0] != 8) return -22;                   /* we have one TLS slot: GDT entry 8 */
    d[0] = 8;
    T[tcur].tls_base = d[1]; T[tcur].gs = 0x43;
    gdt_set(8, d[1], 0xFFFFF, 0xF2, 0xCF);                              /* the program loads GS = 0x43 next */
    return 0;
}
static int l_stat_path(uint32_t upath, uint32_t ua, int x, int dirfd, int flags) {
    LObj o;
    if (x && (flags & 0x1000)) {                                        /* AT_EMPTY_PATH: the fd itself */
        char t[4]; if (!ustr(upath, t, 4) || !t[0]) { LFd *f = fdp(dirfd); if (!f) return -9; fd_obj(f, &o); return fill_statx(ua, &o); }
    }
    char p[256]; if (!lpath(upath, p)) return -14;
    if (!lfind_do(p, &o, (flags & 0x100) ? 0 : 1)) return -2;             /* 0x100 = AT_SYMLINK_NOFOLLOW */
    return x ? fill_statx(ua, &o) : fill_stat64(ua, &o);
}
/* a socket call that cannot finish yet sleeps; a receive timer that ran out is EAGAIN and does not wait again */
static int sock_wait(LFd *f, int err, int nb) {
    if (err == -110) return -11;
    if (err != -11) return err;
    if (nb || (f->flags & 0x800u)) return -11;
    if (sig_interrupt()) return -4;
    return lblock();
}
static int l_etc_read(LFd *f, uint32_t buf, uint32_t n) {
    char tmp[480]; int L = etc_text((int)f->ino, tmp, 480); if (L < 0) L = 0;
    if (f->pos >= (uint32_t)L) return 0;
    uint32_t k = (uint32_t)L - f->pos; if (k > n) k = n;
    kmemcpy((void *)(uintptr_t)buf, tmp + f->pos, k); f->pos += k; return (int)k;
}
static int l_sock_read(LFd *f, uint32_t buf, uint32_t n) {
    int nb = (f->flags & 0x800u) != 0;
    int k = sock_recv((int)f->ino, (uint8_t *)(uintptr_t)buf, (int)n, 0, 0, 0, nb);
    return sock_wait(f, k, nb);
}
static int l_sock_write(LFd *f, uint32_t buf, uint32_t n) {
    int nb = (f->flags & 0x800u) != 0;
    int k = sock_send((int)f->ino, (const uint8_t *)(uintptr_t)buf, (int)n);
    if (k == -32) { sig_send(T[tcur].owner, 13); return -32; }   /* EPIPE, same as a pipe with no reader */
    return sock_wait(f, k, nb);
}
/* sockaddr_in: family, port in network order, IPv4 in network order */
static int rd_sin(uint32_t ua, uint32_t len, uint32_t *ip, int *port) {
    if (len < 8) return -22;
    uint32_t n = len < 16 ? len : 16; if (!uok(ua, n)) return -14;
    const uint8_t *b = (const uint8_t *)(uintptr_t)ua;
    int fam = (int)b[0] | ((int)b[1] << 8);
    if (fam != 2) return -97;
    *port = ((int)b[2] << 8) | b[3];
    *ip = len >= 8 ? get32(b + 4) : 0;
    return 0;
}
static int wr_sin(uint32_t ua, uint32_t alen, uint32_t ip, int port) {
    if (alen && !uok(alen, 4)) return -14;
    uint32_t cap = alen ? *(uint32_t *)(uintptr_t)alen : 0;
    if (alen) *(uint32_t *)(uintptr_t)alen = 16;
    if (!ua) return 0;
    if (cap < 16) return 0;
    if (!uok(ua, 16)) return -14;
    uint8_t *b = (uint8_t *)(uintptr_t)ua; for (int i = 0; i < 16; i++) b[i] = 0;
    b[0] = 2; b[2] = (uint8_t)(port >> 8); b[3] = (uint8_t)port; put32(b + 4, ip);
    return 0;
}
static int l_sock_of(int fd, LFd **out) {
    LFd *f = fdp(fd); if (!f) return -9; if (f->kind != 6) return -88; *out = f; return (int)f->ino;
}
static int l_socket(int domain, int type, int proto) {
    int id = sock_create(domain, type, proto); if (id < 0) return id;
    int fd = fd_new(0); if (fd < 0) { sock_release(id); return fd; }
    LFd *f = &lfd[T[tcur].owner][fd];
    f->kind = 6; f->dir = 0; f->acc = 2; f->ino = (uint32_t)id; f->clus = 0; f->size = 0; f->pos = 0;
    f->flags = 2;                                        /* O_RDWR */
    if (type & 0x800) f->flags |= 0x800u;                /* SOCK_NONBLOCK */
    if (type & 0x80000) f->flags |= O_CLOEXEC_;
    return fd;
}
static int l_bind(int fd, uint32_t addr, uint32_t len) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    uint32_t ip; int port; int k = rd_sin(addr, len, &ip, &port); if (k < 0) return k;
    return sock_bind_ip(id, ip, port);
}
static int l_connect(int fd, uint32_t addr, uint32_t len) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    uint32_t ip; int port; int k = rd_sin(addr, len, &ip, &port); if (k < 0) return k;
    k = sock_connect_ip(id, ip, port);
    if (k == -115) {                                     /* handshake still going */
        if (f->flags & 0x800u) return -115;              /* non-blocking: EINPROGRESS */
        return sock_wait(f, -11, 0);
    }
    return k;
}
static int l_listen(int fd, int backlog) { LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id; return sock_listen(id, backlog); }
static int l_accept(int fd, uint32_t addr, uint32_t alen, uint32_t flags) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    int n = sock_take(id);
    if (n == -11) {
        int w = sock_wait(f, -11, (f->flags & 0x800u) != 0 || (flags & 0x800u) != 0);
        if (w == -11 && ((f->flags & 0x800u) || (flags & 0x800))) return -11;
        return w;
    }
    if (n < 0) return n;
    int nfd = fd_new(0); if (nfd < 0) { sock_release(n); return nfd; }
    LFd *d = &lfd[T[tcur].owner][nfd];
    d->kind = 6; d->dir = 0; d->acc = 2; d->ino = (uint32_t)n; d->flags = 2;
    if (flags & 0x800u) d->flags |= 0x800u;
    if (flags & O_CLOEXEC_) d->flags |= O_CLOEXEC_;
    if (addr || alen) { uint32_t ip; int port; if (!sock_getpeername(n, &ip, &port)) wr_sin(addr, alen, ip, port); }
    return nfd;
}
static int l_sendto(int fd, uint32_t buf, uint32_t len, uint32_t flags, uint32_t addr, uint32_t alen) {
    (void)flags;
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    if (len && !uok(buf, len)) return -14;
    int k;
    if (addr && alen) {
        uint32_t ip; int port; int e = rd_sin(addr, alen, &ip, &port); if (e < 0) return e;
        k = sock_sendto(id, (const uint8_t *)(uintptr_t)buf, (int)len, ip, port);
    } else k = sock_send(id, (const uint8_t *)(uintptr_t)buf, (int)len);
    if (k == -32) { sig_send(T[tcur].owner, 13); return -32; }
    return sock_wait(f, k, (f->flags & 0x800u) != 0 || (flags & 0x40u) != 0);
}
static int l_recvfrom(int fd, uint32_t buf, uint32_t len, uint32_t flags, uint32_t addr, uint32_t alen) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    if (len && !uok(buf, len)) return -14;
    uint32_t ip = 0; int port = 0;
    int k = sock_recv(id, (uint8_t *)(uintptr_t)buf, (int)len, (int)flags, addr ? &ip : 0, addr ? &port : 0, (f->flags & 0x800u) != 0 || (flags & 0x40u) != 0);
    if (k >= 0 && addr) wr_sin(addr, alen, ip, port);
    return sock_wait(f, k, (f->flags & 0x800u) != 0 || (flags & 0x40u) != 0);
}
static int l_shutdown(int fd, int how) { LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id; return sock_shutdown_s(id, how); }
static int l_getsockname(int fd, uint32_t addr, uint32_t alen) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    uint32_t ip; int port; int k = sock_getsockname(id, &ip, &port); if (k < 0) return k;
    return wr_sin(addr, alen, ip, port);
}
static int l_getpeername(int fd, uint32_t addr, uint32_t alen) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    uint32_t ip; int port; int k = sock_getpeername(id, &ip, &port); if (k < 0) return k;
    return wr_sin(addr, alen, ip, port);
}
static int l_setsockopt(int fd, int level, int opt, uint32_t val, uint32_t len) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    if (len > 64) len = 64;
    if (len && !uok(val, len)) return -14;
    uint8_t tmp[64]; if (len) kmemcpy(tmp, (const void *)(uintptr_t)val, len);
    return sock_setopt(id, level, opt, tmp, (int)len);
}
static int l_getsockopt(int fd, int level, int opt, uint32_t val, uint32_t alen) {
    LFd *f; int id = l_sock_of(fd, &f); if (id < 0) return id;
    if (!uok(alen, 4)) return -14;
    uint32_t cap = *(uint32_t *)(uintptr_t)alen; if (cap > 64) cap = 64;
    if (cap && !uok(val, cap)) return -14;
    uint8_t tmp[64]; int out = 0;
    int k = sock_getopt(id, level, opt, tmp, (int)cap, &out); if (k < 0) return k;
    if (out > (int)cap) out = (int)cap;
    if (out) kmemcpy((void *)(uintptr_t)val, tmp, (uint32_t)out);
    *(uint32_t *)(uintptr_t)alen = (uint32_t)out; return 0;
}
static int msg_iov(uint32_t msg, uint32_t *iov, uint32_t *ni, uint32_t *name, uint32_t *nlen) {
    if (!uok(msg, 28)) return -14;
    const uint32_t *m = (const uint32_t *)(uintptr_t)msg;
    *name = m[0]; *nlen = m[1]; *iov = m[2]; *ni = m[3];
    if (*ni > 8) *ni = 8;
    if (*ni && !uok(*iov, *ni * 8)) return -14;
    return 0;
}
static int l_sendmsg(int fd, uint32_t msg, uint32_t flags) {
    uint32_t iov, ni, name, nlen; int e = msg_iov(msg, &iov, &ni, &name, &nlen); if (e < 0) return e;
    const uint32_t *iv = (const uint32_t *)(uintptr_t)iov; int total = 0;
    for (uint32_t i = 0; i < ni; i++) {
        if (!iv[i * 2 + 1]) continue;
        int k = l_sendto(fd, iv[i * 2], iv[i * 2 + 1], flags, name, nlen);
        if (k == LBLOCK) { if (total) { T[tcur].state = T_READY; T[tcur].in_block = 0; break; } return LBLOCK; }
        if (k < 0) return total ? total : k;
        total += k; if ((uint32_t)k < iv[i * 2 + 1]) break;
    }
    return total;
}
static int l_recvmsg(int fd, uint32_t msg, uint32_t flags) {
    uint32_t iov, ni, name, nlen; int e = msg_iov(msg, &iov, &ni, &name, &nlen); if (e < 0) return e;
    (void)nlen;
    if (!ni) return 0;
    const uint32_t *iv = (const uint32_t *)(uintptr_t)iov;
    /* msg_namelen sits in the msghdr (a value, updated in place), 4 bytes after msg_name */
    return l_recvfrom(fd, iv[0], iv[1], flags, name, name ? msg + 4 : 0);
}
static int uargs(uint32_t ua, uint32_t *o, int n) {
    if (!uok(ua, (uint32_t)n * 4)) return 0;
    const uint32_t *p = (const uint32_t *)(uintptr_t)ua;
    for (int i = 0; i < n; i++) o[i] = p[i];
    return 1;
}
static int l_socketcall(int call, uint32_t args) {
    uint32_t v[6]; int need = 3;
    if (call == 4 || call == 13) need = 2;
    else if (call == 9 || call == 10 || call == 18) need = 4;
    else if (call == 8 || call == 14 || call == 15) need = 5;
    else if (call == 11 || call == 12) need = 6;
    else if (call == 16 || call == 17) need = 3;
    else if (call < 1 || call > 18) return -22;
    if (!uargs(args, v, need)) return -14;
    switch (call) {
    case 1: return l_socket((int)v[0], (int)v[1], (int)v[2]);
    case 2: return l_bind((int)v[0], v[1], v[2]);
    case 3: return l_connect((int)v[0], v[1], v[2]);
    case 4: return l_listen((int)v[0], (int)v[1]);
    case 5: return l_accept((int)v[0], v[1], v[2], 0);
    case 6: return l_getsockname((int)v[0], v[1], v[2]);
    case 7: return l_getpeername((int)v[0], v[1], v[2]);
    case 8: return -95;                                  /* socketpair: not two local ends */
    case 9: return l_sendto((int)v[0], v[1], v[2], v[3], 0, 0);
    case 10: return l_recvfrom((int)v[0], v[1], v[2], v[3], 0, 0);
    case 11: return l_sendto((int)v[0], v[1], v[2], v[3], v[4], v[5]);
    case 12: return l_recvfrom((int)v[0], v[1], v[2], v[3], v[4], v[5]);
    case 13: return l_shutdown((int)v[0], (int)v[1]);
    case 14: return l_setsockopt((int)v[0], (int)v[1], (int)v[2], v[3], v[4]);
    case 15: return l_getsockopt((int)v[0], (int)v[1], (int)v[2], v[3], v[4]);
    case 16: return l_sendmsg((int)v[0], v[1], v[2]);
    case 17: return l_recvmsg((int)v[0], v[1], v[2]);
    case 18: return l_accept((int)v[0], v[1], v[2], v[3]);
    default: return -22;
    }
}
static int fd_events(int fd) {
    if (fd < 0) return 0;
    LFd *f = fdp(fd); if (!f) return 0x20;               /* POLLNVAL */
    if (f->kind == 6) return sock_events((int)f->ino);
    if (f->kind == 5) return pipe_events(f);
    if (f->kind == 1) return tty_events();
    return 0x5;                                          /* a real file is always readable and writable */
}
static int l_poll(uint32_t ufds, uint32_t nfds, int timeout_ms) {
    if (nfds > 32) return -22;
    if (nfds && !uok(ufds, nfds * 8)) return -14;
    int o = T[tcur].owner;
    uint8_t *b = (uint8_t *)(uintptr_t)ufds;
    int ready = 0;
    for (uint32_t i = 0; i < nfds; i++) {
        uint8_t *e = b + i * 8;
        int fd = (int)((uint32_t)e[0] | ((uint32_t)e[1] << 8) | ((uint32_t)e[2] << 16) | ((uint32_t)e[3] << 24));
        int want = (int)(int16_t)((uint32_t)e[4] | ((uint32_t)e[5] << 8));
        int got = fd_events(fd);
        int re = (fd < 0) ? 0 : (got & (want | 0x8 | 0x10 | 0x20));
        e[6] = (uint8_t)re; e[7] = (uint8_t)(re >> 8);
        if (re) ready++;
    }
    if (ready) { poll_on[o] = 0; return ready; }
    if (!poll_on[o] || poll_ufds[o] != ufds || poll_nfds[o] != nfds || poll_to[o] != timeout_ms) {
        poll_on[o] = 1; poll_ufds[o] = ufds; poll_nfds[o] = nfds; poll_to[o] = timeout_ms;
        poll_dead[o] = timeout_ms < 0 ? 0xFFFFFFFFu : ticks + ((uint32_t)timeout_ms + 9) / 10;
    }
    if (poll_dead[o] != 0xFFFFFFFFu && (int32_t)(ticks - poll_dead[o]) >= 0) { poll_on[o] = 0; return 0; }
    if (sig_interrupt()) { poll_on[o] = 0; return -4; }
    return lblock();
}
/* the new system calls; returns 1 if handled (result in *ret) */
static int lin_sys2(struct regs *r, int n, int *ret) {
    uint32_t a = (uint32_t)r->rbx, b = (uint32_t)r->rcx, c = (uint32_t)r->rdx, d = (uint32_t)r->rsi, e = (uint32_t)r->rdi, g = (uint32_t)r->rbp;
    int R = -38; LFd *f; LObj o; char p[256];
    { int k = proc_sys(r, n); if (k != LNONE) { *ret = k; return 1; } }   /* fork, exec, wait, pipes, signals (process.c) */
    switch (n) {
    case 3: R = l_read((int)a, b, c); break;
    case 4: R = l_write((int)a, b, c); break;
    case 145: case 146: {                                               /* readv / writev */
        if (!uok(b, c * 8)) { R = -14; break; }
        const uint32_t *iov = (const uint32_t *)(uintptr_t)b; R = 0;
        for (uint32_t i = 0; i < c; i++) {
            if (!iov[i * 2 + 1]) continue;
            int k = n == 146 ? l_write((int)a, iov[i * 2], iov[i * 2 + 1]) : l_read((int)a, iov[i * 2], iov[i * 2 + 1]);
            if (k == LBLOCK && R) { T[tcur].state = T_READY; T[tcur].in_block = 0; break; }   /* part done: return that, don't wait */
            if (k < 0) { if (!R) R = k; break; }
            R += k; if ((uint32_t)k < iov[i * 2 + 1]) break;
        }
        break; }
    case 180: case 181: {                                               /* pread64 / pwrite64: i386 passes the offset low half in esi, high half in edi */
        f = fdp((int)a); if (!f) { R = -9; break; }
        if (f->kind == 1 || f->kind == 5 || f->kind == 6) { R = -29; break; }   /* ESPIPE: terminal, pipe, socket */
        if (e) { R = -75; break; }                                      /* EOVERFLOW: bigger than 4 GB */
        uint32_t keep = f->pos; f->pos = d; R = n == 180 ? l_read((int)a, b, c) : l_write((int)a, b, c); f->pos = keep; break; }
    case 5: R = l_open(a, b); break;
    case 295: R = l_open(b, c); break;                                  /* openat: path + flags, O_CLOEXEC kept on the fd */
    case 6: f = fdp((int)a); if (!f) { R = -9; break; } fd_unref(f); f->kind = 0; R = 0; break;
    case 19: case 140: {                                                /* lseek / _llseek */
        f = fdp((int)a); if (!f) { R = -9; break; }
        if (f->kind == 1 || f->kind == 5 || f->kind == 6) { R = -29; break; }   /* ESPIPE: terminal, pipe, socket */
        int64_t off = n == 19 ? (int64_t)(int32_t)b : (int64_t)(((uint64_t)b << 32) | c);
        int wh = (int)(n == 19 ? c : e);
        fd_obj(f, &o);
        int64_t np = wh == 0 ? off : wh == 1 ? (int64_t)f->pos + off : wh == 2 ? (int64_t)o.size + off : -1;
        if (np < 0 || np > 0x7FFFFFFF) { R = -22; break; }
        f->pos = (uint32_t)np;
        if (n == 140) { if (!uok(d, 8)) { R = -14; break; } lput64((uint8_t *)(uintptr_t)d, (uint64_t)np); R = 0; } else R = (int)np;
        break; }
    case 195: R = l_stat_path(a, b, 0, -100, 0); break;                /* stat64: follow a symlink */
    case 196: R = l_stat_path(a, b, 0, -100, 0x100); break;            /* lstat64: the link itself */
    case 197: f = fdp((int)a); if (!f) { R = -9; break; } fd_obj(f, &o); R = fill_stat64(b, &o); break;
    case 300: {                                                         /* fstatat64 */
        char t[4]; if ((d & 0x1000) && ustr(b, t, 4) && !t[0]) { f = fdp((int)a); if (!f) { R = -9; break; } fd_obj(f, &o); R = fill_stat64(c, &o); break; }
        R = l_stat_path(b, c, 0, (int)a, (int)d); break; }
    case 383: R = l_stat_path(b, e, 1, (int)a, (int)c); break;          /* statx(dirfd, path, flags, mask, buf) */
    case 220: R = l_getdents64((int)a, b, c); break;
    case 33: case 307: case 439: {                                      /* access, faccessat, faccessat2 */
        if (!lpath(n == 33 ? a : b, p)) { R = -14; break; }
        if (!lfind(p, &o)) { R = -2; break; }
        if (!path_may_search(p)) { R = -13; break; }
        { int mode = n == 33 ? (int)b : (int)c;                         /* R_OK 4, W_OK 2, X_OK 1; 0 = just "is it there" */
          if (o.kind == 2 && (mode & 7) && !ino_perm(o.ino, mode & 7)) { R = -13; break; } }
        R = 0; break; }
    case 39: case 296: {                                                /* mkdir, mkdirat */
        if (!lpath(n == 39 ? a : b, p)) { R = -14; break; }
        if (lfind(p, &o)) { R = -17; break; }
        if (!path_may_search(p)) { R = -13; break; }
        { int pe = parent_may_write(p); if (pe) { R = pe; break; } }
        if (is_usb(p)) { uint32_t c, loc; R = fat_create(p, 1, &c, &loc); (void)c; (void)loc; break; }
        if (!vfs_ok) { R = -30; break; }
        R = vfs_create(p, IT_DIR) ? 0 : -2; break; }
    case 10: case 40: case 301: {                                       /* unlink, rmdir, unlinkat */
        uint32_t up = n == 301 ? b : a; int rmdir = n == 40 || (n == 301 && (c & 0x200));
        if (!lpath(up, p)) { R = -14; break; }
        if (!lfind_do(p, &o, 0)) { R = -2; break; }                     /* do not follow the last symlink */
        if (!path_may_search(p)) { R = -13; break; }
        { int pe = parent_may_write(p); if (pe) { R = pe; break; } }
        if (o.dir && !rmdir) { R = -21; break; }
        if (!o.dir && rmdir) { R = -20; break; }
        if (o.kind == 3) { R = fat_unlink(p, rmdir); break; }
        if (o.kind != 2) { R = -30; break; }
        int k = vfs_unlink(p); R = k == 1 ? 0 : k < 0 ? -39 : -2; break; }
    case 38: case 302: case 353: {                                      /* rename, renameat, renameat2 */
        char q[256];
        if (!lpath(n == 38 ? a : b, p) || !lpath(n == 38 ? b : d, q)) { R = -14; break; }
        if (!path_may_search(p) || !path_may_search(q)) { R = -13; break; }
        { int e1 = parent_may_write(p), e2 = parent_may_write(q); if (e1) { R = e1; break; } if (e2) { R = e2; break; } }
        if (is_usb(p) || is_usb(q)) { R = (is_usb(p) && is_usb(q)) ? fat_rename(p, q) : -18; break; }   /* EXDEV across disks */
        R = vfs_rename(p, q) ? 0 : -2; break; }
    case 83: {                                                          /* symlink(target, linkpath) */
        char tgt[256], p[256];
        if (!ustr(a, tgt, 256) || !lpath(b, p)) { R = -14; break; }
        if (!tgt[0]) { R = -22; break; }
        if (!vfs_ok || is_usb(p)) { R = -38; break; }
        if (vfs_lookup_nofollow(p)) { R = -17; break; }                 /* EEXIST */
        { int pe = parent_may_write(p); if (pe) { R = pe; break; } }
        R = vfs_symlink(p, tgt) ? 0 : -28;
        break; }
    case 306: {                                                         /* symlinkat(target, dirfd, linkpath). dirfd is the current folder. */
        char tgt[256];
        if (!ustr(a, tgt, 256) || !lpath(c, p)) { R = -14; break; }
        if (!tgt[0]) { R = -22; break; }
        if (!vfs_ok || is_usb(p)) { R = -38; break; }
        if (vfs_lookup_nofollow(p)) { R = -17; break; }
        { int pe = parent_may_write(p); if (pe) { R = pe; break; } }
        R = vfs_symlink(p, tgt) ? 0 : -28;
        break; }
    case 16: case 182: case 198: case 207: case 212: R = 0; break;      /* lchown, chown, lchown32, fchown32, chown32. tar does not check the result */
    case 271: case 320: R = 0; break;                                  /* utimes, utimensat: the file time is not kept */
    case 194: R = 0; break;                                            /* ftruncate64: the write already set the length */
    case 15: {                                                          /* chmod(path, mode). tar ignores a failure, but a stored mode lets exec see +x */
        char p[256];
        if (!lpath(a, p)) { R = -14; break; }
        if (!vfs_ok || is_usb(p)) { R = 0; break; }
        R = vfs_chmod(p, b) ? 0 : -2;
        break; }
    case 85: case 305: {                                                /* readlink(at): the link text, not the file it names. /proc/self/exe is handled earlier */
        uint32_t up = n == 85 ? a : b, ub = n == 85 ? b : c, sz = n == 85 ? c : d;
        char p[256];
        if (!lpath(up, p)) { R = -14; break; }
        if (!sz) { R = -22; break; }
        if (!uok(ub, sz)) { R = -14; break; }
        uint32_t ino = vfs_ok ? vfs_lookup_nofollow(p) : 0;
        if (!ino) { R = -2; break; }
        Inode ln; iget(ino, &ln);
        if (ln.type != IT_LNK) { R = -22; break; }
        uint32_t L = ln.size; if (L > sz) L = sz;
        if (L && vfs_read(ino, 0, (void *)(uintptr_t)ub, L) != (int)L) { R = -5; break; }
        R = (int)L;
        break; }
    case 183: {                                                         /* getcwd */
        const char *cw = lcwd[T[tcur].owner]; uint32_t L = (uint32_t)kstrlen(cw) + 1;
        if (b < L) { R = -34; break; } if (!uok(a, L)) { R = -14; break; }
        kmemcpy((void *)(uintptr_t)a, cw, L); R = (int)L; break; }
    case 12: {                                                          /* chdir */
        if (!lpath(a, p)) { R = -14; break; }
        if (!lfind(p, &o)) { R = -2; break; } if (!o.dir) { R = -20; break; }
        if (!path_may_search(p) || (o.kind == 2 && !ino_perm(o.ino, 1))) { R = -13; break; }
        scpy(lcwd[T[tcur].owner], p, 128); R = 0; break; }
    case 41: f = fdp((int)a); if (!f) { R = -9; break; } R = fd_new(0); if (R >= 0) { LFd *d2 = &lfd[T[tcur].owner][R]; *d2 = *f; d2->flags &= ~O_CLOEXEC_; fd_ref(d2); } break;
    case 63: case 330: {                                                /* dup2, dup3 */
        f = fdp((int)a); if (!f) { R = -9; break; }
        if (b >= LFDN) { R = -9; break; }
        if (a == b) { R = n == 330 ? -22 : (int)b; break; }
        LFd *d2 = &lfd[T[tcur].owner][b];
        if (d2->kind) fd_unref(d2);                                     /* the old file at that number is closed first */
        *d2 = *f; d2->flags = (f->flags & ~O_CLOEXEC_) | (n == 330 && (c & O_CLOEXEC_) ? O_CLOEXEC_ : 0); fd_ref(d2);
        R = (int)b; break; }
    case 55: case 221: {                                                /* fcntl, fcntl64 */
        f = fdp((int)a); if (!f) { R = -9; break; }
        if (b == 0 || b == 1030) {                                      /* F_DUPFD(_CLOEXEC) */
            R = fd_new((int)c);
            if (R >= 0) { LFd *d2 = &lfd[T[tcur].owner][R]; *d2 = *f; d2->flags = (f->flags & ~O_CLOEXEC_) | (b == 1030 ? O_CLOEXEC_ : 0); fd_ref(d2); }
        }
        else if (b == 1) R = (f->flags & O_CLOEXEC_) ? 1 : 0;           /* F_GETFD */
        else if (b == 2) { if (c & 1) f->flags |= O_CLOEXEC_; else f->flags &= ~O_CLOEXEC_; R = 0; }   /* F_SETFD */
        else if (b == 3) R = (int)(f->flags & ~(0x40u | O_CLOEXEC_));   /* F_GETFL */
        else if (b == 4) { f->flags = (f->flags & ~0xC00u) | (c & 0xC00u); R = 0; }   /* F_SETFL: O_APPEND, O_NONBLOCK */
        else R = 0;                                                     /* locks: fine */
        break; }
    case 54: {                                                          /* ioctl */
        f = fdp((int)a); if (!f) { R = -9; break; }
        if (f->kind == 5 && b == 0x541B) { if (!uok(c, 4)) { R = -14; break; } *(uint32_t *)(uintptr_t)c = pipe_avail(f); R = 0; break; }   /* FIONREAD */
        if (f->kind == 6 && b == 0x541B) { if (!uok(c, 4)) { R = -14; break; } *(uint32_t *)(uintptr_t)c = (uint32_t)sock_avail((int)f->ino); R = 0; break; }
        if (f->kind == 6 && b == 0x5421) {                               /* FIONBIO: turn O_NONBLOCK on or off */
            if (!uok(c, 4)) { R = -14; break; }
            if (*(uint32_t *)(uintptr_t)c) f->flags |= 0x800u; else f->flags &= ~0x800u;
            R = 0; break;
        }
        if (f->kind != 1) { R = -25; break; }                            /* ENOTTY */
        if (b == 0x5413) { if (!uok(c, 8)) { R = -14; break; } uint16_t *w = (uint16_t *)(uintptr_t)c; w[0] = 24; w[1] = (uint16_t)out_width; w[2] = w[3] = 0; R = 0; }   /* TIOCGWINSZ */
        else R = tty_ioctl(b, c);                                       /* TCGETS / TCSETS / FIONREAD ... */
        break; }
    case 60: R = 022; break;                                            /* umask */
    case 192: R = l_mmap(a, b, c, d, (int)e, g * 4096); break;          /* mmap2: offset in pages */
    case 90: {                                                          /* old mmap: arguments in memory */
        if (!uok(a, 24)) { R = -14; break; }
        const uint32_t *m = (const uint32_t *)(uintptr_t)a;
        R = l_mmap(m[0], m[1], m[2], m[3], (int)m[4], m[5]); break; }
    case 91: R = l_munmap(a, b); break;                                 /* munmap */
    case 125: case 219: case 144: R = 0; break;                         /* mprotect (pages stay writable), madvise, msync */
    case 163: R = -12; break;                                           /* mremap: glibc falls back to copy */
    case 243: R = l_set_tls(a); break;                                  /* set_thread_area */
    case 244: if (!uok(a, 16)) { R = -14; break; } ((uint32_t *)(uintptr_t)a)[1] = T[tcur].tls_base; R = 0; break;
    case 120: {                                                         /* clone: threads (CLONE_VM), with CLONE_SETTLS */
        const uint32_t *tls = 0;
        if (a & 0x80000) { if (!uok(d, 16)) { R = -14; break; } tls = (const uint32_t *)(uintptr_t)d; }
        R = task_clone(r, a, b, (uint32_t)r->rdi, tls);
        if (R > 0 && (a & 0x100000) && uok(c, 4))   /* CLONE_PARENT_SETTID */ *(volatile uint32_t *)(uintptr_t)c = (uint32_t)R;
        break; }
    case 2: case 190: case 11: R = -38; break;                          /* fork, vfork, execve: not yet */
    case 7: case 114: R = -10; break;                                   /* waitpid / wait4: no child processes */
    case 13: R = (int)rt_secs(); if (a) { if (uok(a, 4)) *(uint32_t *)(uintptr_t)a = (uint32_t)R; else R = -14; } break;
    case 78: {                                                          /* gettimeofday */
        if (a) { if (!uok(a, 8)) { R = -14; break; } uint32_t *tv = (uint32_t *)(uintptr_t)a; tv[0] = (uint32_t)rt_secs(); tv[1] = (ticks % 100) * 10000; }
        if (b && uok(b, 8)) bzero_((uint8_t *)(uintptr_t)b, 8);
        R = 0; break; }
    case 265: R = l_clock((int)a, b, 0); break;                         /* clock_gettime */
    case 403: R = l_clock((int)a, b, 1); break;                         /* clock_gettime64 */
    case 266: case 406: if (b) { if (!uok(b, n == 406 ? 16 : 8)) { R = -14; break; } uint8_t *t = (uint8_t *)(uintptr_t)b; if (n == 406) { lput64(t, 0); lput64(t + 8, 10000000); } else { lput32(t, 0); lput32(t + 4, 10000000); } } R = 0; break;
    case 162: { if (!uok(a, 8)) { R = -14; break; } const uint32_t *ts = (const uint32_t *)(uintptr_t)a; R = l_sleep(ts[0], ts[1], 0, 1); break; }
    case 267: { if (!uok(c, 8)) { R = -14; break; } const uint32_t *ts = (const uint32_t *)(uintptr_t)c; R = l_sleep(ts[0], ts[1], (b & 1) != 0, (int)a); break; }
    case 407: { if (!uok(c, 16)) { R = -14; break; } const uint32_t *ts = (const uint32_t *)(uintptr_t)c; R = l_sleep(((uint64_t)ts[1] << 32) | ts[0], ts[2], (b & 1) != 0, (int)a); break; }
    case 174: if (c && uok(c, 20)) bzero_((uint8_t *)(uintptr_t)c, 20); R = 0; break;   /* rt_sigaction: accepted */
    case 175: if (c && uok(c, 8)) bzero_((uint8_t *)(uintptr_t)c, 8); R = 0; break;     /* rt_sigprocmask */
    case 186: R = 0; break;                                             /* sigaltstack */
    case 37: case 238: case 270: {                                      /* kill, tkill, tgkill: to itself = stop (abort, raise) */
        int sig = (int)(n == 270 ? c : b);
        if (!sig) { R = 0; break; }
        puts("\n  [the program stopped itself with signal "); putu((uint32_t)sig); puts(sig == 6 ? " (abort)]\n" : "]\n");
        task_exit_group(128 + sig); R = 0; break; }
    case 311: R = 0; break;                                             /* set_robust_list */
    case 386: R = -38; break;                                           /* rseq: glibc runs without it */
    case 340: R = l_rlimit((int)b, d, 1); break;                        /* prlimit64(pid, resource, new, old) */
    case 191: case 76: R = l_rlimit((int)a, b, 0); break;               /* ugetrlimit, getrlimit */
    case 75: R = 0; break;                                              /* setrlimit */
    case 355: {                                                         /* getrandom */
        if (!uok(a, b)) { R = -14; break; }
        uint8_t *q = (uint8_t *)(uintptr_t)a; for (uint32_t i = 0; i < b; i++) q[i] = (uint8_t)(lin_rand() >> 11); R = (int)b; break; }
    case 242: if (c < 4) { R = -22; break; } if (!uok(c, 4)) { R = -14; break; } bzero_((uint8_t *)(uintptr_t)c, b < 128 ? b : 128); *(uint32_t *)(uintptr_t)c = 1; R = 4; break;   /* sched_getaffinity: core 0 */
    case 116: {                                                         /* sysinfo */
        if (!uok(a, 64)) { R = -14; break; }
        uint8_t *s = (uint8_t *)(uintptr_t)a; bzero_(s, 64);
        lput32(s, ticks / 100); lput32(s + 16, mem_total_kb * 1024); lput32(s + 20, mem_total_kb * 512); s[40] = (uint8_t)tasks_alive(); lput32(s + 52, 1); R = 0; break; }
    case 64: R = 1; break;                                              /* getppid: the desktop */
    case 199: case 200: R = (int)login_uid; break;                      /* getuid32, geteuid32: the signed-in user */
    case 201: case 202: R = 1000; break;                                /* getgid32, getegid32 */
    case 57: R = 0; break;                                              /* setpgid */
    case 65: case 66: case 132: case 147: R = T[T[tcur].owner].pid; break;   /* getpgrp, setsid, getpgid, getsid */
    case 158: need_resched = 1; R = 0; break;
    case 240: case 422: {                                               /* futex, futex_time64 */
        int op = (int)(b & 127);
        if (op == 0 || op == 9) {                                       /* WAIT / WAIT_BITSET: sleep a tick if *uaddr == val (early wakeups are allowed) */
            if (!uok(a, 4)) { R = -14; break; }
            if (*(volatile int *)(uintptr_t)a != (int)c) { R = -11; break; }
            task_sleep(1); R = 0;
        } else if (op == 1 || op == 10) R = 0;                          /* WAKE: sleepers re-check on their own */
        else R = -38;
        break; }
    case 435: R = -38; break;                                           /* clone3: glibc falls back to clone */
    case 102: R = l_socketcall((int)a, b); break;                       /* socketcall: the i386 multiplexer glibc still uses */
    case 359: R = l_socket((int)a, (int)b, (int)c); break;
    case 360: R = -95; break;                                           /* socketpair */
    case 361: R = l_bind((int)a, b, c); break;
    case 362: R = l_connect((int)a, b, c); break;
    case 363: R = l_listen((int)a, (int)b); break;
    case 364: R = l_accept((int)a, b, c, d); break;                     /* accept4 */
    case 365: R = l_getsockopt((int)a, (int)b, (int)c, d, e); break;
    case 366: R = l_setsockopt((int)a, (int)b, (int)c, d, e); break;
    case 367: R = l_getsockname((int)a, b, c); break;
    case 368: R = l_getpeername((int)a, b, c); break;
    case 369: R = l_sendto((int)a, b, c, d, e, g); break;
    case 370: R = l_sendmsg((int)a, b, c); break;
    case 371: R = l_recvfrom((int)a, b, c, d, e, g); break;
    case 372: R = l_recvmsg((int)a, b, c); break;
    case 373: R = l_shutdown((int)a, (int)b); break;
    case 142: {                                                         /* _newselect(nfds, read, write, except, timeout) */
        if (a > 1024) { R = -22; break; }
        int tms = -1;
        if (e) {
            if (!uok(e, 8)) { R = -14; break; }
            const uint32_t *tv = (const uint32_t *)(uintptr_t)e;
            uint32_t sec = tv[0] > 2000000u ? 2000000u : tv[0];
            tms = (int)(sec * 1000u + tv[1] / 1000u);
        }
        uint32_t bytes = a ? (a + 7) / 8 : 0; if (bytes > 128) bytes = 128;
        if ((b && bytes && !uok(b, bytes)) || (c && bytes && !uok(c, bytes)) || (d && bytes && !uok(d, bytes))) { R = -14; break; }
        uint8_t rb[128], wb[128]; for (int i = 0; i < 128; i++) rb[i] = wb[i] = 0;
        int ready = 0;
        for (uint32_t fd = 0; fd < a && bytes; fd++) {
            uint32_t bi = fd >> 3, m = 1u << (fd & 7);
            int want_r = b && (((uint8_t *)(uintptr_t)b)[bi] & m);
            int want_w = c && (((uint8_t *)(uintptr_t)c)[bi] & m);
            if (!want_r && !want_w) continue;
            int got = fd_events((int)fd);
            if (want_r && (got & 0x19)) { rb[bi] |= (uint8_t)m; ready++; }
            if (want_w && (got & 0x4)) { wb[bi] |= (uint8_t)m; ready++; }
        }
        int ow = T[tcur].owner;
        if (!ready && tms != 0) {
            if (!poll_on[ow] || poll_ufds[ow] != b || poll_nfds[ow] != a || poll_to[ow] != tms) {
                poll_on[ow] = 1; poll_ufds[ow] = b; poll_nfds[ow] = a; poll_to[ow] = tms;
                poll_dead[ow] = tms < 0 ? 0xFFFFFFFFu : ticks + ((uint32_t)tms + 9) / 10;
            }
            if (!(poll_dead[ow] != 0xFFFFFFFFu && (int32_t)(ticks - poll_dead[ow]) >= 0)) {
                if (sig_interrupt()) { poll_on[ow] = 0; R = -4; break; }
                R = lblock(); break;
            }
        }
        poll_on[ow] = 0;
        if (b && bytes) { for (uint32_t i = 0; i < bytes; i++) ((uint8_t *)(uintptr_t)b)[i] = rb[i]; }
        if (c && bytes) { for (uint32_t i = 0; i < bytes; i++) ((uint8_t *)(uintptr_t)c)[i] = wb[i]; }
        if (d && bytes) { for (uint32_t i = 0; i < bytes; i++) ((uint8_t *)(uintptr_t)d)[i] = 0; }
        R = ready; break; }
    case 168: R = l_poll(a, b, (int)c); break;                          /* poll */
    case 309: {                                                         /* ppoll(fds, nfds, timespec, sigmask, size) */
        int tms = -1;
        if (c) { if (!uok(c, 8)) { R = -14; break; } const uint32_t *ts = (const uint32_t *)(uintptr_t)c; tms = (int)(ts[0] * 1000u + ts[1] / 1000000u); if (tms < 0) tms = 0; }
        R = l_poll(a, b, tms); break; }
    default: return 0;
    }
    *ret = R; return 1;
}
