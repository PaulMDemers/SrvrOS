/* AP-only code. Never calls C, allocator, scheduler or BSP interrupt handlers.
 * r12 permanently owns a static slot. All descriptors/stacks remain until reset. */
.text
.macro read_msr reg,target
    mov $\reg, %ecx
    rdmsr
    shl $32, %rdx
    or %rdx, %rax
    mov %rax, \target
.endm
.global ap_probe_entry
.type ap_probe_entry,@function
ap_probe_entry:
    cli
    cld
    mov 24(%rdi), %r12
    mov 160(%r12), %rsp
    xor %rbp, %rbp
    lgdt 128(%r12)
    pushq $8
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    mov $16, %eax
    mov %ax, %ss
    mov %ax, %ds
    mov %ax, %es
    xor %eax, %eax
    mov %ax, %fs
    mov %ax, %gs
    mov $24, %eax
    ltr %ax
    lidt 144(%r12)
    mov $1, %eax
    xor %ecx, %ecx
    cpuid
    mov %eax, %eax
    mov %rax, 96(%r12)
    shr $24, %ebx
    mov %rbx, 88(%r12)
#ifdef SRVROS_PRO112_PEERS
    cmpq $0, 104(%r12)
    je .peer_caps_done /* VM uses PAUSE, no MSR or MONITOR. */
    cmp $0x40661, %eax
    jne .bad
    and $0x80000088, %ecx
    cmp $0x88, %ecx
    jne .bad
    mov $5, %eax
    xor %ecx, %ecx
    cpuid
    cmp $0x42120, %edx
    jne .bad
    cmp $3, %ecx
    jne .bad
    cmp $64, %eax
    jne .bad
    cmp $64, %ebx
    jne .bad
.peer_caps_done:
#endif
    xor %r13d, %r13d
    xor %r15d, %r15d
    cmpq $0, 168(%r12)
    je .caps_done
    mov $5, %eax
    xor %ecx, %ecx
    cpuid
#ifdef SRVROS_AIR72_PEER
    cmpq $2, 168(%r12)
    je .caps_done /* VM uses PAUSE and simulated acknowledgements only. */
    cmpq $0x306d4, 96(%r12)
    jne .bad
    cmp $0x11142120, %edx
    jne .bad
    cmp $3, %ecx
    jne .bad
    cmp $64, %eax
    jne .bad
    cmp $64, %ebx
    jne .bad
#endif
#ifdef SRVROS_AIR71_DEPTH
    /* Require the same native MONITOR capabilities as the BSP, including
     * C6 and four C7 substates. Leave c3_cap zero on a mismatch. */
    cmp $0x11142120, %edx
    jne .caps_done
    cmp $3, %ecx
    jne .caps_done
    cmp $64, %eax
    jne .caps_done
    cmp $64, %ebx
    jne .caps_done
#endif
    shr $8, %edx
    and $15, %edx
    mov %rdx, 240(%r12)
.caps_done:
    /* VM-only injections are set by BSP after verifying CPUID hypervisor. */
    cmpq $1, 120(%r12)
    je .missing
    cmpq $2, 120(%r12)
    jne .ready
    ud2
.ready:
    movq $1, 72(%r12)
.loop:
    mov 0(%r12), %r14
    cmp $-1, %r14
    je .retire
    cmp %r13, %r14
    jne .command
    cmpq $0, 104(%r12)
    je .pause
    mov %r12, %rax
    xor %ecx, %ecx
    xor %edx, %edx
    monitor
    mov 0(%r12), %r14
    cmp %r13, %r14
    jne .loop
    incq 112(%r12)
    xor %eax, %eax
    xor %ecx, %ecx
#ifdef SRVROS_AIR72_PARK
#ifdef SRVROS_AIR72_IDLE
    /* APIC 1 shares the boot core. Keep the peers parked for both
     * policies. APIC 2 first backs up the timer wake rehearsal. */
    cmp $32, %r13
    jb .park_wait
    cmp $40, %r13
    jae .park_wait
