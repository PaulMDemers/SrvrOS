/* Terminal v15/v16 observer. No other HDA consumer until machine reset.
 * HDA 1.0a 3.3.7-9. Only the old SDIN0 latch is acknowledged, while
 * RESET# is asserted in v15 or before assertion in v16. Never clear the new presence bit or enable DMA. */
extern bool air71_audio_step(const char *);
extern void air71_audio_halt(void);
static struct {
    uint64_t start,low,settle;
    unsigned commands,last,reply,stage,sets,power[25],final[25];
    struct cs71_image image[2];
    bool uncertain;
    unsigned failure,pre,post,release_state;
#ifdef SRVROS_AIR71_PREACK
    unsigned high,held;
    uint64_t released;
    unsigned rounds,stable;
    struct {unsigned begin[3],end[3],raw[3];} timing[32];
    bool read_high,read_held,wait_complete,settled;
#endif
    bool read_pre,ack,read_post,read_release;
    uint64_t observed;
    unsigned samples;
    struct {unsigned first,last,status;} sample[6];
    const char *sample_stop;
} crst;

/* Remember the failing comparison only. Never poll or paint from the
 * reporter. A skipped register read must be distinguishable from zero. */
static bool s2_fail(unsigned check,uint64_t value) {
    if(check){crst.failure=check;crst.observed=value;}
    return false;
}

static bool link_owner_at(unsigned base) {
    if(!air_audio_command_guard_mode(pch.dev,pch.root,true,2,true))return s2_fail(base,0);
    uint64_t smi=bootstrap_smi_count(BOOT_SMI_START);
    if(smi!=air_boot.seed_smi)return s2_fail(base?base+1:0,smi);
    uint64_t age=timer_monotonic_us()-crst.start;
    if(age>=500000)return s2_fail(base?base+2:0,age);
    return true;
}

static bool link_owner(void) {return link_owner_at(0);}

/* Only the pre-reset profile can admit a delayed clear. Follow SDIN0-only
 * readback. Time zero is immediately after the original readback, so
 * nothing is inserted between the W1C store and that read. */
static bool s2_sample_guard(uint64_t begin) {
    return link_owner() && timer_monotonic_us()-begin<10000 &&
           air_audio_read(8,4)==(crst.stage==1?1u:0u) && !air_audio_read(12,2);
}

static const char *s2_samples(uint64_t begin) {
    static const unsigned targets[]={100,250,500,1000,2000,4000};
    _Static_assert(sizeof targets/sizeof targets[0]==sizeof crst.sample/sizeof crst.sample[0],
                   "one slot per wake sample");
    uint64_t origin=timer_monotonic_us();
    for(unsigned i=0;i<sizeof targets/sizeof targets[0];i++){
        uint64_t now=timer_monotonic_us();
        if(now-begin>=10000 || now<origin)return "deadline";
        uint64_t elapsed=now-origin;
        if(elapsed<targets[i] && !timer_delay_us(targets[i]-elapsed))return "delay";
        if(!s2_sample_guard(begin))return "guard";
        uint64_t first=timer_monotonic_us();
        if(first-begin>=10000 || first-origin<targets[i] ||
           (i && first-origin<=crst.sample[i-1].last))return "clock";
        unsigned status=air_audio_read(14,2);
        uint64_t last=timer_monotonic_us();
        if(last<first || last-begin>=10000)return "deadline";
        crst.sample[i].first=first-origin;
        crst.sample[i].last=last-origin;
        crst.sample[i].status=status;
        crst.samples++;
        if(status&~1u)return "other-bits";
        if(!s2_sample_guard(begin))return "guard";
    }
#ifdef SRVROS_AIR71_PREACK
    crst.wait_complete=true; /* includes the guard after the final read */
#endif
    return "complete";
}

static void s2_value(bool valid,unsigned value) {
    if(valid)console_printf("%u",(uint64_t)value);
    else console_write("unread");
}

