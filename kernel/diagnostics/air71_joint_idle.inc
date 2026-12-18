/* Diagnostic only. The normal timer, IOAPIC and device workers have not
 * started. Keep IF clear during MWAIT. Only admit the pending private tick
 * after releasing peers, with all lower priority classes blocked. */
#define JR(off) (*(volatile uint32_t *)(0xffffc000fee00000ull+(off)))
#define JT_MASK (1u<<16)
#define JT_LVT (0x20000u|240u)
static struct {
    uint32_t lvt,divide,priority,period,initial;
    unsigned retired;
    bool saved;
} jt;
volatile uint64_t joint_irqs;
__asm__(".text\n.global joint_timer_irq\njoint_timer_irq:\n incq joint_irqs(%rip)\n iretq\n");
static uint64_t quiet_line[8] __attribute__((aligned(64)));

static bool jt_quiet(void) {
    return JR(0xf0)==0x1ff && (JR(0x350)&JT_MASK) && !(JR(0x270)&0xffff0000u) &&
           !(JR(0x170)&0xffff0000u) && JR(0x80)==0xe0 && JR(0xa0)==0xe0;
}
static bool jt_drain(void) {
    JR(0x320)=JT_MASK|240;
    JR(0x380)=0;
    if(JR(0x390) || JR(0x80)!=0xe0 || !(JR(0x350)&JT_MASK) ||
       (JR(0x270)&0xffff0000u)!=JT_MASK || (JR(0x170)&0xffff0000u))return false;
    uint64_t before=joint_irqs;
    __asm__ volatile("sti; nop; cli":::"memory","cc");
    if(joint_irqs!=before+1 || (JR(0x170)&0xffff0000u)!=JT_MASK)return false;
    JR(0xb0)=0;
    return jt_quiet();
}
static bool jt_arm(void) {
    if(!jt_quiet() || JR(0x390) || JR(0x3e0)!=3)return false;
    JR(0x320)=JT_LVT;
    JR(0x380)=jt.period;
    return JR(0x320)==JT_LVT && JR(0x380)==jt.period && JR(0x390)>jt.period/2;
}
static bool jt_prove(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0":"=r"(flags));
    if((flags&512) || JR(0x20) || !(JR(0x320)&JT_MASK) ||
       !(JR(0x350)&JT_MASK) || JR(0xa0) || JR(0x80))return false;
    /* Firmware may leave a masked periodic counter running. Preserve its
     * period and mode, never restart a spent one-shot or alter a deadline. */
    jt.lvt=JR(0x320);
    jt.initial=JR(0x380);
    if((jt.lvt&0x40000) || (!(jt.lvt&0x20000) && (jt.initial || JR(0x390))))return false;
    jt.divide=JR(0x3e0);jt.priority=JR(0x80);jt.saved=true;
    JR(0x380)=0;
    JR(0x80)=0xe0;
    if(!jt_quiet())return false;
    JR(0x320)=JT_MASK|240;
    JR(0x3e0)=3;
    uint64_t t=timer_monotonic_us();
    JR(0x380)=UINT32_MAX;
    if(!timer_delay_us(5000))return false;
    uint64_t elapsed=UINT32_MAX-JR(0x390),us=timer_monotonic_us()-t;
    JR(0x380)=0;
    if(us<5000 || us>7000 || elapsed<25000 || elapsed>50000)return false;
    jt.period=elapsed*10000/us;
    t=timer_monotonic_us();
    if(jt.period<58000 || jt.period>67000 || !jt_arm())return false;
    for(unsigned i=0;i<1000000;i++) {
        us=timer_monotonic_us()-t;
        if(us>15000)return false;
        if(JR(0x270)&JT_MASK)return jt_drain() && us>=9000 && us<=11000;
    }
    return false;
}

static bool joint_wait(void) {
    uint64_t start=timer_monotonic_us(),seq=coord_rounds+1;
    if(!ap_c3_prepare(1,seq,start))return false;
    if(!jt_arm())return coord_fail(10);
    uint64_t t=read64(0x10),c=read64(0x3fc),p=read64(0x3f8);
    __asm__ volatile("monitor"::"a"(quiet_line),"c"(0),"d"(0):"memory");
    __asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
    uint64_t dp=read64(0x3f8)-p,dc=read64(0x3fc)-c,dt=read64(0x10)-t;
    bool ok=ap_c3_finish(seq,start,dt,dc,dp,true);
    uint64_t us=timer_monotonic_us()-start;
    return jt_drain() && ok && us>=9000 && us<=15000;
}

bool air_joint_start(const char *line) {
    return ap_probe_run(line) && jt_prove() && joint_wait() && joint_wait();
}
bool air_joint_window(unsigned phase,uint64_t *v) {
    if(phase>=3 || coord_rounds!=2+10*phase)return false;
    v[0]=timer_monotonic_us();
    uint64_t t=read64(0x10),c=read64(0x3fc),p2=read64(0x60d),p3=read64(0x3f8);
    for(unsigned n=0;n<10;n++) {
        if(!joint_wait())return false;
        const struct coord_row *r=&coord_rows[coord_rounds-1];
        for(unsigned j=0;j<count;j++)if(info[j]->lapic_id==2) {
            v[6]+=r->peer_tsc[j];v[7]+=r->peer_core[j];
        }
    }
    v[4]=read64(0x3f8)-p3;v[3]=read64(0x60d)-p2;
    v[5]=read64(0x3fc)-c;v[2]=read64(0x10)-t;
    v[1]=timer_monotonic_us();
    return v[1]-v[0]>=90000 && v[1]-v[0]<=130000 && v[2] && v[3]<=v[2] &&
           v[4]<=v[2]-v[3] && v[5]<=v[2] && v[6] && v[7]<=v[6] && read64(0xe2)==coord_config;
}
bool air_joint_stop(uint64_t *stats) {
    bool ok=true;
    if(jt.saved) {
        JR(0x320)=JT_MASK|240;JR(0x380)=0;
        if(JR(0x270)&JT_MASK)ok=jt_drain();
        ok=ok && jt_quiet() && !JR(0x390);
        JR(0x3e0)=jt.divide;JR(0x320)=jt.lvt;JR(0x380)=jt.initial;JR(0x80)=jt.priority;
        ok=ok && JR(0x3e0)==jt.divide && JR(0x320)==jt.lvt && JR(0x380)==jt.initial &&
           JR(0x80)==jt.priority;
    }
    if(owner_pending) {
        for(unsigned i=0;i<count;i++)put(&slots[i].command,AP_PROBE_STOP);
        for(unsigned i=0;i<count;i++)
            if(wait_value(&slots[i],true,2,&retire[i],NULL,true) &&
               get(&slots[i].ack)==AP_PROBE_STOP && !get(&slots[i].fault))jt.retired++;
        ok=ok && jt.retired==count;
    }
    stats[0]=coord_rounds;stats[1]=jt.retired;stats[2]=joint_irqs;
    stats[3]=jt.period;stats[4]=coord_fault;
    return ok;
}
