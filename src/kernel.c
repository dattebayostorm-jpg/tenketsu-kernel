/*
 * Tenketsu OS 0.3 "Aurora" - written from scratch by Tenketsu Systems.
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
struct gdt_ptr { uint16_t limit; uint64_t base; } __attribute__((packed));
/* 64-bit kernel. Selectors: 0x08 kernel code (64-bit), 0x10 kernel data, 0x1B user code (32-bit compatibility mode,
   for 32-bit Linux and Windows programs), 0x23 user data, 0x28 TSS (takes 2 slots), 0x3B user FS (Windows TEB) */
static struct gdt_entry gdt[10];
struct tss_t { uint32_t r0; uint64_t rsp0, rsp1, rsp2, r1, ist[7], r2; uint16_t r3, iomap; } __attribute__((packed));
static struct tss_t tss;
static uint8_t kstack_irq[65536] __attribute__((aligned(16)));   /* kernel stack used when user programs are interrupted */
extern void tss_flush(void);
static struct gdt_ptr gp;
extern void gdt_flush(uint64_t);
static void gdt_set(int i, uint32_t base, uint32_t lim, uint8_t access, uint8_t gran) {
    gdt[i].base_lo = base & 0xFFFF; gdt[i].base_mid = (base >> 16) & 0xFF; gdt[i].base_hi = (base >> 24) & 0xFF;
    gdt[i].lim = lim & 0xFFFF; gdt[i].gran = (uint8_t)(((lim >> 16) & 0x0F) | (gran & 0xF0)); gdt[i].access = access;
}
static void gdt_init(void) {
    gp.limit = sizeof(gdt) - 1; gp.base = (uint64_t)&gdt;
    gdt_set(0, 0, 0, 0, 0);
    gdt_set(1, 0, 0xFFFFFFFF, 0x9A, 0xAF);   /* kernel code, 64-bit (L bit) */
    gdt_set(2, 0, 0xFFFFFFFF, 0x92, 0xCF);   /* kernel data */
    gdt_set(3, 0, 0xFFFFFFFF, 0xFA, 0xCF);   /* user code, 32-bit (ring 3, compatibility mode) */
    gdt_set(4, 0, 0xFFFFFFFF, 0xF2, 0xCF);   /* user data (ring 3) */
    for (uint32_t i = 0; i < sizeof(tss); i++) ((uint8_t *)&tss)[i] = 0;
    tss.rsp0 = (uint64_t)(kstack_irq + sizeof(kstack_irq)); tss.iomap = sizeof(tss);
    uint64_t tb = (uint64_t)&tss;
    gdt_set(5, (uint32_t)tb, sizeof(tss) - 1, 0x89, 0x00);     /* 64-bit TSS: low half */
    *(uint64_t *)&gdt[6] = tb >> 32;                           /* 64-bit TSS: high half of the base */
    gdt_set(7, 0, 0xFFF, 0xF2, 0x40);                          /* user FS segment (Windows thread block, set per program) */
    gdt_set(8, 0, 0xFFFFF, 0xF2, 0xCF);                        /* user GS: Linux thread-local storage (set_thread_area), base set per thread */
    gdt_flush((uint64_t)&gp);
    tss_flush();
}

/* ------------------------------------------------------------------ IDT + PIC + interrupt dispatch */
struct idt_entry { uint16_t off_lo; uint16_t sel; uint8_t ist; uint8_t flags; uint16_t off_mid; uint32_t off_hi, zero; } __attribute__((packed));
struct idt_ptr { uint16_t limit; uint64_t base; } __attribute__((packed));
static struct idt_entry idt[256];
static struct idt_ptr ip;
extern void idt_load(uint64_t);
/* saved by isr_common (64-bit) - for 32-bit user programs only the low halves matter */
struct regs { uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax, int_no, err, rip, cs, rflags, rsp, ss; };

#define ISRS X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19) \
             X(32) X(33) X(34) X(35) X(36) X(37) X(38) X(39) X(40) X(41) X(42) X(43) X(44) X(45) X(46) X(47) X(128) X(129)
#define X(n) extern void isr##n(void);
ISRS
#undef X

