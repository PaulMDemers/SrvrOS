/* Guest-only xAPIC, physical fixed delivery to APIC ID 1. */
extern void pro121_ipi_wait(void);
static volatile uint32_t *const apic=(volatile uint32_t *)IPI_VA;
static uint64_t deliveries,detached,flushed;
static void setup_apic(unsigned id){
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0x1b));
    CHECK(!hi && (lo&0xfffffc00u)==0xfee00800u && apic[0x20/4]==id<<24);
    apic[0x320/4]=1u<<16;
    apic[0x350/4]=1u<<16;
    apic[0x360/4]=1u<<16;
    apic[0x80/4]=0;
    apic[0xf0/4]=0x1ff;
    CHECK((apic[0xf0/4]&0x1ff)==0x1ff);
}
static void wait_icr(void){
    for(unsigned i=0;i<1000000;i++){
        if(!(apic[0x300/4]&(1u<<12)))return;
        __asm__ volatile("pause");
    }
    stop(17,"FAIL busy ICR, resources retained\n");
}
static void notify_peer(void){
    wait_icr();
    __asm__ volatile("mfence":::"memory");
    apic[0x310/4]=1u<<24;
    apic[0x300/4]=(1u<<14)|IPI_VECTOR;
    wait_icr();
}
static void service(uint64_t seq);
#ifdef SRVROS_PRO121_ACTIVE_VM
static bool writer_interrupt(void);
#endif
void pro121_ipi_handle(void){
    unsigned isr=(0x100+16*(IPI_VECTOR/32))/4;
    uint32_t bit=1u<<(IPI_VECTOR%32);
    uint64_t seq=acquire(&channel.sent);
    CHECK(!(reserved_guard_flags()&512) && apic[0x20/4]==1u<<24 &&
          (apic[isr]&bit) && acquire(&channel.ack)==seq-1);
#ifdef SRVROS_PRO121_ACTIVE_VM
    if(writer_interrupt())return;
#endif
    CHECK(seq==deliveries+2);
    service(seq);
    apic[0xb0/4]=0;
    CHECK(!(apic[isr]&bit));
    ++deliveries;
}
