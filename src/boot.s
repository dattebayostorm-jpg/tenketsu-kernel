/* Tenketsu OS: entry point. GRUB (multiboot) loads us, we set up a stack and jump to C. */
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

.section .bss
.align 16
.global stack_bottom
stack_bottom:
.skip 1048576              /* 1 MB kernel stack (64 KB overflowed into .data) */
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
