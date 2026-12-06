/*
 * ACPI - written from scratch. ACPI is how a PC describes itself to the OS: which CPUs it has, how to
 * power off, how to restart. This first version:
 *  - finds the RSDP (from Tenketsu Boot on UEFI machines, or by scanning the BIOS area), then the RSDT/XSDT
 *  - lists every table the firmware provides (FACP, APIC, HPET, MCFG, ...)
 *  - FADT: the power-management ports, the reset register, the DSDT
 *  - real power off: finds the \_S5 sleep values in the DSDT bytecode and writes them to PM1 control
 *  - real restart: the ACPI reset register (falls back to the keyboard controller)
 *  - MADT: counts the CPU cores (needed later for using every core)
 * Battery %, lid and sleep need an AML bytecode interpreter - that is the next ACPI step, not done yet.
 */
static uint64_t acpi_rsdp_hint;                     /* set by kmain when Tenketsu Boot passed the RSDP */
static uint8_t acpi_apic_id[64]; static int acpi_napic;          /* enabled CPU cores (local APIC ids), for smp.c */
static int acpi_ok, acpi_rev, acpi_ncpu, acpi_nioapic, acpi_ntab, acpi_s5_ok;
static uint32_t acpi_pm1a, acpi_pm1b, acpi_smi; static uint8_t acpi_en;
static uint16_t acpi_slp_a, acpi_slp_b;
static int acpi_reset_ok; static uint8_t acpi_reset_space, acpi_reset_val; static uint64_t acpi_reset_addr;
static char acpi_oem[7], acpi_tabs[32][5];
static const uint8_t *acpi_dsdt; static uint32_t acpi_dsdt_len;

