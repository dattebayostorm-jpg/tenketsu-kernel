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
static void vm_free(VSpace *s) { for (int i = 0; i < s->nframes; i++) pmm_free(s->frames[i]); s->nframes = 0; s->nlazy = 0; s->active = 0; }
static void vm_leave(void) { vm_kernel(); vm_free(vsp); }        /* abandon a space being built */
/* drop pages in [lo, hi). The frames stay on this program's list and are freed when it exits, so a later
   map of the same address gets a fresh page and nothing is freed twice. */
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
/* page fault: if the address is in the program's heap/stack range, give it a page and carry on */
static int vm_fault(void) {
    if (!vsp || !vsp->active) return 0;
    uint64_t a = read_cr2();
    for (int i = 0; i < vsp->nlazy; i++)
        if (a >= vsp->lazy_lo[i] && a < vsp->lazy_hi[i]) { vm_faults++; return vm_map((uint32_t)a & ~0xFFFu); }
    return 0;
}
