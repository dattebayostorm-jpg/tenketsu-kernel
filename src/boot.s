/* Tenketsu OS: entry point. GRUB (multiboot) starts us in 32-bit protected mode; we build page tables,
   switch the CPU into 64-bit long mode, and jump to C. The first 4 GB are identity-mapped with 2 MB pages
   (kernel only: each program gets its own page tables, see vm.c). */
.set MB_MAGIC,    0x1BADB002
.set MB_FLAGS,    (1<<0) | (1<<1) | (1<<2)  /* align modules, memory map, and a graphics mode please */
.set MB_CHECKSUM, -(MB_MAGIC + MB_FLAGS)

.section .multiboot
.align 4
.long MB_MAGIC
.long MB_FLAGS
.long MB_CHECKSUM
.long 0, 0, 0, 0, 0       /* address fields (unused: we are an ELF) */
.long 0                   /* mode type: linear framebuffer */
.long 1024                /* width */
.long 768                 /* height */
.long 32                  /* bits per pixel */
.align 8
.ascii "TKBOOT64"           /* Tenketsu Boot (UEFI) looks for this, then jumps to the address below */
.quad _start64

.section .bss
.align 4096
.global pml4
.global pdpt
.global pds
pml4:   .skip 4096
pdpt:   .skip 4096
pds:    .skip 4096 * 4
.align 16
.global stack_bottom
stack_bottom:
.skip 1048576              /* 1 MB kernel stack */
stack_top:
mb_magic: .skip 4
mb_info:  .skip 4

.section .rodata
.align 16
gdt64:
    .quad 0
    .quad 0x00AF9A000000FFFF  /* 0x08: 64-bit code */
    .quad 0x00CF92000000FFFF  /* 0x10: data */
gdt64_ptr:
    .word gdt64_ptr - gdt64 - 1
    .quad gdt64

.section .text
.code32
.global _start
.type _start, @function
_start:
    cli
    mov $stack_top, %esp
    mov %eax, mb_magic
    mov %ebx, mb_info

    /* page tables: PML4[0] -> PDPT; PDPT[0..3] -> 4 page directories; each PD entry = 2 MB page */
    mov $pdpt, %eax
    or $7, %eax               /* present, writable, user */
    mov %eax, pml4
    mov %eax, pml4+256*8      /* same tables at 0xFFFF800000000000: the kernel's direct view of all physical memory */
    mov $0, %ecx
1:  mov %ecx, %eax
    shl $12, %eax
    add $pds, %eax
    or $7, %eax
    mov %eax, pdpt(,%ecx,8)
    inc %ecx
    cmp $4, %ecx
    jne 1b
    mov $0, %ecx              /* 2048 entries x 2 MB = 4 GB */
2:  mov %ecx, %eax
    shl $21, %eax
    or $0x83, %eax            /* present, writable, 2 MB page, kernel only (programs get their own tables) */
    mov %eax, pds(,%ecx,8)
    mov %ecx, %eax
    shr $11, %eax             /* high dword of the address (always 0 below 4 GB) */
    movl $0, pds+4(,%ecx,8)
    inc %ecx
    cmp $2048, %ecx
    jne 2b

    mov $pml4, %eax
    mov %eax, %cr3
    mov %cr4, %eax
    or $(1<<5) | (1<<9) | (1<<10), %eax   /* PAE, and allow SSE for user programs (OSFXSR, OSXMMEXCPT) */
    mov %eax, %cr4
    mov $0xC0000080, %ecx     /* EFER: long mode enable */
    rdmsr
    or $(1<<8), %eax
    wrmsr
    mov %cr0, %eax
    and $~(1<<2), %eax        /* no FPU emulation */
    or $(1<<31) | (1<<1), %eax  /* paging + monitor coprocessor */
    mov %eax, %cr0
    lgdt gdt64_ptr
    ljmp $0x08, $long_start

