/* One controlled ring-3 image per process. The private interrupt gate
 * accepts only the three fixed requests below. No external IRQs. */
.text
.global window_enter_user,window_user_gate,window_program,window_program_end
window_enter_user:
    pushq $0x1b
    pushq $0x401000
    pushq $2
    pushq $0x23
    pushq $0x401000
    iretq
window_user_gate:
    cld
    movq %rsp,%rdx
    movq %rdi,%rsi
    movq %rax,%rdi
    subq $8,%rsp
    call window_user_call
    addq $8,%rsp
    iretq

/* Position independent. The kernel copies just this range into an RX page. */
window_program:
    pushq $42
    movl $62,%eax
    movl $0x10000000,%edi
    int $0x80
    cmpq $-1,%rax
    jne 1f
    movl $85,%eax
    movl $0x40000000,%edi
    int $0x80
    testq %rax,%rax
    jne 1f
    popq %rdi
    movl $2,%eax
    int $0x80
1:  ud2
window_program_end:
