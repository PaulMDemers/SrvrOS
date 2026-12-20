/* Copied to a single owned page in real-mode RAM. The caller fills the
 * segment and physical pointers before publishing the legacy FACS vector. */
#include "s3_rtc_trace.h"

/* A nonzero base denotes an admitted inactive 24-hour BCD alarm. Check
 * control again after firmware wake; skip the write if its ownership changed.
 * No stack is available at the first three wake checkpoints. */
.macro rtc_stage source, stage
    movb \source, %al
    testb %al, %al
    jz 992f
    orb $\stage, %al
    movb %al, %ah
    movb $0x8b, %al
    outb %al, $0x70
    inb $0x71, %al
    andb $0xa6, %al
    cmpb $0x02, %al
    jne 991f
    movb $0x81, %al
    outb %al, $0x70
    inb $0x71, %al
    xorb %ah, %al
    testb $0xf0, %al
    jne 991f
    movb %ah, %al
    outb %al, $0x71
991:
    movb $0x0d, %al
    outb %al, $0x70
992:
.endm

.section .rodata.s3_wake,"a",@progbits
.code16
.global s3_wake_start, s3_wake_end, s3_wake_segment, s3_wake_gdt, s3_wake_gdt_base
.global s3_wake_cr3, s3_wake_efer, s3_wake_cr0, s3_wake_flat, s3_wake_long, s3_wake_return
.global s3_wake_pat
.global s3_wake_pm32, s3_wake_pm32_target
.global s3_wake_rtc_base
s3_wake_start:
    .byte 0xea
    .word .Lreal - s3_wake_start
s3_wake_segment:
    .word 0
.Lreal:
    cli
    cld
    rtc_stage %cs:(s3_wake_rtc_base - s3_wake_start), S3_RTC_REAL
    /* POST checkpoints are observable with a hardware POST reader. */
    movb $0xa1, %al
    outb %al, $0x80
    xorl %ebx, %ebx
    movw %cs, %bx
    shll $4, %ebx
    lgdtl %cs:(.Lgdtr - s3_wake_start)
    movl %cr0, %eax
    orl $1, %eax
    movl %eax, %cr0
    .byte 0x66, 0xea
s3_wake_pm32:
    .long 0
    .word 0x18
.code32
s3_wake_pm32_target:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    rtc_stage (s3_wake_rtc_base - s3_wake_start)(%ebx), S3_RTC_PROTECTED
    movb $0xa2, %al
    outb %al, $0x80
    movl $0x20, %eax /* PAE with a four-level root. */
    movl %eax, %cr4
    /* Snapshot the firmware PAT in EDI:ESI for the return log. Restore the
     * saved table while paging and global translations are disabled. */
    movl $0x277, %ecx
    rdmsr
    movl %eax, %esi
    movl %edx, %edi
    cmpl (s3_wake_pat - s3_wake_start)(%ebx), %eax
    jne .Lrestore_pat
    cmpl (s3_wake_pat + 4 - s3_wake_start)(%ebx), %edx
    je .Lload_paging
.Lrestore_pat:
    movl %cr0, %eax
    andl $0xdfffffff, %eax /* NW=0 */
    orl $0x40000000, %eax /* CD=1 */
    movl %eax, %cr0
    wbinvd
    movl (s3_wake_pat - s3_wake_start)(%ebx), %eax
    movl (s3_wake_pat + 4 - s3_wake_start)(%ebx), %edx
    wrmsr
    wbinvd
.Lload_paging:
    /* Load CR3 with PGE clear before restoring the saved CR0. */
    movl (s3_wake_cr3 - s3_wake_start)(%ebx), %eax
    movl %eax, %cr3
    movl $0xc0000080, %ecx
    movl (s3_wake_efer - s3_wake_start)(%ebx), %eax
    xorl %edx, %edx
    wrmsr
    movl (s3_wake_cr0 - s3_wake_start)(%ebx), %eax
    movl %eax, %cr0
    .byte 0xea
s3_wake_flat:
    .long 0
    .word 0x08
.code64
s3_wake_long:
    rtc_stage s3_wake_rtc_base(%rip), S3_RTC_LONG
    movb $0xa3, %al
    outb %al, $0x80
    movw $0x10, %ax
    movw %ax, %ss
    movw %ax, %ds
    movw %ax, %es
.global s3_wake_dispatch
s3_wake_dispatch:
    jmp *s3_wake_return(%rip)
.balign 8
s3_wake_return:
    .quad 0
s3_wake_pat:
    .quad 0
s3_wake_cr3:
    .long 0
s3_wake_efer:
    .long 0
s3_wake_cr0:
    .long 0
s3_wake_rtc_base:
    .byte 0
.balign 8
s3_wake_gdt:
    /* Preset Accessed because the identity mapping is read-only. */
    .quad 0, 0x00209b0000000000, 0x00cf93000000ffff, 0x00cf9b000000ffff
.Lgdtr:
    .word .Lgdtr - s3_wake_gdt - 1
s3_wake_gdt_base:
    .long 0
s3_wake_end:

.bss
.balign 8
.Lreturn_stack: .quad 0
.Lreturn_cr4: .quad 0
.Lreturn_cr3: .quad 0
.global s3_resume_wake_cr3
s3_resume_wake_cr3: .quad 0
.global s3_resume_firmware_pat
s3_resume_firmware_pat: .quad 0
.Lreturn_gdtr: .skip 10
.Lreturn_idtr: .skip 10
.Lreturn_ports: .long 0
.Lreturn_rtc_base: .byte 0
.Lawake: .byte 0
.balign 2
.global s3_resume_pm1_status, s3_resume_lid_status
s3_resume_pm1_status: .word 0
s3_resume_lid_status: .byte 0

.text
.global s3_fixture_enter, s3_fixture_resume
.type s3_fixture_enter, @function
.macro save_context
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, .Lreturn_stack(%rip)
    movq %cr3, %rax
    movq %rax, .Lreturn_cr3(%rip)
    movq %cr4, %rax
    movq %rax, .Lreturn_cr4(%rip)
    sgdt .Lreturn_gdtr(%rip)
    sidt .Lreturn_idtr(%rip)
.endm
s3_fixture_enter:
    save_context
    movb $0, .Lawake(%rip)
    movl %r8d, .Lreturn_ports(%rip)
    movb %cl, .Lreturn_rtc_base(%rip)
    wbinvd
    movzbl %dl, %r8d
    movl %edi, %edx
    movb $0xa0, %al
    outb %al, $0x80
    rtc_stage .Lreturn_rtc_base(%rip), S3_RTC_REQUEST
    movl %esi, %eax
    outw %ax, %dx
    /* A physical SLP_EN write can retire before power is removed.
     * Leave the FACS vector installed while hardware completes entry. */
    testl %r8d, %r8d
    jz .Lsleep_returned
    movw .Lreturn_ports(%rip), %dx
    movl $1000000, %ecx
.Lwait_for_sleep:
    inw %dx, %ax
    testw $0x8000, %ax
    jnz .Lsleep_returned
    pause
    loop .Lwait_for_sleep
.Lsleep_returned:
    rtc_stage .Lreturn_rtc_base(%rip), S3_RTC_IN_PLACE
    xorl %eax, %eax
    jmp .Lunwind
.size s3_fixture_enter, . - s3_fixture_enter

/* Awake only. Jump into the copied page at its final indirect branch.
 * Use the actual private-root return, status sampler and stack unwind.
 * No sleep write, segment reload, POST or alarm access on this path. */
.global s3_test_dispatch
.type s3_test_dispatch, @function
s3_test_dispatch:
    save_context
    movb $1, .Lawake(%rip)
    movb $0, .Lreturn_rtc_base(%rip)
    movl %edx, .Lreturn_ports(%rip)
    movq %rdi, %r8
    movq %rsi, %r9
    movl $0x277, %ecx
    rdmsr
    movl %eax, %esi
    movl %edx, %edi
    movq %r8, %cr3
    jmp *%r9
.size s3_test_dispatch, . - s3_test_dispatch

/* Only the private trampoline targets this higher-half entry. Both roots
 * share this code and data. Restore the kernel root before using a stack,
 * preserving the firmware PAT in EDI:ESI. */
.global s3_private_resume
.type s3_private_resume, @function
s3_private_resume:
    movq %cr3, %rax
    movq %rax, s3_resume_wake_cr3(%rip)
    movq .Lreturn_cr3(%rip), %rax
    movq %rax, %cr3
    jmp s3_fixture_resume
.size s3_private_resume, . - s3_private_resume

/* No stack on the wake path. Preserve EDI:ESI (the firmware PAT).
 * Use the same reads in an awake trial and in the first wake code. */
.macro sample_status
    xorl %eax, %eax
    inw %dx, %ax
    shrl $16, %edx
    jz 993f
    movl %eax, %ecx
    xorl %eax, %eax
    inb %dx, %al
    shll $16, %eax
    orl %ecx, %eax
993:
.endm

.global s3_read_status
.type s3_read_status, @function
s3_read_status:
    movl %edi, %edx
    sample_status
    ret
.size s3_read_status, . - s3_read_status

.type s3_fixture_resume, @function
s3_fixture_resume:
    movl .Lreturn_ports(%rip), %edx
    sample_status
    movw %ax, s3_resume_pm1_status(%rip)
    shrl $16, %eax
    movb %al, s3_resume_lid_status(%rip)
    movl %esi, s3_resume_firmware_pat(%rip)
    movl %edi, s3_resume_firmware_pat+4(%rip)
    movq .Lreturn_stack(%rip), %rsp
    movq .Lreturn_cr4(%rip), %rax
    movq %rax, %cr4
    lgdt .Lreturn_gdtr(%rip)
    lidt .Lreturn_idtr(%rip)
    cmpb $0, .Lawake(%rip)
    jne .Lreturned
    rtc_stage .Lreturn_rtc_base(%rip), S3_RTC_STACK
    movb $0xa4, %al
    outb %al, $0x80
.Lreturned:
    movl $1, %eax
.Lunwind:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.size s3_fixture_resume, . - s3_fixture_resume
