/*
 * Other CPU cores (SMP) - written from scratch. Step 1: wake every core and prove it runs our code.
 *  - the core list comes from ACPI's MADT (acpi.c); the local APIC is found through MSR 0x1B
 *  - the start-up code (boot.s, ap_tramp_*) is copied to a free page below 1 MB
 *  - each core gets INIT, then two STARTUP signals; it climbs from 16-bit real mode to 64-bit mode, uses the
 *    kernel's page tables and its own stack, checks in here, then rests (hlt) until it is given work
 * The scheduler still runs everything on the first core. Spreading programs over the cores is the next step.
 */
extern const uint8_t ap_tramp_start[], ap_tramp_end[];
extern char ap_cr3_off[], ap_stack_off[], ap_entry_off[];
#define AP_BASE 0x8000u
static volatile uint32_t *lapic; static int smp_bsp_id = -1, smp_tried;
static volatile int smp_online = 1;                                   /* the boot core counts as online */
static volatile int smp_ids[64]; static volatile uint64_t smp_beats[64];
static volatile int smp_checked_in;
static inline uint64_t rdmsr(uint32_t m) { uint32_t lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return ((uint64_t)hi << 32) | lo; }
static uint32_t la_r(int reg) { return lapic[reg / 4]; }
static void la_w(int reg, uint32_t v) { lapic[reg / 4] = v; (void)lapic[0x20 / 4]; }
static void la_wait_icr(void) { for (uint32_t t0 = ticks; (la_r(0x300) & (1u << 12)) && ticks - t0 < 10;) __asm__ volatile("pause"); }
/* each woken core arrives here, in 64-bit mode, interrupts off */
static void ap_main(void) {
    vm_wp();                                                          /* same write-protect rule as the boot core */
    int id = (int)(lapic[0x20 / 4] >> 24);
    int n = __atomic_add_fetch(&smp_online, 1, __ATOMIC_SEQ_CST);
    if (n - 1 < 64) smp_ids[n - 1] = id;
    smp_checked_in = 1;
    for (;;) {                                                          /* rest; a tiny heartbeat proves it stays alive */
        if (n - 1 < 64) smp_beats[n - 1]++;
        for (volatile int k = 0; k < 2000000; k++) __asm__ volatile("pause");
    }
}
static void smp_init(void) {
    smp_tried = 1;
    if (acpi_napic < 2) { dbg("smp: one CPU core\n"); return; }
    uint64_t base = rdmsr(0x1B);
    if (!(base & (1u << 11))) { dbg("smp: local APIC is off\n"); return; }
    lapic = (volatile uint32_t *)(uintptr_t)(base & 0xFFFFF000u);
    la_w(0xF0, la_r(0xF0) | 0x100);                                     /* software-enable the boot core's APIC */
    smp_bsp_id = (int)(la_r(0x20) >> 24); smp_ids[0] = smp_bsp_id;
    if (!mm_range_ok(AP_BASE, AP_BASE + 4096)) { dbg("smp: start-up page 0x8000 is not free RAM - not waking cores\n"); return; }
    uint32_t sz = (uint32_t)(ap_tramp_end - ap_tramp_start);
    if (sz > 4096) { dbg("smp: start-up code too big\n"); return; }
    uint8_t *page = (uint8_t *)(uintptr_t)AP_BASE;
    for (uint32_t i = 0; i < sz; i++) page[i] = ap_tramp_start[i];
    uint64_t cr3; __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    *(volatile uint64_t *)(page + (uintptr_t)ap_cr3_off) = cr3;
    *(volatile uint64_t *)(page + (uintptr_t)ap_entry_off) = (uint64_t)(uintptr_t)ap_main;
    int woke = 0;
    for (int c = 0; c < acpi_napic; c++) {
        int id = acpi_apic_id[c];
        if (id == smp_bsp_id) continue;
        uint8_t *stk = kmalloc(16384); if (!stk) break;
        *(volatile uint64_t *)(page + (uintptr_t)ap_stack_off) = ((uint64_t)(uintptr_t)stk + 16384) & ~15ull;
        smp_checked_in = 0;
        __asm__ volatile("" ::: "memory");
        la_w(0x310, (uint32_t)id << 24); la_w(0x300, 0x4500); la_wait_icr();          /* INIT */
        sleep_ms(10);
        for (int k = 0; k < 2 && !smp_checked_in; k++) {                              /* STARTUP twice, vector = page number */
            la_w(0x310, (uint32_t)id << 24); la_w(0x300, 0x4600 | (AP_BASE >> 12)); la_wait_icr();
            for (uint32_t t0 = ticks; !smp_checked_in && ticks - t0 < 2;) __asm__ volatile("pause");
        }
        for (uint32_t t0 = ticks; !smp_checked_in && ticks - t0 < 20;) __asm__ volatile("pause");
        if (smp_checked_in) woke++; else { dbgn("smp: core did not answer, APIC id ", (uint32_t)id); kfree(stk); }
    }
    dbgn("smp: CPU cores online ", (uint32_t)smp_online); dbgn("smp: CPU cores in ACPI ", (uint32_t)acpi_napic);
    (void)woke;
}
static int smp_cmd(char *line) {
    if (!kstreq(line, "cpus") && !kstreq(line, "cores")) return 0;
    if (!smp_tried || acpi_napic < 2) { puts("  1 CPU core"); putc(10); return 1; }
    puts("  CPU cores online: "); putu((uint32_t)smp_online); puts(" of "); putu((uint32_t)acpi_napic); putc(10);
    for (int i = 0; i < smp_online && i < 64; i++) {
        puts("    core "); putu((uint32_t)i); puts("  APIC id "); putu((uint32_t)smp_ids[i]);
        if (i == 0) puts("  (runs Tenketsu)"); else { puts("  awake, resting - heartbeat "); putu((uint32_t)smp_beats[i]); }
        putc(10);
    }
    puts("  programs still run on core 0; sharing work across cores is the next step"); putc(10);
    dbgn("smp: cpus command, online ", (uint32_t)smp_online);
    return 1;
}
