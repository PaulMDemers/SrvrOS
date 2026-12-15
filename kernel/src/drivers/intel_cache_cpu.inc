static void cpuid(uint32_t leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(leaf),"c"(0));
}
static bool read_cpu(void *ctx,struct x86_cache_cpu *c) {
    (void)ctx;uint32_t a,b,x,d;
    cpuid(0,&a,&b,&x,&d);if(a<1)return false;
    c->vendor[0]=b;c->vendor[1]=d;c->vendor[2]=x;
    cpuid(1,&a,&b,&x,&d);c->signature=a;c->features=d;
    cpuid(0x80000000,&a,&b,&x,&d);if(a<0x80000008)return false;
    cpuid(0x80000008,&a,&b,&x,&d);c->physical_bits=a&255;
    __asm__ volatile("mov %%cr0,%0":"=r"(c->cr0));return true;
}
static bool read_msr(void *ctx,uint32_t n,uint64_t *v) {
    (void)ctx;uint32_t a,d;
    /* The core admits exactly architectural PAT/MTRR reads after feature
     * checks. No external register index or write callback is accepted. */
    __asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(n));*v=a|((uint64_t)d<<32);return true;
}