static void idt_set(int n, uint64_t h) {
    idt[n].off_lo = h & 0xFFFF; idt[n].off_mid = (h >> 16) & 0xFFFF; idt[n].off_hi = (uint32_t)(h >> 32);
    idt[n].sel = 0x08; idt[n].ist = 0; idt[n].zero = 0; idt[n].flags = 0x8E;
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
    ip.limit = sizeof(idt) - 1; ip.base = (uint64_t)&idt;
#define X(n) idt_set(n, (uint64_t)isr##n);
    ISRS
#undef X
    idt[128].flags = 0xEE;                  /* int 0x80 may be called from user mode (DPL 3) */
    pic_remap();
    idt_load((uint64_t)&ip);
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
#define K_CA 0x15
#define K_CC 0x16
#define K_CX 0x17
#define K_CZ 0x18
#define K_CS 0x19
#define K_CF 0x1A
#define K_CY 0x1C
#define K_CN 0x1D
static const char km[128] = { 0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' ' };
static const char kms[128] = { 0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' ' };
static volatile char kbuf[256];
static volatile uint8_t khead, ktail;
static int shift, caps, e0, ctrl, alt, super, super_used;
/* shortcuts (Windows-style) go to their own queue */
enum { SC_NONE, SC_WIN_D, SC_WIN_E, SC_WIN_L, SC_WIN_DOT, SC_WIN_V, SC_WIN_LEFT, SC_WIN_RIGHT, SC_WIN_UP, SC_WIN_DOWN,
       SC_ALT_TAB, SC_ALT_F4, SC_CTRL_ALT_DEL, SC_PRTSC, SC_WIN, SC_CTRL_V, SC_ALT_UP, SC_ALT_SHIFT_TAB, SC_WIN_I, SC_WIN_A, SC_WIN_N, SC_WIN_PLUS, SC_WIN_MINUS, SC_WIN_CTRL_O, SC_F2, SC_CTRL_SHIFT_C,
       SC_WIN_TAB, SC_WIN_CTRL_D, SC_WIN_CTRL_LEFT, SC_WIN_CTRL_RIGHT, SC_WIN_CTRL_F4, SC_WIN_W, SC_WIN_R, SC_WIN_X, SC_WIN_Z, SC_WIN_S,
       SC_WIN_1, SC_WIN_2, SC_WIN_3, SC_WIN_4, SC_WIN_5, SC_WIN_6, SC_WIN_7, SC_WIN_8, SC_WIN_9, SC_WIN_C };
static volatile uint8_t scq[32]; static volatile uint8_t sc_head, sc_tail;
static void sc_push(int s) { uint8_t n = (uint8_t)((sc_head + 1) & 31); if (n != sc_tail) { scq[sc_head] = (uint8_t)s; sc_head = n; } }
static void kb_feed(uint8_t sc);
static void kb_irq(void) { kb_feed(inb(0x60)); }
static void kb_feed(uint8_t sc) {                   /* one scancode, from the PS/2 keyboard or translated from USB */
    if (sc == 0xE0) { e0 = 1; return; }
    int ext = e0; e0 = 0;
    int rel = sc & 0x80; uint8_t k = sc & 0x7F;
    if (!ext && (k == 0x2A || k == 0x36)) { shift = !rel; return; }
    if (ext && k == 0x2A) return;                         /* fake shift around PrintScreen */
    if (k == 0x1D) { ctrl = !rel; return; }
    if (k == 0x38) { alt = !rel; if (rel) sc_push(SC_ALT_UP); return; }
    if (ext && (k == 0x5B || k == 0x5C)) {                /* Windows / Super key */
        if (!rel) { super = 1; super_used = 0; } else { if (!super_used) sc_push(SC_WIN); super = 0; }
        return;
    }
    if (!rel && k == 0x3A) { caps = !caps; return; }
    if (rel) return;                                      /* key released */
    if (ext && k == 0x37) { sc_push(SC_PRTSC); return; }  /* PrintScreen */
    if (super) {
        super_used = 1;
        if (ctrl && k == 0x20) { sc_push(SC_WIN_CTRL_D); return; }          /* Windows 11 extras */
        if (ctrl && k == 0x4B) { sc_push(SC_WIN_CTRL_LEFT); return; }
        if (ctrl && k == 0x4D) { sc_push(SC_WIN_CTRL_RIGHT); return; }
        if (ctrl && k == 0x3E) { sc_push(SC_WIN_CTRL_F4); return; }
        if (k == 0x0F) { sc_push(SC_WIN_TAB); return; }
        if (k == 0x11) { sc_push(SC_WIN_W); return; }
        if (k == 0x13) { sc_push(SC_WIN_R); return; }
        if (k == 0x2D) { sc_push(SC_WIN_X); return; }
        if (k == 0x2C) { sc_push(SC_WIN_Z); return; }
        if (k == 0x1F) { sc_push(SC_WIN_S); return; }
        if (k == 0x2E) { sc_push(SC_WIN_C); return; }                     /* Tenketsu One panel */
        if (k >= 0x02 && k <= 0x0A) { sc_push(SC_WIN_1 + (k - 0x02)); return; }
        if (k == 0x20) sc_push(SC_WIN_D); else if (k == 0x12) sc_push(SC_WIN_E); else if (k == 0x26) sc_push(SC_WIN_L);
        else if (k == 0x34) sc_push(SC_WIN_DOT); else if (k == 0x2F) sc_push(SC_WIN_V); else if (k == 0x17) sc_push(SC_WIN_I);
        else if (k == 0x1E) sc_push(SC_WIN_A); else if (k == 0x31) sc_push(SC_WIN_N);
        else if (k == 0x0D || k == 0x4E) sc_push(SC_WIN_PLUS); else if (k == 0x0C || k == 0x4A) sc_push(SC_WIN_MINUS);
        else if (k == 0x18 && ctrl) sc_push(SC_WIN_CTRL_O);
        else if (k == 0x4B) sc_push(SC_WIN_LEFT); else if (k == 0x4D) sc_push(SC_WIN_RIGHT); else if (k == 0x48) sc_push(SC_WIN_UP); else if (k == 0x50) sc_push(SC_WIN_DOWN);
        return;
    }
    if (alt && k == 0x0F) { sc_push(shift ? SC_ALT_SHIFT_TAB : SC_ALT_TAB); return; }
    if (alt && k == 0x3E) { sc_push(SC_ALT_F4); return; }
    if (ctrl && alt && ext && k == 0x53) { sc_push(SC_CTRL_ALT_DEL); return; }
    if (ctrl && k == 0x2F) { sc_push(SC_CTRL_V); return; }
    if (ctrl && shift && k == 0x2E) { sc_push(SC_CTRL_SHIFT_C); return; }
    if (!ext && k == 0x3C) { sc_push(SC_F2); return; }
    if (ctrl) {                                           /* Ctrl+letter -> control codes the apps understand */
        char cc = 0;
        if (k == 0x1E) cc = 0x15; else if (k == 0x2E) cc = 0x16; else if (k == 0x2D) cc = 0x17; else if (k == 0x2C) cc = 0x18;
        else if (k == 0x1F) cc = 0x19; else if (k == 0x21) cc = 0x1A; else if (k == 0x15) cc = 0x1C; else if (k == 0x31) cc = 0x1D;
        else if (k == 0x20) cc = 0x04;                    /* Ctrl+D: end of input for programs */
        if (cc) kbuf[khead++] = cc;
        return;
    }
    char c = 0;
    if (k == 0x48) c = K_UP; else if (k == 0x50) c = K_DOWN; else if (k == 0x4B) c = K_LEFT; else if (k == 0x4D) c = K_RIGHT;
    else if (!ext) {
        c = shift ? kms[k] : km[k];
        if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32); else if (caps && c >= 'A' && c <= 'Z' && shift) c = (char)(c + 32);
    }
    if (ext && k == 0x1C) c = 10;                         /* keypad Enter */
    if (c) { kbuf[khead++] = c; }
}
static int haskey(void) { return khead != ktail; }
static void task_yield(void);
static void tasks_reap(void);
static char getch(void) { while (khead == ktail) { tasks_reap(); task_yield(); __asm__ volatile("hlt"); } return kbuf[ktail++]; }

/* ------------------------------------------------------------------ mouse (PS/2) */
static volatile int mx, my, mbtn, mmoved, mwheel; static int mplen = 3;
struct mevent { uint8_t type; int16_t x, y; };      /* type: 0 left up, 1 left down, 2 right up, 3 right down */
static volatile struct mevent mev[256];
static volatile uint8_t mev_head, mev_tail;
static int MW = 1024, MH = 768;
static uint8_t mpkt[4];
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
    m_write(0xF3); m_write(200); m_write(0xF3); m_write(100); m_write(0xF3); m_write(80);   /* IntelliMouse knock: unlocks the wheel */
    m_wait_w(); outb(0x64, 0xD4); m_wait_w(); outb(0x60, 0xF2); m_wait_r(); (void)inb(0x60); m_wait_r();
    if (inb(0x60) == 3) mplen = 4;
    m_write(0xF4);                                         /* start sending movement packets */
    for (int i = 0; i < 64 && (inb(0x64) & 1); i++) (void)inb(0x60);   /* throw away leftover replies */
    mx = MW / 2; my = MH / 2; mcycle = 0;
    __asm__ volatile("sti");
}
static void mouse_feed(int dx, int dy, int nb, int wheel);
static void mouse_irq(void) {
    uint8_t st = inb(0x64);
    if (!(st & 1)) return;                                 /* nothing to read */
    uint8_t b = inb(0x60);
    if (!(st & 0x20)) return;                              /* that byte came from the keyboard side, not the mouse */
    if (b == 0xFA && mcycle == 0) return;                  /* a late "acknowledged" reply, not movement */
    if (mcycle == 0 && !(b & 8)) return;                  /* out of sync: the first byte always has bit 3 set */
    mpkt[mcycle++] = b;
    if (mcycle < mplen) return;
    mcycle = 0;
    if (mpkt[0] & 0xC0) return;                            /* overflow: drop it */
    int dx = (int)mpkt[1] - ((mpkt[0] << 4) & 0x100);
    int dy = (int)mpkt[2] - ((mpkt[0] << 3) & 0x100);
    mouse_feed(dx, -dy, mpkt[0] & 7, mplen == 4 ? ((int)(mpkt[3] & 0x0F) ^ 8) - 8 : 0);
}
static void mouse_feed(int dx, int dy, int nb, int wheel) {   /* movement from PS/2 or USB (dy: down is positive) */
    int x = mx + dx, y = my + dy;
    if (x < 0) x = 0; if (y < 0) y = 0; if (x >= MW) x = MW - 1; if (y >= MH) y = MH - 1;
    int ob = mbtn;
    mx = x; my = y; mbtn = nb; mmoved = 1;
    mwheel += wheel;
    /* queue button changes so a quick click is never lost, however long a frame takes to draw */
    for (int b = 0; b < 2; b++) if ((nb ^ ob) & (1 << b)) {
        uint8_t n = (uint8_t)(mev_head + 1);
        if (n != mev_tail) { mev[mev_head].type = (uint8_t)(b * 2 + ((nb >> b) & 1)); mev[mev_head].x = (int16_t)x; mev[mev_head].y = (int16_t)y; mev_head = n; }
    }
}

