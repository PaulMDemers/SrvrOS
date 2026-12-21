/* Diagnostic entries build the production isr_frame. Save SIMD state on
 * each thread's own kernel stack across preemption and blocking calls. */
.text
.global window_enter_user,window_user_gate,window_program,window_program_end
.global window_enter_peer,window_timer_gate
window_enter_user:
    pushq $0x1b
    pushq $0x401000
    pushq $2
    pushq $0x23
    pushq $0x401000
    iretq
window_enter_peer:
    subq $8,%rsp
    call window_arm_timer
    pushq $0x1b
    pushq $0x801000
    pushq $0x202
    pushq $0x23
    pushq $(0x401000+peer_program-window_program)
    iretq
window_user_gate:
    pushq $0
    pushq $128
    jmp dispatch
window_timer_gate:
    pushq $0
    pushq $32
dispatch:
    cld
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp,%rdi
    subq $512,%rsp
    fxsave (%rsp)
    call window_interrupt
    fxrstor (%rsp)
    addq $512,%rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16,%rsp
    iretq

window_program:
    pushq $42
    movl $62,%eax
    movl $0x10000000,%edi
    movl $8192,%esi
    movl $3,%edx
    movl $0x32,%ecx
    movq $-1,%r8
    xor %r9d,%r9d
    int $0x80
    cmpq $-1,%rax
    jne bad
    movl $85,%eax
    movl $0x40000000,%edi
    xor %esi,%esi
    xor %edx,%edx
    int $0x80
    testq %rax,%rax
    jne bad
    movl $86,%eax
    movl $1,%esi
    int $0x80
    cmpq $1,%rax
    jne bad
    popq %rdi
    movl $2,%eax
    int $0x80
bad:
    ud2
peer_program:
    movl $0x121,%r12d
1:  pause
    cmpl $0,0x800000
    je 1b
    cmpl $0x121,%r12d
    jne bad
    movl $85,%eax
    movl $0x40000000,%edi
    xor %esi,%esi
    xor %edx,%edx
    int $0x80
    ud2
window_program_end:
