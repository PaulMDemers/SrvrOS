/* A freestanding VM fixture, never a hardware payload. Reuse the actual
 * slot layout, private descriptor setup and matching AP assembly. Only the
 * helpers referenced below survive section GC. No scheduler or devices. */
#include "ap_probe.c"

#define REQUEST __attribute__((used,section(".limine_requests")))
__attribute__((used,section(".limine_requests_start")))
static volatile uint64_t begin_requests[]=LIMINE_REQUESTS_START_MARKER;
REQUEST static volatile uint64_t base[]=LIMINE_BASE_REVISION(6);
REQUEST volatile struct limine_mp_request ap_probe_request={.id=LIMINE_MP_REQUEST_ID};
REQUEST static volatile struct limine_executable_cmdline_request args={
    .id=LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID};
__attribute__((used,section(".limine_requests_end")))
static volatile uint64_t end_requests[]=LIMINE_REQUESTS_END_MARKER;

_Static_assert(offsetof(struct limine_mp_info,extra_argument)==24,"AP argument");
static void emit(const char *s) {
    while (*s) __asm__ volatile("outb %0,$0xe9"::"a"(*s++));
}
static void digit(unsigned n) {
    char value[]={(char)('0'+n),0};
    emit(value);
}
static __attribute__((noreturn)) void finish(const char *result) {
    emit(result);
    __asm__ volatile("cli; 1: hlt; .global pro121_bsp_park; pro121_bsp_park: jmp 1b":::"memory");
    __builtin_unreachable();
}
static bool same(const char *a,const char *b) {
    while (*a && *a==*b) { a++; b++; }
    return *a==*b;
}
static uint64_t stamp(void) {
    uint32_t lo,hi;
    __asm__ volatile("lfence; rdtsc":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
/* Virtual TSC ticks, not a native microsecond calibration. */
static bool await_word(struct slot *s,uint64_t *word,uint64_t want) {
    uint64_t start=stamp();
    for (unsigned i=0;i<2000000;i++) {
        uint64_t value=get(word), now=stamp();
        if (now<start || now-start>200000000 || get(&s->fault) || value>want) return false;
        if (value==want) return true;
        __asm__ volatile("pause");
    }
    return false;
}

static bool inventory(struct limine_mp_response *r) {
    if (!r || r->revision || r->flags || r->bsp_lapic_id || r->cpu_count!=4 || !r->cpus)
        return false;
    for (unsigned i=0;i<4;i++) {
        struct limine_mp_info *p=r->cpus[i];
        if (!p || p->lapic_id>=4 || info[p->lapic_id] || p->goto_address) return false;
        for (unsigned j=0;j<i;j++)
            if (r->cpus[j]->processor_id==p->processor_id) return false;
        info[p->lapic_id]=p;
    }
    return true;
}

void kmain(void) {
    __asm__ volatile("cli; cld":::"memory");
    unsigned sig,b,c,d;
    cpuid(1,&sig,&b,&c,&d);
    if (!(c&(1u<<31))) for (;;) __asm__ volatile("hlt");
    if (!LIMINE_BASE_REVISION_SUPPORTED(base) || b>>24 || !args.response ||
        !args.response->cmdline || !inventory(ap_probe_request.response))
        finish("REFUSE inventory\n");
    const char *line=args.response->cmdline;
    unsigned inject=same(line,"pro121-vm-missing")?1:same(line,"pro121-vm-fault")?2:0;
    if (!inject && !same(line,"pro121-vm-park")) finish("REFUSE profile\n");

    /* APIC 0 stays on the bootstrap path. Publish all three slots before
     * waiting, then always request STOP from every published processor. */
    for (unsigned i=1;i<4;i++) {
        prepare(&slots[i],false,i==2?inject:0);
        info[i]->extra_argument=(uintptr_t)&slots[i];
    }
    for (unsigned i=1;i<4;i++)
        __atomic_store_n(&info[i]->goto_address,ap_probe_entry,__ATOMIC_RELEASE);
    bool ok=true;
    for (unsigned i=1;i<4;i++) {
        struct slot *s=&slots[i];
        if (!await_word(s,&s->state,1) || get(&s->apic)!=i ||
            get(&s->signature)!=sig || get(&s->ack)) ok=false;
    }
    unsigned completed=0;
    for (unsigned seq=1;ok && seq<=AP_PROBE_ROUNDS;seq++) {
        for (unsigned i=1;i<4;i++) put(&slots[i].command,seq);
        for (unsigned i=1;i<4;i++) {
            struct slot *s=&slots[i];
            if (!await_word(s,&s->ack,seq) || get(&s->state)!=1) ok=false;
        }
        if (ok) completed++;
    }
    for (unsigned i=1;i<4;i++) put(&slots[i].command,AP_PROBE_STOP);
    for (unsigned i=1;i<4;i++) {
        struct slot *s=&slots[i];
        if (!await_word(s,&s->state,2) || get(&s->ack)!=AP_PROBE_STOP ||
            get(&s->waits) || get(&s->apic)!=i || get(&s->signature)!=sig) ok=false;
        emit("AP "); digit(i); emit(" id="); digit(get(&s->apic));
        emit(" state="); digit(get(&s->state)); emit(" fault="); digit(get(&s->fault)); emit("\n");
    }
    finish(ok && completed==32 ? "READY bsp=0 rounds=32\n":"REFUSE protocol\n");
}
