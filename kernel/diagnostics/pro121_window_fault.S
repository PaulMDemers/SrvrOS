/* Private IDT. Only the exact fault sites, address and error codes
 * below may resume. The probes return zero if the access succeeded. */
.text
.global pro121_window_write, pro121_window_read, pro121_window_fault
pro121_window_write:
    movl $0,(%rdi)
    xor %eax,%eax
    ret
pro121_window_read:
    movl (%rdi),%eax
    xor %eax,%eax
    ret
#ifdef SRVROS_PRO121_PAIR_VM
.global pro121_absent_write
pro121_absent_write:
    movl $0,(%rdi)
    xor %eax,%eax
    ret
#endif
pro121_window_fault:
    movq %cr2,%rax
    cmpq %rdi,%rax
    jne abort_fault
#ifdef SRVROS_PRO121_PAIR_VM
    leaq pro121_absent_write(%rip),%rax
    cmpq %rax,8(%rsp)
    jne check_protected
    cmpq $2,(%rsp)
    jne abort_fault
    jmp recovered
check_protected:
#endif
    leaq pro121_window_write(%rip),%rax
    cmpq %rax,8(%rsp)
    jne check_read
    cmpq $3,(%rsp)
    jne abort_fault
    jmp recovered
check_read:
    leaq pro121_window_read(%rip),%rax
    cmpq %rax,8(%rsp)
    jne abort_fault
    cmpq $0,(%rsp)
    jne abort_fault
recovered:
    leaq resume_probe(%rip),%rax
    movq %rax,8(%rsp)
    addq $8,%rsp
    iretq
resume_probe:
    movl $1,%eax
    ret
abort_fault:
    movl $19,%eax
    outl %eax,$0xf4
1:  cli
    hlt
    jmp 1b