static int acpi_sum(const uint8_t *p, uint32_t n) { uint8_t s = 0; for (uint32_t i = 0; i < n; i++) s = (uint8_t)(s + p[i]); return s == 0; }
static uint64_t acpi_rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }
static const uint8_t *acpi_find_rsdp(void) {
    if (acpi_rsdp_hint && acpi_rsdp_hint < 0x100000000ull) {
        const uint8_t *p = (const uint8_t *)(uintptr_t)acpi_rsdp_hint;
        if (kstarts((const char *)p, "RSD PTR ") && acpi_sum(p, 20)) return p;
    }
    uint32_t ebda = (uint32_t)(*(volatile uint16_t *)0x40E) << 4;               /* first KB of the EBDA, then the BIOS ROM area */
    if (ebda >= 0x80000 && ebda < 0xA0000)
        for (uint32_t a = ebda; a < ebda + 1024; a += 16) if (kstarts((const char *)(uintptr_t)a, "RSD PTR ") && acpi_sum((const uint8_t *)(uintptr_t)a, 20)) return (const uint8_t *)(uintptr_t)a;
    for (uint32_t a = 0xE0000; a < 0x100000; a += 16)
        if (kstarts((const char *)(uintptr_t)a, "RSD PTR ") && acpi_sum((const uint8_t *)(uintptr_t)a, 20)) return (const uint8_t *)(uintptr_t)a;
    return 0;
}
/* \_S5 = the "soft off" sleep state: Name(_S5_, Package() { SLP_TYPa, SLP_TYPb, ... }) in AML bytecode */
static int acpi_aml_int(const uint8_t **p, uint16_t *v) {
    uint8_t op = **p;
    if (op == 0x0A) { *v = (*p)[1]; *p += 2; return 1; }                         /* BytePrefix n */
    if (op == 0x0B) { *v = (uint16_t)((*p)[1] | ((*p)[2] << 8)); *p += 3; return 1; }   /* WordPrefix n */
    if (op == 0x00 || op == 0x01) { *v = op; *p += 1; return 1; }                /* Zero / One */
    if (op == 0xFF) { *v = 0xFFFF; *p += 1; return 1; }                           /* Ones */
    return 0;
}
static void acpi_find_s5(void) {
    if (!acpi_dsdt || acpi_dsdt_len < 40) return;
    for (uint32_t i = 36; i + 8 < acpi_dsdt_len; i++) {
        const uint8_t *d = acpi_dsdt + i;
        if (!(d[0] == '_' && d[1] == 'S' && d[2] == '5' && d[3] == '_')) continue;
        if (!(d[-1] == 0x08 || (d[-2] == 0x08 && d[-1] == '\\'))) continue;        /* must be a NameOp */
        if (d[4] != 0x12) continue;                                              /* PackageOp */
        const uint8_t *p = d + 5; p += ((*p & 0xC0) >> 6) + 1; p++;               /* skip PkgLength + NumElements */
        uint16_t a, b;
        if (!acpi_aml_int(&p, &a) || !acpi_aml_int(&p, &b)) return;
        acpi_slp_a = a; acpi_slp_b = b; acpi_s5_ok = 1; return;
    }
}
static void acpi_table(const uint8_t *t) {
    if (!t || !acpi_sum(t, rd32(t + 4))) return;
    if (acpi_ntab < 32) { for (int i = 0; i < 4; i++) acpi_tabs[acpi_ntab][i] = (char)t[i]; acpi_tabs[acpi_ntab][4] = 0; acpi_ntab++; }
    uint32_t len = rd32(t + 4);
    if (kstarts((const char *)t, "FACP")) {
        acpi_smi = rd32(t + 48); acpi_en = t[52]; acpi_pm1a = rd32(t + 64); acpi_pm1b = rd32(t + 68);
        uint64_t dsdt = rd32(t + 40); if (len >= 148 && acpi_rd64(t + 140)) dsdt = acpi_rd64(t + 140);
        if (dsdt && dsdt < 0x100000000ull) { acpi_dsdt = (const uint8_t *)(uintptr_t)dsdt; acpi_dsdt_len = rd32(acpi_dsdt + 4); }
        if (len >= 129 && (rd32(t + 112) & (1u << 10))) {                         /* reset register supported */
            acpi_reset_space = t[116]; acpi_reset_addr = acpi_rd64(t + 120); acpi_reset_val = t[128]; acpi_reset_ok = 1;
        }
    } else if (kstarts((const char *)t, "APIC")) {
        for (uint32_t o = 44; o + 2 <= len;) {
            uint8_t ty = t[o], el = t[o + 1]; if (el < 2) break;
            if (ty == 0 && (rd32(t + o + 4) & 3)) acpi_ncpu++;                    /* local APIC: enabled or can be */
            if (ty == 0 && (rd32(t + o + 4) & 1) && acpi_napic < 64) acpi_apic_id[acpi_napic++] = t[o + 3];
            if (ty == 9 && (rd32(t + o + 8) & 3)) acpi_ncpu++;                    /* x2APIC */
            if (ty == 1) acpi_nioapic++;
            o += el;
        }
    }
}
static void acpi_init(void) {
    const uint8_t *r = acpi_find_rsdp();
    if (!r) { dbg("acpi: no RSDP found\n"); return; }
    for (int i = 0; i < 6; i++) acpi_oem[i] = (char)r[9 + i];
    acpi_oem[6] = 0; for (int i = 5; i >= 0 && acpi_oem[i] == ' '; i--) acpi_oem[i] = 0;
    acpi_rev = r[15];
    uint64_t xsdt = (acpi_rev >= 2) ? acpi_rd64(r + 24) : 0, rsdt = rd32(r + 16);
    if (xsdt && xsdt < 0x100000000ull) {
        const uint8_t *x = (const uint8_t *)(uintptr_t)xsdt; uint32_t n = (rd32(x + 4) - 36) / 8;
        for (uint32_t i = 0; i < n && i < 64; i++) { uint64_t a = acpi_rd64(x + 36 + i * 8); if (a < 0x100000000ull) acpi_table((const uint8_t *)(uintptr_t)a); }
    } else if (rsdt) {
        const uint8_t *x = (const uint8_t *)(uintptr_t)rsdt; uint32_t n = (rd32(x + 4) - 36) / 4;
        for (uint32_t i = 0; i < n && i < 64; i++) acpi_table((const uint8_t *)(uintptr_t)rd32(x + 36 + i * 4));
    }
    if (acpi_dsdt && acpi_sum(acpi_dsdt, acpi_dsdt_len)) { acpi_table(acpi_dsdt); acpi_find_s5(); }
    acpi_ok = 1;
    dbg("acpi: RSDP found, OEM "); dbg(acpi_oem); dbgn(" revision ", (uint32_t)acpi_rev);
    dbg("acpi: tables"); for (int i = 0; i < acpi_ntab; i++) { dbg(" "); dbg(acpi_tabs[i]); } dbg("\n");
    dbgn("acpi: CPU cores ", (uint32_t)acpi_ncpu);
    dbgn("acpi: PM1a control port ", acpi_pm1a);
    dbgn(acpi_s5_ok ? "acpi: power-off values found, SLP_TYPa " : "acpi: no power-off values ", acpi_slp_a);
    dbgn("acpi: reset register ", (uint32_t)acpi_reset_ok);
}
/* returns only if power off did not work */
static void acpi_poweroff(void) {
    if (!acpi_ok || !acpi_s5_ok || !acpi_pm1a) return;
    dbg("acpi: powering off\n");
    if (acpi_smi && acpi_en && !(inw((uint16_t)acpi_pm1a) & 1)) {              /* switch the chipset into ACPI mode first */
        outb((uint16_t)acpi_smi, acpi_en);
        for (uint32_t t0 = ticks; !(inw((uint16_t)acpi_pm1a) & 1) && ticks - t0 < 300;) __asm__ volatile("pause");
    }
    outw((uint16_t)acpi_pm1a, (uint16_t)((acpi_slp_a << 10) | (1u << 13)));     /* SLP_TYP + SLP_EN */
    if (acpi_pm1b) outw((uint16_t)acpi_pm1b, (uint16_t)((acpi_slp_b << 10) | (1u << 13)));
    for (uint32_t t0 = ticks; ticks - t0 < 100;) __asm__ volatile("pause");
}
static void acpi_reset(void) {
    if (!acpi_reset_ok) return;
    dbg("acpi: restarting through the reset register\n");
    if (acpi_reset_space == 1) outb((uint16_t)acpi_reset_addr, acpi_reset_val);                       /* I/O port */
    else if (acpi_reset_space == 0 && acpi_reset_addr < 0x100000000ull) *(volatile uint8_t *)(uintptr_t)acpi_reset_addr = acpi_reset_val;   /* memory */
    for (uint32_t t0 = ticks; ticks - t0 < 50;) __asm__ volatile("pause");
}
static int acpi_cmd(char *line) {
    if (!kstreq(line, "acpi") && !kstreq(line, "poweroff") && !kstreq(line, "battery")) return 0;
    if (kstreq(line, "battery")) { puts("  battery: not yet - reading it needs an ACPI bytecode (AML) interpreter, the next ACPI step"); putc(10); return 1; }
    if (kstreq(line, "poweroff")) {
        puts("  powering off..."); putc(10); sleep_ms(300);
        acpi_poweroff(); outw(0x604, 0x2000);                                  /* fallback: QEMU */
        puts("  power off did not work on this machine"); putc(10); return 1;
    }
    if (!acpi_ok) { puts("  no ACPI tables found"); putc(10); return 1; }
    puts("  ACPI from \""); puts(acpi_oem); puts("\", revision "); putu((uint32_t)acpi_rev); putc(10);
    puts("  tables:"); for (int i = 0; i < acpi_ntab; i++) { puts(" "); puts(acpi_tabs[i]); } putc(10);
    puts("  CPU cores: "); putu((uint32_t)acpi_ncpu); puts("   I/O APICs: "); putu((uint32_t)acpi_nioapic); putc(10);
    puts("  power off: "); puts(acpi_s5_ok ? "ready (ACPI S5)" : "not found"); puts("   restart: "); puts(acpi_reset_ok ? "ACPI reset register" : "keyboard controller"); putc(10);
    puts("  battery, lid, sleep: next step (needs an AML interpreter)"); putc(10);
    dbg("acpi: command shown\n");
    return 1;
}
