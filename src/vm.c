/*
 * Virtual memory: one private, protected address space per program - written from scratch.
 *
 * Layout every program sees (all addresses 32-bit, since programs run in 32-bit compatibility mode):
 *   0x00000000 - 0x07FFFFFF   kernel (identity mapped, KERNEL ONLY: a program touching it is stopped)
 *   0x08000000 - 0x3FFFFFFF   the program's own memory (4 KB pages backed by frames from the page allocator)
 *                            a dynamically linked program sits near 0x08048000; its interpreter (ld.so)
 *                            is loaded near 0x18000000, below the mmap area at 0x20000000
 *   0x40000000 - 0xFFFFFFFF   kernel identity map (framebuffer, devices) - KERNEL ONLY
 * The kernel also sees all physical memory at 0xFFFF800000000000 (P2V) to edit page tables.
 * Pages in "lazy" ranges (heap, stack) are only given memory when first touched (demand paging, via page faults).
 * fork shares a program's pages instead of copying them: both sides map the same frame read-only, and the first
 * write (a page fault whose error code says "write") gets its own copy. Page-table frames are never shared.
 */
#define VM_WIN_LO 0x08000000u
#define VM_WIN_HI 0x40000000u
#define P2V(p) ((uint64_t *)((uint64_t)(p) + 0xFFFF800000000000ull))
extern uint64_t pml4[], pdpt[], pds[];
#define VM_MAXF 49152                              /* frames one program may own (192 MB) */
typedef struct {
    uint64_t pml4, pdpt, pd;                         /* physical addresses of this program's top tables */
    uint32_t frames[VM_MAXF]; int nframes;
    uint32_t lazy_lo[4], lazy_hi[4]; int nlazy;
    int active;
} VSpace;
#define NTASK 16                                     /* the desktop + up to 15 programs (a shell pipeline needs several) */
static VSpace vspaces[NTASK];                        /* one address space per task slot */
static VSpace *vsp;                                  /* the address space being built or running (0 = kernel) */
static uint32_t vm_faults, vm_pages_peak;
static inline void write_cr3(uint64_t v) { __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory"); }
static inline uint64_t read_cr2(void) { uint64_t v; __asm__ volatile("mov %%cr2, %0" : "=r"(v)); return v; }
static uint32_t vm_frame(void) {
    if (vsp->nframes >= VM_MAXF) return 0;
    uint32_t f = pmm_alloc(); if (f) vsp->frames[vsp->nframes++] = f;
    return f;
}
/* create an empty address space: kernel parts shared (kernel only), program window empty */
static int vm_new(void) {
    vsp->nframes = 0; vsp->nlazy = 0; vsp->active = 0;
    uint32_t a = vm_frame(), b = vm_frame(), c = vm_frame();
    if (!a || !b || !c) return 0;
    vsp->pml4 = a; vsp->pdpt = b; vsp->pd = c;
    uint64_t *P4 = P2V(a), *P3 = P2V(b), *P2 = P2V(c);
    for (int i = 0; i < 512; i++) P4[i] = pml4[i];
    for (int i = 0; i < 512; i++) P3[i] = pdpt[i];
    for (int i = 0; i < 512; i++) P2[i] = pds[i] & ~4ull;              /* first GB: kernel-only 2 MB pages ... */
    for (uint32_t i = VM_WIN_LO >> 21; i < VM_WIN_HI >> 21; i++) P2[i] = 0;   /* ... except the program window: empty */
    P3[0] = c | 7; P4[0] = b | 7;
    return 1;
}
/* map one 4 KB page of the program window to a fresh zeroed frame */
static int vm_map(uint32_t va) {
    if (va < VM_WIN_LO || va >= VM_WIN_HI) return 0;
    uint64_t *P2 = P2V(vsp->pd); uint32_t di = va >> 21;
    if (!(P2[di] & 1)) { uint32_t pt = vm_frame(); if (!pt) return 0; P2[di] = (uint64_t)pt | 7; }
    uint64_t *P1 = P2V(P2[di] & ~0xFFFull); uint32_t ti = (va >> 12) & 511;
    if (P1[ti] & 1) return 1;
    uint32_t f = vm_frame(); if (!f) return 0;
    P1[ti] = (uint64_t)f | 7;                                           /* present, writable, user */
    if ((uint32_t)vsp->nframes > vm_pages_peak) vm_pages_peak = (uint32_t)vsp->nframes;
    return 1;
}
static int vm_map_range(uint32_t lo, uint32_t hi) {
    for (uint32_t va = lo & ~0xFFFu; va < hi; va += 4096) if (!vm_map(va)) return 0;
    return 1;
}
static void vm_lazy(uint32_t lo, uint32_t hi) { if (vsp->nlazy < 4) { vsp->lazy_lo[vsp->nlazy] = lo; vsp->lazy_hi[vsp->nlazy] = hi; vsp->nlazy++; } }
static void vm_enter(void) { write_cr3(vsp->pml4); vsp->active = 1; }
static void vm_kernel(void) { write_cr3((uint64_t)(uintptr_t)pml4); }
/* bit 9 of a page-table entry is free for the OS. Set: this read-only page is shared, copy it on a write. */
#define PTE_COW 0x200ull
static uint32_t vm_cow_shared, vm_cow_copies;          /* pages handed out shared at fork; pages actually copied later */
static inline void vm_invlpg(uint32_t va) { __asm__ volatile("invlpg (%0)" :: "r"((uintptr_t)va) : "memory"); }
static int vm_loaded(VSpace *s) {
    uint64_t cr3; __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    return s && (cr3 & ~0xFFFull) == (s->pml4 & ~0xFFFull);
}
static void vm_copy_frame(uint32_t dst, uint32_t src) {
    uint64_t *d = P2V(dst), *s = P2V(src);
    for (int i = 0; i < 512; i++) d[i] = s[i];
}
/* without this, the kernel (which runs as supervisor) would write straight through a read-only user page
   and both processes would see the change. WP makes that write fault, like a write from the program. */
static void vm_wp(void) {
    uint64_t cr0; __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 1ull << 16;
    __asm__ volatile("mov %0, %%cr0" :: "r"(cr0) : "memory");
}
static void vm_free(VSpace *s) {
    /* one reference each. A frame another process still uses stays allocated (pmm_free drops the count). */
    for (int i = 0; i < s->nframes; i++) pmm_free(s->frames[i]);
    s->nframes = 0; s->nlazy = 0; s->active = 0;
}
static void vm_leave(void) { vm_kernel(); vm_free(vsp); }        /* abandon a space being built */
/* make this one page private and writable in s. Already-private pages are left as they are. */
static int vm_break_cow(VSpace *s, uint32_t va) {
    va &= ~0xFFFu;
    if (!s || va < VM_WIN_LO || va >= VM_WIN_HI) return 0;
    uint64_t *P2 = P2V(s->pd); uint32_t di = va >> 21;
    if (!(P2[di] & 1)) return 0;
    uint64_t *P1 = P2V(P2[di] & ~0xFFFull); uint32_t ti = (va >> 12) & 511;
    uint64_t e = P1[ti];
    if (!(e & 1)) return 0;
    if (!(e & PTE_COW)) {
        if (e & 2) { if (vm_loaded(s)) vm_invlpg(va); return 1; }   /* already writable: just drop a stale TLB entry */
        return 0;
    }
    uint32_t old = (uint32_t)(e & ~0xFFFull);
    if (pmm_refs(old) <= 1) {                            /* nobody else has it: no copy, just allow the write */
        P1[ti] = (e | 2ull) & ~PTE_COW;
        if (vm_loaded(s)) vm_invlpg(va);
        return 1;
    }
    int idx = -1;
    for (int i = 0; i < s->nframes; i++) if (s->frames[i] == old) { idx = i; break; }
    if (idx < 0 && s->nframes >= VM_MAXF) return 0;
    uint32_t nf = pmm_alloc();
    if (!nf) return 0;
    vm_copy_frame(nf, old);
    if (idx >= 0) s->frames[idx] = nf; else s->frames[s->nframes++] = nf;
    pmm_free(old);                                       /* the other process keeps the original */
    P1[ti] = (uint64_t)nf | 7ull;                        /* present, writable, user */
    if (vm_loaded(s)) vm_invlpg(va);
    vm_cow_copies++;
    if ((uint32_t)s->nframes > vm_pages_peak) vm_pages_peak = (uint32_t)s->nframes;
    return 1;
}
/* child = vsp (just created by vm_new). Share every present page of src, read-only, and mark src the same way.
   Page-table frames are new for the child. Returns 0 if a table cannot be allocated (src may already be read-only;
   the caller frees the child, which drops those references back). */
static int vm_share_from(VSpace *src) {
    if (!src || src == vsp) return 0;
    uint64_t *SP2 = P2V(src->pd), *DP2 = P2V(vsp->pd);
    int flush = vm_loaded(src), changed = 0;
    for (uint32_t di = VM_WIN_LO >> 21; di < VM_WIN_HI >> 21; di++) {
        if (!(SP2[di] & 1)) continue;
        uint64_t *SP1 = P2V(SP2[di] & ~0xFFFull);
        for (uint32_t ti = 0; ti < 512; ti++) {
            uint64_t e = SP1[ti];
            if (!(e & 1)) continue;
            uint32_t frame = (uint32_t)(e & ~0xFFFull);
            if (!(DP2[di] & 1)) {
                uint32_t pt = vm_frame();                /* the child's own page table, never shared */
                if (!pt) goto fail;
                DP2[di] = (uint64_t)pt | 7ull;
            }
            uint64_t *DP1 = P2V(DP2[di] & ~0xFFFull);
            if (vsp->nframes >= VM_MAXF) goto fail;
            if ((e & 2) || (e & PTE_COW)) {
                if (!pmm_share(frame)) {                 /* count full: this one page is copied for real */
                    uint32_t nf = vm_frame();
                    if (!nf) goto fail;
                    vm_copy_frame(nf, frame);
                    DP1[ti] = (uint64_t)nf | 7ull;
                    continue;
                }
                vsp->frames[vsp->nframes++] = frame;
                SP1[ti] = (e & ~0xFFFull) | 5ull | PTE_COW;   /* present + user, not writable */
                DP1[ti] = (uint64_t)frame | 5ull | PTE_COW;
                changed = 1; vm_cow_shared++;
            } else {
                if (!pmm_share(frame)) goto fail;
                vsp->frames[vsp->nframes++] = frame;
                DP1[ti] = (uint64_t)frame | (e & 0xFFFull);   /* already read-only: share it that way */
                vm_cow_shared++;
            }
        }
    }
    for (int i = 0; i < src->nlazy; i++) { vsp->lazy_lo[i] = src->lazy_lo[i]; vsp->lazy_hi[i] = src->lazy_hi[i]; }
    vsp->nlazy = src->nlazy; vsp->active = 1;
    if ((uint32_t)vsp->nframes > vm_pages_peak) vm_pages_peak = (uint32_t)vsp->nframes;
    if (changed && flush) write_cr3(src->pml4);      /* drop writable copies of these pages from the TLB */
    return 1;
fail:
    if (changed && flush) write_cr3(src->pml4);
    return 0;
}
/* drop pages in [lo, hi). The frames stay on this program's list and are freed when it exits, so a later
   map of the same address gets a fresh page and nothing is freed twice. A shared copy-on-write frame keeps
   its reference here until exit, so the other process still sees the right count. */
static void vm_unmap(uint32_t lo, uint32_t hi) {
    if (!vsp) return;
    lo &= ~0xFFFu;
    for (uint32_t va = lo; va < hi && va >= lo; va += 4096) {
        if (va < VM_WIN_LO || va >= VM_WIN_HI) return;
        uint64_t *P2 = P2V(vsp->pd); uint32_t di = va >> 21;
        if (!(P2[di] & 1)) continue;
        uint64_t *P1 = P2V(P2[di] & ~0xFFFull);
        P1[(va >> 12) & 511] = 0;
    }
    if (vsp->active) write_cr3(vsp->pml4);
}
static int vm_shared_pages(const VSpace *s) {
    int n = 0; if (!s) return 0;
    for (int i = 0; i < s->nframes; i++) if (pmm_refs(s->frames[i]) > 1) n++;
    return n;
}
/* page fault. Not-present in the heap/stack: give a fresh page. Present + write (error bit 1): break copy-on-write. */
static int vm_in_fault;
static int vm_fault(uint64_t err) {
    if (!vsp || !vsp->active || vm_in_fault) return 0;
    vm_in_fault = 1;
    int ok = 0;
    uint64_t a = read_cr2();
    if (!(err & 1)) {
        for (int i = 0; i < vsp->nlazy; i++)
            if (a >= vsp->lazy_lo[i] && a < vsp->lazy_hi[i]) { vm_faults++; ok = vm_map((uint32_t)a & ~0xFFFu); break; }
    } else if ((err & 2) && a >= VM_WIN_LO && a < VM_WIN_HI) ok = vm_break_cow(vsp, (uint32_t)a);
    vm_in_fault = 0;
    return ok;
}
