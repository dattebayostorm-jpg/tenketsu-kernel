/*
 * TKFS2 - Tenketsu's on-disk file system, written from scratch.
 * Real folders, files of any size (up to 4 GB), and everything saved on the disk itself.
 *
 *  block 0           superblock
 *  bitmap blocks     1 bit per 4 KB block (used / free)
 *  inode table       128-byte inodes: type, size, times, parent, 12 direct + 1 indirect + 1 double-indirect block,
 *                    plus an owner id and mode bits. A zero owner or mode is an old disk: the admin owns it,
 *                    and the mode is 0644 for a file or 0755 for a folder.
 *  data blocks       file contents and folders (a folder is a list of 64-byte entries: inode, type, name)
 *
 * Inode 1 is the root folder "/". New disks get /home, /system, /programs, /bin, /lib and /usr/lib (where the dynamic
 * linker looks for shared libraries). A symbolic link (type 3) stores its target as the file text. Lookup follows
 * links, so opening /lib/ld-linux.so.2 reads the real linker. The simple 32-file table the apps use (FS[] in
 * desktop.c) is kept in sync with /home, so every existing app keeps working.
 */
#define BS 4096
#define TK2_MAGIC 0x32534B54u                       /* "TKS2" */
typedef struct { uint32_t magic, version, nblocks, ninodes, bmap_start, bmap_blocks, itab_start, itab_blocks, data_start, root, free_blocks, free_inodes; char label[32]; } Super;
typedef struct { uint16_t type, links; uint32_t size, mtime, ctime, direct[12], ind, dind, parent; uint32_t uid; uint16_t mode, gid; uint32_t pad[11]; } Inode;   /* 128 bytes. uid 0 / mode 0 = not stored yet */
_Static_assert(sizeof(Inode) == 128, "TKFS2 inode is 128 bytes so old disks still line up");
typedef struct { uint32_t ino; uint8_t type, nlen; char name[58]; } Dirent;                                          /* 64 bytes */
enum { IT_FREE = 0, IT_FILE = 1, IT_DIR = 2, IT_LNK = 3 };
static Super sb; static int vfs_ok;
static uint32_t vfs_lba;                            /* sector where block 0 lives (0 = the whole disk, else a GPT partition) */
/* Tenketsu data partition: 544B4653-3200-4B54-A000-54454E4B4554 */
static const uint8_t TKFS_GUID[16] = { 0x53, 0x46, 0x4B, 0x54, 0x00, 0x32, 0x54, 0x4B, 0xA0, 0x00, 0x54, 0x45, 0x4E, 0x4B, 0x45, 0x54 };
static int vfs_tkfs_guid(const uint8_t *g) { for (int i = 0; i < 16; i++) if (g[i] != TKFS_GUID[i]) return 0; return 1; }
static uint32_t cwd_ino = 1; static char cwd_path[256] = "/";
static uint32_t vfs_reads, vfs_writes;

/* ---------------------------------------------------------------- block cache (write-through) */
#define BC_N 128
static uint8_t *bc_data; static uint32_t bc_blk[BC_N]; static uint8_t bc_valid[BC_N];
static int blk_read(uint32_t b, uint8_t *out) {
    int k = (int)(b % BC_N);
    if (bc_valid[k] && bc_blk[k] == b) { kmemcpy(out, bc_data + k * BS, BS); return 1; }
    if (!ata_rw_n(vfs_lba + b * 8, out, 8, 0)) return 0;
    vfs_reads++;
    kmemcpy(bc_data + k * BS, out, BS); bc_blk[k] = b; bc_valid[k] = 1;
    return 1;
}
static int blk_write(uint32_t b, const uint8_t *in) {
    int k = (int)(b % BC_N);
    kmemcpy(bc_data + k * BS, in, BS); bc_blk[k] = b; bc_valid[k] = 1;
    if (!ata_rw_n(vfs_lba + b * 8, (uint8_t *)in, 8, 1)) return 0;
    vfs_writes++;
    return 1;
}
static uint8_t vb[BS], vb2[BS];                     /* scratch blocks (the file system runs on the desktop task) */
static void vfs_cache_clear(void) { for (int i = 0; i < BC_N; i++) bc_valid[i] = 0; }
static void sb_save(void) { for (int i = 0; i < BS; i++) vb[i] = 0; kmemcpy(vb, &sb, sizeof(sb)); blk_write(0, vb); }

