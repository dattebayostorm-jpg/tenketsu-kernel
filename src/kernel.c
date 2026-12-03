/*
 * Tenketsu OS 0.2 - written from scratch by Tenketsu Systems.
 * No Linux, no libc: just us and the hardware.
 *
 *   - CPU setup:   our own GDT (memory segments) and IDT (interrupt table), PIC remapped, exceptions caught
 *   - timer:       PIT at 100 Hz -> uptime, animation, games
 *   - keyboard:    PS/2 driver (scancode set 1, shift, caps lock, arrow keys)
 *   - mouse:       PS/2 mouse driver (IRQ 12, 3-byte packets)
 *   - clock:       CMOS real-time clock
 *   - graphics:    1024x768 32-bit framebuffer, double buffering, our own drawing + text renderer
 *   - desktop:     window manager (drag, focus, close), taskbar, start menu, desktop icons
 *   - apps:        Terminal (tsh shell), Paint, Snake, System monitor, About
 *   - text mode:   if no graphics mode is available we fall back to the VGA text shell
 */
#include <stdint.h>
#include <stddef.h>
#include "font.h"

/* ------------------------------------------------------------------ low-level port I/O */
static inline void outb(uint16_t p, uint8_t v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t r; __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void io_wait(void) { outb(0x80, 0); }

/* ------------------------------------------------------------------ small string helpers (no libc) */
static size_t kstrlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static int kstreq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int kstarts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
static void kmemcpy(void *d, const void *s, uint32_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; }

/* ------------------------------------------------------------------ text output (VGA text screen, or the Terminal window) */
#define VGA_W 80
#define VGA_H 25
static volatile uint16_t *const VGA = (uint16_t *)0xB8000;
static int cur_x, cur_y;
static uint8_t color = 0x0F;
enum { BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LGREY, DGREY, LBLUE, LGREEN, LCYAN, LRED, LMAGENTA, YELLOW, WHITE };
static void set_color(uint8_t fg, uint8_t bg) { color = (uint8_t)(fg | (bg << 4)); }
static void move_cursor(void) {
    uint16_t pos = (uint16_t)(cur_y * VGA_W + cur_x);
    outb(0x3D4, 14); outb(0x3D5, (uint8_t)(pos >> 8));
    outb(0x3D4, 15); outb(0x3D5, (uint8_t)pos);
}
static void vga_clear(void) {
    for (int i = 0; i < VGA_W * VGA_H; i++) VGA[i] = (uint16_t)(' ' | (color << 8));
    cur_x = cur_y = 0; move_cursor();
}
static void vga_scroll(void) {
    for (int i = 0; i < VGA_W * (VGA_H - 1); i++) VGA[i] = VGA[i + VGA_W];
    for (int i = VGA_W * (VGA_H - 1); i < VGA_W * VGA_H; i++) VGA[i] = (uint16_t)(' ' | (color << 8));
    cur_y = VGA_H - 1;
}
static void vga_putc(char c) {
    if (c == '\n') { cur_x = 0; cur_y++; }
    else if (c == '\b') { if (cur_x > 0) { cur_x--; VGA[cur_y * VGA_W + cur_x] = (uint16_t)(' ' | (color << 8)); } }
    else { VGA[cur_y * VGA_W + cur_x] = (uint16_t)((uint8_t)c | (color << 8)); if (++cur_x >= VGA_W) { cur_x = 0; cur_y++; } }
    if (cur_y >= VGA_H) vga_scroll();
    move_cursor();
}
static void (*outc)(char) = vga_putc;     /* where text goes: the VGA screen or the Terminal window */
static void (*clearfn)(void) = vga_clear;
static int out_width = VGA_W;
static void putc(char c) { outc(c); }
static void clear(void) { clearfn(); }
static void puts(const char *s) { while (*s) putc(*s++); }
static void putu(uint32_t n) { char b[12]; int i = 0; if (!n) { putc('0'); return; } while (n) { b[i++] = (char)('0' + n % 10); n /= 10; } while (i) putc(b[--i]); }
static void puti(int32_t n) { if (n < 0) { putc('-'); putu((uint32_t)(-n)); } else putu((uint32_t)n); }
static void puthex(uint32_t n) { const char *h = "0123456789ABCDEF"; puts("0x"); for (int i = 28; i >= 0; i -= 4) putc(h[(n >> i) & 15]); }
static void put2(uint32_t n) { putc((char)('0' + n / 10 % 10)); putc((char)('0' + n % 10)); }
static void center(const char *s, uint8_t fg) { uint8_t old = color; set_color(fg, BLACK); int pad = (out_width - (int)kstrlen(s)) / 2; while (pad-- > 0) putc(' '); puts(s); putc('\n'); color = old; }

/* ------------------------------------------------------------------ GDT: flat 4 GB code + data segments */
struct gdt_entry { uint16_t lim; uint16_t base_lo; uint8_t base_mid; uint8_t access; uint8_t gran; uint8_t base_hi; } __attribute__((packed));
struct gdt_ptr { uint16_t limit; uint32_t base; } __attribute__((packed));
static struct gdt_entry gdt[3];
static struct gdt_ptr gp;
extern void gdt_flush(uint32_t);
static void gdt_set(int i, uint32_t base, uint32_t lim, uint8_t access, uint8_t gran) {
    gdt[i].base_lo = base & 0xFFFF; gdt[i].base_mid = (base >> 16) & 0xFF; gdt[i].base_hi = (base >> 24) & 0xFF;
    gdt[i].lim = lim & 0xFFFF; gdt[i].gran = (uint8_t)(((lim >> 16) & 0x0F) | (gran & 0xF0)); gdt[i].access = access;
}
static void gdt_init(void) {
    gp.limit = sizeof(gdt) - 1; gp.base = (uint32_t)&gdt;
    gdt_set(0, 0, 0, 0, 0);
    gdt_set(1, 0, 0xFFFFFFFF, 0x9A, 0xCF);   /* kernel code */
    gdt_set(2, 0, 0xFFFFFFFF, 0x92, 0xCF);   /* kernel data */
    gdt_flush((uint32_t)&gp);
}

/* ------------------------------------------------------------------ IDT + PIC + interrupt dispatch */
struct idt_entry { uint16_t off_lo; uint16_t sel; uint8_t zero; uint8_t flags; uint16_t off_hi; } __attribute__((packed));
struct idt_ptr { uint16_t limit; uint32_t base; } __attribute__((packed));
static struct idt_entry idt[256];
static struct idt_ptr ip;
extern void idt_load(uint32_t);
struct regs { uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, int_no, err; };

#define ISRS X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19) \
             X(32) X(33) X(34) X(35) X(36) X(37) X(38) X(39) X(40) X(41) X(42) X(43) X(44) X(45) X(46) X(47)
#define X(n) extern void isr##n(void);
ISRS
#undef X

static void idt_set(int n, uint32_t h) {
    idt[n].off_lo = h & 0xFFFF; idt[n].off_hi = (h >> 16) & 0xFFFF; idt[n].sel = 0x08; idt[n].zero = 0; idt[n].flags = 0x8E;
}
static void pic_remap(void) {           /* move hardware IRQs 0-15 to interrupts 32-47 so they don't clash with CPU exceptions */
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();
    outb(0x21, 32); io_wait(); outb(0xA1, 40); io_wait();
    outb(0x21, 4); io_wait(); outb(0xA1, 2); io_wait();
    outb(0x21, 1); io_wait(); outb(0xA1, 1); io_wait();
    outb(0x21, 0xF8);                   /* unmask timer (IRQ0), keyboard (IRQ1), cascade (IRQ2) */
    outb(0xA1, 0xEF);                   /* unmask mouse (IRQ12) */
}
static void idt_init(void) {
    ip.limit = sizeof(idt) - 1; ip.base = (uint32_t)&idt;
#define X(n) idt_set(n, (uint32_t)isr##n);
    ISRS
#undef X
    pic_remap();
    idt_load((uint32_t)&ip);
}

/* ------------------------------------------------------------------ timer */
static volatile uint32_t ticks;
static void timer_init(uint32_t hz) { uint32_t d = 1193180 / hz; outb(0x43, 0x36); outb(0x40, d & 0xFF); outb(0x40, (d >> 8) & 0xFF); }
static void sleep_ms(uint32_t ms) { uint32_t end = ticks + ms / 10; while (ticks < end) __asm__ volatile("hlt"); }

/* ------------------------------------------------------------------ keyboard */
#define K_UP 0x11
#define K_DOWN 0x12
#define K_LEFT 0x13
#define K_RIGHT 0x14
static const char km[128] = { 0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' ' };
static const char kms[128] = { 0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' ' };
static volatile char kbuf[256];
static volatile uint8_t khead, ktail;
static int shift, caps, e0;
static void kb_irq(void) {
    uint8_t sc = inb(0x60);
    if (sc == 0xE0) { e0 = 1; return; }
    int ext = e0; e0 = 0;
    if (!ext && (sc == 0x2A || sc == 0x36)) { shift = 1; return; }
    if (!ext && (sc == 0xAA || sc == 0xB6)) { shift = 0; return; }
    if (sc == 0x3A) { caps = !caps; return; }
    if (sc & 0x80) return;              /* key released */
    char c = 0;
    if (sc == 0x48) c = K_UP; else if (sc == 0x50) c = K_DOWN; else if (sc == 0x4B) c = K_LEFT; else if (sc == 0x4D) c = K_RIGHT;
    else if (!ext) {
        c = shift ? kms[sc] : km[sc];
        if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32); else if (caps && c >= 'A' && c <= 'Z' && shift) c = (char)(c + 32);
    }
    if (c) { kbuf[khead++] = c; }
}
static int haskey(void) { return khead != ktail; }
static char getch(void) { while (khead == ktail) __asm__ volatile("hlt"); return kbuf[ktail++]; }

