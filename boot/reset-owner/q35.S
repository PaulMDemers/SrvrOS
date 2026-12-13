/* Q35 TCG only. RAM is available at reset. Identity-map the first 4 GiB
 * with supervisor pages, keep the ROM read-only and leave interrupts off. */
.section .text,"ax"
.code32
.global q35_memory_ready
q35_memory_ready:
    movl %edi,%esi
    movb $'R',%al
    outb %al,$0xe9
    movl $0x1000,%edi
    xorl %eax,%eax
    movl $(0x6000/4),%ecx
    rep stosl
    movl $0x2003,0x1000
    movl $0x3003,0x2000
    movl $0x4003,0x2008
    movl $0x5003,0x2010
    movl $0x6003,0x2018
    xorl %ecx,%ecx
    movl $0x83,%eax
1:  movl %eax,0x3000(,%ecx,8)
    addl $0x200000,%eax
    incl %ecx
    cmpl $2048,%ecx
    jne 1b
    andl $-3,0x6ff8
    movl $0x20,%eax
    movl %eax,%cr4
    movl $0x1000,%eax
    movl %eax,%cr3
    movl $0xc0000080,%ecx
    rdmsr
    orl $0x100,%eax
    wrmsr
    movl %cr0,%eax
    orl $0x80010000,%eax
    movl %eax,%cr0
    ljmpl $24,$long_entry
.code64
long_entry:
    movl $0x80000,%esp
    movl $bss_start,%edi
    movl $bss_size,%ecx
    xorl %eax,%eax
    rep stosb
    movl %ebp,%edi
    movl %ebx,%edx
    call srvr_reset_display
1:  hlt
    jmp 1b