static void s2_report(void) {
    console_printf("air71-s2: check=%u observed=%u low_us=%u\n",
        (uint64_t)crst.failure,crst.observed,crst.low);
    console_write("STATESTS before=");
    s2_value(crst.read_pre,crst.pre);
    console_printf(" ack=%u after=",(uint64_t)crst.ack);
    s2_value(crst.read_post,crst.post);
    console_write(" release=");
    s2_value(crst.read_release,crst.release_state);
    console_write("\n");
#ifdef SRVROS_AIR71_PREACK
    console_printf("air71-ackwait: v=1 samples=%u settled=%u\n",
        (uint64_t)crst.samples,(uint64_t)crst.settled);
    console_write("air71-preack: high=");
    s2_value(crst.read_high,crst.high);
    console_write(" held=");
    s2_value(crst.read_held,crst.held);
    console_write("\n");
#endif
    if(crst.sample_stop){
        console_write("SDIN0 samples after readback: ");
        console_write(crst.sample_stop);
        console_write("\n");
        for(unsigned i=0;i<crst.samples;i++)
            console_printf("  +%u..%u us  STATESTS=%u\n",(uint64_t)crst.sample[i].first,
                (uint64_t)crst.sample[i].last,(uint64_t)crst.sample[i].status);
    }
}

static bool link_quiet(void) {
    struct air_audio_point a={0};
    return link_owner() && air_audio_sample(&a) && a.cap==0x4401 && a.ctrl==1 &&
           a.streams==8 && !a.wake && !a.irq && !a.corb && !a.rirb && !a.run &&
           !a.position && !a.reset && !a.interrupts && air_audio_read(14,2)==1 &&
           !air_audio_read(0x24,4) && !air_audio_read(0x4d,1) && !air_audio_read(0x5d,1) &&
           !air_audio_read(0x40,4) && !air_audio_read(0x44,4) &&
           !air_audio_read(0x50,4) && !air_audio_read(0x54,4) &&
           !air_audio_read(0x74,4) && link_owner();
}

static bool link_command(unsigned n,unsigned op,unsigned *reply) {
    if(!link_live || n>36 || op>0xfffff || crst.uncertain || !link_quiet())return false;
    if(!(op&0x80000) && !(n==3 && op==0x24011 && crst.stage==6 &&
        !crst.sets && crst.last==0x3a0000 && !crst.reply))return false;
    if(crst.commands){
        if(air_audio_read(0x68,2)!=2 || air_audio_read(0x60,4)!=crst.last ||
           air_audio_read(0x64,4)!=crst.reply)return false;
        cs71_status(2);
    }
    if(air_audio_read(0x68,2) || !link_owner())return false;
    crst.uncertain=true;
    crst.last=(n<<20)|op;
    *(volatile uint32_t *)(AIR_PCH_VA+0x60)=crst.last;
    if(air_audio_read(0x60,4)!=crst.last || air_audio_read(0x68,2) || !link_owner())return false;
    if(!(op&0x80000))crst.sets++;
    cs71_status(1);
    crst.commands++;
    uint64_t begin=timer_monotonic_us();
    for(unsigned i=0;i<100000;i++){
        unsigned status=air_audio_read(0x68,2);
        if(status>2 || timer_monotonic_us()-begin>=5000)return false;
        if(status==2){
            *reply=crst.reply=air_audio_read(0x64,4);
            if(!link_quiet())return false;
            crst.uncertain=false;
            return true;
        }
        __asm__ volatile("pause");
    }
    return false;
}

static bool link_expect(unsigned n,unsigned op,unsigned value) {
    unsigned v;
    return link_command(n,op,&v) && v==value;
}

static bool link_image(struct cs71_image *s) {
    static const unsigned gpio[]={0xf0011,0xf1500,0xf1600,0xf1700,0xf1800,0xf1900,0xf1a00,0xf0800};
    for(unsigned i=0;i<8;i++)if(!route_read(1,gpio[i],&s->gpio[i]))return false;
    for(unsigned n=2;n<=36;n++)if(!route_node(n,s->node[n]))return false;
    return true;
}

static unsigned link_changes(const struct cs71_image *s,bool report) {
    unsigned changed=0;
    for(unsigned n=1;n<=36;n++){
        const unsigned *a=n==1?routes[0].gpio:routes[0].node[n];
        const unsigned *b=n==1?s->gpio:s->node[n];
        for(unsigned i=0;i<(n==1?8:R_WORDS);i++)if(a[i]!=b[i]){
            changed++;
            if(report)console_printf("air71-crst-diff: n=%u field=%u old=%u new=%u\n",
                (uint64_t)n,(uint64_t)i,(uint64_t)a[i],(uint64_t)b[i]);
        }
    }
    return changed;
}

#ifdef SRVROS_AIR71_PREACK
/* Time each GET from the first confirmed CRST-high readback. Do not
 * infer a transition instant from the end of a three-node sweep. */
