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
 * Not yet: fork/execve, pipes, sockets, signal delivery, reading the keyboard (stdin reads return end-of-file).
 * munmap forgets the pages (the frames are released when the program exits). mprotect is accepted and does nothing:
 * every page is left writable, which is what the dynamic linker needs when it fills in a library.
 */
#define LFDN 32
typedef struct { uint8_t kind, dir; uint16_t acc; uint32_t flags, ino, clus, size, pos; } LFd;   /* kind: 0 free, 1 terminal, 2 TKFS, 3 FAT (/usb), 4 /dev/null, 5 pipe (ino = pipe number) */
/* process.c: keyboard input, pipes, the process system calls */
static int tty_read(uint32_t buf, uint32_t n);
static int pipe_read(LFd *f, uint32_t buf, uint32_t n);
static int pipe_write(LFd *f, uint32_t buf, uint32_t n);
static uint32_t pipe_avail(LFd *f);
static void fd_ref(LFd *f);
static void fd_unref(LFd *f);
static int tty_ioctl(uint32_t req, uint32_t arg);
static int proc_sys(struct regs *r, int n);
#define O_CLOEXEC_ 0x80000u
static LFd lfd[NTASK][LFDN];                       /* one table per program (its main task's slot) */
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
typedef struct { int kind, dir; uint32_t ino, clus, size, mtime, uid, mode; } LObj;   /* mode bit 16 set means the permission bits are real */
static int lfind(const char *p, LObj *o) {
    o->kind = 0; o->dir = 0; o->ino = o->clus = o->size = o->mtime = o->uid = o->mode = 0;
    if (kstreq(p, "/dev/null")) { o->kind = 4; return 1; }
    if (kstreq(p, "/dev/tty") || kstreq(p, "/dev/stdout") || kstreq(p, "/dev/stderr") || kstreq(p, "/dev/stdin")) { o->kind = 1; return 1; }
    if (is_usb(p)) {
        uint32_t c, sz, loc; int d;
        if (!fat_lookup2(p, &c, &sz, &d, &loc)) return 0;
        o->kind = 3; o->dir = d; o->clus = c; o->size = sz; o->ino = loc; return 1;
    }
    if (!vfs_ok) return 0;
    uint32_t ino = vfs_lookup(p); if (!ino) return 0;
    Inode n; iget(ino, &n);
    o->kind = 2; o->dir = n.type == IT_DIR; o->ino = ino; o->size = n.size; o->mtime = n.mtime;
    o->uid = n.uid;
    { uint32_t perm = (n.mode & 0x8000u) ? (n.mode & 07777u) : (n.type == IT_DIR ? 0755u : 0644u); o->mode = 0x10000u | perm; }
    return 1;
}
static LFd *fdp(int fd) { if (fd < 0 || fd >= LFDN) return 0; LFd *f = &lfd[T[tcur].owner][fd]; return f->kind ? f : 0; }
static int fd_new(int from) { LFd *t = lfd[T[tcur].owner]; for (int i = from; i < LFDN; i++) if (!t[i].kind) return i; return -24; }   /* EMFILE */
static void lin_fds_init(int ti, const char *cwd) {
    for (int i = 0; i < LFDN; i++) lfd[ti][i].kind = 0;
    for (int i = 0; i < 3; i++) { lfd[ti][i].kind = 1; lfd[ti][i].acc = 2; lfd[ti][i].dir = 0; lfd[ti][i].pos = 0; lfd[ti][i].flags = 2; }
    if (!cwd) cwd = cwd_path;
    scpy(lcwd[ti], cwd[0] == '/' ? cwd : "/", 128);
}
static void lput64(uint8_t *b, uint64_t v) { for (int i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i)); }
static void lput32(uint8_t *b, uint32_t v) { for (int i = 0; i < 4; i++) b[i] = (uint8_t)(v >> (8 * i)); }
static void bzero_(uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) b[i] = 0; }
static uint32_t luid(const LObj *o) { return o->kind == 2 ? (o->uid ? o->uid : users_admin_uid()) : 1000; }   /* a missing owner is the admin */
static uint32_t lmode(const LObj *o) {
    if (o->kind == 5) return 0010600;
    if (o->kind == 1 || o->kind == 4) return 0020666;
    if (o->kind == 2) {
        uint32_t perm = (o->mode & 0x10000u) ? (o->mode & 07777u) : (o->dir ? 0755u : 0644u);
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
    o->kind = f->kind; o->dir = f->dir; o->ino = f->ino; o->clus = f->clus; o->size = f->size; o->mtime = 0; o->uid = 0; o->mode = 0;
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
    if (!(flags & 0x20)) { f = fdp(fd); if (!f || f->dir || (f->kind != 2 && f->kind != 3)) return -9; }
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
    if (!lfind(p, &o)) return -2;
    return x ? fill_statx(ua, &o) : fill_stat64(ua, &o);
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
        if (f->kind == 1 || f->kind == 5) { R = -29; break; }           /* ESPIPE */
        if (e) { R = -75; break; }                                      /* EOVERFLOW: bigger than 4 GB */
        uint32_t keep = f->pos; f->pos = d; R = n == 180 ? l_read((int)a, b, c) : l_write((int)a, b, c); f->pos = keep; break; }
    case 5: R = l_open(a, b); break;
    case 295: R = l_open(b, c); break;                                  /* openat: path + flags, O_CLOEXEC kept on the fd */
    case 6: f = fdp((int)a); if (!f) { R = -9; break; } fd_unref(f); f->kind = 0; R = 0; break;
    case 19: case 140: {                                                /* lseek / _llseek */
        f = fdp((int)a); if (!f) { R = -9; break; }
        if (f->kind == 1 || f->kind == 5) { R = -29; break; }            /* ESPIPE */
        int64_t off = n == 19 ? (int64_t)(int32_t)b : (int64_t)(((uint64_t)b << 32) | c);
        int wh = (int)(n == 19 ? c : e);
        fd_obj(f, &o);
        int64_t np = wh == 0 ? off : wh == 1 ? (int64_t)f->pos + off : wh == 2 ? (int64_t)o.size + off : -1;
        if (np < 0 || np > 0x7FFFFFFF) { R = -22; break; }
        f->pos = (uint32_t)np;
        if (n == 140) { if (!uok(d, 8)) { R = -14; break; } lput64((uint8_t *)(uintptr_t)d, (uint64_t)np); R = 0; } else R = (int)np;
        break; }
    case 195: case 196: R = l_stat_path(a, b, 0, -100, 0); break;      /* stat64, lstat64 (no links on our disks) */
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
        if (!lfind(p, &o)) { R = -2; break; }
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
    case 85: case 305: R = -2; break;                                   /* readlink: no symbolic links (not even /proc/self/exe) */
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
    default: return 0;
    }
    *ret = R; return 1;
}
