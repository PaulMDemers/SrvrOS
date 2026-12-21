/* CPU1 only. Two independent worker stacks, one active register probe.
 * SysV callee saves belong to the worker. The asynchronous interrupt
 * must preserve even caller-saved registers and the live FPU image. */
.text
.global pro121_active_work, pro121_ipi_entry
pro121_active_work:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp,expected_sp(%rip)
    movb $0,returned(%rip)
    fninit
    fld1
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
        mov $0x100+\n,%eax
        movd %eax,%xmm\n
        pshufd $0,%xmm\n,%xmm\n
    .endr
    fxsave64 pro121_fx_before(%rip)
    xor %eax,%eax
    xor %ecx,%ecx
    xor %edx,%edx
    mov $0x44,%ebx
    mov $0x55,%ebp
    mov $0x66,%esi
    .irp n,8,9,10,11,12,13,14,15
        mov $0x700+\n,%r\n
    .endr
    /* Publish the sequence only after the worker has started computing.
     * CPU0 waits for this value before sending the interrupt. */
    std
    sti
work_begin:
    stc
    inc %rax
    dec %rcx
    jnc broken
    add $3,%rdx
    mov %rdi,pro121_work_ready(%rip)
    cmpb $0,returned(%rip)
    je work_begin
    cli
work_end:
    pushfq
    cld
    testq $1024,(%rsp)
    jz broken
    add $8,%rsp
    mov %r10,pro121_saved_r10(%rip)
    fxsave64 pro121_fx_after(%rip)
    fninit
    cmp expected_sp(%rip),%rsp
    jne broken
    cmp pro121_work_ready(%rip),%rdi
    jne broken
    test %rax,%rax
    jz broken
    neg %rcx
    cmp %rax,%rcx
    jne broken
    lea (%rax,%rax,2),%rcx
    cmp %rcx,%rdx
    jne broken
    cmp $0x44,%rbx
    jne broken
    cmp $0x55,%rbp
    jne broken
    cmp $0x66,%rsi
    jne broken
    .irp n,8,9,11,12,13,14,15
        cmp $0x700+\n,%r\n
        jne broken
    .endr
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret

pro121_ipi_entry:
    /* Five hardware words, fifteen GPRs. RSP is now 16-byte aligned. */
    .irp reg,rax,rbx,rcx,rdx,rsi,rdi,rbp,r8,r9,r10,r11,r12,r13,r14,r15
        push %\reg
    .endr
    cld
    lea work_begin(%rip),%rax
    cmp %rax,120(%rsp)
    jb broken
    lea work_end(%rip),%rax
    cmp %rax,120(%rsp)
    jae broken
    testq $512,136(%rsp)
    jz broken
    mov expected_sp(%rip),%rax
    cmp %rax,144(%rsp)
    jne broken
    sub $528,%rsp
    fxsave64 (%rsp)
    mov %cr2,%rax
    mov %rax,512(%rsp)
    fninit
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
        pxor %xmm\n,%xmm\n
    .endr
    call pro121_ipi_handle
    mov 512(%rsp),%rax
    mov %rax,%cr2
    fxrstor64 (%rsp)
    add $528,%rsp
    movb $1,returned(%rip)
    .irp reg,r15,r14,r13,r12,r11,r10,r9,r8,rbp,rdi,rsi,rdx,rcx,rbx,rax
        pop %\reg
    .endr
    /* Negative boots corrupt one restored register before returning. */
    cmpb $1,pro121_damage(%rip)
    jne 1f
    xor $1,%r10
1:  cmpb $2,pro121_damage(%rip)
    jne 2f
    pxor %xmm15,%xmm15
2:  iretq
broken:
    cli
    mov $19,%eax
    outl %eax,$0xf4
    hlt
    jmp broken

.bss
.balign 16
.global pro121_fx_before,pro121_fx_after,pro121_work_ready
pro121_fx_before: .zero 512
pro121_fx_after: .zero 512
pro121_work_ready: .quad 0
expected_sp: .quad 0
returned: .byte 0