/* ------------------------------------------------------------------ CPU exceptions + interrupt dispatch */
static const char *EXC[] = { "Divide by zero", "Debug", "NMI", "Breakpoint", "Overflow", "Bound range", "Invalid opcode", "No FPU",
    "Double fault", "Coprocessor", "Bad TSS", "Segment not present", "Stack fault", "General protection fault", "Page fault", "Reserved",
    "FPU error", "Alignment check", "Machine check", "SIMD error" };
static int gfx_on;
static void panic_screen(const char *msg, uint32_t err);
static void syscall_handler(struct regs *r);
static void user_crash(struct regs *r);
static int tcur, need_resched;                   /* multitasking (sched.c) */
static struct regs *sched_switch(struct regs *r);
static void sched_tick(void);
static int slice_over(void);
static int vm_fault(uint64_t err);
static void ser_hex(const char *label, uint64_t v) {     /* crash details to the serial port (COM1), for debugging */
    for (const char *p = label; *p; p++) { while (!(inb(0x3F8 + 5) & 0x20)) ; outb(0x3F8, (uint8_t)*p); }
    for (int i = 60; i >= 0; i -= 4) { while (!(inb(0x3F8 + 5) & 0x20)) ; outb(0x3F8, (uint8_t)"0123456789ABCDEF"[(v >> i) & 15]); }
    while (!(inb(0x3F8 + 5) & 0x20)) ;
    outb(0x3F8, 10);
}
struct regs *isr_handler(struct regs *r) {        /* returns the register frame to resume (maybe another task's) */
    if (r->int_no == 128) syscall_handler(r);
    else if (r->int_no == 129) need_resched = 1;                   /* the desktop hands the CPU to programs */
    else if (r->int_no == 14 && vm_fault(r->err)) { }              /* not present: first touch of heap/stack; write (error bit 1): copy-on-write */
    else if (r->int_no < 32 && (r->cs & 3) == 3) user_crash(r);   /* a program crashed: stop just that program */
    else if (r->int_no < 32) {
        ser_hex("PANIC int=", r->int_no); ser_hex("PANIC rip=", r->rip); ser_hex("PANIC rsp=", r->rsp); ser_hex("PANIC err=", r->err);
        panic_screen(r->int_no < 20 ? EXC[r->int_no] : "exception", r->err); for (;;) __asm__ volatile("cli; hlt");
    } else {
        if (r->int_no == 32) { ticks++; sched_tick(); if (tcur && (r->cs & 3) == 3 && slice_over()) need_resched = 1; }   /* pre-empt programs */
        else if (r->int_no == 33) kb_irq();
        else if (r->int_no == 44) mouse_irq();
        if (r->int_no >= 40) outb(0xA0, 0x20);
        outb(0x20, 0x20);                    /* tell the PIC we're done */
    }
    /* a write fault inside a system call is a nested interrupt: finish it, do not switch tasks mid-call */
    if (need_resched && !(r->int_no == 14 && (r->cs & 3) == 0)) { need_resched = 0; return sched_switch(r); }
    return r;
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
extern char kernel_start[], kernel_end[];
static uint32_t heap, heap_start, mem_total_kb;
extern uint8_t stack_bottom[];
/* fill the unused part of the kernel stack with a pattern so we can measure the deepest use */
static void stack_guard_init(void) { uint8_t *sp; sp = (uint8_t *)__builtin_frame_address(0); for (uint8_t *p = stack_bottom; p < sp - 256; p++) *p = 0x5A; }
static uint32_t stack_used(void) { uint32_t i = 0; while (i < 1048576 && stack_bottom[i] == 0x5A) i++; return 1048576 - i; }
#include "mm.c"
#include "vm.c"

/* ------------------------------------------------------------------ the shell (tsh): works in text mode and in the Terminal app */
static int want_open = -1;              /* "open paint" in the Terminal asks the desktop to open an app */
static int (*extra_cmd)(char *);        /* the desktop adds file + app commands here */
static void logo(void) {
    set_color(LCYAN, BLACK);
    center("      .:::::::::.      ", LGREY);
    center("   .:::'       ':::.   ", LGREY);
    center("  ::'    .:::::.    '::  ", LCYAN);
    center("  ::    :::::::::    ::  ", LCYAN);
    center("  ::.    ':::::'    .::  ", LCYAN);
    center("   ':::.       .:::'   ", LGREY);
    center("      ':::::::::'      ", LGREY);
    center("T E N K E T S U   O S   0 . 3", WHITE);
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
    puts("        .:::.        "); set_color(WHITE, BLACK); puts("Tenketsu OS 0.3\n"); set_color(LGREY, BLACK);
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
        puts("  ls  cat X  rm X  touch X  write X text   (files)\n");
        puts("  open X    open an app        apps      list the apps\n");
        puts("  logo      the logo            clear     clear the screen\n");
        puts("  reboot    restart             halt      stop the CPU\n");
    } else if (kstreq(line, "about")) {
        puts("  Tenketsu OS 0.3: a 32-bit x86 operating system written from scratch.\n");
        puts("  Our own boot code, interrupts, timer, keyboard + mouse drivers, graphics,\n");
        puts("  window manager, apps and this shell. No Linux, no libc.\n");
    } else if (kstreq(line, "mem")) {
        puts("  RAM: "); putu(mem_total_kb / 1024); puts(" MB\n  kernel ends at "); puthex((uint32_t)kernel_end);
        puts("\n  heap used:     "); putu((heap - heap_start) / 1024); puts(" KB\n");
        puts("  heap reusable: "); putu(kheap_free_bytes() / 1024); puts(" KB in freed blocks ("); putu(kh_live); puts(" live blocks)\n");
        puts("  page frames:   "); putu(pmm_total - pmm_used); puts(" free of "); putu(pmm_total); puts(" (4 KB each)\n");
    } else if (kstreq(line, "uptime")) { puts("  "); show_uptime(); putc('\n');
    } else if (kstreq(line, "date")) { show_date();
    } else if (kstreq(line, "sysinfo") || kstreq(line, "neofetch")) { sysinfo();
    } else if (kstreq(line, "whoami")) { puts("  tenketsu\n");
    } else if (kstarts(line, "echo ")) { puts("  "); puts(line + 5); putc('\n');
    } else if (kstarts(line, "calc ")) { puts("  "); calc(line + 5);
    } else if (kstarts(line, "color ")) { const char *p = line + 6; int c = katoi(&p); if (c > 0 && c < 16) { set_color((uint8_t)c, BLACK); puts("  colour changed\n"); }
    } else if (kstreq(line, "clear")) { clear();
    } else if (kstreq(line, "logo")) { logo();
    } else if (kstreq(line, "reboot")) { puts("  restarting...\n"); sleep_ms(300); uint8_t g = 0x02; while (g & 0x02) g = inb(0x64); outb(0x64, 0xFE);
    } else if (kstreq(line, "halt")) { puts("  CPU stopped. You can turn the computer off.\n"); __asm__ volatile("cli; hlt");
    } else if (!(extra_cmd && extra_cmd(line))) { puts("  unknown command: "); puts(line); puts("  (type help)\n"); }
}

#include "desktop.c"
