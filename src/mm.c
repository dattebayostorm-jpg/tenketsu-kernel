/*
 * Memory manager - written from scratch.
 *  1. Kernel heap: kmalloc / kfree with a first-fit free list. Freed blocks are reused and neighbours merge, so
 *     memory is no longer lost forever (the old allocator could only grow). Every block is zeroed when handed out.
 *     `heap` stays the high-water mark (other code shows it as "memory used").
 *  2. Physical page allocator: a bitmap of 4 KB frames for page tables and (soon) per-program memory.
 *     It owns all RAM above the kernel heap; programs' pages (vm.c) come from here.
 */
#define KHEAP_MAGIC 0x4B484550u
#define KHEAP_END   0x08000000u                 /* kernel heap may grow up to 128 MB (user programs start there) */
static uint32_t kheap_end = KHEAP_END;          /* lowered by mm_limit_heap() if the firmware reserved RAM below 128 MB */
typedef struct KBlk { uint64_t size; struct KBlk *next; uint32_t free, magic; uint64_t pad; } KBlk;   /* 32 bytes */
static KBlk *kh_first, *kh_last;
static uint32_t kh_live, kh_freed_total;
static void kh_zero(void *p, uint64_t n) { uint64_t *q = p; for (uint64_t i = 0; i < n / 8; i++) q[i] = 0; }
static void *kmalloc(uint32_t n) {
    uint64_t need = ((uint64_t)n + 31) & ~31ull;
    if (!need) need = 32;
    for (KBlk *b = kh_first; b; b = b->next) {
        if (!b->free || b->size < need) continue;
        if (b->size >= need + sizeof(KBlk) + 64) {      /* split: keep the tail as a free block */
            KBlk *t = (KBlk *)((uint8_t *)(b + 1) + need);
            t->size = b->size - need - sizeof(KBlk); t->next = b->next; t->free = 1; t->magic = KHEAP_MAGIC;
            if (kh_last == b) kh_last = t;
            b->next = t; b->size = need;
        }
        b->free = 0; kh_live++; kh_zero(b + 1, b->size); return b + 1;
    }
    heap = (heap + 31) & ~31u;
    if ((uint64_t)heap + sizeof(KBlk) + need > kheap_end) return 0;
    KBlk *b = (KBlk *)(uintptr_t)heap;
    b->size = need; b->next = 0; b->free = 0; b->magic = KHEAP_MAGIC;
    if (kh_last) kh_last->next = b; else kh_first = b;
    kh_last = b; heap += (uint32_t)(sizeof(KBlk) + need); kh_live++;
    kh_zero(b + 1, need);
    return b + 1;
}
static void kfree(void *p) {
    if (!p) return;
    KBlk *b = (KBlk *)p - 1;
    if (b->magic != KHEAP_MAGIC || b->free) return;  /* not ours, or freed twice: ignore safely */
    b->free = 1; kh_live--; kh_freed_total++;
    for (KBlk *x = kh_first; x && x->next;) {       /* merge free neighbours */
        if (x->free && x->next->free && (uint8_t *)(x + 1) + x->size == (uint8_t *)x->next) {
            KBlk *n = x->next; x->size += sizeof(KBlk) + n->size; x->next = n->next; if (kh_last == n) kh_last = x;
        } else x = x->next;
    }
    if (kh_last && kh_last->free) {                  /* give the top block back to the heap */
        KBlk *prev = 0; for (KBlk *x = kh_first; x && x != kh_last; x = x->next) prev = x;
        heap = (uint32_t)(uintptr_t)kh_last;
        if (prev) prev->next = 0; else kh_first = 0;
        kh_last = prev;
    }
}
static uint32_t kheap_free_bytes(void) { uint32_t f = 0; for (KBlk *b = kh_first; b; b = b->next) if (b->free) f += (uint32_t)b->size; return f; }

/* ---------------------------------------------------------------- physical frames (4 KB) */
#define PMM_LO KHEAP_END
#define PMM_HI 0xFFFFF000u                      /* everything above the kernel heap, up to 4 GB */
#define PMM_FRAMES ((PMM_HI - PMM_LO) / 4096)
static uint8_t pmm_map[PMM_FRAMES / 8];
static uint8_t pmm_ref[PMM_FRAMES];          /* how many address spaces use this frame (0 = free). Page tables stay at 1. */
static uint32_t pmm_used, pmm_total, pmm_shared_now;   /* pmm_shared_now: frames whose count is above 1 right now */
/* ---------------------------------------------------------------- firmware memory map
 * GRUB and Tenketsu Boot both hand over the multiboot memory map: which RAM is free, and which the firmware keeps
 * (ACPI tables, UEFI runtime code, device memory). On a VM all low RAM is free, but on real laptops the firmware
 * often keeps pieces, and writing over them crashes the machine or corrupts the firmware. So the kernel heap and
 * the page allocator only ever use RAM the map calls "available". With no map, the old guess is kept. */
