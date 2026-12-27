/* SrvrOS ET_EXEC with an embedded startup linker. Keep static TLS last. */
OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

PHDRS
{
    text PT_LOAD FILEHDR PHDRS FLAGS(5);
    dynamic PT_DYNAMIC FLAGS(6);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
    tls PT_TLS FLAGS(4);
    unwind PT_GNU_EH_FRAME FLAGS(4);
}

SECTIONS
{
    __srvros_elf_start = 0x500000;
    . = __srvros_elf_start + SIZEOF_HEADERS;

    .text : ALIGN(0x1000)
    {
        *(.text*)
        *(.plt .plt.*)
    } :text

    .rodata : ALIGN(0x1000)
    {
        *(.rodata*)
    } :rodata

    .eh_frame_hdr : { *(.eh_frame_hdr) } :rodata :unwind
    .eh_frame : { KEEP(*(.eh_frame)) } :rodata
    .gcc_except_table : { *(.gcc_except_table*) } :rodata

    .hash : { *(.hash) } :rodata
    .gnu.hash : { *(.gnu.hash) } :rodata
    .dynsym : { *(.dynsym) } :rodata
    .dynstr : { *(.dynstr) } :rodata
    .rela.dyn : { *(.rela.dyn) } :rodata
    .rela.plt : { *(.rela.plt) } :rodata

    .dynamic : ALIGN(0x1000) { *(.dynamic) } :data :dynamic
    .data : ALIGN(0x10)
    {
        *(.data*)
    } :data

    .init_array : ALIGN(0x10)
    {
        PROVIDE(__init_array_start = .);
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
        KEEP(*(.init_array))
        PROVIDE(__init_array_end = .);
    } :data

    .fini_array : ALIGN(0x10)
    {
        PROVIDE(__fini_array_start = .);
        KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*)))
        KEEP(*(.fini_array))
        PROVIDE(__fini_array_end = .);
    } :data

    /* Keep LLD's GOT out of the TLS program header, including when .tdata
       is empty and only zero-initialized TLS is present. */
    .got : ALIGN(0x8)
    {
        *(.got .got.* .igot .igot.*)
    } :data

    .tdata : ALIGN(0x10)
    {
        *(.tdata*)
    } :data :tls

    .tbss : ALIGN(0x10)
    {
        *(.tbss*)
    } :data :tls

    .bss : ALIGN(0x1000)
    {
        *(COMMON)
        *(.bss*)
    } :data
}
