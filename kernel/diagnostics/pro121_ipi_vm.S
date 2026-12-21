/* IF is set only across HLT. The interrupted context is a SysV call
 * boundary, so the C handler may clobber caller-saved registers. */
.text
.global pro121_ipi_wait, pro121_ipi_entry
pro121_ipi_wait:
    sti
    hlt
1:  cli
    ret

pro121_ipi_entry:
    leaq 1b(%rip),%rax
    cmpq %rax,(%rsp)
    jne 2f
    testq $512,16(%rsp)
    jz 2f
    /* Long-mode interrupt stack is aligned down then five words pushed. */
    pushq %rbp
    call pro121_ipi_handle
    popq %rbp
    iretq
2:  movl $19,%eax
    outl %eax,$0xf4
    cli
    hlt
    jmp 2b
