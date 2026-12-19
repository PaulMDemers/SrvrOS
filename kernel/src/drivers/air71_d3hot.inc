/* v17 active BSP or v18 coordinated C7s. Keep CRST asserted throughout.
 * PCI PM 1.2 transition quiet time in both directions. No audio MMIO
 * between clearing Command and verifying D0, identity, BAR and decode.
 * Never replay bus master, firmware buffers, PME status or wake events. */
struct d3_window { uint64_t us,tsc,c2,c3; };
static struct {
    unsigned phase,stores,pm,cmd;
    uint64_t wait[2],held;
    struct d3_window row[3];
} d3;

static uint64_t d3_counter(unsigned index) {
#ifdef TEST_CODEC
    return index==0x10 ? clock_us*1600 : 0;
#else
    unsigned lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(index):"memory");
    return ((uint64_t)hi<<32)|lo;
#endif
}

static bool d3_guard(unsigned cmd,unsigned pm) {
    return air_audio_pm_guard(pch.dev,pch.root,true,cmd,true,pm) &&
           pci_read_config16(pch.dev,0x52)==0xc843 &&
           bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi &&
           timer_monotonic_us()-crst.start<120000 &&
           (d3.cmd=pci_read_config16(pch.dev,4))==cmd &&
           (d3.pm=pci_read_config16(pch.dev,0x54))==pm;
}

static bool d3_reset_held(void) {
    return link_owner() && !air_audio_read(8,4) && !air_audio_read(12,2) &&
           !air_audio_read(14,2) && d3_guard(2,8);
}

#ifdef SRVROS_AIR71_D3IDLE
extern bool air71_d3_idle_ready(unsigned);
extern bool air71_d3_idle_wait(unsigned);
#endif

/* Keep the outer counters around the entire request. In v18 the
 * nested sample covers only the interval after arming all peers. */
static bool d3_measure(unsigned i,unsigned pm) {
    struct d3_window *r=&d3.row[i];
    if(!d3_guard(0,pm))return false;
    uint64_t start=timer_monotonic_us(),tsc=d3_counter(0x10);
    uint64_t c2=d3_counter(0x60d),c3=d3_counter(0x3f8);
#ifdef SRVROS_AIR71_D3IDLE
    bool ok=air71_d3_idle_wait(i);
#else
    bool ok=timer_delay_us(10000);
#endif
    r->c3=d3_counter(0x3f8)-c3;
    r->c2=d3_counter(0x60d)-c2;
    r->tsc=d3_counter(0x10)-tsc;
    r->us=timer_monotonic_us()-start;
    return ok && r->us>=10000 && r->us<15000 && r->tsc>=r->us*1400 &&
           r->tsc<=r->us*1800 && r->c2<=r->tsc && r->c3<=r->tsc-r->c2 &&
           d3_guard(0,pm);
}

static bool d3_change(unsigned i,unsigned from,unsigned to) {
    if(d3.stores!=i || !d3_guard(0,from))return false;
    d3.stores++;
    pci_write_config16(pch.dev,0x54,to);
    uint64_t start=timer_monotonic_us();
    if(!timer_delay_us(12000))return false;
    d3.wait[i]=timer_monotonic_us()-start;
    return d3.wait[i]>=12000 && d3.wait[i]<20000 && d3_guard(0,to);
}

__attribute__((noinline)) static bool air71_d3_cycle(uint64_t begin) {
    if(d3.phase || crst.stage!=2 || !crst.read_held || crst.held ||
       !crst.ack || !d3_reset_held())return false;
#ifdef SRVROS_AIR71_D3IDLE
    if(!air71_d3_idle_ready(0))return false;
#endif
    d3.phase=1;
    pci_write_config16(pch.dev,4,0);
    if(!d3_measure(0,8))return false;
#ifdef SRVROS_AIR71_D3IDLE
    if(!air71_d3_idle_ready(1))return false;
#endif
    d3.phase=2;
    if(!d3_change(0,8,11))return false;
    d3.phase=3;
    bool measured=d3_measure(1,11);
    /* A counter error is not ownership loss. Attempt the guarded
     * return even if the observation failed. Never force a write. */
    d3.phase=4;
    if(!d3_change(1,11,8))return false;
    d3.phase=5;
    bool final=measured && d3_measure(2,8);
    if(!d3_guard(0,8))return false;
    pci_write_config16(pch.dev,4,2);
    d3.phase=6;
    if(!d3_reset_held())return false;
    d3.held=timer_monotonic_us()-begin;
    return measured && final && d3.held>=crst.low+54000 && d3.held<100000;
}

static void d3_report(void) {
    console_printf("air71-d3: phase=%u stores=%u pm=%u cmd=%u in=%u out=%u held=%u\n",
        (uint64_t)d3.phase,(uint64_t)d3.stores,(uint64_t)d3.pm,(uint64_t)d3.cmd,
        d3.wait[0],d3.wait[1],d3.held);
    for(unsigned i=0;i<3;i++){
        const struct d3_window *r=&d3.row[i];
        console_printf("air71-d3-window: i=%u pm=%u us=%u tsc=%u c2=%u c3=%u\n",
            (uint64_t)i,(uint64_t)(i==1?11:8),r->us,r->tsc,r->c2,r->c3);
    }
}
