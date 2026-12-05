/*
 * Tenketsu Boot - our own UEFI bootloader, written from scratch (no GRUB, no gnu-efi, no EDK2 headers).
 * Built as a UEFI application (EFI/BOOT/BOOTX64.EFI). It:
 *   1. picks a screen mode through the Graphics Output Protocol (1024x768 if the firmware offers it)
 *   2. reads \tenketsu\kernel.elf from the same partition it was started from
 *   3. copies the kernel's ELF segments to their addresses (1 MB and up) and clears the rest
 *   4. reads the memory map, leaves UEFI boot services, and jumps into the kernel's 64-bit entry
 * It hands the kernel the same boot information block GRUB would (memory size + framebuffer), so the kernel
 * works with either.
 */
typedef unsigned long long u64; typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8;
typedef u64 UINTN; typedef u64 STATUS; typedef void *HANDLE; typedef u16 CHAR16;
#define EFIAPI __attribute__((ms_abi))
typedef struct { u32 a; u16 b, c; u8 d[8]; } GUID;
typedef struct { u64 sig; u32 rev, size, crc, res; } Hdr;
typedef struct { void *reset; STATUS (EFIAPI *out)(void *, const CHAR16 *); } TextOut;
typedef struct { Hdr h; CHAR16 *vendor; u32 frev; HANDLE inh; void *in; HANDLE outh; TextOut *out; HANDLE errh; void *err; void *rt; void **bs; UINTN ncfg; void *cfg; } SysTab;
/* boot services, by position after the header */
enum { BS_ALLOC_PAGES = 2, BS_GET_MMAP = 4, BS_ALLOC_POOL = 5, BS_HANDLE_PROTO = 16, BS_EXIT_BS = 26, BS_WATCHDOG = 29, BS_LOCATE_PROTO = 37 };
typedef struct { u32 ver, w, h, fmt, mask[4], stride; } GopInfo;
typedef struct { u32 maxmode, mode; GopInfo *info; UINTN infosize; u64 fb; UINTN fbsize; } GopMode;
typedef struct { STATUS (EFIAPI *query)(void *, u32, UINTN *, GopInfo **); STATUS (EFIAPI *set)(void *, u32); void *blt; GopMode *mode; } Gop;
typedef struct { u32 rev; HANDLE parent; SysTab *st; HANDLE device; } LoadedImage;
typedef struct File { u64 rev; STATUS (EFIAPI *open)(struct File *, struct File **, const CHAR16 *, u64, u64); STATUS (EFIAPI *close)(struct File *);
    void *del; STATUS (EFIAPI *read)(struct File *, UINTN *, void *); } File;