.code64
/* entry from Tenketsu Boot (UEFI): already in 64-bit mode; rdi = magic, rsi = boot info. Build our own page tables. */
.global _start64
_start64:
    cli
    mov $stack_top, %rsp
    mov %edi, mb_magic(%rip)
    mov %esi, mb_info(%rip)
    lea pdpt(%rip), %rax
    or $7, %rax
    mov %rax, pml4(%rip)
    mov %rax, pml4+256*8(%rip)
    xor %rcx, %rcx
4:  mov %rcx, %rax
    shl $12, %rax
    lea pds(%rip), %rdx
    add %rdx, %rax
    or $7, %rax
    lea pdpt(%rip), %rdx
    mov %rax, (%rdx,%rcx,8)
    inc %rcx
    cmp $4, %rcx
    jne 4b
    xor %rcx, %rcx
5:  mov %rcx, %rax
    shl $21, %rax
    or $0x83, %rax
    lea pds(%rip), %rdx
    mov %rax, (%rdx,%rcx,8)
    inc %rcx
    cmp $2048, %rcx
    jne 5b
    lea pml4(%rip), %rax
    mov %rax, %cr3
    lgdt gdt64_ptr(%rip)
    pushq $0x08
    lea long_start(%rip), %rax
    push %rax
    lretq
long_start:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    mov %ax, %ss
    mov $stack_top, %rsp
    fninit
    mov mb_magic(%rip), %edi  /* kmain(magic, multiboot info) */
    mov mb_info(%rip), %esi
    call kmain
    cli
3:  hlt
    jmp 3b

/* ---------------------------------------------------------------- other CPU cores (smp.c)
   This trampoline is copied to a free page below 1 MB (AP_BASE, 0x8000 normally). A core woken with
   INIT + SIPI starts here in 16-bit real mode; it climbs to protected mode, turns on long mode with the
   kernel's page tables, takes the stack smp.c left in ap_stack and calls ap_entry. Addresses are
   computed for the copy, so smp.c must copy it to exactly AP_BASE. */
.set AP_BASE, 0x8000
.section .rodata
.global ap_tramp_start
.global ap_tramp_end
.code16
ap_tramp_start:
    cli
    xor %ax, %ax
    mov %ax, %ds
    lgdtl (ap_gdtr - ap_tramp_start + AP_BASE)
    mov %cr0, %eax
    or $1, %eax
    mov %eax, %cr0
    ljmpl $0x08, $(ap_pm - ap_tramp_start + AP_BASE)
.code32
ap_pm:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov (ap_cr3 - ap_tramp_start + AP_BASE), %eax
    mov %eax, %cr3
    mov %cr4, %eax
    or $(1<<5) | (1<<9) | (1<<10), %eax
    mov %eax, %cr4
    mov $0xC0000080, %ecx
    rdmsr
    or $(1<<8), %eax
    wrmsr
    mov %cr0, %eax
    and $~(1<<2), %eax
    or $(1<<31) | (1<<1), %eax
    mov %eax, %cr0
    ljmp $0x18, $(ap_lm - ap_tramp_start + AP_BASE)
.code64
ap_lm:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov (ap_stack - ap_tramp_start + AP_BASE), %rsp
    mov (ap_entry - ap_tramp_start + AP_BASE), %rax
    call *%rax
2:  cli
    hlt
    jmp 2b
.align 8
ap_gdt:
    .quad 0
    .quad 0x00CF9A000000FFFF      /* 0x08: 32-bit code */
    .quad 0x00CF92000000FFFF      /* 0x10: data */
    .quad 0x00AF9A000000FFFF      /* 0x18: 64-bit code */
ap_gdtr:
    .word 31
    .long ap_gdt - ap_tramp_start + AP_BASE
.align 8
.global ap_cr3_off
.set ap_cr3_off, ap_cr3 - ap_tramp_start
ap_cr3:   .quad 0
.global ap_stack_off
.set ap_stack_off, ap_stack - ap_tramp_start
ap_stack: .quad 0
.global ap_entry_off
.set ap_entry_off, ap_entry - ap_tramp_start
ap_entry: .quad 0
ap_tramp_end:
