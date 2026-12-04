/* 32-bit Windows user runtime, linked at WU_ADDR (0x0E000000) and turned into a flat binary */
OUTPUT_FORMAT(elf32-i386)
ENTRY(wu_start)
SECTIONS {
    . = 0x0E000000;
    .hdr : { KEEP(*(.hdr)) }
    .text : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
