.section .boot,"ax"
.code32
.align 4
.long 0x1badb002, 0, -0x1badb002
.global _start
_start:
 cli
 cld
 mov $top,%esp
 mov $low,%eax
 or $3,%eax
 mov %eax,root
 mov $high,%eax
 or $3,%eax
 mov %eax,root+2048
 mov $low_pd,%eax
 or $3,%eax
 mov %eax,low
 mov $high_pd,%eax
 or $3,%eax
 mov %eax,high+16
 movl $0x8ac000a3,high_pd+0x56*8
 mov $0x83,%eax
 xor %ecx,%ecx
1:
 mov %eax,low_pd(,%ecx,8)
 add $0x200000,%eax
 inc %ecx
 cmp $8,%ecx
 jne 1b
 lgdt gdtr
 mov $0x20,%eax
 mov %eax,%cr4
 mov $root,%eax
 mov %eax,%cr3
 mov $0xc0000080,%ecx
 rdmsr
 or $0x900,%eax
 wrmsr
 mov %cr0,%eax
 or $0x80010001,%eax
 mov %eax,%cr0
 ljmp $8,$long_mode
.code64
long_mode:
 mov $16,%eax
 mov %eax,%ss
 mov %eax,%ds
 mov %eax,%es
 mov $fault,%eax
 mov %ax,idt+14*16
 shr $16,%eax
 mov %ax,idt+14*16+6
 movw $8,idt+14*16+2
 movw $0x8e00,idt+14*16+4
 lidt idtr
 call guest
2: hlt
 jmp 2b
.global probe_byte
probe_byte:
 xor %eax,%eax
load_byte:
 movb (%rdi),%al
 ret
fault:
 cmpq $0,(%rsp)
 jne bad
 cmpq $load_byte,8(%rsp)
 jne bad
 mov %cr2,%rax
 cmp %rdi,%rax
 jne bad
 addq $8,%rsp
 addq $2,(%rsp)
 mov $256,%eax
 iretq
bad:
 mov $77,%al
 out %al,$0xf4
 jmp 2b
.align 8
gdt: .quad 0,0x00af9a000000ffff,0x00cf92000000ffff
gdtr: .word 23
.long gdt
idtr: .word 4095
.quad idt
.bss
.align 4096
root: .skip 4096
low: .skip 4096
high: .skip 4096
low_pd: .skip 4096
high_pd: .skip 4096
idt: .skip 4096
.skip 65536
top:
.section .note.GNU-stack,"",@progbits