#else
    /* Edges 33..40 bracket four windows. Change the hint at the end
     * of a window so the next settle interval uses the new hint too.
     * Re-arm after unrelated wakes, but bound a runaway retry loop. */
    cmp $34, %r13
    jb .park_wait
    cmp $37, %r13
    ja .park_wait
#endif
    inc %r15
    cmp $1000000, %r15
    ja .bad
    mov $0x10, %eax
.park_wait:
#endif
#ifdef SRVROS_PRO112_PEERS
    test %r13, %r13
    jz .peer_wait
    cmp $-2, %r13
    je .peer_wait
    inc %r15
    cmp $1000000, %r15
    ja .bad
    /* Open/restore parks in C6. Only an owned low-ratio
     * transition selects C7s until the next mailbox command. */
    mov $0x20, %eax
    test $1, %r13
    jnz .peer_wait
    cmpq $1, 280(%r12)
    jne .peer_wait
    mov $0x32, %eax
.peer_wait:
#endif
    mwait /* Monitored BSP store is the wake source. IF remains clear. */
    jmp .loop
.pause:
    pause
    jmp .loop
.command:
#ifdef SRVROS_PRO112_PEERS
    /* Even commands lower, odd commands restore. The close command
     * can follow any state. Only restore may overtake a timed-out lower. */
    cmp $-2, %r14
    je .peer_command
    lea 1(%r13), %rax
    cmp %rax, %r14
    je .peer_command
    test $1, %r14
    jz .bad
    inc %rax
    cmp %rax, %r14
    jne .bad
.peer_command:
    xor %r15d, %r15d
#include "pro112_ratio.inc"
#else
    cmp $32, %r13
    jae .deep_command
    lea 1(%r13), %rax
    cmp %rax, %r14
    jne .bad
    cmp $32, %r14
    ja .bad
#endif
    mov %r14, %r13
    mov %r14, 64(%r12)
    jmp .loop
.deep_command:
#ifdef SRVROS_AIR72_IDLE
    cmpq $2, 88(%r12)
    jne .park_edge
    cmp $321, %r13
    je .guard_complete
    cmp $32, %r13
    je .guard_first
    cmp $257, %r13
    jb .park_edge
    jmp .guard_next
.guard_first:
    mov $256, %r13d
.guard_next:
    inc %r13
    cmp %r13, %r14
    jne .bad
    mov %r13, 64(%r12)
    /* 3 ms dry store then 16 ms backstop at the gated 2.2 GHz TSC.
     * Observe STOP and cancellation even if the counter stops. */
    cmpq $2, 168(%r12)
    je .guard_sim
    mov $35200000, %r8d
    cmp $257, %r13
    jne .guard_begin
    mov $6600000, %r8d
.guard_begin:
    mov $10000000, %r9d
    lfence
    rdtsc
    shl $32, %rdx
    or %rdx, %rax
    mov %rax, %r10
.guard_watch:
    cmpq $-1, 0(%r12)
    je .retire
    cmp %r13, 272(%r12)
    je .guard_cancel
    pause
    lfence
    rdtsc
    shl $32, %rdx
    or %rdx, %rax
    sub %r10, %rax
    cmp %r8, %rax
    jae .guard_fire
    dec %r9d
    jnz .guard_watch
    mov %r13, 320(%r12)
    jmp .bad
.guard_sim:
    cmp $257, %r13
    je .guard_fire
    cmpq $-1, 0(%r12)
    je .retire
    pause
    cmp %r13, 272(%r12)
    jne .guard_sim
.guard_cancel:
    /* Cancellation proves the BSP saw our guard acknowledgement. Restore
     * the last regular ack before publishing completion or the first
     * window command would observe a future sequence number. */
    cmp $321, %r13
    jne .guard_cancelled
    movq $32, 64(%r12)
.guard_cancelled:
    lea 1024(%r13), %rax
    mov %rax, 320(%r12)
    jmp .loop
.guard_fire:
    mov %r13, 320(%r12)
    jmp .loop
.guard_complete:
    mov $32, %r13d
.park_edge:
#endif
#ifdef SRVROS_AIR72_PARK
    lea 1(%r13), %rax
    cmp %rax, %r14
    jne .bad
    cmp $40, %r14
    ja .bad
    mov %r14, %r13
    cmpq $2, 168(%r12)
    je .park_ack
    read_msr 0xe2, %r8
    cmp $0x408, %r8
    jne .bad
    read_msr 0x10, 248(%r12)
    read_msr 0x3fc, 256(%r12)
.park_ack:
    mov %r15, 264(%r12)
    mov %r13, 64(%r12)
    jmp .loop
#endif
#ifdef SRVROS_AIR71_SINGLE
#ifdef SRVROS_AIR71_CYCLES
    /* APIC 1 uses the existing coordinated mailbox, never the watchdog. */
    cmpq $1, 88(%r12)
    je .sibling
#endif
    /* Commands 33 (proof) and 34 onward (backstop) only on APIC 2. Static slot
     * stores remain valid even if the BSP has already requested retirement. */
    cmpq $2, 88(%r12)
    jne .bad
    lea 1(%r13), %rax
    cmp %rax, %r14
    jne .bad
#ifdef SRVROS_AIR71_CYCLES
    cmp $65, %r14
#else
    cmp $34, %r14
#endif
    ja .bad
    mov %r14, %r13
    mov 208(%r12), %r8
    mov $10000000, %r9d
    lfence
    rdtsc
    shl $32, %rdx
    or %rdx, %rax
    mov %rax, %r10
    mov %r13, 176(%r12)
.guard_loop:
    pause
    lfence
    rdtsc
    shl $32, %rdx
    or %rdx, %rax
    sub %r10, %rax
    cmp %r8, %rax
    jae .guard_store
    dec %r9d
    jnz .guard_loop
    mov %r13, 200(%r12)
.guard_store:
    mov %r13, 184(%r12)
    jmp .loop
#endif
#if !defined(SRVROS_AIR71_SINGLE) || defined(SRVROS_AIR71_CYCLES)
.sibling:
    cmpq $0, 168(%r12)
    je .bad
#ifdef SRVROS_AIR71_D3IDLE
    cmp $35, %r15
#else
    cmp $32, %r15
#endif
    jae .bad
    lea 257(%r15), %rax
    cmp %rax, %r14
    jne .bad
    inc %r15
    mov %r14, %r13
    cmpq $3, 120(%r12)
    je .missing
    cmpq $5, 120(%r12)
    jne .deep_caps
    ud2
.deep_caps:
    cmpq $2, 168(%r12)
    je .sim_arm
    cmpq $0, 240(%r12)
    je .bad
    read_msr 0xe2,%r8
    mov %r8, 224(%r12)
#ifdef SRVROS_AIR72_PEER
    cmp $0x408, %r8
    jne .bad
#endif
    read_msr 0x10,%r9
    read_msr 0x3fc,%r10
#ifdef SRVROS_AIR71_DEPTH
    read_msr 0x3fd,%rsi
#ifdef SRVROS_AIR71_C7S
    read_msr 0x3fe,%rbx
#endif
#endif
    mov %r12, %rax
    xor %ecx, %ecx
    xor %edx, %edx
    monitor
    cmp %r13, 0(%r12)
    jne .deep_canceled
    mov %r15, 176(%r12)
    cmp %r13, 0(%r12)
    jne .deep_canceled
    incq 192(%r12)
    mov $16, %eax
#ifdef SRVROS_AIR71_DEPTH
    /* r15 is the checked, one-based round number. */
    cmp $9, %r15
    jb .hint_ready
#ifdef SRVROS_AIR71_D3IDLE
    cmp $33, %r15
    jae .audio_c7s
#endif
    cmp $24, %r15
    ja .hint_ready