/* ------------------------------------------------------------------ mouse (PS/2) */
static volatile int mx, my, mbtn, mmoved;
static int MW = 1024, MH = 768;
static uint8_t mpkt[3];
static int mcycle;
static void m_wait_w(void) { int t = 100000; while (t-- && (inb(0x64) & 2)) ; }
static void m_wait_r(void) { int t = 100000; while (t-- && !(inb(0x64) & 1)) ; }
static void m_write(uint8_t v) { m_wait_w(); outb(0x64, 0xD4); m_wait_w(); outb(0x60, v); m_wait_r(); (void)inb(0x60); }
static void mouse_init(void) {
    __asm__ volatile("cli");                               /* poll the controller without the IRQ stealing replies */
    m_wait_w(); outb(0x64, 0xA8);                          /* enable the second PS/2 port (the mouse) */
    m_wait_w(); outb(0x64, 0x20); m_wait_r();
    uint8_t st = (uint8_t)((inb(0x60) | 2) & ~0x20);       /* turn on IRQ 12, turn on the mouse clock */
    m_wait_w(); outb(0x64, 0x60); m_wait_w(); outb(0x60, st);
    m_write(0xF6);                                         /* default settings */
    m_write(0xF4);                                         /* start sending movement packets */
    for (int i = 0; i < 64 && (inb(0x64) & 1); i++) (void)inb(0x60);   /* throw away leftover replies */
    mx = MW / 2; my = MH / 2; mcycle = 0;
    __asm__ volatile("sti");
}
static void mouse_irq(void) {
    uint8_t st = inb(0x64);
    if (!(st & 1)) return;                                 /* nothing to read */
    uint8_t b = inb(0x60);
    if (!(st & 0x20)) return;                              /* that byte came from the keyboard side, not the mouse */
    if (b == 0xFA && mcycle == 0) return;                  /* a late "acknowledged" reply, not movement */
    if (mcycle == 0 && !(b & 8)) return;                  /* out of sync: the first byte always has bit 3 set */
    mpkt[mcycle++] = b;
    if (mcycle < 3) return;
    mcycle = 0;
    if (mpkt[0] & 0xC0) return;                            /* overflow: drop it */
    int dx = (int)mpkt[1] - ((mpkt[0] << 4) & 0x100);
    int dy = (int)mpkt[2] - ((mpkt[0] << 3) & 0x100);
    int x = mx + dx, y = my - dy;
    if (x < 0) x = 0; if (y < 0) y = 0; if (x >= MW) x = MW - 1; if (y >= MH) y = MH - 1;
    mx = x; my = y; mbtn = mpkt[0] & 7; mmoved = 1;
}

/* ------------------------------------------------------------------ CPU exceptions + interrupt dispatch */
static const char *EXC[] = { "Divide by zero", "Debug", "NMI", "Breakpoint", "Overflow", "Bound range", "Invalid opcode", "No FPU",
    "Double fault", "Coprocessor", "Bad TSS", "Segment not present", "Stack fault", "General protection fault", "Page fault", "Reserved",
    "FPU error", "Alignment check", "Machine check", "SIMD error" };
static int gfx_on;
static void panic_screen(const char *msg, uint32_t err);
void isr_handler(struct regs *r) {
    if (r->int_no < 32) { panic_screen(r->int_no < 20 ? EXC[r->int_no] : "exception", r->err); for (;;) __asm__ volatile("cli; hlt"); }
    if (r->int_no == 32) ticks++;
    else if (r->int_no == 33) kb_irq();
    else if (r->int_no == 44) mouse_irq();
    if (r->int_no >= 40) outb(0xA0, 0x20);
    outb(0x20, 0x20);                    /* tell the PIC we're done */
}

/* ------------------------------------------------------------------ real-time clock (CMOS) */
static uint8_t cmos(uint8_t r) { outb(0x70, r); return inb(0x71); }
static void rtc_read(int *h, int *m, int *s, int *d, int *mo, int *y) {
    while (cmos(0x0A) & 0x80) ;                            /* wait until the clock isn't mid-update */
    uint8_t ss = cmos(0), mm = cmos(2), hh = cmos(4), dd = cmos(7), MM = cmos(8), yy = cmos(9), b = cmos(0x0B);
    if (!(b & 4)) {                                        /* values are BCD: convert */
        ss = (uint8_t)((ss & 15) + (ss >> 4) * 10); mm = (uint8_t)((mm & 15) + (mm >> 4) * 10);
        hh = (uint8_t)(((hh & 15) + ((hh & 0x70) >> 4) * 10) | (hh & 0x80));
        dd = (uint8_t)((dd & 15) + (dd >> 4) * 10); MM = (uint8_t)((MM & 15) + (MM >> 4) * 10); yy = (uint8_t)((yy & 15) + (yy >> 4) * 10);
    }
    if (!(b & 2) && (hh & 0x80)) hh = (uint8_t)(((hh & 0x7F) + 12) % 24);
    *h = hh & 0x7F; *m = mm; *s = ss; *d = dd; *mo = MM; *y = 2000 + yy;
}

/* ------------------------------------------------------------------ CPU info */
static void cpuid(uint32_t l, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(l), "c"(0));
}
static char cpu_name[49];
static void cpu_detect(void) {
    uint32_t a, b, c, d;
    cpuid(0x80000000, &a, &b, &c, &d);
    if (a >= 0x80000004) {
        uint32_t *p = (uint32_t *)cpu_name;
        for (uint32_t i = 0; i < 3; i++) { cpuid(0x80000002 + i, &p[i * 4], &p[i * 4 + 1], &p[i * 4 + 2], &p[i * 4 + 3]); }
        cpu_name[48] = 0;
    } else {
        cpuid(0, &a, &b, &c, &d);
        uint32_t *p = (uint32_t *)cpu_name; p[0] = b; p[1] = d; p[2] = c; cpu_name[12] = 0;
    }
    char *s = cpu_name; while (*s == ' ') s++;              /* brand strings often start with spaces */
    if (s != cpu_name) { int i = 0; while (s[i]) { cpu_name[i] = s[i]; i++; } cpu_name[i] = 0; }
}

/* ------------------------------------------------------------------ memory */
struct mb_info {
    uint32_t flags, mem_lower, mem_upper, boot_device, cmdline, mods_count, mods_addr, syms[4];
    uint32_t mmap_length, mmap_addr, drives_length, drives_addr, config_table, boot_loader_name, apm_table;
    uint32_t vbe_control_info, vbe_mode_info; uint16_t vbe_mode, vbe_seg, vbe_off, vbe_len;
    uint64_t fb_addr; uint32_t fb_pitch, fb_width, fb_height; uint8_t fb_bpp, fb_type;
} __attribute__((packed));
extern char kernel_end[];
static uint32_t heap, heap_start, mem_total_kb;
static void *kmalloc(uint32_t n) { heap = (heap + 15) & ~15u; void *p = (void *)heap; heap += n; return p; }

/* ------------------------------------------------------------------ the shell (tsh): works in text mode and in the Terminal app */
static int want_open = -1;              /* "open paint" in the Terminal asks the desktop to open an app */
static const char *const APP_CMD[] = { "terminal", "paint", "snake", "system", "about" };
static void logo(void) {
    set_color(LCYAN, BLACK);
    center("      .:::::::::.      ", LGREY);
    center("   .:::'       ':::.   ", LGREY);
    center("  ::'    .:::::.    '::  ", LCYAN);
    center("  ::    :::::::::    ::  ", LCYAN);
    center("  ::.    ':::::'    .::  ", LCYAN);
    center("   ':::.       .:::'   ", LGREY);
    center("      ':::::::::'      ", LGREY);
    center("T E N K E T S U   O S   0 . 2", WHITE);
    center("written from scratch by Tenketsu Systems", DGREY);
    set_color(LGREY, BLACK);
}
static int katoi(const char **s) { int n = 0, neg = 0; while (**s == ' ') (*s)++; if (**s == '-') { neg = 1; (*s)++; } while (**s >= '0' && **s <= '9') n = n * 10 + (*(*s)++ - '0'); return neg ? -n : n; }
static void calc(const char *e) {       /* "calc 12 * 34": two numbers and one operator */
    int a = katoi(&e); while (*e == ' ') e++; char op = *e ? *e++ : 0; int b = katoi(&e);
    puts("= ");
    if (op == '+') puti(a + b); else if (op == '-') puti(a - b); else if (op == '*') puti(a * b);
    else if (op == '/') { if (b) puti(a / b); else puts("can't divide by zero"); }
    else if (op == '%') { if (b) puti(a % b); else puts("can't divide by zero"); } else puts("try: calc 12 * 34");
    putc('\n');
}
static void show_date(void) {
    int h, m, s, d, mo, y; rtc_read(&h, &m, &s, &d, &mo, &y);
    puts("  "); put2((uint32_t)d); putc('/'); put2((uint32_t)mo); putc('/'); putu((uint32_t)y);
    puts("  "); put2((uint32_t)h); putc(':'); put2((uint32_t)m); putc(':'); put2((uint32_t)s); putc('\n');
}
static void show_uptime(void) { uint32_t s = ticks / 100; putu(s / 3600); puts("h "); putu((s / 60) % 60); puts("m "); putu(s % 60); puts("s"); }
static void sysinfo(void) {
    puts("        .:::.        "); set_color(WHITE, BLACK); puts("Tenketsu OS 0.2\n"); set_color(LGREY, BLACK);
    puts("      .:'   ':.      kernel:  Tenketsu Kernel (from scratch)\n");
    puts("     ::  .:.  ::     cpu:     "); puts(cpu_name); putc('\n');
    puts("     ::  ':'  ::     memory:  "); putu(mem_total_kb / 1024); puts(" MB\n");
    puts("      ':.   .:'      uptime:  "); show_uptime(); putc('\n');
    puts("        ':::'        shell:   tsh\n");
}
static void run_cmd(char *line) {
    while (*line == ' ') line++;
    if (!*line) return;
    set_color(LGREY, BLACK);
    if (kstreq(line, "help")) {
        puts("  help      this list           sysinfo   about this computer\n");
        puts("  about     what this is        mem       memory info\n");
        puts("  uptime    time since boot     date      date and time\n");
        puts("  echo X    print X             calc A + B  maths (+ - * / %)\n");
        puts("  open X    open an app: terminal paint snake system about\n");
        puts("  logo      the logo            clear     clear the screen\n");
        puts("  reboot    restart             halt      stop the CPU\n");
    } else if (kstreq(line, "about")) {
        puts("  Tenketsu OS 0.2: a 32-bit x86 operating system written from scratch.\n");
        puts("  Our own boot code, interrupts, timer, keyboard + mouse drivers, graphics,\n");
        puts("  window manager, apps and this shell. No Linux, no libc.\n");
    } else if (kstreq(line, "mem")) {
        puts("  RAM: "); putu(mem_total_kb / 1024); puts(" MB\n  kernel ends at "); puthex((uint32_t)kernel_end);
        puts("\n  heap used:     "); putu((heap - heap_start) / 1024); puts(" KB\n");
    } else if (kstreq(line, "uptime")) { puts("  "); show_uptime(); putc('\n');
    } else if (kstreq(line, "date")) { show_date();
    } else if (kstreq(line, "sysinfo") || kstreq(line, "neofetch")) { sysinfo();
    } else if (kstreq(line, "whoami")) { puts("  tenketsu\n");
    } else if (kstarts(line, "echo ")) { puts("  "); puts(line + 5); putc('\n');
    } else if (kstarts(line, "calc ")) { puts("  "); calc(line + 5);
    } else if (kstarts(line, "open ")) {
        if (!gfx_on) { puts("  apps need the desktop (boot 'Tenketsu OS (desktop)')\n"); return; }
        for (int i = 0; i < 5; i++) if (kstreq(line + 5, APP_CMD[i])) { want_open = i; puts("  opening "); puts(APP_CMD[i]); putc('\n'); return; }
        puts("  no app called "); puts(line + 5); putc('\n');
    } else if (kstarts(line, "color ")) { const char *p = line + 6; int c = katoi(&p); if (c > 0 && c < 16) { set_color((uint8_t)c, BLACK); puts("  colour changed\n"); }
    } else if (kstreq(line, "clear")) { clear();
    } else if (kstreq(line, "logo")) { logo();
    } else if (kstreq(line, "reboot")) { puts("  restarting...\n"); sleep_ms(300); uint8_t g = 0x02; while (g & 0x02) g = inb(0x64); outb(0x64, 0xFE);
    } else if (kstreq(line, "halt")) { puts("  CPU stopped. You can turn the computer off.\n"); __asm__ volatile("cli; hlt");
    } else { puts("  unknown command: "); puts(line); puts("  (type help)\n"); }
}