typedef struct { u64 rev; STATUS (EFIAPI *openvol)(void *, File **); } Sfs;
typedef struct { u32 type, pad; u64 phys, virt, pages, attr; } MemDesc;
/* the same layout as struct mb_info in the kernel (Multiboot 1 information block) */
typedef struct __attribute__((packed)) {
    u32 flags, mem_lower, mem_upper, boot_device, cmdline, mods_count, mods_addr, syms[4];
    u32 mmap_length, mmap_addr, drives_length, drives_addr, config_table, boot_loader_name, apm_table;
    u32 vbe_control_info, vbe_mode_info; u16 vbe_mode, vbe_seg, vbe_off, vbe_len;
    u64 fb_addr; u32 fb_pitch, fb_width, fb_height; u8 fb_bpp, fb_type;
} BootInfo;
static SysTab *ST; static void **BS;
#define CALL(i, type) ((type)BS[i])
static const GUID GOP_G = { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } };
static const GUID LIMG_G = { 0x5B1B31A1, 0x9562, 0x11d2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
static const GUID SFS_G = { 0x964e5b22, 0x6459, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
static void say(const char *s) { CHAR16 b[128]; int i = 0; while (*s && i < 126) { if (*s == '\n') b[i++] = '\r'; b[i++] = (CHAR16)*s++; } b[i] = 0; ST->out->out(ST->out, b); }
static void hex(u64 v) { char b[19]; b[0] = '0'; b[1] = 'x'; for (int i = 0; i < 16; i++) b[2 + i] = "0123456789ABCDEF"[(v >> (60 - 4 * i)) & 15]; b[18] = 0; say(b); }
static void ser(const char *s) { while (*s) { u8 st; do __asm__ volatile("inb %1, %0" : "=a"(st) : "Nd"((u16)0x3FD)); while (!(st & 0x20)); __asm__ volatile("outb %0, %1" : : "a"((u8)*s), "Nd"((u16)0x3F8)); s++; } }
static void halt(const char *why) { say("Tenketsu Boot: "); say(why); say("\n"); ser("tkboot: "); ser(why); ser("\n"); for (;;) __asm__ volatile("hlt"); }
static BootInfo bi;

STATUS EFIAPI efi_main(HANDLE img, SysTab *st) {
    ST = st; BS = (void **)((u8 *)st->bs + sizeof(Hdr));
    CALL(BS_WATCHDOG, STATUS (EFIAPI *)(UINTN, u64, UINTN, CHAR16 *))(0, 0, 0, 0);       /* no 5-minute auto-reset */
    say("Tenketsu Boot - our own bootloader\n"); ser("tkboot: started\n");
    /* 1. screen */
    Gop *gop = 0;
    if (CALL(BS_LOCATE_PROTO, STATUS (EFIAPI *)(const GUID *, void *, void **))(&GOP_G, 0, (void **)&gop) || !gop) halt("no graphics (GOP)");
    /* native resolution: the biggest mode the screen offers tells us its shape (16:9, 16:10, 3:2...).
       Pick the largest mode with that same shape that fits 1920x1200 (sharp, and fits the kernel's memory);
       if none has that shape, the largest that fits; if nothing fits, keep the firmware's mode. */
    u32 nw = 0, nh = 0, best = 0xFFFFFFFF, bw = 0, bh = 0; int same = 0;
    for (u32 m = 0; m < gop->mode->maxmode; m++) {
        UINTN sz; GopInfo *in;
        if (gop->query(gop, m, &sz, &in) == 0 && (in->fmt == 0 || in->fmt == 1) && (u64)in->w * in->h > (u64)nw * nh) { nw = in->w; nh = in->h; }
    }
    for (u32 m = 0; m < gop->mode->maxmode; m++) {
        UINTN sz; GopInfo *in;
        if (gop->query(gop, m, &sz, &in) || !(in->fmt == 0 || in->fmt == 1) || in->w > 1920 || in->h > 1200 || in->w < 800) continue;
        int s = (u64)in->w * nh == (u64)in->h * nw;
        if ((s && !same) || (s == same && (u64)in->w * in->h > (u64)bw * bh)) { best = m; bw = in->w; bh = in->h; same = s; }
    }
    if (best != 0xFFFFFFFF) gop->set(gop, best);
    { char b[48]; int k = 0; u32 v[2] = { gop->mode->info->w, gop->mode->info->h };
      for (int j = 0; j < 2; j++) { char t[12]; int n = 0; u32 x = v[j]; do { t[n++] = (char)('0' + x % 10); x /= 10; } while (x); while (n) b[k++] = t[--n]; b[k++] = j ? '\n' : 'x'; }
      b[k] = 0; ser("tkboot: screen "); ser(b); }
    GopInfo *gi = gop->mode->info;
    /* 2. kernel file from our own partition */
    LoadedImage *li; Sfs *fs; File *root, *kf;
    if (CALL(BS_HANDLE_PROTO, STATUS (EFIAPI *)(HANDLE, const GUID *, void **))(img, &LIMG_G, (void **)&li)) halt("no loaded image");
    if (CALL(BS_HANDLE_PROTO, STATUS (EFIAPI *)(HANDLE, const GUID *, void **))(li->device, &SFS_G, (void **)&fs)) halt("no file system");
    if (fs->openvol(fs, &root)) halt("cannot open the boot partition");
    static const CHAR16 path[] = { '\\', 't', 'e', 'n', 'k', 'e', 't', 's', 'u', '\\', 'k', 'e', 'r', 'n', 'e', 'l', '.', 'e', 'l', 'f', 0 };
    if (root->open(root, &kf, path, 1, 0)) halt("\\tenketsu\\kernel.elf not found");
    u8 *elf = 0; UINTN cap = 96u << 20;
    if (CALL(BS_ALLOC_POOL, STATUS (EFIAPI *)(u32, UINTN, void **))(2, cap, (void **)&elf)) halt("out of memory");
    UINTN got = cap; if (kf->read(kf, &got, elf) || got < 64) halt("cannot read the kernel");
    kf->close(kf);
    say("kernel: "); hex(got); say(" bytes\n");
    /* 3. ELF64 segments */
    if (!(elf[0] == 0x7F && elf[1] == 'E' && elf[2] == 'L' && elf[3] == 'F' && elf[4] == 2)) halt("kernel is not a 64-bit ELF");
    u64 phoff = *(u64 *)(elf + 32); u16 phent = *(u16 *)(elf + 54), phnum = *(u16 *)(elf + 56);
    u64 hi = 0, lo = ~0ull;
    for (int i = 0; i < phnum; i++) {
        u8 *ph = elf + phoff + (u64)i * phent;
        if (*(u32 *)ph != 1) continue;
        u64 off = *(u64 *)(ph + 8), pa = *(u64 *)(ph + 24), fsz = *(u64 *)(ph + 32), msz = *(u64 *)(ph + 40);
        u64 a = pa & ~0xFFFull, pages = (pa + msz - a + 4095) / 4096;
        if (CALL(BS_ALLOC_PAGES, STATUS (EFIAPI *)(u32, u32, UINTN, u64 *))(2, 2, pages, &a))   /* claim it (AllocateAddress) */
            ser("tkboot: WARNING the kernel's memory was not free - the firmware may be using it\n");
        u8 *d = (u8 *)pa;
        for (u64 k = 0; k < fsz; k++) d[k] = elf[off + k];
        for (u64 k = fsz; k < msz; k++) d[k] = 0;
        if (pa + msz > hi) hi = pa + msz;
        if (pa < lo) lo = pa;
    }
    /* the 64-bit entry address sits right after the multiboot header: "TKBOOT64" + address */
    u64 entry = 0;
    for (u8 *p = (u8 *)lo; p < (u8 *)(lo + 0x2000); p += 4)
        if (p[0] == 'T' && p[1] == 'K' && p[2] == 'B' && p[3] == 'O' && p[4] == 'O' && p[5] == 'T' && p[6] == '6' && p[7] == '4') { entry = *(u64 *)(p + 8); break; }
    if (!entry) halt("kernel has no 64-bit entry");
    /* 4. memory size, framebuffer, leave UEFI, jump */
    bi.flags = 1 | (1u << 12); bi.mem_lower = 640;
    /* ACPI: on UEFI machines the RSDP is in the firmware's configuration table, not in the old BIOS area.
       Hand it over in config_table, with flag bit 31 meaning "this is the ACPI RSDP" (GRUB never sets it). */
    for (UINTN i = 0; i < ST->ncfg; i++) {
        u8 *e = (u8 *)ST->cfg + i * 24; GUID *g = (GUID *)e; u64 addr = *(u64 *)(e + 16);
        int acpi2 = g->a == 0x8868e871 && g->b == 0xe4f1 && g->c == 0x11d3, acpi1 = g->a == 0xeb9d2d30 && g->b == 0x2d88 && g->c == 0x11d3;
        if ((acpi2 || (acpi1 && !(bi.flags & (1u << 31)))) && addr && addr < 0x100000000ull) {
            bi.config_table = (u32)addr; bi.flags |= 1u << 31; ser("tkboot: found the ACPI tables\n");
        }
    }
    bi.fb_addr = gop->mode->fb; bi.fb_pitch = gi->stride * 4; bi.fb_width = gi->w; bi.fb_height = gi->h; bi.fb_bpp = 32; bi.fb_type = 1;
    say("screen "); hex(gi->w); say(" x "); hex(gi->h); say(" - starting Tenketsu\n"); ser("tkboot: jumping to the kernel\n");
    static u8 map[64 * 1024]; UINTN key = 0, dsz = 0; u32 dver;
    static struct __attribute__((packed)) { u32 size; u64 base, len; u32 type; } mbmap[256];
    for (int tries = 0; tries < 4; tries++) {
        UINTN msz = sizeof(map);
        if (CALL(BS_GET_MMAP, STATUS (EFIAPI *)(UINTN *, void *, UINTN *, UINTN *, u32 *))(&msz, map, &key, &dsz, &dver)) continue;
        u64 top = 0;
        for (UINTN o = 0; o + dsz <= msz; o += dsz) {
            MemDesc *m = (MemDesc *)(map + o);
            if (m->type >= 1 && m->type <= 7) { u64 e = m->phys + m->pages * 4096; if (e > top && e <= 0x100000000ull) top = e; }
        }
        bi.mem_upper = (u32)((top - 0x100000) / 1024);
        /* hand the kernel the memory map in multiboot form: 1 free, 2 reserved, 3 ACPI tables, 4 ACPI NVS.
           Boot-services and loader memory is free once we leave UEFI; runtime-services memory never is. */
        u32 n = 0;
        for (UINTN o = 0; o + dsz <= msz; o += dsz) {
            MemDesc *m = (MemDesc *)(map + o);
            u32 t = (m->type == 7 || (m->type >= 1 && m->type <= 4)) ? 1 : m->type == 9 ? 3 : m->type == 10 ? 4 : m->type == 8 ? 5 : 2;
            u64 b = m->phys, l = m->pages * 4096;
            if (n && mbmap[n - 1].type == t && mbmap[n - 1].base + mbmap[n - 1].len == b) mbmap[n - 1].len += l;
            else if (n < 256) { mbmap[n].size = 20; mbmap[n].base = b; mbmap[n].len = l; mbmap[n].type = t; n++; }
        }
        if ((u64)mbmap + n * sizeof(mbmap[0]) < 0x100000000ull) { bi.mmap_addr = (u32)(u64)mbmap; bi.mmap_length = n * (u32)sizeof(mbmap[0]); bi.flags |= 1u << 6; }
        if (CALL(BS_EXIT_BS, STATUS (EFIAPI *)(HANDLE, UINTN))(img, key) == 0) {
            ((void (__attribute__((sysv_abi)) *)(u32, BootInfo *))entry)(0x2BADB002, &bi);    /* never returns */
        }
    }
    halt("could not leave UEFI boot services");
    return 0;
}
