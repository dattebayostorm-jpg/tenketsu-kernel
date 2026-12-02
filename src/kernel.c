/*
 * Tenketsu Kernel 0.1 - written from scratch by Tenketsu Systems.
 * No Linux, no libc: just us and the hardware.
 *
 *   - screen:     VGA text mode driver (80x25, 16 colours, scrolling, hardware cursor)
 *   - CPU setup:  our own GDT (memory segments) and IDT (interrupt table)
 *   - interrupts: PIC remapped, CPU exceptions caught and reported
 *   - timer:      PIT at 100 Hz -> uptime + sleep
 *   - keyboard:   PS/2 driver (scancode set 1, shift, caps lock, backspace)
 *   - memory:     reads the memory map from the bootloader, simple bump allocator
 *   - shell:      tsh, with help / about / mem / uptime / echo / clear / color / logo / calc / reboot / halt
 */
#include <stdint.h>
#include <stddef.h>

/* ------------------------------------------------------------------ low-level port I/O */
static inline void outb(uint16_t p, uint8_t v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t r; __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void io_wait(void) { outb(0x80, 0); }

/* ------------------------------------------------------------------ small string helpers (no libc) */
static size_t kstrlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static int kstreq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int kstarts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }

/* ------------------------------------------------------------------ VGA text screen */
#define VGA_W 80
#define VGA_H 25
static volatile uint16_t *const VGA = (uint16_t *)0xB8000;
static int cur_x, cur_y;
static uint8_t color = 0x0F;              /* white on black */
enum { BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LGREY, DGREY, LBLUE, LGREEN, LCYAN, LRED, LMAGENTA, YELLOW, WHITE };
static void set_color(uint8_t fg, uint8_t bg) { color = (uint8_t)(fg | (bg << 4)); }

static void move_cursor(void) {
    uint16_t pos = (uint16_t)(cur_y * VGA_W + cur_x);
    outb(0x3D4, 14); outb(0x3D5, (uint8_t)(pos >> 8));
    outb(0x3D4, 15); outb(0x3D5, (uint8_t)pos);
}
static void clear(void) {
    for (int i = 0; i < VGA_W * VGA_H; i++) VGA[i] = (uint16_t)(' ' | (color << 8));
    cur_x = cur_y = 0; move_cursor();
}
static void scroll(void) {
    for (int i = 0; i < VGA_W * (VGA_H - 1); i++) VGA[i] = VGA[i + VGA_W];
    for (int i = VGA_W * (VGA_H - 1); i < VGA_W * VGA_H; i++) VGA[i] = (uint16_t)(' ' | (color << 8));
    cur_y = VGA_H - 1;
}
static void putc(char c) {
    if (c == '\n') { cur_x = 0; cur_y++; }
    else if (c == '\b') { if (cur_x > 0) { cur_x--; VGA[cur_y * VGA_W + cur_x] = (uint16_t)(' ' | (color << 8)); } }
    else { VGA[cur_y * VGA_W + cur_x] = (uint16_t)((uint8_t)c | (color << 8)); if (++cur_x >= VGA_W) { cur_x = 0; cur_y++; } }
    if (cur_y >= VGA_H) scroll();
    move_cursor();
}
static void puts(const char *s) { while (*s) putc(*s++); }
static void putu(uint32_t n) { char b[12]; int i = 0; if (!n) { putc('0'); return; } while (n) { b[i++] = (char)('0' + n % 10); n /= 10; } while (i) putc(b[--i]); }
static void puti(int32_t n) { if (n < 0) { putc('-'); putu((uint32_t)(-n)); } else putu((uint32_t)n); }
static void puthex(uint32_t n) { const char *h = "0123456789ABCDEF"; puts("0x"); for (int i = 28; i >= 0; i -= 4) putc(h[(n >> i) & 15]); }
static void center(const char *s, uint8_t fg) { uint8_t old = color; set_color(fg, BLACK); int pad = (VGA_W - (int)kstrlen(s)) / 2; while (pad-- > 0) putc(' '); puts(s); putc('\n'); color = old; }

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
    uint8_t a1 = inb(0x21), a2 = inb(0xA1);
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();
    outb(0x21, 32); io_wait(); outb(0xA1, 40); io_wait();
    outb(0x21, 4); io_wait(); outb(0xA1, 2); io_wait();
    outb(0x21, 1); io_wait(); outb(0xA1, 1); io_wait();
    (void)a1; (void)a2;
    outb(0x21, 0xFC);                   /* unmask timer (IRQ0) + keyboard (IRQ1) only */
    outb(0xA1, 0xFF);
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
static const char km[128] = { 0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' ' };
static const char kms[128] = { 0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' ' };
static volatile char kbuf[256];
static volatile uint8_t khead, ktail;
static int shift, caps;
static void kb_irq(void) {
    uint8_t sc = inb(0x60);
    if (sc == 0x2A || sc == 0x36) { shift = 1; return; }
    if (sc == 0xAA || sc == 0xB6) { shift = 0; return; }
    if (sc == 0x3A) { caps = !caps; return; }
    if (sc & 0x80) return;              /* key released */
    char c = shift ? kms[sc] : km[sc];
    if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32); else if (caps && c >= 'A' && c <= 'Z' && shift) c = (char)(c + 32);
    if (c) { kbuf[khead++] = c; }
}
static char getch(void) { while (khead == ktail) __asm__ volatile("hlt"); return kbuf[ktail++]; }

static const char *EXC[] = { "Divide by zero", "Debug", "NMI", "Breakpoint", "Overflow", "Bound range", "Invalid opcode", "No FPU",
    "Double fault", "Coprocessor", "Bad TSS", "Segment not present", "Stack fault", "General protection fault", "Page fault", "Reserved",
    "FPU error", "Alignment check", "Machine check", "SIMD error" };
void isr_handler(struct regs *r) {
    if (r->int_no < 32) {                /* a CPU exception: show a clear message instead of rebooting */
        set_color(WHITE, RED); puts("\n Tenketsu Kernel stopped: "); puts(r->int_no < 20 ? EXC[r->int_no] : "exception");
        puts(" (error "); puthex(r->err); puts(") \n"); for (;;) __asm__ volatile("cli; hlt");
    }
    if (r->int_no == 32) ticks++;
    else if (r->int_no == 33) kb_irq();
    if (r->int_no >= 40) outb(0xA0, 0x20);
    outb(0x20, 0x20);                    /* tell the PIC we're done */
}

/* ------------------------------------------------------------------ memory */
struct mb_info { uint32_t flags, mem_lower, mem_upper; /* rest unused here */ };
extern char kernel_end[];
static uint32_t heap, mem_total_kb;
static void *kmalloc(uint32_t n) { heap = (heap + 15) & ~15u; void *p = (void *)heap; heap += n; return p; }

/* ------------------------------------------------------------------ shell (tsh) */
static void logo(void) {
    set_color(LCYAN, BLACK);
    center("      .:::::::::.      ", LGREY);
    center("   .:::'       ':::.   ", LGREY);
    center("  ::'    .:::::.    '::  ", LCYAN);
    center("  ::    :::::::::    ::  ", LCYAN);
    center("  ::.    ':::::'    .::  ", LCYAN);
    center("   ':::.       .:::'   ", LGREY);
    center("      ':::::::::'      ", LGREY);
    center("T E N K E T S U   K E R N E L   0 . 1", WHITE);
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
static void prompt(void) { set_color(LCYAN, BLACK); puts("tenketsu"); set_color(DGREY, BLACK); puts(" > "); set_color(WHITE, BLACK); }
static void run_cmd(char *line) {
    while (*line == ' ') line++;
    if (!*line) return;
    set_color(LGREY, BLACK);
    if (kstreq(line, "help")) {
        puts("  help      this list\n  about     what this is\n  mem       memory info\n  uptime    time since boot\n");
        puts("  echo X    print X\n  calc A + B  maths (+ - * / %)\n  color N   text colour 1-15\n  logo      show the logo\n");
        puts("  clear     clear the screen\n  reboot    restart\n  halt      stop the CPU\n");
    } else if (kstreq(line, "about")) {
        puts("  Tenketsu Kernel 0.1, a 32-bit x86 kernel written from scratch.\n");
        puts("  Our own: boot code, GDT/IDT, interrupt handling, timer, keyboard driver,\n  screen driver, memory allocator and this shell. No Linux, no libc.\n");
    } else if (kstreq(line, "mem")) {
        puts("  RAM: "); putu(mem_total_kb / 1024); puts(" MB\n  kernel ends at "); puthex((uint32_t)kernel_end);
        puts("\n  heap now at    "); puthex(heap); putc('\n');
    } else if (kstreq(line, "uptime")) {
        uint32_t s = ticks / 100; puts("  "); putu(s / 3600); puts("h "); putu((s / 60) % 60); puts("m "); putu(s % 60); puts("s\n");
    } else if (kstarts(line, "echo ")) { puts("  "); puts(line + 5); putc('\n');
    } else if (kstarts(line, "calc ")) { puts("  "); calc(line + 5);
    } else if (kstarts(line, "color ")) { const char *p = line + 6; int c = katoi(&p); if (c > 0 && c < 16) { set_color((uint8_t)c, BLACK); puts("  colour changed\n"); }
    } else if (kstreq(line, "clear")) { clear();
    } else if (kstreq(line, "logo")) { logo();
    } else if (kstreq(line, "reboot")) { puts("  restarting...\n"); sleep_ms(300); uint8_t g = 0x02; while (g & 0x02) g = inb(0x64); outb(0x64, 0xFE);
    } else if (kstreq(line, "halt")) { puts("  CPU stopped. You can turn the computer off.\n"); __asm__ volatile("cli; hlt");
    } else { puts("  unknown command: "); puts(line); puts("  (type help)\n"); }
}

void kmain(uint32_t magic, struct mb_info *mb) {
    set_color(LGREY, BLACK); clear();
    gdt_init();
    idt_init();
    timer_init(100);
    __asm__ volatile("sti");
    mem_total_kb = (magic == 0x2BADB002 && (mb->flags & 1)) ? mb->mem_upper + 1024 : 0;
    heap = (uint32_t)kernel_end;
    char *line = kmalloc(128);

    putc('\n'); logo(); putc('\n');
    set_color(DGREY, BLACK);
    puts("  [ok] memory segments (GDT)\n  [ok] interrupts (IDT, PIC)\n  [ok] timer 100 Hz\n  [ok] keyboard\n  [ok] ");
    putu(mem_total_kb / 1024); puts(" MB RAM\n\n");
    set_color(LGREY, BLACK); puts("  Type "); set_color(WHITE, BLACK); puts("help"); set_color(LGREY, BLACK); puts(" to see what I can do.\n\n");

    for (;;) {
        prompt();
        int n = 0;
        for (;;) {
            char c = getch();
            if (c == '\n') { putc('\n'); break; }
            if (c == '\b') { if (n) { n--; putc('\b'); } continue; }
            if (n < 126 && c >= ' ') { line[n++] = c; putc(c); }
        }
        line[n] = 0;
        run_cmd(line);
    }
}
