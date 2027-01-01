/* AP command path, IF clear. Each thread owns its IA32_PERF_CTL.
 * In virtual rehearsals exercise the identical mask and readbacks on
 * a private shadow value, never MSRs. Layout checked in pro112_peers.c. */
.macro peer_read
    cmpq $0, 104(%r12)
    jne 1f
    mov 296(%r12), %r8
    jmp 2f
1:  read_msr 0x199,%r8
2:
.endm

.macro peer_write
    cmpq $0, 104(%r12)
    jne 1f
    mov %r8, 296(%r12)
    jmp 2f
1:  mov %r8, %rax
    mov %r8, %rdx
    shr $32, %rdx
    mov $0x199, %ecx
    wrmsr
2:  peer_read
.endm

    cmp $1, %r14
    je .peer_open
    cmp $-2, %r14
    je .peer_close
    test $1, %r14
    jz .peer_lower
    jmp .peer_restore
.peer_close:
    /* Recheck restoration before terminal park. */
    call .peer_undo
    peer_read
    mov %r8, 272(%r12)
    jmp .peer_counters
.peer_open:
    peer_read
    mov %r8, 248(%r12)
    cmpq $0, 104(%r12)
    je .peer_ack
    read_msr 0x1a0,%r8
    mov %r8, 288(%r12)
.peer_counters:
    cmpq $0, 104(%r12)
    je .peer_ack
    read_msr 0x10,%r8
    read_msr 0x3fd,%r9
    read_msr 0x3fe,%r10
    sub 304(%r12), %r10
    mov %r10, 304(%r12)
    sub 208(%r12), %r8
    sub 216(%r12), %r9
    mov %r8, 208(%r12)
    mov %r9, 216(%r12)
    jmp .peer_ack
.peer_lower:
    peer_read
    mov 248(%r12), %r9
    cmp %r9, %r8
    je .peer_validate
    /* A sibling may have just applied the identical request. Reject
     * any other drift, including changes outside the ratio field. */
    mov %r9, %rax
    and $-65281, %rax
    or $0xc00, %rax
    cmp %rax, %r8
    jne .peer_ack
.peer_validate:
    /* Require EIST and a known, restorable ratio. */
    testq $0x10000, 288(%r12)
    jz .peer_ack
    mov %r9, %rax
    and $0xff00, %eax
    cmp $0x800, %eax
    jb .peer_ack
    cmp $0x2500, %eax
    ja .peer_ack
    movq $1, 280(%r12)
    and $-65281, %r8
    or $0xc00, %r8
    peer_write
    mov %r8, 256(%r12)
    jmp .peer_ack
.peer_restore:
    call .peer_undo
    peer_read
    mov %r8, 264(%r12)
    jmp .peer_ack
.peer_undo:
    cmpq $0, 280(%r12)
    je .peer_return
    peer_read
    mov 248(%r12), %r9
    and $0xff00, %r9
    and $-65281, %r8
    or %r9, %r8
    peer_write
    cmp 248(%r12), %r8
    jne .peer_return
    movq $0, 280(%r12)
.peer_return:
    ret
.peer_ack:
