/*
 * Virtual memory: one private, protected address space per program - written from scratch.
 *
 * Layout every program sees (all addresses 32-bit, since programs run in 32-bit compatibility mode):
 *   0x00000000 - 0x07FFFFFF   kernel (identity mapped, KERNEL ONLY: a program touching it is stopped)
 *   0x08000000 - 0x3FFFFFFF   the program's own memory (4 KB pages backed by frames from the page allocator)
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
static VSpace vs;                                    /* one program at a time for now (multitasking comes next) */
static uint32_t vm_faults, vm_pages_peak;
static inline void write_cr3(uint64_t v) { __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory"); }
static inline uint64_t read_cr2(void) { uint64_t v; __asm__ volatile("mov %%cr2, %0" : "=r"(v)); return v; }
static uint32_t vm_frame(void) {
    if (vs.nframes >= VM_MAXF) return 0;
    uint32_t f = pmm_alloc(); if (f) vs.frames[vs.nframes++] = f;
    return f;
}
/* create an empty address space: kernel parts shared (kernel only), program window empty */
static int vm_new(void) {
    vs.nframes = 0; vs.nlazy = 0; vs.active = 0;
    uint32_t a = vm_frame(), b = vm_frame(), c = vm_frame();
    if (!a || !b || !c) return 0;
    vs.pml4 = a; vs.pdpt = b; vs.pd = c;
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
    uint64_t *P2 = P2V(vs.pd); uint32_t di = va >> 21;
    if (!(P2[di] & 1)) { uint32_t pt = vm_frame(); if (!pt) return 0; P2[di] = (uint64_t)pt | 7; }
    uint64_t *P1 = P2V(P2[di] & ~0xFFFull); uint32_t ti = (va >> 12) & 511;
    if (P1[ti] & 1) return 1;
    uint32_t f = vm_frame(); if (!f) return 0;
    P1[ti] = (uint64_t)f | 7;                                           /* present, writable, user */
    if ((uint32_t)vs.nframes > vm_pages_peak) vm_pages_peak = (uint32_t)vs.nframes;
    return 1;
}
static int vm_map_range(uint32_t lo, uint32_t hi) {
    for (uint32_t va = lo & ~0xFFFu; va < hi; va += 4096) if (!vm_map(va)) return 0;
    return 1;
}
static void vm_lazy(uint32_t lo, uint32_t hi) { if (vs.nlazy < 4) { vs.lazy_lo[vs.nlazy] = lo; vs.lazy_hi[vs.nlazy] = hi; vs.nlazy++; } }
static void vm_enter(void) { write_cr3(vs.pml4); vs.active = 1; }
static void vm_leave(void) {
    write_cr3((uint64_t)(uintptr_t)pml4); vs.active = 0;
    for (int i = 0; i < vs.nframes; i++) pmm_free(vs.frames[i]);       /* give every page back */
    vs.nframes = 0; vs.nlazy = 0;
}
/* page fault: if the address is in the program's heap/stack range, give it a page and carry on */
static int vm_fault(void) {
    if (!vs.active) return 0;
    uint64_t a = read_cr2();
    for (int i = 0; i < vs.nlazy; i++)
        if (a >= vs.lazy_lo[i] && a < vs.lazy_hi[i]) { vm_faults++; return vm_map((uint32_t)a & ~0xFFFu); }
    return 0;
}