static bool widget_settle(void) {
    static const unsigned nodes[]={2,6,7};
    unsigned seen=0;
    for(unsigned i=0;i<32;i++){
        if(i && !timer_delay_us(1000))return false;
        for(unsigned k=0;k<3;k++){
            uint64_t first=timer_monotonic_us()-crst.released;
            if(first>=100000 || first<crst.settle ||
               (k && first<crst.timing[i].end[k-1]) ||
               (!k && i && first<crst.timing[i-1].end[2]+1000))return false;
            unsigned v;
            if(!link_command(nodes[k],0xf0500,&v))return false;
            uint64_t last=timer_monotonic_us()-crst.released;
            if(last<first || last>=100000)return false;
            crst.timing[i].begin[k]=first;
            crst.timing[i].end[k]=last;
            crst.timing[i].raw[k]=v;
        }
        crst.rounds++;
        for(unsigned k=0;k<3;k++){
            unsigned raw=crst.timing[i].raw[k];
            if(!raw)seen|=1u<<k;
            else if(raw!=0x30 || (seen&(1u<<k)))return false;
        }
        if(seen==7 && ++crst.stable==3)return true;
    }
    return false;
}

static void widget_report(void) {
    for(unsigned i=0;i<crst.rounds;i++){
        console_printf("air71-settle: i=%u",(uint64_t)i);
        for(unsigned k=0;k<3;k++)
            console_printf(" %u,%u,%u",(uint64_t)crst.timing[i].begin[k],
                (uint64_t)crst.timing[i].end[k],(uint64_t)crst.timing[i].raw[k]);
        console_write("\n");
    }
}
#endif

static bool link_recover(void) {
    crst.stage=4;
    if(!air71_audio_step("Audio 83  Reset released. SDIN0 returned. Checking identity\n"))return false;
    if(!link_expect(0,0xf0000,0x10134208) || !link_expect(0,0xf0002,0x100300) ||
       !link_expect(0,0xf0004,0x10001) || !link_expect(1,0xf0004,0x20023) ||
       !link_expect(1,0xf2000,0x106b7d00))return false;
    crst.stage=5;
    if(!air71_audio_step("Audio 84  Reading power, GPIO and routes\n"))return false;
    bool power_same=true;
#ifdef SRVROS_AIR71_PREACK
    if(!widget_settle())return false;
    /* A transient must never widen eligibility for a format SET. */
    if(crst.rounds>3)power_same=false;
#endif
    for(unsigned n=1;n<=24;n++){
        if(!link_command(n,0xf0500,&crst.power[n]) || (crst.power[n]&~0x4ffu))return false;
        if((crst.power[n]&255)!=cs71.power[1][n])power_same=false;
    }
    if(!link_image(&crst.image[0]))return false;
    crst.stage=6;
    if(!air71_audio_step("Audio 85  Comparing settings and checking format restore\n"))return false;
    /* Only replay the exact muted, unassigned speaker converter format
     * if it is the sole loss. Never write pins, gain, GPIO or power. */
    const unsigned *dac=routes[0].node[3];
    if(power_same && link_changes(&crst.image[0],false)==1 && dac[R_CAP]==0xd043d &&
       dac[R_FORMAT]==0x4011 && !dac[R_STREAM] && dac[R_OUT]==0x8080 &&
       !crst.image[0].node[3][R_FORMAT] && routes[0].node[18][R_LIST]==3){
        if(!link_expect(3,0xf0600,0) || !link_expect(3,0xba000,128) ||
           !link_expect(3,0xb8000,128) || !link_expect(3,0xa0000,0) ||
           !link_expect(3,0x24011,0) || !link_expect(3,0xa0000,0x4011))return false;
    }
    crst.stage=7;
    if(!air71_audio_step("Audio 86  Verifying power and routes\n"))return false;
    for(unsigned n=1;n<=24;n++)
        if(!link_command(n,0xf0500,&crst.final[n]) || (crst.final[n]&~0x4ffu))return false;
    if(!link_image(&crst.image[1]) || !link_expect(0,0xf0002,0x100300))return false;
    crst.stage=8;
    return true;
}

#ifdef SRVROS_AIR71_PREACK
/* This Air sometimes returns the captured bit on the immediate read.
 * Never accept any nonzero delayed sample, even if it later clears.
 * Keep the original high-state recheck and full snapshot after this. */