/* ================================================================== GRAPHICS */
static uint32_t *fb, *bb, *wall, *tgt;  /* screen, back buffer, wallpaper, where drawing goes */
static int FW, FH, FPITCH;              /* width, height, pitch (in pixels) */
#define TB 40                           /* taskbar height */
#define C_ACC  0x00C8FF
#define C_ACC2 0x8A5CFF
#define C_BG   0x0B1020
#define C_WIN  0x151B2E
#define C_TXT  0xE6EAF2
#define C_DIM  0x8B93A8

static void cpy32(uint32_t *d, const uint32_t *s, uint32_t n) { __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); }
static void set32(uint32_t *d, uint32_t v, uint32_t n) { __asm__ volatile("rep stosl" : "+D"(d), "+c"(n) : "a"(v) : "memory"); }
static void flip(void) {
    if (FPITCH == FW) cpy32(fb, bb, (uint32_t)(FW * FH));
    else for (int y = 0; y < FH; y++) cpy32(fb + y * FPITCH, bb + y * FW, (uint32_t)FW);
}
static inline uint32_t blend(uint32_t a, uint32_t b, uint32_t t) {   /* t = 0..255 how much of b */
    uint32_t rb = ((((a & 0xFF00FF) * (255 - t)) + ((b & 0xFF00FF) * t)) >> 8) & 0xFF00FF;
    uint32_t g = ((((a & 0x00FF00) * (255 - t)) + ((b & 0x00FF00) * t)) >> 8) & 0x00FF00;
    return rb | g;
}
static inline void pset(int x, int y, uint32_t c) { if ((unsigned)x < (unsigned)FW && (unsigned)y < (unsigned)FH) tgt[y * FW + x] = c; }
static void fill(int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > FW) w = FW - x; if (y + h > FH) h = FH - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) set32(tgt + (y + j) * FW + x, c, (uint32_t)w);
}
static void shade(int x, int y, int w, int h, uint32_t c, uint32_t t) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > FW) w = FW - x; if (y + h > FH) h = FH - y;
    for (int j = 0; j < h; j++) { uint32_t *p = tgt + (y + j) * FW + x; for (int i = 0; i < w; i++) p[i] = blend(p[i], c, t); }
}
static void frame_rect(int x, int y, int w, int h, uint32_t c) { fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c); fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c); }
static void disc(int cx, int cy, int r, uint32_t c) {
    for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) if (dx * dx + dy * dy <= r * r) pset(cx + dx, cy + dy, c);
}
static void ring(int cx, int cy, int r1, int r2, uint32_t c, uint32_t t) {   /* ring between radius r1 and r2, t = opacity */
    for (int dy = -r2; dy <= r2; dy++) for (int dx = -r2; dx <= r2; dx++) {
        int d = dx * dx + dy * dy;
        if (d >= r1 * r1 && d <= r2 * r2) { int x = cx + dx, y = cy + dy; if ((unsigned)x < (unsigned)FW && (unsigned)y < (unsigned)FH) tgt[y * FW + x] = blend(tgt[y * FW + x], c, t); }
    }
}
static void glyph(int x, int y, unsigned char ch, uint32_t c, int sc) {
    const unsigned char *g = FONT[ch];
    for (int r = 0; r < 16; r++) { unsigned char bits = g[r]; if (!bits) continue;
        for (int b = 0; b < 8; b++) if (bits & (0x80 >> b)) { if (sc == 1) pset(x + b, y + r, c); else fill(x + b * sc, y + r * sc, sc, sc, c); } }
}
static int text(int x, int y, const char *s, uint32_t c, int sc) { int x0 = x; while (*s) { glyph(x, y, (unsigned char)*s++, c, sc); x += 8 * sc; } return x - x0; }
static int text_w(const char *s, int sc) { return (int)kstrlen(s) * 8 * sc; }
static void text_c(int cx, int y, const char *s, uint32_t c, int sc) { text(cx - text_w(s, sc) / 2, y, s, c, sc); }
static void num_str(uint32_t n, char *out) { char b[12]; int i = 0; if (!n) b[i++] = '0'; while (n) { b[i++] = (char)('0' + n % 10); n /= 10; } int j = 0; while (i) out[j++] = b[--i]; out[j] = 0; }

/* the Tenketsu mark: rings + four "pressure points" */
static void tk_logo(int cx, int cy, int r) {
    ring(cx, cy, r * 9 / 10, r, C_ACC, 230);
    ring(cx, cy, r * 6 / 10, r * 7 / 10, C_ACC2, 220);
    ring(cx, cy, 0, r * 3 / 10, 0xFFFFFF, 240);
    int p = r * 8 / 10, d = r / 9 + 1;
    disc(cx, cy - p - r / 5, d, C_ACC); disc(cx, cy + p + r / 5, d, C_ACC); disc(cx - p - r / 5, cy, d, C_ACC); disc(cx + p + r / 5, cy, d, C_ACC);
}

static void make_wallpaper(void) {
    tgt = wall;
    for (int y = 0; y < FH; y++) {
        uint32_t base = blend(0x070B18, 0x1A0F33, (uint32_t)(y * 255 / FH));
        for (int x = 0; x < FW; x++) {
            int dx = x - FW * 2 / 3, dy = y - FH * 2 / 5;
            int d = (dx * dx + dy * dy) / 900;            /* soft cyan glow */
            uint32_t t = d < 200 ? (uint32_t)(200 - d) / 3 : 0;
            int ex = x - FW / 5, ey = y - FH * 4 / 5;
            int e = (ex * ex + ey * ey) / 700;            /* soft purple glow */
            uint32_t u = e < 200 ? (uint32_t)(200 - e) / 3 : 0;
            uint32_t c = blend(base, 0x0A4A6A, t);
            wall[y * FW + x] = blend(c, 0x3A1A6A, u);
        }
    }
    for (int i = 0; i < 90; i++) {                        /* a few stars */
        uint32_t s = (uint32_t)i * 2654435761u;
        pset((int)(s % (uint32_t)FW), (int)((s >> 11) % (uint32_t)(FH - TB)), blend(0x000000, 0xFFFFFF, 90 + (s >> 25)));
    }
    tk_logo(FW * 2 / 3, FH * 2 / 5, 90);
    text_c(FW * 2 / 3, FH * 2 / 5 + 130, "TENKETSU", 0xFFFFFF, 3);
    text_c(FW * 2 / 3, FH * 2 / 5 + 182, "written from scratch", C_DIM, 1);
    tgt = bb;
}

/* mouse pointer: X = outline, . = fill */
static const char *const CURSOR[] = {
    "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ", "X....X      ", "X.....X     ", "X......X    ",
    "X.......X   ", "X........X  ", "X.........X ", "X......XXXXX", "X...X..X    ", "X..XX..X    ", "X.X  X..X   ", "XX   X..X   ",
    "X     X..X  ", "      X..X  ", "       XX   " };
static void draw_cursor(int x, int y) {
    for (int r = 0; r < 19; r++) for (int c = 0; c < 12; c++) {
        char k = CURSOR[r][c];
        if (k == 'X') pset(x + c, y + r, 0x000000); else if (k == '.') pset(x + c, y + r, 0xFFFFFF);
    }
}

/* ================================================================== WINDOWS + APPS */
enum { A_TERM, A_PAINT, A_SNAKE, A_SYS, A_ABOUT, NAPP };
static const char *const APP_NAME[NAPP] = { "Terminal", "Paint", "Snake", "System", "About" };
typedef struct { int x, y, w, h, open; } Win;
static Win W[NAPP] = {
    { 170, 50, 0, 0, 0 }, { 250, 110, 600, 450, 0 }, { 430, 70, 418, 347, 0 }, { 560, 290, 420, 330, 0 }, { 300, 170, 460, 340, 0 } };
static int Z[NAPP], NZ;                 /* window stacking order, Z[NZ-1] is on top (focused) */
#define TITLE 30
static int top_app(void) { return NZ ? Z[NZ - 1] : -1; }
static void raise_app(int a) { int k = -1; for (int i = 0; i < NZ; i++) if (Z[i] == a) k = i; if (k < 0) return; for (int i = k; i < NZ - 1; i++) Z[i] = Z[i + 1]; Z[NZ - 1] = a; }
static void app_opened(int a);
static void open_app(int a) {
    if (W[a].open) { raise_app(a); return; }
    W[a].open = 1; Z[NZ++] = a; app_opened(a);
}
static void close_app(int a) {
    if (!W[a].open) return;
    W[a].open = 0; int k = 0; for (int i = 0; i < NZ; i++) if (Z[i] != a) Z[k++] = Z[i]; NZ = k;
}

/* ---- Terminal */
#define TCOLS 76
#define TROWS 22
static char tbuf[TROWS][TCOLS];
static uint8_t tatt[TROWS][TCOLS];
static int tr, tc; static uint8_t tattr;
static char tline[128]; static int tlen;
static void term_clear(void) { for (int r = 0; r < TROWS; r++) for (int c = 0; c < TCOLS; c++) { tbuf[r][c] = ' '; tatt[r][c] = 0; } tr = tc = 0; }
static void term_newline(void) {
    tc = 0;
    if (++tr >= TROWS) {
        for (int r = 1; r < TROWS; r++) for (int c = 0; c < TCOLS; c++) { tbuf[r - 1][c] = tbuf[r][c]; tatt[r - 1][c] = tatt[r][c]; }
        for (int c = 0; c < TCOLS; c++) { tbuf[TROWS - 1][c] = ' '; tatt[TROWS - 1][c] = 0; }
        tr = TROWS - 1;
    }
}
static void term_putc(char c) {
    if (c == '\n') { term_newline(); return; }
    if (c == '\b') { if (tc > 0) { tc--; tbuf[tr][tc] = ' '; } return; }
    tbuf[tr][tc] = c; tatt[tr][tc] = tattr;
    if (++tc >= TCOLS) term_newline();
}
static void term_prompt(void) { tattr = 1; puts("tenketsu"); tattr = 2; puts(" > "); tattr = 0; }
static void term_start(void) {
    outc = term_putc; clearfn = term_clear; out_width = TCOLS;
    tattr = 1; puts("Tenketsu OS 0.2"); tattr = 2; puts("  -  type help\n\n"); tattr = 0;
    term_prompt();
}
static void term_key(char c) {
    if (c == '\n') {
        tline[tlen] = 0; term_newline(); run_cmd(tline); tlen = 0; term_prompt();
    } else if (c == '\b') { if (tlen) { tlen--; term_putc('\b'); } }
    else if (c >= ' ' && c < 127 && tlen < 120) { tline[tlen++] = c; term_putc(c); }
}
static void term_draw(int x, int y) {
    fill(x, y, TCOLS * 8 + 16, TROWS * 16 + 16, 0x0A0E1A);
    static const uint32_t col[3] = { 0xD8DEEA, C_ACC, 0x5E6780 };
    for (int r = 0; r < TROWS; r++) for (int c = 0; c < TCOLS; c++) if (tbuf[r][c] != ' ')
        glyph(x + 8 + c * 8, y + 8 + r * 16, (unsigned char)tbuf[r][c], col[tatt[r][c] % 3], 1);
    if ((ticks / 50) % 2 == 0) fill(x + 8 + tc * 8, y + 8 + tr * 16 + 13, 8, 2, C_ACC);
}

/* ---- Paint */
static uint32_t *canvas; static int CW, CH, pcol = 0, plx = -1, ply = -1;
static const uint32_t PAL[10] = { 0x111111, 0xFFFFFF, 0xE53935, 0xFB8C00, 0xFDD835, 0x43A047, 0x00C8FF, 0x1E64FF, 0x8A5CFF, 0xEC407A };
static void paint_open(void) {
    CW = W[A_PAINT].w - 2 - 16; CH = W[A_PAINT].h - TITLE - 1 - 46;
    if (!canvas) canvas = kmalloc((uint32_t)(CW * CH * 4));
    for (int i = 0; i < CW * CH; i++) canvas[i] = 0xFFFFFF;
}
static void paint_dot(int x, int y) {
    for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) if (dx * dx + dy * dy <= 9) {
        int px = x + dx, py = y + dy; if (px >= 0 && py >= 0 && px < CW && py < CH) canvas[py * CW + px] = PAL[pcol]; }
}
static void paint_mouse(int lx, int ly, int kind) {   /* kind 1 = press, 2 = drag */
    if (ly < 38) {
        if (kind != 1) return;
        for (int i = 0; i < 10; i++) if (lx >= 8 + i * 30 && lx < 8 + i * 30 + 24) pcol = i;
        if (lx >= CW + 8 - 70 && lx < CW + 8) for (int i = 0; i < CW * CH; i++) canvas[i] = 0xFFFFFF;
        return;
    }
    int x = lx - 8, y = ly - 38;
    if (kind == 1 || plx < 0) { paint_dot(x, y); plx = x; ply = y; return; }
    int dx = x - plx, dy = y - ply, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    for (int i = 1; i <= n; i++) paint_dot(plx + dx * i / n, ply + dy * i / n);
    if (!n) paint_dot(x, y);
    plx = x; ply = y;
}
static void paint_draw(int x, int y) {
    fill(x, y, CW + 16, 38, 0x1C2238);
    for (int i = 0; i < 10; i++) { fill(x + 8 + i * 30, y + 7, 24, 24, PAL[i]); if (i == pcol) frame_rect(x + 6 + i * 30, y + 5, 28, 28, C_ACC); }
    fill(x + CW + 8 - 70, y + 7, 70, 24, 0x2A3150); text_c(x + CW + 8 - 35, y + 11, "Clear", C_TXT, 1);
    fill(x, y + 38, CW + 16, CH + 8, 0x1C2238);
    for (int j = 0; j < CH; j++) cpy32(tgt + (y + 38 + j) * FW + x + 8, canvas + j * CW, (uint32_t)CW);
}