typedef struct { uint64_t base, len; uint32_t type; } MemRgn;
#define MM_MAXR 128
static MemRgn mm_rgn[MM_MAXR];
static int mm_nrgn, mm_kernel_ok = 1, mm_heap_cut;
static uint32_t mm_usable_kb;
static void mm_read_map(uint32_t addr, uint32_t length) {
    mm_nrgn = 0; mm_usable_kb = 0;
    for (uint32_t o = 0; o + 24 <= length && mm_nrgn < MM_MAXR;) {
        uint8_t *e = (uint8_t *)(uintptr_t)(addr + o); uint32_t sz = *(uint32_t *)e;
        if (sz < 20) break;
        MemRgn r; r.base = *(uint64_t *)(e + 4); r.len = *(uint64_t *)(e + 12); r.type = *(uint32_t *)(e + 20);
        o += sz + 4;
        if (!r.len) continue;
        if (r.type == 1) mm_usable_kb += (uint32_t)(r.len / 1024);
        mm_rgn[mm_nrgn++] = r;
    }
}
static int mm_range_ok(uint64_t a, uint64_t b) {     /* [a,b) is fully inside available RAM and touches nothing reserved */
    if (!mm_nrgn) return 1;
    int in = 0;
    for (int i = 0; i < mm_nrgn; i++) {
        uint64_t s = mm_rgn[i].base, e = s + mm_rgn[i].len;
        if (mm_rgn[i].type == 1) { if (s <= a && b <= e) in = 1; }
        else if (s < b && a < e) return 0;
    }
    return in;
}
static void mm_limit_heap(void) {                   /* the heap grows up from heap_start: stop at the first reserved byte */
    if (!mm_nrgn) return;
    mm_kernel_ok = mm_range_ok((uint32_t)(uintptr_t)kernel_start, heap_start);
    uint32_t a = heap_start;
    while (a < KHEAP_END && mm_range_ok(a, (uint64_t)a + 4096)) a += 4096;
    if (a == heap_start) return;                     /* map makes no sense here: keep the old limit rather than no heap */
    if (a < KHEAP_END) { kheap_end = a; mm_heap_cut = 1; }
}
static void pmm_init(void) {
    uint32_t top = mem_total_kb * 1024; pmm_total = 0;
    if (mm_nrgn) {
        for (uint32_t i = 0; i < PMM_FRAMES / 8; i++) pmm_map[i] = 0xFF;
        for (int r = 0; r < mm_nrgn; r++) {         /* free every whole frame inside an available region ... */
            if (mm_rgn[r].type != 1) continue;
            uint64_t s = (mm_rgn[r].base + 4095) & ~4095ull, e = (mm_rgn[r].base + mm_rgn[r].len) & ~4095ull;
            if (s < PMM_LO) s = PMM_LO;
            if (e > PMM_HI) e = PMM_HI;
            for (uint64_t a = s; a < e; a += 4096) { uint32_t i = (uint32_t)((a - PMM_LO) / 4096); pmm_map[i / 8] &= (uint8_t)~(1 << (i % 8)); }
        }
        for (int r = 0; r < mm_nrgn; r++) {         /* ... then take back anything a reserved region overlaps */
            if (mm_rgn[r].type == 1) continue;
            uint64_t s = mm_rgn[r].base & ~4095ull, e = mm_rgn[r].base + mm_rgn[r].len;
            if (s < PMM_LO) s = PMM_LO;
            if (e > PMM_HI) e = PMM_HI;
            for (uint64_t a = s; a < e; a += 4096) { uint32_t i = (uint32_t)((a - PMM_LO) / 4096); pmm_map[i / 8] |= (uint8_t)(1 << (i % 8)); }
        }
        for (uint32_t i = 0; i < PMM_FRAMES; i++) if (!(pmm_map[i / 8] & (1 << (i % 8)))) pmm_total++;
        pmm_used = 0;
        return;
    }
    for (uint32_t i = 0; i < PMM_FRAMES; i++) {
        uint32_t a = PMM_LO + i * 4096;
        if (a + 4096 <= top) { pmm_map[i / 8] &= (uint8_t)~(1 << (i % 8)); pmm_total++; } else pmm_map[i / 8] |= (uint8_t)(1 << (i % 8));
    }
    pmm_used = 0;
}
static const char *mm_type_name(uint32_t t) {
    return t == 1 ? "free RAM" : t == 3 ? "ACPI tables" : t == 4 ? "ACPI saved state (NVS)" : t == 5 ? "bad RAM" : "reserved by firmware";
}
static void mm_put64(uint64_t v) { if (v >> 32) { puthex((uint32_t)(v >> 32)); puts("_"); } puthex((uint32_t)v); }
static int mm_cmd(char *line) {
    if (!kstreq(line, "memmap") && !kstreq(line, "memory map")) return 0;
    if (!mm_nrgn) { puts("  the boot loader gave no memory map - using the old size guess"); putc(10); return 1; }
    puts("  memory map from the firmware ("); putu((uint32_t)mm_nrgn); puts(" regions):"); putc(10);
    for (int i = 0; i < mm_nrgn; i++) {
        puts("    "); mm_put64(mm_rgn[i].base); puts("  ");
        uint64_t kb = mm_rgn[i].len / 1024; if (kb >= 4096) { putu((uint32_t)(kb / 1024)); puts(" MB  "); } else { putu((uint32_t)kb); puts(" KB  "); }
        puts(mm_type_name(mm_rgn[i].type)); putc(10);
    }
    puts("  free RAM: "); putu(mm_usable_kb / 1024); puts(" MB.  kernel heap: up to "); putu(kheap_end >> 20); puts(" MB");
    puts(mm_heap_cut ? " (cut short by a reserved region)" : ""); putc(10);
    puts("  page frames for programs: "); putu(pmm_total - pmm_used); puts(" free of "); putu(pmm_total); putc(10);
    puts(mm_kernel_ok ? "  the kernel sits in free RAM - good" : "  WARNING: the kernel overlaps memory the firmware reserved"); putc(10);
    return 1;
}
static uint32_t pmm_alloc(void) {                   /* returns a zeroed 4 KB physical frame, or 0. The caller owns the one reference. */
    for (uint32_t i = 0; i < PMM_FRAMES / 8; i++) {
        if (pmm_map[i] == 0xFF) continue;
        for (int k = 0; k < 8; k++) if (!(pmm_map[i] & (1 << k))) {
            uint32_t fi = i * 8 + (uint32_t)k;
            pmm_map[i] |= (uint8_t)(1 << k); pmm_used++; pmm_ref[fi] = 1;
            uint32_t a = PMM_LO + fi * 4096; kh_zero((void *)((uint64_t)a + 0xFFFF800000000000ull), 4096); return a;
        }
    }
    return 0;
}
/* one more address space is using this frame (copy-on-write fork). 0 if it cannot be shared. */
static int pmm_share(uint32_t a) {
    if (a < PMM_LO || a >= PMM_HI || (a & 0xFFF)) return 0;
    uint32_t i = (a - PMM_LO) / 4096;
    if (!pmm_ref[i] || pmm_ref[i] == 255) return 0;
    if (pmm_ref[i] == 1) pmm_shared_now++;
    pmm_ref[i]++;
    return 1;
}
static int pmm_refs(uint32_t a) {
    if (a < PMM_LO || a >= PMM_HI || (a & 0xFFF)) return 0;
    return (int)pmm_ref[(a - PMM_LO) / 4096];
}
/* drop one reference. The frame goes back to the free list only when nothing points at it. */
static void pmm_free(uint32_t a) {
    if (a < PMM_LO || a >= PMM_HI || (a & 0xFFF)) return;
    uint32_t i = (a - PMM_LO) / 4096;
    if (pmm_ref[i] > 1) {
        pmm_ref[i]--;
        if (pmm_ref[i] == 1) pmm_shared_now--;
        return;
    }
    pmm_ref[i] = 0;
    if (pmm_map[i / 8] & (1 << (i % 8))) { pmm_map[i / 8] &= (uint8_t)~(1 << (i % 8)); if (pmm_used) pmm_used--; }
}
/* boot-time self-test: allocate, free, reuse - logged to the serial port */
static int mm_selftest(void) {
    void *a = kmalloc(1000), *b = kmalloc(5000), *c = kmalloc(200);
    if (!a || !b || !c) return 0;
    kfree(b); void *d = kmalloc(4000);              /* must reuse b's space */
    int ok = d == b;
    kfree(a); kfree(c); kfree(d);
    uint32_t f1 = pmm_alloc(), f2 = pmm_alloc(); pmm_free(f1); uint32_t f3 = pmm_alloc();
    ok = ok && f1 && f2 && f3 == f1;
    pmm_free(f2); pmm_free(f3);
    return ok;
}
