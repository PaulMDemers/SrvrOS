/* Copied to a private RX page. Both threads enter through usermode_enter. */
.text
.global window_program,window_program_end,peer_program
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
    /* A read-only stack must not publish a worker or consume a TID. */
    movl $79,%eax
    leaq peer_program(%rip),%rdi
    movl $0x121,%esi
    movl $0x402000,%edx
    xor %ecx,%ecx
    int $0x80
    cmpq $-1,%rax
    jne bad
    movl $79,%eax
    movl $0x801000,%edx
    int $0x80
    cmpq $2,%rax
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
    cmpl $0x121,%edi
    jne bad
    movl %edi,%r12d
    movl $23,%eax
    int $0x80
    testq %rax,%rax
    jne bad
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
