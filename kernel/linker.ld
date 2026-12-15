OUTPUT_FORMAT(elf64-x86-64)
ENTRY(kmain)

PHDRS
{
    limine_requests PT_LOAD;
    text PT_LOAD;
    rodata PT_LOAD;
    data PT_LOAD;
}

SECTIONS
{
    . = 0xffffffff80000000;

    .limine_requests : {
        KEEP(*(.limine_requests_start))
        KEEP(*(.limine_requests))
        KEEP(*(.limine_requests_end))
    } :limine_requests

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .text : {
        PROVIDE_HIDDEN(__air61_sample_text_begin = .);
        *(.text.air61_sample)
        PROVIDE_HIDDEN(__air61_sample_text_end = .);
        PROVIDE_HIDDEN(__bcm4360_test_start = .);
        *(.text.bcm4360_test)
        PROVIDE_HIDDEN(__bcm4360_test_end = .);
        PROVIDE_HIDDEN(__bcm4360_start = .);
        *air72-bcm4360/sta.o(.text .text.*)
        PROVIDE_HIDDEN(__bcm4360_end = .);
        *(.text .text.*)
    } :text

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .rodata : {
        *(.rodata .rodata.*)
    } :rodata

    .note.gnu.build-id : {
        *(.note.gnu.build-id)
    } :rodata

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .data : {
        *(.data .data.*)
    } :data

    .bss : {
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note .note.*)
    }
}

