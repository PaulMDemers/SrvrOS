/* Execute in place. No stack, writable memory, firmware service or PCI
 * configuration data write before the board-specific DRAM boundary.
 * Enter only from this image's reset vector. No EFI entry point. */
#ifdef SRVROS_AIR72_CAR
/* The coreboot port supplies reset, GDT and cache-as-RAM. Share the
 * exact pre-memory census without installing a second reset vector. */
.section .text.air72_census,"ax"
.code32
.global air72_census
air72_census:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
#else
.section .reset,"ax"
.code16
.global reset_vector
reset_vector:
    jmp reset_start
.section .start,"ax"
reset_start:
    cli
    cld
    lgdtl %cs:(gdtr-reset_start)
    movl %cr0,%eax
    orl $1,%eax
    movl %eax,%cr0
    ljmpl $8,$premem
.balign 8
gdt:
    .quad 0,0x00cf9b000000ffff,0x00cf93000000ffff,0x00af9b000000ffff
gdtr:
    .short gdtr-gdt-1
    .long gdt

.code32
#endif
/* ESI = mechanism 1 selector. Preserve all registers except EAX, EDX. */
.macro read_cfg reg
    leal \reg(%esi),%eax
    movw $0xcf8,%dx
    outl %eax,%dx
    movw $0xcfc,%dx
    inl %dx,%eax
.endm

#ifndef SRVROS_AIR72_CAR
premem:
    movw $16,%ax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%ss
#endif
flat_entry:
    movl $0x80000000,%esi
    read_cfg 0
#ifdef SRVROS_RESET_Q35
    cmpl $0x29c08086,%eax
#else
    cmpl $0x16048086,%eax
#endif
    jne bad_host
    movl %eax,%ebp
#ifndef SRVROS_RESET_Q35
    xorl %eax,%eax
    cpuid
    testl %eax,%eax
    jz bad_host
    cmpl $0x756e6547,%ebx
    jne bad_host
    cmpl $0x49656e69,%edx
    jne bad_host
    cmpl $0x6c65746e,%ecx
    jne bad_host
    movl $1,%eax
    cpuid
    testl $32,%edx
    jz bad_host
    cmpl $0x306d4,%eax
    jne bad_host
    testl $0x80000000,%ecx
    jnz bad_host
    movl $0x1b,%ecx
    rdmsr
    testl $0x100,%eax
    jz bad_host
    /* Refuse a prior SMI on this BSP. Zero cannot exclude a future SMI. */
    movl $0x34,%ecx
    rdmsr
    testl %eax,%eax
    jnz bad_host
    movl $0x8000f800,%esi
    read_cfg 0
    cmpl $0x9cc38086,%eax
    jne bad_host
#endif
    movl $0x80001000,%esi
    read_cfg 0
#ifdef SRVROS_RESET_Q35
    cmpl $0x11111234,%eax
#else
    cmpl $0x16268086,%eax
#endif
    jne bad_display
    movl %eax,%edi
    read_cfg 8
#ifdef SRVROS_RESET_Q35
    shrl $16,%eax
    cmpl $0x0300,%eax
#else
    cmpl $0x03000009,%eax
#endif
    jne bad_display
    read_cfg 4
    testw $7,%ax
    jnz bad_display
    /* Do not inherit an assigned BAR or an enabled expansion ROM. */
    read_cfg 0x10
#ifdef SRVROS_RESET_Q35
    cmpl $8,%eax
#else
    cmpl $4,%eax
#endif
    jnz bad_display
    read_cfg 0x14
    testl %eax,%eax
    jnz bad_display
    read_cfg 0x18
#ifdef SRVROS_RESET_Q35
    testl %eax,%eax
#else
    cmpl $12,%eax
#endif
    jnz bad_display
    read_cfg 0x1c
    testl %eax,%eax
    jnz bad_display
    read_cfg 0x20
#ifdef SRVROS_RESET_Q35
    testl %eax,%eax
#else
    cmpl $1,%eax
#endif
    jnz bad_display
    read_cfg 0x24
    testl %eax,%eax
    jnz bad_display
    read_cfg 0x30
    testl %eax,%eax
    jnz bad_display

    /* All 256 bus-zero functions, including holes and nonzero functions.
     * Never adopt an already routed bridge or clear an inherited master.
     * This observes configuration only. No posted-write drain is implied. */
    movl $0x80000000,%esi
    xorl %ebx,%ebx
scan:
    read_cfg 0
    cmpl $0x80000000,%esi
    jne 1f
    cmpl %ebp,%eax
    jne bad_host
1:  cmpl $0x80001000,%esi
    jne 1f
    cmpl %edi,%eax
    jne bad_display
1:
#ifndef SRVROS_RESET_Q35
    cmpl $0x8000f800,%esi
    jne 1f
    cmpl $0x9cc38086,%eax
    jne bad_host
1:
#endif
    cmpl $-1,%eax
    je next
    testw %ax,%ax
    jz bad_peer
    cmpw $-1,%ax
    je bad_peer
    incl %ebx
    read_cfg 4
#ifdef SRVROS_AIR72_CAR
    /* PCH initialization uses LPC and SMBus I/O. Neither may master. */
    cmpl $0x8000f800,%esi
    je 1f
    cmpl $0x8000fb00,%esi
    jne 2f
1:  andw $0xfffe,%ax
2:
#endif
    testw $7,%ax
    jnz bad_peer
    read_cfg 12
    shrl $16,%eax
    andl $0x7f,%eax
    jz next
    cmpl $1,%eax
    jne bad_peer
    read_cfg 0x18
    testl $0x00ffffff,%eax
    jnz bad_peer
next:
    addl $256,%esi
    cmpl $0x80010000,%esi
    jne scan
    /* EBP = host, EDI = display, EBX = number present. CPU control
     * continues directly. Never deserialize a claim from guest memory. */
#ifdef SRVROS_RESET_Q35
    jmp q35_memory_ready
#else
    movl $0x34,%ecx
    rdmsr
    testl %eax,%eax
    jnz bad_host
#ifdef SRVROS_AIR72_CAR
    movl %ebx,%eax
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
#else
    /* Deliberately unresolved until there is an audited board port.
     * Cold-reset provenance, SMI/ME policy and memory training must be
     * established by that port before using any graphics address. */
air72_boundary:
    jmp air72_board_premem
#endif
#endif
bad_host:
    movb $'H',%al
    jmp refuse
bad_display:
    movb $'D',%al
    jmp refuse
bad_peer:
    movb $'P',%al
refuse:
#ifdef SRVROS_RESET_Q35
    outb %al,$0xe9
#endif
1:  hlt
    jmp 1b