/* ---- Snake */
#define GW 26
#define GH 18
static int sx[GW * GH], sy[GW * GH], slen, sdir, sndir, fx, fy, alive, score, best, autop;
static uint32_t rng = 12345, slast;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void snake_food(void) {
    for (;;) { fx = (int)(rnd() % GW); fy = (int)(rnd() % GH); int ok = 1; for (int i = 0; i < slen; i++) if (sx[i] == fx && sy[i] == fy) ok = 0; if (ok) return; }
}
static void snake_reset(void) {
    rng ^= ticks * 2654435761u; slen = 4; sdir = sndir = 3;
    for (int i = 0; i < slen; i++) { sx[i] = 8 - i; sy[i] = GH / 2; }
    alive = 1; score = 0; snake_food();
}
static int snake_free(int x, int y, int upto) {          /* is this cell inside the board and not snake body? */
    if (x < 0 || y < 0 || x >= GW || y >= GH) return 0;
    for (int i = 0; i < upto; i++) if (sx[i] == x && sy[i] == y) return 0;
    return 1;
}
static int snake_room(int x, int y) {                    /* how many free cells can we reach from here (flood fill, capped) */
    static uint8_t seen[GW * GH]; static int qx[GW * GH], qy[GW * GH];
    static const int DX[4] = { 0, 0, -1, 1 }, DY[4] = { -1, 1, 0, 0 };
    for (int i = 0; i < GW * GH; i++) seen[i] = 0;
    for (int i = 0; i < slen - 1; i++) seen[sy[i] * GW + sx[i]] = 1;
    int h = 0, t = 0, n = 0; qx[t] = x; qy[t] = y; t++; seen[y * GW + x] = 1;
    while (h < t && n < 120) {
        int cx = qx[h], cy = qy[h]; h++; n++;
        for (int d = 0; d < 4; d++) { int nx = cx + DX[d], ny = cy + DY[d];
            if (nx >= 0 && ny >= 0 && nx < GW && ny < GH && !seen[ny * GW + nx]) { seen[ny * GW + nx] = 1; qx[t] = nx; qy[t] = ny; t++; } }
    }
    return n;
}
static void snake_ai(void) {                             /* autopilot: go for the food, never into a wall/body or a dead end */
    static const int DX[4] = { 0, 0, -1, 1 }, DY[4] = { -1, 1, 0, 0 };
    int best_d = -1, best_score = -1000000;
    for (int d = 0; d < 4; d++) {
        if ((d == 0 && sdir == 1) || (d == 1 && sdir == 0) || (d == 2 && sdir == 3) || (d == 3 && sdir == 2)) continue;
        int nx = sx[0] + DX[d], ny = sy[0] + DY[d];
        if (!snake_free(nx, ny, slen - 1)) continue;
        int room = snake_room(nx, ny);
        int dist = (nx > fx ? nx - fx : fx - nx) + (ny > fy ? ny - fy : fy - ny);
        int sc = (room >= slen + 2 ? 1000 : room * 5) - dist * 10;
        if (sc > best_score) { best_score = sc; best_d = d; }
    }
    if (best_d >= 0) sndir = best_d;
}
static void snake_key(char c) {
    if (c == 'a' || c == 'A') { autop = !autop; return; }
    if (!alive) { if (c == ' ' || c == '\n') snake_reset(); return; }
    if (c == K_UP && sdir != 1) sndir = 0; else if (c == K_DOWN && sdir != 0) sndir = 1;
    else if (c == K_LEFT && sdir != 3) sndir = 2; else if (c == K_RIGHT && sdir != 2) sndir = 3;
}
static void snake_step(void) {
    if (!alive) { if (autop) snake_reset(); return; }
    if (autop) snake_ai();
    sdir = sndir;
    int nx = sx[0] + (sdir == 3) - (sdir == 2), ny = sy[0] + (sdir == 1) - (sdir == 0);
    if (nx < 0 || ny < 0 || nx >= GW || ny >= GH) { alive = 0; if (score > best) best = score; return; }
    for (int i = 0; i < slen - 1; i++) if (sx[i] == nx && sy[i] == ny) { alive = 0; if (score > best) best = score; return; }
    int grow = (nx == fx && ny == fy);
    if (grow && slen < GW * GH) slen++;
    for (int i = slen - 1; i > 0; i--) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
    sx[0] = nx; sy[0] = ny;
    if (grow) { score += 10; snake_food(); }
}
static void snake_draw(int x, int y) {
    char b[16];
    fill(x, y, GW * 16, 28, 0x1C2238);
    text(x + 10, y + 6, "Score", C_DIM, 1); num_str((uint32_t)score, b); text(x + 58, y + 6, b, 0xFFFFFF, 1);
    text(x + 130, y + 6, "Best", C_DIM, 1); num_str((uint32_t)best, b); text(x + 170, y + 6, b, 0xFFFFFF, 1);
    if (autop) { fill(x + GW * 16 - 176, y + 4, 168, 20, 0x2A1F55); text(x + GW * 16 - 168, y + 6, "AI autopilot: ON", C_ACC, 1); }
    else text(x + GW * 16 - 200, y + 6, "arrows  |  A = AI plays", C_DIM, 1);
    y += 28;
    for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++) fill(x + i * 16, y + j * 16, 16, 16, ((i + j) & 1) ? 0x0E1426 : 0x111930);
    disc(x + fx * 16 + 8, y + fy * 16 + 8, 6, 0xFF4D6A);
    for (int i = slen - 1; i >= 0; i--) fill(x + sx[i] * 16 + 1, y + sy[i] * 16 + 1, 14, 14, i ? blend(0x43E08A, 0x1E8A50, (uint32_t)(i * 200 / slen)) : 0x7DFFB2);
    if (!alive) { shade(x, y, GW * 16, GH * 16, 0x000000, 150); text_c(x + GW * 8, y + GH * 8 - 30, "GAME OVER", 0xFFFFFF, 3); text_c(x + GW * 8, y + GH * 8 + 24, "press space to play again", C_TXT, 1); }
    else if (top_app() != A_SNAKE) { shade(x, y, GW * 16, GH * 16, 0x000000, 120); text_c(x + GW * 8, y + GH * 8 - 8, "paused - click to play", C_TXT, 1); }
}

/* ---- System monitor */
static uint32_t frames, fps, fps_t, fps_hist[48];
static void sys_line(int x, int y, const char *k, const char *v) { text(x, y, k, C_DIM, 1); text(x + 96, y, v, C_TXT, 1); }
static void sys_draw(int x, int y, int w) {
    char b[48], n[12];
    fill(x, y, w, 298, C_WIN);
    tk_logo(x + 40, y + 40, 22); text(x + 80, y + 22, "Tenketsu OS 0.2", 0xFFFFFF, 1); text(x + 80, y + 42, "System monitor", C_DIM, 1);
    sys_line(x + 16, y + 84, "CPU", cpu_name);
    num_str(mem_total_kb / 1024, b); { char *p = b; while (*p) p++; kmemcpy(p, " MB", 4); } sys_line(x + 16, y + 106, "Memory", b);
    num_str((uint32_t)FW, b); { char *p = b; while (*p) p++; *p++ = 'x'; num_str((uint32_t)FH, p); while (*p) p++; kmemcpy(p, " 32-bit", 8); } sys_line(x + 16, y + 128, "Screen", b);
    uint32_t s = ticks / 100; num_str(s / 60, b); { char *p = b; while (*p) p++; kmemcpy(p, " min ", 6); p += 5; num_str(s % 60, n); kmemcpy(p, n, (uint32_t)kstrlen(n) + 1); while (*p) p++; kmemcpy(p, " s", 3); } sys_line(x + 16, y + 150, "Uptime", b);
    num_str((heap - heap_start) / 1024, b); { char *p = b; while (*p) p++; kmemcpy(p, " KB", 4); } sys_line(x + 16, y + 172, "Heap used", b);
    num_str(fps, b); { char *p = b; while (*p) p++; kmemcpy(p, " frames/s", 10); } sys_line(x + 16, y + 194, "Graphics", b);
    int gx = x + 16, gy = y + 222, gw = w - 32, gh = 60;
    fill(gx, gy, gw, gh, 0x0A0E1A);
    for (int i = 0; i < 48; i++) { int v = (int)fps_hist[i]; if (v > 60) v = 60; int bh = v * (gh - 4) / 60; fill(gx + 4 + i * (gw - 8) / 48, gy + gh - 2 - bh, (gw - 8) / 48 - 1, bh, blend(C_ACC2, C_ACC, (uint32_t)(i * 5))); }
}

/* ---- About */
static void about_draw(int x, int y, int w) {
    fill(x, y, w, 308, C_WIN);
    tk_logo(x + w / 2, y + 66, 46);
    text_c(x + w / 2, y + 128, "Tenketsu OS 0.2", 0xFFFFFF, 2);
    text_c(x + w / 2, y + 166, "Kernel, drivers, graphics, window manager", C_TXT, 1);
    text_c(x + w / 2, y + 184, "and apps - all written from scratch.", C_TXT, 1);
    text_c(x + w / 2, y + 202, "No Linux. No libc.", C_ACC, 1);
    text_c(x + w / 2, y + 236, "Built by Tenketsu Systems", C_DIM, 1);
    text_c(x + w / 2, y + 270, "Font: Terminus (SIL Open Font License 1.1)", 0x5E6780, 1);
}

