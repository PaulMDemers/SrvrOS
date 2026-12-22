#pragma once
#ifndef SRVROS_PRO121_COMBINED_VM
#error "The two-CPU scheduler is confined to the synthetic guest"
#endif
/* The guest validates the topology before scheduler startup. No migration
 * or CPU hotplug. CPUID also works before the APIC page is mapped. */
static inline unsigned guest_cpu(void) {
    unsigned a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if ((b>>24)>1) __builtin_trap();
    return b>>24;
}
