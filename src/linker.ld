OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
SECTIONS {
    /* 32 MB, not the classic 1 MB: UEFI firmware keeps memory around 8 MB (ACPI NVS on OVMF, other
       pieces on real laptops). The kernel heap follows the image and must end below 128 MB (user programs). */
    . = 32M;
    kernel_start = .;
    .text BLOCK(4K) : ALIGN(4K) { *(.multiboot) *(.text*) }
    .rodata BLOCK(4K) : ALIGN(4K) { *(.rodata*) }
    .data BLOCK(4K) : ALIGN(4K) { *(.data*) }
    .bss BLOCK(4K) : ALIGN(4K) { *(COMMON) *(.bss*) }
    kernel_end = .;
    ASSERT(kernel_end < 0x6000000, "kernel image too big: it must end below 96 MB to leave room for the heap")
}
