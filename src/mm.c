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
    if ((uint64_t)heap + sizeof(KBlk) + need > KHEAP_END) return 0;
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
static uint32_t pmm_used, pmm_total;
static void pmm_init(void) {
    uint32_t top = mem_total_kb * 1024; pmm_total = 0;
    for (uint32_t i = 0; i < PMM_FRAMES; i++) {
        uint32_t a = PMM_LO + i * 4096;
        if (a + 4096 <= top) { pmm_map[i / 8] &= (uint8_t)~(1 << (i % 8)); pmm_total++; } else pmm_map[i / 8] |= (uint8_t)(1 << (i % 8));
    }
    pmm_used = 0;
}
static uint32_t pmm_alloc(void) {                   /* returns a zeroed 4 KB physical frame, or 0 */
    for (uint32_t i = 0; i < PMM_FRAMES / 8; i++) {
        if (pmm_map[i] == 0xFF) continue;
        for (int k = 0; k < 8; k++) if (!(pmm_map[i] & (1 << k))) {
            pmm_map[i] |= (uint8_t)(1 << k); pmm_used++;
            uint32_t a = PMM_LO + (i * 8 + (uint32_t)k) * 4096; kh_zero((void *)((uint64_t)a + 0xFFFF800000000000ull), 4096); return a;
        }
    }
    return 0;
}
static void pmm_free(uint32_t a) {
    if (a < PMM_LO || a >= PMM_HI || (a & 0xFFF)) return;
    uint32_t i = (a - PMM_LO) / 4096;
    if (pmm_map[i / 8] & (1 << (i % 8))) { pmm_map[i / 8] &= (uint8_t)~(1 << (i % 8)); pmm_used--; }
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