static void app_opened(int a) {
    if (a == A_PAINT) paint_open();
    if (a == A_SNAKE) snake_reset();
}

static void app_icon(int a, int x, int y) {   /* 48x48 */
    if (a == A_TERM) { fill(x, y, 48, 48, 0x0D1117); frame_rect(x, y, 48, 48, C_ACC); text(x + 8, y + 16, ">_", 0x43E08A, 1); }
    else if (a == A_PAINT) { fill(x, y, 48, 48, 0xF4F1EA); disc(x + 15, y + 16, 6, 0xE53935); disc(x + 32, y + 15, 6, 0x1E64FF); disc(x + 16, y + 33, 6, 0xFDD835); disc(x + 33, y + 32, 6, 0x43A047); }
    else if (a == A_SNAKE) { fill(x, y, 48, 48, 0x0E1426); for (int i = 0; i < 4; i++) fill(x + 6 + i * 9, y + 26, 8, 8, 0x43E08A); fill(x + 33, y + 17, 8, 8, 0x43E08A); disc(x + 14, y + 14, 4, 0xFF4D6A); }
    else if (a == A_SYS) { fill(x, y, 48, 48, 0x111930); fill(x + 8, y + 28, 7, 12, C_ACC); fill(x + 20, y + 16, 7, 24, C_ACC2); fill(x + 32, y + 22, 7, 18, C_ACC); }
    else { fill(x, y, 48, 48, 0x111930); disc(x + 24, y + 24, 18, C_ACC2); text(x + 20, y + 16, "i", 0xFFFFFF, 1); }
}

static void win_size(int a, int *w, int *h) {
    if (a == A_TERM) { *w = TCOLS * 8 + 16 + 2; *h = TROWS * 16 + 16 + TITLE + 1; }
    else { *w = W[a].w; *h = W[a].h; }
}
static void draw_window(int a) {
    int w, h; win_size(a, &w, &h); int x = W[a].x, y = W[a].y, focus = top_app() == a;
    shade(x + 8, y + 10, w, h, 0x000000, 110);                           /* shadow */
    fill(x, y, w, h, C_WIN);
    for (int i = 0; i < TITLE; i++) fill(x, y + i, w, 1, focus ? blend(C_ACC2, C_ACC, (uint32_t)(i * 3)) : 0x262C44);
    frame_rect(x, y, w, h, focus ? C_ACC : 0x2E3552);
    text(x + 12, y + 7, APP_NAME[a], 0xFFFFFF, 1);
    disc(x + w - 18, y + 15, 7, 0xFF5F57); text(x + w - 22, y + 7, "x", 0x5A1010, 1);
    int cx = x + 1, cy = y + TITLE;
    if (a == A_TERM) term_draw(cx, cy);
    else if (a == A_PAINT) paint_draw(cx, cy);
    else if (a == A_SNAKE) snake_draw(cx, cy);
    else if (a == A_SYS) sys_draw(cx, cy, w - 2);
    else about_draw(cx, cy, w - 2);
}

/* ---- desktop, taskbar, start menu */
static int menu_open;
#define ICON_X 28
#define ICON_Y 28
#define ICON_STEP 92
static void draw_desktop_icons(void) {
    for (int a = 0; a < NAPP; a++) {
        int x = ICON_X, y = ICON_Y + a * ICON_STEP;
        if (mx >= x - 8 && mx < x + 56 && my >= y - 6 && my < y + 76) shade(x - 8, y - 6, 64, 82, 0xFFFFFF, 30);
        app_icon(a, x, y);
        text_c(x + 24, y + 56, APP_NAME[a], 0xFFFFFF, 1);
    }
}
static void draw_taskbar(void) {
    int y = FH - TB;
    shade(0, y, FW, TB, 0x05070F, 200);
    fill(0, y, FW, 1, 0x2A3150);
    shade(4, y + 4, 128, TB - 8, menu_open ? C_ACC : 0xFFFFFF, menu_open ? 70 : 18);
    tk_logo(22, y + TB / 2, 11); text(40, y + 12, "Tenketsu", 0xFFFFFF, 1);
    int bx = 144;
    for (int a = 0; a < NAPP; a++) if (W[a].open) {
        int focus = top_app() == a;
        shade(bx, y + 4, 112, TB - 8, focus ? C_ACC : 0xFFFFFF, focus ? 60 : 18);
        if (focus) fill(bx + 20, y + TB - 6, 72, 2, C_ACC);
        text(bx + 12, y + 12, APP_NAME[a], 0xFFFFFF, 1); bx += 118;
    }
    int h, m, s, d, mo, yy; rtc_read(&h, &m, &s, &d, &mo, &yy);
    char clk[9] = { (char)('0' + h / 10), (char)('0' + h % 10), ':', (char)('0' + m / 10), (char)('0' + m % 10), ':', (char)('0' + s / 10), (char)('0' + s % 10), 0 };
    char dt[11] = { (char)('0' + d / 10), (char)('0' + d % 10), '/', (char)('0' + mo / 10), (char)('0' + mo % 10), '/', (char)('0' + yy / 1000), (char)('0' + yy / 100 % 10), (char)('0' + yy / 10 % 10), (char)('0' + yy % 10), 0 };
    text(FW - 92, y + 4, clk, 0xFFFFFF, 1); text(FW - 96, y + 20, dt, C_DIM, 1);
}
#define MENU_W 230
#define MENU_ITEM 40
static int menu_y(void) { return FH - TB - 8 - (NAPP * MENU_ITEM + 56); }
static void draw_menu(void) {
    int x = 6, y = menu_y(), h = NAPP * MENU_ITEM + 56;
    shade(x + 6, y + 8, MENU_W, h, 0x000000, 110);
    fill(x, y, MENU_W, h, 0x10152A); frame_rect(x, y, MENU_W, h, 0x2E3552);
    tk_logo(x + 26, y + 26, 14); text(x + 50, y + 10, "Tenketsu OS", 0xFFFFFF, 1); text(x + 50, y + 28, "from scratch", C_DIM, 1);
    for (int a = 0; a < NAPP; a++) {
        int iy = y + 52 + a * MENU_ITEM;
        if (mx >= x && mx < x + MENU_W && my >= iy && my < iy + MENU_ITEM) fill(x + 2, iy, MENU_W - 4, MENU_ITEM, 0x1F2846);
        tgt = bb; fill(x + 14, iy + 8, 24, 24, a == A_TERM ? 0x0D1117 : a == A_PAINT ? 0xF4F1EA : a == A_SNAKE ? 0x43E08A : a == A_SYS ? C_ACC : C_ACC2);
        text(x + 50, iy + 12, APP_NAME[a], C_TXT, 1);
    }
}

