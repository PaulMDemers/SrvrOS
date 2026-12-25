/* Disposable single-CPU Q35 ROM only. The supervisor opens the gate
 * at a test-specific checkpoint. No access to PCI, USB or remapper pages. */
.code16
.text
.global _start
_start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %ss
    movw $0x8000, %sp
    movb $0xff, %al
    outb %al, $0x21
    outb %al, $0xa1
    movl $(0xf0000000 + control - _start), 81*4
    movl $(0xf0000000 + usb - _start), 97*4
    movl $(0xf0000000 + peer - _start), 113*4
    movl $(0xf0000000 + shared - _start), 145*4
    movl $0xfee00000, %edi
    movl $0x1ff, 0xf0(%edi)
    movl $1, 0x500
gate:
    pause
    cmpl $0, 0x518
    je gate
    incl 0x504
    sti
idle:
    hlt
    jmp idle

/* Capture the in-service bit before EOI and count each handler. */
usb:
    movl 0x130(%edi), %eax
    movl %eax, 0x508
    incl 0x50c
    cmpl $2, 0x518              /* Negative control withholds USB EOI. */
    jne eoi
    iretw
peer:
    movl 0x130(%edi), %eax
    movl %eax, 0x51c
    incl 0x520
    jmp eoi
/* The supervisor acknowledges the two external level sources. Wait
 * for permission before each EOI so it can inspect remote IRR. */
shared:
    movl 0x140(%edi), %eax
    movl %eax, 0x524
    movl 0x1c0(%edi), %eax
    movl %eax, 0x534
    incl 0x528
    movl 0x528, %eax
1:
    pause
    cmpl %eax, 0x52c
    jb 1b
    movl $0, 0xb0(%edi)
    incl 0x530
    iretw
control:
    movl 0x120(%edi), %eax
    movl %eax, 0x510
    incl 0x514
eoi:
    movl $0, 0xb0(%edi)
    iretw

.org 0xfff0
    ljmp $0xf000, $0
.org 0x10000
