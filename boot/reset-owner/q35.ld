OUTPUT_FORMAT(elf64-x86-64)
ENTRY(reset_vector)
SECTIONS {
    .bss 0x10000 (NOLOAD) : { bss_start = .; *(.bss .bss.* COMMON) }
    bss_size = SIZEOF(.bss);
    ASSERT(bss_size <= 0x10000, "reset BSS too large")
    .text 0xffff0000 : { KEEP(*(.start)) *(.text .text.*) *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    ASSERT(SIZEOF(.data) == 0, "reset image must not need initialized RAM")
    .reset 0xfffffff0 : { KEEP(*(.reset)) . = 15; BYTE(0xff) }
    /DISCARD/ : { *(.comment .note* .eh_frame*) }
}
