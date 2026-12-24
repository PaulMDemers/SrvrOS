.text
.global k_cas
k_cas:
    cmp $8,%ecx
    je 1f
    mov (%rsi),%eax
    lock cmpxchgl %edx,(%rdi)
    je 2f
    mov %eax,(%rsi)
    xor %eax,%eax
    ret
1:
    mov (%rsi),%rax
    lock cmpxchgq %rdx,(%rdi)
    je 2f
    mov %rax,(%rsi)
    xor %eax,%eax
    ret
2:
    mov $1,%eax
    ret
.global k_sub
k_sub:
    mov %rsi,%rax
    neg %rax
    cmp $8,%edx
    je 1f
    lock xaddl %eax,(%rdi)
    ret
1:
    lock xaddq %rax,(%rdi)
    ret
.global k_xchg
k_xchg:
    mov %esi,%eax
    xchgb %al,(%rdi)
    movzbl %al,%eax
    ret
.global k_or
k_or:
    lock orq %rsi,(%rdi)
    ret
.global k_and
.global k_rdrand
k_rdrand:
    .byte 0x48,0x0f,0xc7,0xf0  /* rdrand %rax */
    mov %rax,(%rdi)
    setc %al
    movzbl %al,%eax
    ret
.global k_fxsave
k_fxsave:
    .byte 0x48
    fxsave (%rdi)
    ret
.global k_fxrstor
k_fxrstor:
    .byte 0x48
    fxrstor (%rdi)
    ret
k_and:
    cmp $8,%edx
    je 2f
    mov (%rdi),%eax
1:
    mov %eax,%ecx
    and %esi,%ecx
    lock cmpxchgl %ecx,(%rdi)
    jne 1b
    ret
2:
    mov (%rdi),%rax
3:
    mov %rax,%rcx
    and %rsi,%rcx
    lock cmpxchgq %rcx,(%rdi)
    jne 3b
    ret
.global k_ffs
k_ffs:
    xor %eax,%eax
    test %rdi,%rdi
    je 1f
    bsf %rdi,%rax
    inc %eax
1:
    ret
.global k_clz
k_clz:
    bsr %rdi,%rax
    xor $63,%eax
    ret
.global k_ldmxcsr
k_ldmxcsr:
    .byte 0x0f,0xae,0x17  /* ldmxcsr (%rdi) */
    ret
