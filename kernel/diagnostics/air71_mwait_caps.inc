static bool air_mwait_caps(void) {
    if(admission.vm)return true; /* Polling substitute, never executes MWAIT. */
    unsigned a,b,c,d;
    cpuid(5,&a,&b,&c,&d);
    if(a!=64 || b!=64 || (c&3)!=3 || !((d>>8)&15))return false;
    cpuid(6,&a,&b,&c,&d);
    if(!(a&4))return false; /* Always-running APIC timer */
    cpuid(0x80000000,&a,&b,&c,&d);
    if(a<0x80000007)return false;
    cpuid(0x80000007,&a,&b,&c,&d);
    return (d&256) && (read64(0x1a0)&(1ull<<18)) && read64(0xe2)==0x408;
}

static uint64_t air_mwait_tsc(void) {
    unsigned lo,hi;
    __asm__ volatile("lfence; rdtsc":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