#ifdef SRVROS_AIR71_C7S
.audio_c7s:
    mov $0x32, %eax
#else
    mov $32, %eax
#endif
.hint_ready:
    mov %rax, 256(%r12)
#endif
    xor %ecx, %ecx
    mwait
#ifdef SRVROS_AIR71_C7S
    /* r14 is free until the next command. Preserve both depth counters. */
    mov 0(%r12), %r14
#endif
#ifdef SRVROS_AIR71_C3
    /* Observe the mailbox before counter reads. Keep the original later
     * check for the protocol decision. Neither read changes the command. */
    mov 0(%r12), %rsi
#endif
#ifdef SRVROS_AIR71_DEPTH
#ifdef SRVROS_AIR71_C7S
    read_msr 0x3fe,%rdi
    sub %rbx, %rdi
    jc .counter_fault
    mov %rdi, 264(%r12)
#endif
    read_msr 0x3fd,%rdi
    sub %rsi, %rdi
    jc .counter_fault
    mov %rdi, 248(%r12)
#endif
    read_msr 0x3fc,%r11
    read_msr 0x10,%r8
    cmp %r9, %r8
    jbe .counter_fault
    cmp %r10, %r11
    jb .counter_fault
#ifdef SRVROS_AIR71_C3
    mov %r9, 248(%r12)
    mov %r8, 256(%r12)
    mov %rsi, 264(%r12)
#endif
#ifdef SRVROS_AIR71_C7S
    mov %r14, 272(%r12)
    mov %r9, 280(%r12)
    mov %r8, 288(%r12)
#endif
    sub %r9, %r8
    sub %r10, %r11
    cmp %r8, %r11
    ja .counter_fault
    mov %r8, 208(%r12)
    mov %r11, 216(%r12)
    read_msr 0xe2,%r8
    mov %r8, 232(%r12)
    jmp .deep_return
.sim_arm:
    /* VM protocol rehearsal only; never executes C3 or reads residency MSRs. */
    mov %r15, 176(%r12)
    incq 192(%r12)
    cmpq $4, 120(%r12)
    je .early
.sim_wait:
    cmp %r13, 0(%r12)
    jne .deep_return
    pause
    jmp .sim_wait
.deep_return:
    cmp %r13, 0(%r12)
    jne .returned
.early:
    mov %r15, 200(%r12)
.returned:
    mov %r15, 184(%r12)
.await_resume:
    mov 0(%r12), %rax
    cmp $-1, %rax
    je .retire
    cmp %r13, %rax
    jne .resume
    pause
    jmp .await_resume
.resume:
    lea 512(%r15), %rdx
    cmp %rdx, %rax
    jne .bad
    mov %rax, %r13
    mov %rax, 64(%r12)
    jmp .loop
.deep_canceled:
    cmpq $-1, 0(%r12)
    je .retire
    jmp .bad
.counter_fault:
    movq $3, 80(%r12)
    jmp .fault_park
#endif
.missing:
    /* Remain cancellable even when simulating missing startup acknowledgement. */
    cmpq $-1, 0(%r12)
    je .retire
    pause
    jmp .missing
.bad:
    movq $2, 80(%r12)
    jmp .fault_park
.retire:
#ifdef SRVROS_PRO112_PEERS
    call .peer_undo
#endif
#ifdef SRVROS_AIR71_C7S
    mov 64(%r12), %rax
    mov %rax, 296(%r12)
#endif
    movq $-1, 64(%r12)
    movq $2, 72(%r12)
.halt:
    cli
    hlt
    jmp .halt
.global ap_probe_fault
.type ap_probe_fault,@function
ap_probe_fault:
    /* Every vector terminates on this AP's dedicated IST stack; no IRET or EOI.
     * A faulted AP is never reused, and all storage remains pinned. */
    cli
    movq $1, 80(%r12)
.fault_park:
    movq $3, 72(%r12)
    jmp .halt
.section .note.GNU-stack,"",@progbits