/* ---------------------------------------------------------------- block + inode allocation */
static uint32_t balloc(void) {
    for (uint32_t m = 0; m < sb.bmap_blocks; m++) {
        blk_read(sb.bmap_start + m, vb2);
        for (uint32_t i = 0; i < BS * 8; i++) {
            uint32_t b = m * BS * 8 + i; if (b >= sb.nblocks) return 0;
            if (!(vb2[i / 8] & (1 << (i % 8)))) {
                vb2[i / 8] |= (uint8_t)(1 << (i % 8)); blk_write(sb.bmap_start + m, vb2);
                sb.free_blocks--;
                uint8_t z[BS]; for (int k = 0; k < BS; k++) z[k] = 0;
                blk_write(b, z);
                return b;
            }
        }
    }
    return 0;
}
static void bfree(uint32_t b) {
    if (b < sb.data_start || b >= sb.nblocks) return;
    uint32_t m = b / (BS * 8), i = b % (BS * 8);
    blk_read(sb.bmap_start + m, vb2);
    if (vb2[i / 8] & (1 << (i % 8))) { vb2[i / 8] &= (uint8_t)~(1 << (i % 8)); blk_write(sb.bmap_start + m, vb2); sb.free_blocks++; }
}
static void iget(uint32_t ino, Inode *n) {
    uint32_t per = BS / sizeof(Inode); blk_read(sb.itab_start + ino / per, vb2);
    kmemcpy(n, vb2 + (ino % per) * sizeof(Inode), sizeof(Inode));
}
static void iput(uint32_t ino, const Inode *n) {
    uint32_t per = BS / sizeof(Inode); blk_read(sb.itab_start + ino / per, vb2);
    kmemcpy(vb2 + (ino % per) * sizeof(Inode), n, sizeof(Inode)); blk_write(sb.itab_start + ino / per, vb2);
}
static uint32_t ialloc(int type, uint32_t parent) {
    Inode n;
    for (uint32_t i = 2; i < sb.ninodes; i++) {
        iget(i, &n);
        if (n.type == IT_FREE) {
            for (uint32_t k = 0; k < sizeof(n); k++) ((uint8_t *)&n)[k] = 0;
            n.type = (uint16_t)type; n.links = 1; n.parent = parent; n.ctime = n.mtime = (uint32_t)unix_time();
            n.uid = login_uid ? login_uid : 1000;                              /* the signed-in user owns a new file */
            n.mode = (uint16_t)(0x8000u | (uint32_t)(type == IT_DIR ? 0755 : 0644));   /* bit 15: a mode was stored */
            iput(i, &n); sb.free_inodes--; return i;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- file block mapping (direct, indirect, double) */
static uint32_t bmap(Inode *n, uint32_t fb, int alloc) {
    uint32_t P = BS / 4;
    if (fb < 12) { if (!n->direct[fb] && alloc) n->direct[fb] = balloc(); return n->direct[fb]; }
    fb -= 12;
    if (fb < P) {
        if (!n->ind) { if (!alloc) return 0; n->ind = balloc(); if (!n->ind) return 0; }
        uint32_t t[BS / 4]; blk_read(n->ind, (uint8_t *)t);
        if (!t[fb] && alloc) { t[fb] = balloc(); blk_write(n->ind, (uint8_t *)t); }
        return t[fb];
    }
    fb -= P;
    if (fb < P * P) {
        if (!n->dind) { if (!alloc) return 0; n->dind = balloc(); if (!n->dind) return 0; }
        uint32_t t[BS / 4]; blk_read(n->dind, (uint8_t *)t);
        uint32_t i1 = fb / P, i2 = fb % P;
        if (!t[i1]) { if (!alloc) return 0; t[i1] = balloc(); if (!t[i1]) return 0; blk_write(n->dind, (uint8_t *)t); }
        uint32_t l2 = t[i1]; blk_read(l2, (uint8_t *)t);
        if (!t[i2] && alloc) { t[i2] = balloc(); blk_write(l2, (uint8_t *)t); }
        return t[i2];
    }
    return 0;
}
static int vfs_read(uint32_t ino, uint32_t off, void *buf, uint32_t n) {
    Inode in; iget(ino, &in);
    if (off >= in.size) return 0;
    if (off + n > in.size) n = in.size - off;
    uint32_t done = 0; uint8_t *o = buf;
    while (done < n) {
        uint32_t fb = (off + done) / BS, bo = (off + done) % BS, k = BS - bo; if (k > n - done) k = n - done;
        uint32_t b = bmap(&in, fb, 0);
        if (b) { blk_read(b, vb); kmemcpy(o + done, vb + bo, k); } else for (uint32_t i = 0; i < k; i++) o[done + i] = 0;
        done += k;
    }
    return (int)done;
}
static int vfs_write(uint32_t ino, uint32_t off, const void *buf, uint32_t n) {
    Inode in; iget(ino, &in);
    uint32_t done = 0; const uint8_t *s = buf;
    while (done < n) {
        uint32_t fb = (off + done) / BS, bo = (off + done) % BS, k = BS - bo; if (k > n - done) k = n - done;
        uint32_t b = bmap(&in, fb, 1);
        if (!b) break;                                  /* disk full */
        if (k < BS) blk_read(b, vb);
        kmemcpy(vb + bo, s + done, k); blk_write(b, vb);
        done += k;
    }
    if (off + done > in.size) in.size = off + done;
    in.mtime = (uint32_t)unix_time(); iput(ino, &in); sb_save();
    return (int)done;
}
static void vfs_truncate(uint32_t ino) {               /* free every block of the file */
    Inode in; iget(ino, &in);
    for (int i = 0; i < 12; i++) { bfree(in.direct[i]); in.direct[i] = 0; }
    uint32_t t[BS / 4], t2[BS / 4];
    if (in.ind) { blk_read(in.ind, (uint8_t *)t); for (int i = 0; i < BS / 4; i++) bfree(t[i]); bfree(in.ind); in.ind = 0; }
    if (in.dind) {
        blk_read(in.dind, (uint8_t *)t);
        for (int i = 0; i < BS / 4; i++) if (t[i]) { blk_read(t[i], (uint8_t *)t2); for (int k = 0; k < BS / 4; k++) bfree(t2[k]); bfree(t[i]); }
        bfree(in.dind); in.dind = 0;
    }
    in.size = 0; in.mtime = (uint32_t)unix_time(); iput(ino, &in); sb_save();
}

/* ---------------------------------------------------------------- folders */
static uint32_t dir_find(uint32_t dir, const char *name) {
    Inode d; iget(dir, &d); Dirent e;
    if (kstreq(name, ".")) return dir;
    if (kstreq(name, "..")) return d.parent ? d.parent : 1;
    for (uint32_t off = 0; off < d.size; off += sizeof(Dirent)) { vfs_read(dir, off, &e, sizeof(e)); if (e.ino && kstreq(e.name, name)) return e.ino; }
    return 0;
}
static int dir_add(uint32_t dir, const char *name, uint32_t ino, int type) {
    Inode d; iget(dir, &d); Dirent e; uint32_t off;
    for (off = 0; off < d.size; off += sizeof(Dirent)) { vfs_read(dir, off, &e, sizeof(e)); if (!e.ino) break; }
    for (uint32_t i = 0; i < sizeof(e); i++) ((uint8_t *)&e)[i] = 0;
    e.ino = ino; e.type = (uint8_t)type; scpy(e.name, name, 58); e.nlen = (uint8_t)kstrlen(e.name);
    return vfs_write(dir, off, &e, sizeof(e)) == (int)sizeof(e);
}
static void dir_remove(uint32_t dir, uint32_t ino) {
    Inode d; iget(dir, &d); Dirent e;
    for (uint32_t off = 0; off < d.size; off += sizeof(Dirent)) { vfs_read(dir, off, &e, sizeof(e)); if (e.ino == ino) { e.ino = 0; vfs_write(dir, off, &e, sizeof(e)); return; } }
}
/* the text of a symbolic link. 0 if it is not a link or the target does not fit. */
static int vfs_link_text(uint32_t ino, char *buf, int cap) {
    Inode n; iget(ino, &n);
    if (n.type != IT_LNK || !n.size || n.size >= (uint32_t)cap) return 0;
    if (vfs_read(ino, 0, buf, n.size) != (int)n.size) return 0;
    buf[n.size] = 0;
    return 1;
}
static int vfs_catpath(char *out, int cap, const char *a, const char *b) {
    int i = 0;
    if (a) while (*a && i < cap - 1) out[i++] = *a++;
    if (b && *b) {
        if (i && out[i - 1] != '/' && *b != '/' && i < cap - 1) out[i++] = '/';
        while (*b && i < cap - 1) out[i++] = *b++;
        if (*b) return 0;
    }
    out[i] = 0;
    return 1;
}
/* walk a path. follow_last 0 leaves the final symlink in place (lstat, readlink). 8 links is the limit. */
static uint32_t vfs_walk(uint32_t start, const char *path, int follow_last, int hops) {
    if (!path || hops > 8) return 0;
    uint32_t cur = start;
    const char *p = path;
    if (p[0] == '/') cur = 1;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char part[58]; int k = 0;
        while (*p && *p != '/' && k < 57) part[k++] = *p++;
        part[k] = 0;
        while (*p && *p != '/') p++;
        int last = (*p == 0);
        Inode n; iget(cur, &n);
        if (n.type != IT_DIR) return 0;
        uint32_t nxt = dir_find(cur, part);
        if (!nxt) return 0;
        iget(nxt, &n);
        if (n.type == IT_LNK && (!last || follow_last)) {
            char tgt[256], rest[256];
            if (!vfs_link_text(nxt, tgt, 256) || !vfs_catpath(rest, 256, tgt, p)) return 0;
            return vfs_walk(tgt[0] == '/' ? 1 : cur, rest, follow_last, hops + 1);
        }
        cur = nxt;
    }
    return cur;
}
/* path -> inode (absolute "/a/b" or relative to the current folder); 0 if missing. Links are followed. */
static uint32_t vfs_lookup(const char *path) {
    if (!vfs_ok || !path || !*path) return 0;
    return vfs_walk(path[0] == '/' ? 1 : cwd_ino, path, 1, 0);
}
static uint32_t vfs_lookup_nofollow(const char *path) {
    if (!vfs_ok || !path || !*path) return 0;
    return vfs_walk(path[0] == '/' ? 1 : cwd_ino, path, 0, 0);
}
static uint32_t vfs_parent(const char *path, char *last) {   /* folder that would hold `path`, and its last name */
    int L = (int)kstrlen(path); while (L > 1 && path[L - 1] == '/') L--;
    int s = L; while (s > 0 && path[s - 1] != '/') s--;
    int k = 0; for (int i = s; i < L && k < 57; i++) last[k++] = path[i];
    last[k] = 0;
    if (s == 0) return cwd_ino;
    char p[256]; int pl = s - 1; if (pl <= 0) return 1;
    if (pl > 255) pl = 255;
    for (int i = 0; i < pl; i++) p[i] = path[i];
    p[pl] = 0;
    return vfs_lookup(p);
}
static uint32_t vfs_create(const char *path, int type) {      /* returns the existing or new inode */
    char name[58]; uint32_t dir = vfs_parent(path, name);
    if (!dir || !name[0]) return 0;
    uint32_t e = dir_find(dir, name); if (e) return e;
    uint32_t ino = ialloc(type, dir); if (!ino) return 0;
    if (!dir_add(dir, name, ino, type)) return 0;
    sb_save(); return ino;
}
static int vfs_unlink(const char *path) {
    char name[58]; uint32_t dir = vfs_parent(path, name), ino = dir ? dir_find(dir, name) : 0;
    if (!ino || ino == 1) return 0;
    Inode n; iget(ino, &n);
    if (n.type == IT_DIR) { Dirent e; for (uint32_t off = 0; off < n.size; off += sizeof(Dirent)) { vfs_read(ino, off, &e, sizeof(e)); if (e.ino) return -1; } }
    vfs_truncate(ino); iget(ino, &n); n.type = IT_FREE; iput(ino, &n); sb.free_inodes++;
    dir_remove(dir, ino); sb_save(); return 1;
}
static int vfs_rename(const char *from, const char *to) {
    char a[58], b[58]; uint32_t d1 = vfs_parent(from, a), ino = d1 ? dir_find(d1, a) : 0;
    if (!ino || ino == 1) return 0;
    uint32_t tgt = vfs_lookup(to); Inode tn;
    if (tgt) { iget(tgt, &tn); if (tn.type == IT_DIR) { dir_remove(d1, ino); Inode n; iget(ino, &n); n.parent = tgt; iput(ino, &n); return dir_add(tgt, a, ino, n.type); } return 0; }
    uint32_t d2 = vfs_parent(to, b); if (!d2 || !b[0]) return 0;
    Inode n; iget(ino, &n); dir_remove(d1, ino); n.parent = d2; iput(ino, &n);
    return dir_add(d2, b, ino, n.type);
}
static uint32_t vfs_size(uint32_t ino) { Inode n; iget(ino, &n); return n.size; }
static int vfs_isdir(uint32_t ino) { Inode n; iget(ino, &n); return n.type == IT_DIR; }
/* a symbolic link. The target is stored as the file text. mode 0777, like a link on Linux. */
static uint32_t vfs_symlink(const char *path, const char *target) {
    char name[58]; uint32_t dir = vfs_parent(path, name);
    if (!dir || !name[0] || !target || !target[0]) return 0;
    if (dir_find(dir, name)) return 0;
    uint32_t ino = ialloc(IT_LNK, dir);
    if (!ino || !dir_add(dir, name, ino, IT_LNK)) return 0;
    uint32_t L = (uint32_t)kstrlen(target);
    if (L > 255 || vfs_write(ino, 0, target, L) != (int)L) return 0;
    Inode n; iget(ino, &n);
    n.mode = (uint16_t)(0x8000u | 0777u);
    iput(ino, &n); sb_save();
    return ino;
}
/* chmod follows a symlink, the same way Linux does. The mode bits are kept (bit 15 says they were stored). */
static int vfs_chmod(const char *path, uint32_t mode) {
    uint32_t ino = vfs_lookup(path);
    if (!ino) return 0;
    Inode n; iget(ino, &n);
    n.mode = (uint16_t)(0x8000u | (mode & 07777u));
    iput(ino, &n); sb_save();
    return 1;
}
/* may this login read (4), write (2) or search (1) the file? an admin may always */
static int vfs_may(uint32_t ino, int need) {
    if (!ino) return 0;
    Inode n; iget(ino, &n);
    return cred_may(n.uid, n.mode, n.type == IT_DIR, need);
}
/* password hashes are not for everyone: only the owner can read these two files */
static void vfs_seal(const char *path) {
    uint32_t ino = vfs_lookup(path); if (!ino) return;
    Inode n; iget(ino, &n); if (n.type != IT_FILE) return;
    n.mode = (uint16_t)(0x8000u | 0600u);
    if (!n.uid) n.uid = users_admin_uid();
    iput(ino, &n);
}
/* folders every disk should have. vfs_create keeps one that is already there, so this is safe on old disks. */
static void vfs_std_dirs(void) {
    vfs_create("/home", IT_DIR); vfs_create("/system", IT_DIR); vfs_create("/programs", IT_DIR);
    vfs_create("/bin", IT_DIR); vfs_create("/lib", IT_DIR); vfs_create("/usr", IT_DIR);
    vfs_create("/usr/bin", IT_DIR); vfs_create("/usr/lib", IT_DIR);
    vfs_create("/var", IT_DIR); vfs_create("/var/lib", IT_DIR); vfs_create("/var/lib/tpkg", IT_DIR);
}

/* ---------------------------------------------------------------- format + mount */
static int vfs_format(uint32_t sectors) {
    for (uint32_t i = 0; i < sizeof(sb); i++) ((uint8_t *)&sb)[i] = 0;
    sb.magic = TK2_MAGIC; sb.version = 1; sb.nblocks = sectors / 8;
    sb.ninodes = sb.nblocks / 4; if (sb.ninodes < 64) sb.ninodes = 64;
    sb.bmap_start = 1; sb.bmap_blocks = (sb.nblocks + BS * 8 - 1) / (BS * 8);
    sb.itab_start = sb.bmap_start + sb.bmap_blocks; sb.itab_blocks = (sb.ninodes * sizeof(Inode) + BS - 1) / BS;
    sb.data_start = sb.itab_start + sb.itab_blocks; sb.root = 1; scpy(sb.label, "Tenketsu", 32);
    if (sb.data_start + 16 > sb.nblocks) return 0;
    for (int i = 0; i < BS; i++) vb[i] = 0;
    for (uint32_t b = 1; b < sb.data_start; b++) blk_write(b, vb);          /* empty bitmap + inode table */
    for (uint32_t b = 0; b < sb.data_start; b++) {                          /* metadata blocks are in use */
        uint32_t m = b / (BS * 8), i = b % (BS * 8); blk_read(sb.bmap_start + m, vb2); vb2[i / 8] |= (uint8_t)(1 << (i % 8)); blk_write(sb.bmap_start + m, vb2);
    }
    sb.free_blocks = sb.nblocks - sb.data_start; sb.free_inodes = sb.ninodes - 2;
    Inode r; for (uint32_t k = 0; k < sizeof(r); k++) ((uint8_t *)&r)[k] = 0;
    r.type = IT_DIR; r.links = 1; r.parent = 1; r.ctime = r.mtime = (uint32_t)unix_time();
    r.uid = login_uid ? login_uid : 1000; r.mode = (uint16_t)(0x8000u | 0755u); iput(1, &r);
    sb_save(); vfs_ok = 1; cwd_ino = 1; ata_flush();
    vfs_std_dirs();
    return 1;
}
static int vfs_mount(void) {
    if (!bc_data) bc_data = kmalloc(BC_N * BS);
    if (!blk_read(0, vb)) return 0;
    Super s; kmemcpy(&s, vb, sizeof(s));
    if (s.magic != TK2_MAGIC) return 0;
    sb = s; vfs_ok = 1; return 1;
}
/* a disk the installer built: protective MBR in sector 0, TKFS2 at the start of its own partition */
static int vfs_mount_gpt(void) {
    uint8_t s[512];
    vfs_lba = 0;
    if (!ata_rw_n(1, s, 1, 0)) return 0;
    if (!(s[0] == 'E' && s[1] == 'F' && s[2] == 'I' && s[3] == ' ' && s[4] == 'P' && s[5] == 'A' && s[6] == 'R' && s[7] == 'T')) return 0;
    uint32_t elba = rd32(s + 72), n = rd32(s + 80), esz = rd32(s + 84);
    if (!elba || esz < 128 || esz > 512 || !n || n > 128) return 0;
    uint32_t per = 512 / esz;
    uint8_t ent[512];
    for (uint32_t i = 0; i < n; i++) {
        if (i % per == 0 && !ata_rw_n(elba + i / per, ent, 1, 0)) return 0;
        const uint8_t *e = ent + (i % per) * esz;
        if (!vfs_tkfs_guid(e)) continue;
        uint32_t start = rd32(e + 32), end = rd32(e + 40);
        if (!start || end < start) continue;
        vfs_lba = start;
        vfs_cache_clear();                                  /* block 0 was the MBR; the partition has its own block 0 */
        if (vfs_mount()) return 1;
        vfs_lba = 0; vfs_cache_clear();
    }
    return 0;
}
static void vfs_home(void) { uint32_t h = vfs_lookup("/home"); if (h) { cwd_ino = h; scpy(cwd_path, "/home", 256); } }

/* ---------------------------------------------------------------- keep the apps' simple file table in step with /home */
static char synced[NFILE][28]; static uint32_t synced_sum[NFILE]; static int nsynced;
static uint32_t file_sum(const File *F) {
    uint32_t h = 2166136261u;
    for (int k = 0; k < F->len; k++) h = (h ^ (uint8_t)F->data[k]) * 16777619u;
    return (h ^ (uint32_t)F->len) * 16777619u;
}
static int synced_find(const char *n) { for (int k = 0; k < nsynced; k++) if (kstreq(synced[k], n)) return k; return -1; }
static void vfs_sync_from_table(void) {              /* FS[] -> /home: only files that changed are written */
    if (!vfs_ok) return;
    char p[64]; char names[NFILE][28]; uint32_t sums[NFILE]; int n = 0;
    for (int i = 0; i < NFILE; i++) if (FS[i].used) {
        uint32_t h = file_sum(&FS[i]); int k = synced_find(FS[i].name);
        if (k < 0 || synced_sum[k] != h) {
            scpy(p, "/home/", 64); scat(p, FS[i].name);
            uint32_t ino = vfs_lookup(p);
            if (ino) { Inode ex; iget(ino, &ex); if (ex.type != IT_FILE) ino = 0; }   /* a home folder lives here: do not wipe it */
            else ino = vfs_create(p, IT_FILE);
            if (ino) { vfs_truncate(ino); vfs_write(ino, 0, FS[i].data, (uint32_t)FS[i].len); }
        }
        scpy(names[n], FS[i].name, 28); sums[n++] = h;
    }
    for (int k = 0; k < nsynced; k++) if (fs_find(synced[k]) < 0) {
        scpy(p, "/home/", 64); scat(p, synced[k]);
        uint32_t ino = vfs_lookup(p); Inode ex;
        if (ino) { iget(ino, &ex); if (ex.type == IT_FILE) vfs_unlink(p); }          /* never remove a user's home folder */
    }
    nsynced = n; for (int k = 0; k < n; k++) { scpy(synced[k], names[k], 28); synced_sum[k] = sums[k]; }
    vfs_seal("/home/.users"); vfs_seal("/home/.account");                            /* hashes stay private */
}
static void vfs_sync_to_table(void) {                /* /home -> FS[] (at boot and after terminal file commands) */
    uint32_t h = vfs_lookup("/home"); if (!h) return;
    for (int i = 0; i < NFILE; i++) FS[i].used = 0;
    nsynced = 0;
    Inode d; iget(h, &d); Dirent e;
    for (uint32_t off = 0; off < d.size; off += sizeof(Dirent)) {
        vfs_read(h, off, &e, sizeof(e));
        if (!e.ino || e.type != IT_FILE || kstrlen(e.name) > 27) continue;
        uint32_t sz = vfs_size(e.ino); if (sz >= FMAX) continue;               /* big files stay disk-only */
        int i = fs_create(e.name); if (i < 0) break;
        vfs_read(e.ino, 0, FS[i].data, sz); FS[i].data[sz] = 0; FS[i].len = (int)sz;
        synced_sum[nsynced] = file_sum(&FS[i]); scpy(synced[nsynced++], e.name, 28);
    }
    fs_sum_saved = fs_checksum();
}

/* the package manager script, linked into the kernel from tools/tpkg */
extern const uint8_t _binary_tpkg_start[];
extern const uint8_t _binary_tpkg_end[];
static void tpkg_seed(void) {
    if (!vfs_ok) return;
    vfs_std_dirs();
    uint32_t n = (uint32_t)(_binary_tpkg_end - _binary_tpkg_start);
    if (!n || n > 256 * 1024) return;
    uint32_t ino = vfs_lookup("/bin/tpkg");
    if (!ino) ino = vfs_create("/bin/tpkg", IT_FILE);
    if (!ino) { dbg("tpkg: could not store /bin/tpkg\n"); return; }
    vfs_truncate(ino);
    if (vfs_write(ino, 0, _binary_tpkg_start, n) != (int)n) { dbg("tpkg: could not write /bin/tpkg\n"); return; }
    Inode node; iget(ino, &node);
    node.mode = (uint16_t)(0x8000u | 0755u);
    iput(ino, &node); sb_save();
    dbg("tpkg: /bin/tpkg\n");
}

/* ---------------------------------------------------------------- storage service: mount at boot, auto-save */
/* a disk is only "blank" if the partition-table area (MBR + GPT) and the usual first-partition sectors are all zero */
static int disk_blank(void) {
    static const uint32_t probe[] = { 0, 1, 2, 3, 33, 34, 63, 64, 2048, 2049 };
    uint8_t s[512];
    for (int p = 0; p < 10; p++) {
        if (probe[p] >= stor_sectors) continue;
        if (!ata_rw_n(probe[p], s, 1, 0)) return 0;
        for (int i = 0; i < 512; i++) if (s[i]) return 0;
    }
    return 1;
}
static void stor_init(void) {
    stor_ok = ata_identify();
    if (!stor_ok) { scpy(stor_status, "no disk - files stay in memory", 64); dbg("disk: none\n"); return; }
    char b[16]; num_str(stor_sectors / 2048, b);
    if (!vfs_mount()) vfs_mount_gpt();            /* whole-disk TKFS2, or the data partition on an installed disk */
    if (vfs_ok) {
        vfs_std_dirs();                                             /* /lib and /usr/lib for shared libraries, if this disk predates them */
        int part = vfs_lba != 0;
        vfs_sync_to_table(); vfs_home();
        scpy(stor_status, part ? "TKFS2 partition (" : "TKFS2 on disk (", 64); scat(stor_status, b); scat(stor_status, " MB)");
        dbg("disk: loaded files\n");
        if (part) dbg("disk: TKFS2 partition\n");
    } else {
        int old = tkfs1_load();                       /* an older Tenketsu disk: keep its files */
        if (!old && !disk_blank()) {                  /* SAFETY: never format a disk that holds anything else */
            stor_ok = 0; scpy(stor_status, "disk has other data (Windows/Linux?) - left untouched", 64);
            dbg("disk: has other data - NOT formatting it (files stay in memory)\n"); return;
        }
        if (!vfs_format(stor_sectors)) { stor_ok = 0; scpy(stor_status, "disk too small", 64); return; }
        vfs_home(); vfs_sync_from_table();
        scpy(stor_status, "new disk (", 64); scat(stor_status, b); scat(stor_status, " MB) - formatted as TKFS2");
        dbg(old ? "disk: upgraded to TKFS2\n" : "disk: formatted\n");
    }
    tpkg_seed();
    dbgn("disk: free blocks ", sb.free_blocks);
}
static int stor_save(void) {
    if (!stor_ok || !vfs_ok) return 0;
    vfs_sync_from_table(); ata_flush(); fs_sum_saved = fs_checksum(); stor_saves++;
    return 1;
}
static void stor_tick(void) {                         /* auto-save 3 s after a change */
    if (!stor_ok || ticks - fs_check_t < 300) return;
    fs_check_t = ticks;
    if (fs_checksum() != fs_sum_saved) stor_save();
}

/* ---------------------------------------------------------------- terminal: folders and files */
static void vfs_abs(const char *p, char *out) {      /* make a readable absolute path for messages */
    if (p[0] == '/') { scpy(out, p, 256); return; }
    scpy(out, cwd_path, 256); if (!(cwd_path[0] == '/' && !cwd_path[1])) scat(out, "/"); scat(out, p);
}
static void put_size(uint32_t n) { if (n >= 1048576) { putu(n / 1048576); puts(" MB"); } else if (n >= 1024) { putu(n / 1024); puts(" KB"); } else { putu(n); puts(" B"); } }
static void vfs_tree(uint32_t dir, int depth) {
    Inode d; iget(dir, &d); Dirent e;
    for (uint32_t off = 0; off < d.size; off += sizeof(Dirent)) {
        vfs_read(dir, off, &e, sizeof(e)); if (!e.ino) continue;
        puts("  "); for (int i = 0; i < depth; i++) puts("|   ");
        puts(e.type == IT_DIR ? "+ " : "- "); puts(e.name);
        if (e.type == IT_DIR) { puts("/"); putc(10); if (depth < 6) vfs_tree(e.ino, depth + 1); }
        else { puts("  ("); put_size(vfs_size(e.ino)); puts(")"); putc(10); }
    }
}
static int vfs_cmd2(char *line);
static int vfs_cmd(char *line) {                    /* every file command ends with the data safely on the disk */
    if (!vfs_ok) return 0;
    int r = vfs_cmd2(line); if (r) ata_flush();
    return r;
}
static int vfs_cmd2(char *line) {
    if (kstreq(line, "pwd")) { puts("  "); puts(cwd_path); putc(10); return 1; }
    if (kstreq(line, "cd") || kstarts(line, "cd ")) {
        const char *p = line[2] ? line + 3 : "/home";
        uint32_t ino = vfs_lookup(p);
        if (!ino || !vfs_isdir(ino)) { puts("  no such folder"); putc(10); return 1; }
        if (!vfs_may(ino, 1)) { puts("  permission denied"); putc(10); return 1; }
        cwd_ino = ino;
        char a[256]; vfs_abs(p, a);
        char out[256]; int k = 0; out[k++] = '/';               /* tidy the path: handle . and .. */
        for (const char *s = a; *s;) {
            while (*s == '/') s++;
            if (!*s) break;
            char part[58]; int n = 0; while (*s && *s != '/' && n < 57) part[n++] = *s++;
            part[n] = 0;
            if (kstreq(part, ".")) continue;
            if (kstreq(part, "..")) { if (k > 1) { k--; while (k > 1 && out[k - 1] != '/') k--; if (k > 1) k--; } continue; }
            if (k > 1) out[k++] = '/';
            for (int i = 0; i < n && k < 250; i++) out[k++] = part[i];
        }
        out[k] = 0; scpy(cwd_path, out, 256);
        return 1;
    }
    if (kstarts(line, "mkdir ")) {
        char last[58]; uint32_t dir = vfs_parent(line + 6, last);
        if (!dir || !last[0]) { puts("  could not create the folder\n"); return 1; }
        if (!vfs_may(dir, 3)) { puts("  permission denied\n"); return 1; }
        stor_save(); puts(vfs_create(line + 6, IT_DIR) ? "" : "  could not create the folder\n"); return 1;
    }
    if (kstarts(line, "rmdir ")) {
        char last[58]; uint32_t dir = vfs_parent(line + 6, last);
        if (dir && !vfs_may(dir, 3)) { puts("  permission denied\n"); return 1; }
        int r = vfs_unlink(line + 6); puts(r > 0 ? "" : r < 0 ? "  folder is not empty\n" : "  no such folder\n"); return 1;
    }
    if (kstreq(line, "ls") || kstarts(line, "ls ") || kstreq(line, "dir")) {
        stor_save();
        uint32_t d = (line[0] == 'l' && line[2]) ? vfs_lookup(line + 3) : cwd_ino;
        if (!d || !vfs_isdir(d)) { puts("  no such folder"); putc(10); return 1; }
        Inode in; iget(d, &in); Dirent e; int n = 0;
        for (uint32_t off = 0; off < in.size; off += sizeof(Dirent)) {
            vfs_read(d, off, &e, sizeof(e)); if (!e.ino || e.name[0] == '.') continue;
            puts("  "); puts(e.name);
            if (e.type == IT_DIR) puts("/"); else { puts("   "); put_size(vfs_size(e.ino)); }
            putc(10); n++;
        }
        if (!n) { puts("  (empty)"); putc(10); }
        return 1;
    }
    if (kstreq(line, "tree")) { stor_save(); puts("  "); puts(cwd_path); putc(10); vfs_tree(cwd_ino, 0); return 1; }
    if (kstreq(line, "df")) {
        uint32_t used = sb.nblocks - sb.free_blocks;
        puts("  TKFS2 disk: "); put_size(sb.nblocks * BS); puts(" total, "); put_size(used * BS); puts(" used, "); put_size(sb.free_blocks * BS);
        puts(" free"); putc(10); puts("  inodes free: "); putu(sb.free_inodes); puts(" of "); putu(sb.ninodes);
        puts("   block reads/writes: "); putu(vfs_reads); putc('/'); putu(vfs_writes); putc(10);
        return 1;
    }
    if (kstarts(line, "cat ") && (line[4] == '/' || cwd_ino != vfs_lookup("/home") || fs_find(line + 4) < 0)) {
        uint32_t ino = vfs_lookup(line + 4);
        if (!ino || vfs_isdir(ino)) { puts("  no such file"); putc(10); return 1; }
        if (!vfs_may(ino, 4)) { puts("  permission denied"); putc(10); return 1; }
        uint32_t sz = vfs_size(ino), off = 0; char b[513];
        while (off < sz && off < 64 * 1024) { int n = vfs_read(ino, off, b, 512); if (n <= 0) break; b[n] = 0; puts(b); off += (uint32_t)n; }
        if (sz > 64 * 1024) { puts("\n  ... (showing the first 64 KB of "); put_size(sz); puts(")"); }
        putc(10); return 1;
    }
    if (kstarts(line, "cp ") || kstarts(line, "mv ")) {
        char a[128], b[128]; const char *p = line + 3; int k = 0;
        while (*p && *p != ' ' && k < 127) a[k++] = *p++;
        a[k] = 0; while (*p == ' ') p++;
        k = 0; while (*p && *p != ' ' && k < 127) b[k++] = *p++;
        b[k] = 0;
        if (!a[0] || !b[0]) return 0;
        stor_save();
        if (!login_admin) {
            char la[58], lb[58]; uint32_t d1 = vfs_parent(a, la);
            uint32_t dest = vfs_lookup(b);
            uint32_t d2 = (dest && vfs_isdir(dest)) ? dest : vfs_parent(b, lb);
            if ((line[0] == 'm' && !vfs_may(d1, 3)) || !vfs_may(d2, 3)) { puts("  permission denied\n"); return 1; }
            if (line[0] != 'm') { uint32_t src0 = vfs_lookup(a); if (src0 && !vfs_may(src0, 4)) { puts("  permission denied\n"); return 1; } }
        }
        if (line[0] == 'm') { puts(vfs_rename(a, b) ? "" : "  could not move it\n"); vfs_sync_to_table(); return 1; }
        uint32_t src = vfs_lookup(a); if (!src || vfs_isdir(src)) { puts("  no such file"); putc(10); return 1; }
        uint32_t dst = vfs_lookup(b);
        char tgt[192];
        if (dst && vfs_isdir(dst)) { char nm[58]; vfs_parent(a, nm); scpy(tgt, b, 192); scat(tgt, "/"); scat(tgt, nm); } else scpy(tgt, b, 192);
        dst = vfs_create(tgt, IT_FILE); if (!dst) { puts("  could not copy"); putc(10); return 1; }
        vfs_truncate(dst);
        uint32_t sz = vfs_size(src); static uint8_t cb[BS];
        for (uint32_t off = 0; off < sz; off += BS) { int n = vfs_read(src, off, cb, BS); vfs_write(dst, off, cb, (uint32_t)n); }
        vfs_sync_to_table(); return 1;
    }
    if (kstarts(line, "rm ") && (line[3] == '/' || cwd_ino != vfs_lookup("/home") || fs_find(line + 3) < 0)) {
        char last[58]; uint32_t dir = vfs_parent(line + 3, last);
        if (dir && !vfs_may(dir, 3)) { puts("  permission denied\n"); return 1; }
        stor_save(); int r = vfs_unlink(line + 3);
        puts(r > 0 ? "" : r < 0 ? "  that folder is not empty\n" : "  no such file\n"); vfs_sync_to_table(); return 1;
    }
    if (kstarts(line, "bigfile ")) {                   /* bigfile <name> <KB>: write a large test file, then check it */
        char nm[64]; const char *p = line + 8; int k = 0; while (*p && *p != ' ' && k < 63) nm[k++] = *p++;
        nm[k] = 0; while (*p == ' ') p++;
        uint32_t kb = 0; while (*p >= '0' && *p <= '9') kb = kb * 10 + (uint32_t)(*p++ - '0');
        if (!kb) kb = 256;
        uint32_t ino = vfs_create(nm, IT_FILE); if (!ino) { puts("  could not create it"); putc(10); return 1; }
        vfs_truncate(ino);
        static uint8_t wb[BS];
        for (uint32_t blk = 0; blk < kb / 4; blk++) { for (int i = 0; i < BS; i++) wb[i] = (uint8_t)((blk * 7 + (uint32_t)i) & 0xFF); vfs_write(ino, blk * BS, wb, BS); }
        uint32_t bad = 0;
        for (uint32_t blk = 0; blk < kb / 4; blk++) { vfs_read(ino, blk * BS, wb, BS); for (int i = 0; i < BS; i++) if (wb[i] != (uint8_t)((blk * 7 + (uint32_t)i) & 0xFF)) bad++; }
        puts("  wrote and read back "); put_size(vfs_size(ino)); puts(bad ? " - MISMATCH" : " - every byte correct"); putc(10);
        dbgn("vfs: bigfile KB ", kb); dbgn("vfs: bigfile bad bytes ", bad);
        return 1;
    }
    return 0;
}