/* ---- input handling */
static int drag_app = -1, drag_dx, drag_dy, cap_app = -1, prev_btn;
static int in_win(int a, int x, int y) { int w, h; win_size(a, &w, &h); return x >= W[a].x && x < W[a].x + w && y >= W[a].y && y < W[a].y + h; }
static void on_press(int x, int y) {
    if (menu_open) {
        int my0 = menu_y();
        menu_open = 0;
        if (x >= 6 && x < 6 + MENU_W && y >= my0 + 52 && y < my0 + 52 + NAPP * MENU_ITEM) { open_app((y - my0 - 52) / MENU_ITEM); return; }
        if (y >= FH - TB && x < 136) return;
    }
    if (y >= FH - TB) {
        if (x < 136) { menu_open = 1; return; }
        int bx = 144;
        for (int a = 0; a < NAPP; a++) if (W[a].open) { if (x >= bx && x < bx + 112) { raise_app(a); return; } bx += 118; }
        return;
    }
    for (int i = NZ - 1; i >= 0; i--) {
        int a = Z[i];
        if (!in_win(a, x, y)) continue;
        raise_app(a);
        int w, h; win_size(a, &w, &h);
        if (y < W[a].y + TITLE) {
            if (x >= W[a].x + w - 28) { close_app(a); return; }
            drag_app = a; drag_dx = x - W[a].x; drag_dy = y - W[a].y; return;
        }
        int lx = x - W[a].x - 1, ly = y - W[a].y - TITLE;
        if (a == A_PAINT) { cap_app = a; paint_mouse(lx, ly, 1); }
        return;
    }
    for (int a = 0; a < NAPP; a++) {
        int ix = ICON_X, iy = ICON_Y + a * ICON_STEP;
        if (x >= ix - 8 && x < ix + 56 && y >= iy - 6 && y < iy + 76) { open_app(a); return; }
    }
}
static void on_drag(int x, int y) {
    if (drag_app >= 0) {
        int nx = x - drag_dx, ny = y - drag_dy;
        if (ny < 0) ny = 0; if (ny > FH - TB - TITLE) ny = FH - TB - TITLE;
        if (nx < -200) nx = -200; if (nx > FW - 60) nx = FW - 60;
        W[drag_app].x = nx; W[drag_app].y = ny;
    } else if (cap_app == A_PAINT && W[A_PAINT].open) paint_mouse(x - W[A_PAINT].x - 1, y - W[A_PAINT].y - TITLE, 2);
}
static void on_release(void) { drag_app = -1; cap_app = -1; plx = -1; }

/* ---- the crash screen (looks nicer than a reboot) */
static void panic_screen(const char *msg, uint32_t err) {
    if (gfx_on && fb) {
        tgt = fb; uint32_t *keep = bb; bb = fb; (void)keep;
        int ow = FW; (void)ow;
        for (int y = 0; y < FH; y++) for (int x = 0; x < FW; x++) fb[y * FPITCH + x] = 0x3A0A14;
        FW = FPITCH;
        text(60, 80, ":(", 0xFFFFFF, 6);
        text(60, 200, "Tenketsu OS stopped to protect your computer.", 0xFFFFFF, 2);
        text(60, 250, msg, 0xFFB4C0, 2);
        char b[12]; num_str(err, b); text(60, 290, "error code", 0xFFB4C0, 1); text(150, 290, b, 0xFFFFFF, 1);
        return;
    }
    set_color(WHITE, RED); puts("\n Tenketsu OS stopped: "); puts(msg); puts(" (error "); puthex(err); puts(") \n");
}

/* ---- boot splash */
static void splash(void) {
    static const char *const STEPS[] = { "memory segments (GDT)", "interrupts (IDT, PIC)", "timer 100 Hz", "keyboard", "mouse", "graphics 1024x768", "desktop" };
    for (int i = 0; i <= 7; i++) {
        set32(bb, 0x070B14, (uint32_t)(FW * FH));
        tk_logo(FW / 2, FH / 2 - 70, 64 + (i & 1) * 2);
        text_c(FW / 2, FH / 2 + 30, "TENKETSU OS", 0xFFFFFF, 3);
        fill(FW / 2 - 160, FH / 2 + 100, 320, 6, 0x1C2238);
        fill(FW / 2 - 160, FH / 2 + 100, 320 * i / 7, 6, C_ACC);
        if (i < 7) { text_c(FW / 2, FH / 2 + 122, STEPS[i], C_DIM, 1); }
        else text_c(FW / 2, FH / 2 + 122, "ready", C_ACC, 1);
        text_c(FW / 2, FH - 40, "written from scratch - no Linux, no libc", 0x4A5270, 1);
        flip(); sleep_ms(260);
    }
}

static void desktop(void) {
    gfx_on = 1;
    MW = FW; MH = FH;
    mouse_init();
    cpu_detect();
    bb = kmalloc((uint32_t)(FW * FH * 4)); wall = kmalloc((uint32_t)(FW * FH * 4)); tgt = bb;
    splash();
    make_wallpaper();
    term_clear(); term_start();
    uint32_t last_draw = 0;
    for (;;) {
        while (haskey()) {
            char c = kbuf[ktail++];
            int a = top_app();
            if (a == A_TERM) term_key(c); else if (a == A_SNAKE) snake_key(c);
            else if (c == 27) menu_open = 0;
        }
        int b = mbtn & 1, x = mx, y = my;
        if (b && !prev_btn) on_press(x, y); else if (b && prev_btn) on_drag(x, y); else if (!b && prev_btn) on_release();
        prev_btn = b;
        if (want_open >= 0) { open_app(want_open); want_open = -1; }
        if (W[A_SNAKE].open && top_app() == A_SNAKE && ticks - slast >= 9) { slast = ticks; snake_step(); }
        if (ticks - fps_t >= 100) { fps = frames; frames = 0; fps_t = ticks; for (int i = 0; i < 47; i++) fps_hist[i] = fps_hist[i + 1]; fps_hist[47] = fps; }
        if (mmoved || ticks - last_draw >= 3) {
            mmoved = 0; last_draw = ticks;
            cpy32(bb, wall, (uint32_t)(FW * FH));
            draw_desktop_icons();
            for (int i = 0; i < NZ; i++) draw_window(Z[i]);
            draw_taskbar();
            if (menu_open) draw_menu();
            draw_cursor(mx, my);
            flip(); frames++;
        }
        __asm__ volatile("hlt");
    }
}

/* ================================================================== start */
void kmain(uint32_t magic, struct mb_info *mb) {
    set_color(LGREY, BLACK);
    gdt_init();
    idt_init();
    timer_init(100);
    __asm__ volatile("sti");
    int ok = magic == 0x2BADB002;
    mem_total_kb = (ok && (mb->flags & 1)) ? mb->mem_upper + 1024 : 0;
    heap = heap_start = ((uint32_t)kernel_end + 0xFFF) & ~0xFFFu;

    if (ok && (mb->flags & (1 << 12)) && mb->fb_type == 1 && mb->fb_bpp == 32 && mb->fb_addr < 0xFFFFFFFFull) {
        fb = (uint32_t *)(uint32_t)mb->fb_addr; FW = (int)mb->fb_width; FH = (int)mb->fb_height; FPITCH = (int)(mb->fb_pitch / 4);
        desktop();
    }

    /* no graphics: the classic text shell */
    vga_clear();
    char *line = kmalloc(128);
    cpu_detect();
    putc('\n'); logo(); putc('\n');
    set_color(DGREY, BLACK);
    puts("  [ok] memory segments (GDT)\n  [ok] interrupts (IDT, PIC)\n  [ok] timer 100 Hz\n  [ok] keyboard\n  [ok] ");
    putu(mem_total_kb / 1024); puts(" MB RAM\n\n");
    set_color(LGREY, BLACK); puts("  Type "); set_color(WHITE, BLACK); puts("help"); set_color(LGREY, BLACK); puts(" to see what I can do.\n\n");
    for (;;) {
        set_color(LCYAN, BLACK); puts("tenketsu"); set_color(DGREY, BLACK); puts(" > "); set_color(WHITE, BLACK);
        int n = 0;
        for (;;) {
            char c = getch();
            if (c == '\n') { putc('\n'); break; }
            if (c == '\b') { if (n) { n--; putc('\b'); } continue; }
            if (n < 126 && c >= ' ' && c < 127) { line[n++] = c; putc(c); }
        }
        line[n] = 0;
        run_cmd(line);
    }
}
