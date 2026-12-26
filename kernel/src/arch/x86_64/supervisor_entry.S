/* Limine AP, static resources. Never enter a CPU0 exception path. */
.text
.global supervisor_entry
.type supervisor_entry,@function
supervisor_entry:
    cli
    cld
    mov 24(%rdi),%rdi
    mov 8(%rdi),%rax
    mov %rax,%cr3
    mov (%rdi),%rsp
    xor %ebp,%ebp
    lgdt 16(%rdi)
    pushq $8
    lea 1f(%rip),%rax
    pushq %rax
    lretq
1:
    mov $16,%eax
    mov %ax,%ss
    mov %ax,%ds
    mov %ax,%es
    xor %eax,%eax
    mov %ax,%fs
    mov %ax,%gs
    mov $24,%eax
    ltr %ax
    lidt 26(%rdi)
    /* The freestanding x86_64 C ABI permits SSE2. */
    mov %cr0,%rax
    and $-13,%rax
    or $2,%rax
    mov %rax,%cr0
    mov %cr4,%rax
    or $0x600,%rax
    mov %rax,%cr4
    fninit
    call supervisor_run
.size supervisor_entry,.-supervisor_entry

.global supervisor_trap
.type supervisor_trap,@function
supervisor_trap:
    cli
    mov $1,%eax
    xchg %eax,supervisor_failure(%rip)
2:
    hlt
    jmp 2b
.size supervisor_trap,.-supervisor_trap