static bool ack_wait_clear(void) {
    if(crst.stage!=1 || !crst.wait_complete || crst.samples!=6 ||
       crst.sample[0].last>500 || crst.sample[5].last>5000 ||
       !restart_owner(2))return false;
    for(unsigned i=0;i<crst.samples;i++)
        if(crst.sample[i].status)return false;
    crst.settled=true;
    return true;
}
#endif

static bool ack_sdin0(uint64_t begin) {
    if(crst.ack)return false;
    crst.pre=air_audio_read(14,2);
    crst.read_pre=true;
    if(crst.pre!=1)return s2_fail(207,crst.pre);
#ifdef TEST_CODEC
    mock_ack();
#else
    *(volatile uint16_t *)(AIR_PCH_VA+14)=1;
#endif
    crst.ack=true;
    crst.post=air_audio_read(14,2);
    crst.read_post=true;
    if(crst.post){
        if(crst.post==1){
            crst.sample_stop=s2_samples(begin);
#ifdef SRVROS_AIR71_PREACK
            if(ack_wait_clear())return true;
#endif
        }
        return s2_fail(208,crst.post);
    }
    return true;
}

#ifdef SRVROS_AIR71_PREACK
/* Intel 9 Series PCH 17.1.2.6 note 3: GCTL is the only writable
 * MMIO register under reset. Clear just the captured flag while up.
 * Revalidate the full quiet signature with STATESTS now exactly zero. */
__attribute__((noinline)) static bool air71_pre_ack(void) {
    if(crst.stage!=1 || !restart_owner(2) || !link_owner())return s2_fail(101,0);
    unsigned control=air_audio_read(8,4);
    if(control!=1)return s2_fail(102,control);
    unsigned wake=air_audio_read(12,2);
    if(wake)return s2_fail(103,wake);
    if(!ack_sdin0(crst.start))return false;
    if(!timer_delay_us(100) || !link_owner())return s2_fail(104,0);
    crst.high=air_audio_read(14,2);
    crst.read_high=true;
    if(crst.high)return s2_fail(105,crst.high);
    if(!restart_snapshot_state(2,0))return s2_fail(106,0);
    return true;
}
#endif

static bool link_edge(unsigned value) {
    if(!link_owner_at(value?213:0))return false;
    unsigned v=air_audio_read(8,4);
    if(v!=(value^1u))return s2_fail(value?216:0,v);
    v=air_audio_read(12,2);
    if(v)return s2_fail(value?217:0,v);
    v=air_audio_read(14,2);
    if(value){crst.release_state=v;crst.read_release=true;}
#ifdef SRVROS_AIR71_PREACK
    if(v)return s2_fail(value?218:107,v);
#else
    if(v!=(value^1u))return s2_fail(value?218:0,v);
#endif
#ifdef TEST_CODEC
    mock_edge(value);
#else
    *(volatile uint32_t *)(AIR_PCH_VA+8)=value;
#endif
    uint64_t begin=timer_monotonic_us();
    for(unsigned i=0;i<100000;i++){
        unsigned read=air_audio_read(8,4);
        if(read>1)return s2_fail(value?219:0,read);
        uint64_t elapsed=timer_monotonic_us()-begin;
        if(elapsed>=10000)return s2_fail(value?220:0,elapsed);
        if(read==value){
#ifdef SRVROS_AIR71_PREACK
            if(value)crst.released=begin+elapsed;
#endif
            return link_owner_at(value?222:0);
        }
        __asm__ volatile("pause");
    }
    return s2_fail(value?221:0,100000);
}

#ifdef SRVROS_AIR71_D3HOT
#include "air71_d3hot.inc"
#endif

static bool link_baseline(void) {
    const unsigned *dac=routes[0].node[3];
    if(dac[R_CAP]!=0xd043d || dac[R_FORMAT]!=0x4011 || dac[R_OUT]!=0x8080 ||
       routes[0].gpio[4] || routes[0].gpio[5] || routes[0].gpio[7])return false;
    for(unsigned n=2;n<=36;n++)
        if(routes[0].node[n][R_STREAM] || routes[0].node[n][R_UNSOL])return false;
    for(unsigned n=1;n<=24;n++){
        unsigned expected=n==3?0x33:0;
        if(cs71.power[1][n]!=expected || (cs71.power[0][n]&~0x400u)!=expected)return false;
    }
    return true;
}

__attribute__((noinline)) static bool air71_link_reset(void) {
    uint64_t pa;
    if(crst.stage || cs71.uncertain || tag_owed || !pch.complete || pch.owed ||
       pch.uncertain || batches!=10 || restart71.checks!=5 || restart71.writes!=4 ||
       cs71.last!=0xf0002 || cs71.reply!=0x100300 ||
       !air_audio_guard(pch.dev,pch.root,false) || vmm_virt_to_phys(AIR_PCH_VA,&pa) ||
       !vmm_map_page(AIR_PCH_VA,AIR_PCH_PA,VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE))
        return false;
    cs71.start=restart71.start=crst.start=timer_monotonic_us();
    crst.stage=1;
    if(!restart_snapshot(6) || !restart_command(6,2) || !restart_snapshot(2) ||
       !timer_delay_us(1000) || !restart_snapshot(2))return false;
#ifdef SRVROS_AIR71_PREACK
    if(!air71_pre_ack())return false;
#endif
    if(!link_edge(0))return false;
    uint64_t begin=timer_monotonic_us();
    crst.stage=2;
    if(!timer_delay_us(1000))return s2_fail(201,0);
    if(!link_owner_at(202))return false;
    unsigned control=air_audio_read(8,4);
    if(control)return s2_fail(205,control);
    unsigned wake=air_audio_read(12,2);
    if(wake)return s2_fail(206,wake);
#ifdef SRVROS_AIR71_PREACK
    crst.held=air_audio_read(14,2);
    crst.read_held=true;
    if(crst.held)return s2_fail(207,crst.held);
#else
    if(!ack_sdin0(begin))return false;
#endif
    if(!timer_delay_us(100))return s2_fail(209,0);
    crst.low=timer_monotonic_us()-begin;
    if(crst.low<1100)return s2_fail(210,crst.low);
    if(crst.low>=10000)return s2_fail(211,crst.low);
#ifdef SRVROS_AIR71_D3HOT
    /* low is the pre-transition reset hold. Log the extended hold separately. */
    if(!air71_d3_cycle(begin))return s2_fail(300+d3.phase,d3.pm);
#endif
    if(!link_edge(1))return false;
    crst.stage=3;
    begin=timer_monotonic_us();
    if(!timer_delay_us(2000) || !link_owner())return false;
    crst.settle=timer_monotonic_us()-begin;
    unsigned presence=air_audio_read(14,2);
    if(crst.settle<2000 || crst.settle>=10000 || !link_quiet() || air_audio_read(0x68,2))
        return false;
    link_live=true;
    bool completed=link_recover();
    link_live=false;
    if(crst.uncertain || !link_quiet() || !vmm_virt_to_phys(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA ||
       !vmm_unmap_page(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA || vmm_virt_to_phys(AIR_PCH_VA,&pa) ||
       !air_audio_command_guard_mode(pch.dev,pch.root,false,2,false))return false;
    s2_report();
#ifdef SRVROS_AIR71_D3HOT
    d3_report();
#endif
#ifdef SRVROS_AIR71_PREACK
    widget_report();
#endif
    if(!completed){
        air71_audio_halt();
        console_printf("Audio 87  Incomplete stage=%u last=%u reply=%u\n",
            (uint64_t)crst.stage,(uint64_t)crst.last,(uint64_t)crst.reply);
        console_set_framebuffer_muted(true);
    }else air71_audio_step("Audio 87  Codec scan complete. DMA remains disabled.\n");
    unsigned before=crst.stage>=6?link_changes(&crst.image[0],true):0;
    unsigned after=completed?link_changes(&crst.image[1],false):0;
    if(crst.stage>=6)for(unsigned n=1;n<=24;n++)
        console_printf("air71-crst-power: n=%u raw=%u final=%u\n",(uint64_t)n,(uint64_t)crst.power[n],(uint64_t)crst.final[n]);
    console_printf("air71-crst: v=1 stage=%u cmd=2 low=%u settle=%u state=1,0,%u commands=%u sets=%u before=%u after=%u last=%u reply=%u\n",
        (uint64_t)crst.stage,crst.low,crst.settle,(uint64_t)presence,(uint64_t)crst.commands,
        (uint64_t)crst.sets,(uint64_t)before,(uint64_t)after,(uint64_t)crst.last,(uint64_t)crst.reply);
    return true;
}
