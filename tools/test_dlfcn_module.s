# Position-independent SysV AMD64. Exercise both local data and BSS.
.text
.globl srvr_add
.type srvr_add,@function
srvr_add:
    movq factor_address(%rip), %rdx
    leal (%rdi,%rsi), %eax
    imull (%rdx), %eax
    addl zero(%rip), %eax
    ret
.size srvr_add, .-srvr_add
.data
.p2align 3
factor_address: .quad factor
factor: .long 1
.bss
.p2align 2
zero: .zero 4
.section .note.GNU-stack,"",@progbits
