/* Tenketsu Kernel: entry point. GRUB (multiboot) loads us, we set up a stack and jump to C. */
.set MB_MAGIC,    0x1BADB002
.set MB_FLAGS,    (1<<0) | (1<<1)          /* align modules, give us a memory map */
.set MB_CHECKSUM, -(MB_MAGIC + MB_FLAGS)

.section .multiboot
.align 4
.long MB_MAGIC
.long MB_FLAGS
.long MB_CHECKSUM

.section .bss
.align 16
stack_bottom:
.skip 32768
stack_top:

.section .text
.global _start
.type _start, @function
_start:
    mov $stack_top, %esp
    push %ebx                 /* multiboot info pointer */
    push %eax                 /* multiboot magic */
    call kmain
    cli
1:  hlt
    jmp 1b
