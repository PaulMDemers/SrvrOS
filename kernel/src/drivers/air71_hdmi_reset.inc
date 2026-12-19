/* v23 only. Keep the BIOS request asserted, link in D0 and DMA
 * inhibited. Never replay the firmware vendor SET or clear a new event. */
static struct {
    unsigned phase,edges,control,state,wake,status,command,response,ring,offset,observed;
    uint64_t low,settle;
} hr;

static bool hr_sample(struct vendor_lease *v) {
    if(!vendor_owned(v,2) || !v->h.mapped)return false;
    volatile const uint16_t *w=(volatile const uint16_t *)HDA_VA;
    volatile const uint32_t *l=(volatile const uint32_t *)HDA_VA;
    hr.control=l[2];
    hr.wake=w[6];
    hr.state=w[7];
    hr.status=w[0x68/2];
    hr.command=l[0x60/4];
    hr.response=l[0x64/4];
    hr.ring=(l[0x4c/4]>>16)|((l[0x5c/4]>>16)<<16);
    return !hr.wake && hr.state<=1 && vendor_owned(v,2);
}

#ifdef SRVROS_AIR71_WPULSE
#include "air71_well_pulse.inc"
#endif

/* Two 28-GET recovery batches, charged at the slower observed rate.
 * Add 8 ms for pulse, settle, inter-pass delay and checkpoints.
 * Keep the last 25 ms for handback. This estimate can only refuse.
 * The original per-command, reset, widget and lease limits still apply. */
static bool hr_budget(uint64_t age,uint64_t reserve){
    return age<45000 && reserve>=8000 && reserve<75000-age;
}

/* A posted write is never retried. Do not write any other register
 * with the link down. Bound the wait by elapsed time and iterations. */
static bool hr_edge(struct vendor_lease *v,unsigned up) {
    if(up>1 || hr.edges!=up || !hr_sample(v) || hr.control!=1-up || hr.state ||
       (!up && (!vendor_quiet(v,2,HDMI_GET) || hr.response)) ||
       !vendor_owned(v,2))return false;
    volatile uint32_t *ctl=(volatile uint32_t *)(HDA_VA+8);
    uint64_t start=timer_monotonic_us();
    if(!start || start-v->start>=70000 || *ctl!=1-up)return false;
    if(!up){
        hp.admit=start-v->start;
        if(!hr_budget(hp.admit,hp.estimate))return false;
    }
    hr.edges++;
#ifdef TEST_AIR71_VENDOR
    mock_hdmi_edge(up);
#else
    *ctl=up;
#endif
    for(unsigned i=0;i<10000;i++){
        hr.control=*ctl;
        if(hr.control>1 || timer_monotonic_us()-start>=5000)return false;
        if(hr.control==up)return vendor_owned(v,2);
        __asm__ volatile("pause");
    }
    return false;
}

static bool hr_pass(struct vendor_lease *v) {
    unsigned start=hdmi_capture.count;
    bool ok=widget_pass(v);
    if(v->stage!=6 || !vendor_quiet(v,2,v->last))return false;
    for(unsigned i=start;i<hdmi_capture.count;i++){
        const struct hdmi_word *r=&hdmi_capture.words[i];
        hr.offset=i;
        hr.observed=r->reply;
        if(i-start>=sizeof hwake_image/sizeof hwake_image[0] ||
           r->command!=hwake_image[i-start].command ||
           r->reply!=hwake_image[i-start].reply){ok=false;break;}
    }
    if(!air71_hdmi_marker(v,hr.phase==6?9:10,hr.offset,hr.observed))return false;
    return ok && hwake_match(start);
}

bool air71_hdmi_reset(struct vendor_lease *v) {
    uint64_t old,begin;
    bool clean=true;
    uint32_t x;
    if(hr.phase || hwake.acks!=1 || hwake.commands!=4 || hwake.final ||
       hwake.reasserted || hwake.restored || v->state || v->reply ||
       !hdmi_capture.complete || hdmi_capture.count!=57 || v->last!=HDMI_GET)return false;
    if(!air71_hdmi_marker(v,4,hwake.immediate,hwake.final))return false;
    hr.phase=1;
    /* Retire the writable audio mapping before the fresh well census. */
    if(!h04_mark(v,1,0,0) || !vendor_quiet(v,2,HDMI_GET))return false;
    if(!h04_mark(v,2,0,0) || !hda_unmap(&v->h))return false;
    if(!h04_mark(v,3,0,0) || vmm_virt_to_phys_in_space(v->panel->cr3,HDA_VA,&old))return false;
    /* Same six pages and comparisons as well_dependencies. Never paint
     * with a panel mapping active or after uncertain page retirement. */
    for(unsigned n=0;n<6;n++){
        unsigned g=n==5?PANEL_POWER:n;
        uint32_t values[14];
        if(!h04_mark(v,4+2*n,0,0) || !panel_page(v->panel,g,values,&clean))return false;
        unsigned i=well_difference(g,values);
        bool differs=i<panel_words[g].count;
        if(!h04_mark(v,5+2*n,differs?panel_words[g].offset[i]+1:0,differs?values[i]:0) ||
           !well_expected(g,values))return false;
    }
#ifdef SRVROS_AIR71_WPULSE
    if(!wp_route(v))return false;
#endif
    if(!h04_mark(v,16,0,0) || !clean)return false;
    if(!h04_mark(v,17,0,0) || !vendor_owned(v,2))return false;
    if(!h04_mark(v,18,0,0) ||
       !vmm_map_page_in_space(v->panel->cr3,HDA_VA,INTEL_HDA_BASE,
          VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE))return false;
    v->h.mapped=true;
    if(!h04_mark(v,19,0,0) || !vendor_quiet(v,2,HDMI_GET))return false;
    if(!h04_mark(v,20,0,0) || h04.at[19]>=45000)return false;
    if(hp.points!=5)return false;
    uint64_t a=hp.cut[1]-hp.cut[0],b=hp.cut[3]-hp.cut[2];
    hp.estimate=8000+2*(a>b?a:b);
#ifdef SRVROS_AIR71_WPULSE
    hp.estimate+=3000; /* Additional well, remap and dependency work. */
#endif
    if(!h04_mark(v,21,0,0) || !vendor_quiet(v,2,HDMI_GET))return false;
    h04.gate=timer_monotonic_us()-v->start;
    if(!h04.gate || h04.gate>=45000)return false;
    if(!hr_budget(h04.gate,hp.estimate)){
        /* No edge or disputed transaction. Refuse via the proven v22
         * mapped handback with the original reply and status checks. */
        hdmi_capture.complete=false;
        return true;
    }
    hr.phase=2;
    if(!air71_hdmi_marker(v,5,v->state,v->reply) || !hr_edge(v,0))return false;
    begin=timer_monotonic_us();
    hr.phase=3;
    if(!timer_delay_us(1100) || !hr_sample(v) || hr.control || hr.state)return false;
#ifdef SRVROS_AIR71_WPULSE
    if(timer_monotonic_us()-begin>=2000 || !air71_well_pulse(v))return false;
#endif
    hr.low=timer_monotonic_us()-begin;
    if(hr.low<1100 || hr.low>=10000 || !hr_edge(v,1))return false;
    begin=timer_monotonic_us();
    hr.phase=4;
    if(!timer_delay_us(2000) || !hr_sample(v))return false;
    hr.settle=timer_monotonic_us()-begin;
    if(hr.control!=1 || !air71_hdmi_marker(v,6,(hr.state<<16)|hr.status,hr.ring))return false;
    if(hr.settle<2000 || hr.settle>=10000 || hr.state!=1 || hr.status)return false;
    if(!air71_hdmi_marker(v,7,hr.command,hr.response) ||
       hr.response || (hr.command && hr.command!=HDMI_GET))return false;
    /* Preserve the fresh codec indication through both PCI readbacks. */
    v->state=1;
    v->last=hr.command;
    v->first_after_reset=true;
    hr.phase=5;
    if(!vendor_quiet(v,0,v->last) || !widget_get(v,8,0xf8100,&x) ||
       !air71_hdmi_marker(v,8,v->last,x) || x)return false;
    hr.phase=6;
    if(!hr_pass(v))return false;
    hr.phase=7;
    if(!timer_delay_us(1000) || !hr_pass(v))return false;
    hr.phase=8;
    if(!widget_get(v,8,0xf8100,&x) || !air71_hdmi_marker(v,11,v->last,x) ||
       x || hdmi_capture.count!=113 ||
       !vendor_quiet(v,2,HDMI_GET))return false;
    hp.recovered=timer_monotonic_us()-v->start;
    if(hp.recovered>=75000)return false;
    hr.phase=9;
    return true;
}

static void hreset_fault(void) {
    console_printf("HDMI HALTED phase=%u edges=%u ctl=%u wake=%u state=%u icis=%u\n",
        (uint64_t)hr.phase,(uint64_t)hr.edges,(uint64_t)hr.control,(uint64_t)hr.wake,
        (uint64_t)hr.state,(uint64_t)hr.status);
    console_printf("HDMI cmd=%u reply=%u ring=%u index=%u value=%u count=%u\n",
        (uint64_t)hr.command,(uint64_t)hr.response,(uint64_t)hr.ring,
        (uint64_t)hr.offset,(uint64_t)hr.observed,(uint64_t)hdmi_capture.count);
}
static void hreset_report(void) {
    unsigned total=hdmi_capture.count+hwake.commands;
#ifdef SRVROS_AIR71_WPULSE
    if(hr.phase==9 && wp.routes==2 && wp.restored)
        console_printf("air71-wpulse: v=1 active=1 routes=%u frames=%u,%u states=1,3,2,0,2,3,1 edges=%u off=%u on=%u restored=%u down_us=%u up_us=%u us=%u tsc=%u c2=%u c3=%u\n",
        (uint64_t)wp.routes,(uint64_t)wp.frames[0],(uint64_t)wp.frames[1],
        (uint64_t)wp.writes,(uint64_t)wp.off,(uint64_t)wp.on,(uint64_t)wp.restored,
        wp.down,wp.up,wp.us,wp.tsc,wp.c2,wp.c3);
    unsigned maps=wp.writes?7:(hr.phase?6:5);
#else
    unsigned maps=hr.phase?6:5;
#endif
    console_printf("air71-hprof: setup=%u first=%u tag=%u second=%u wake=%u guards=%u guard_us=%u pairs=%u joined=%u reserve=%u admit=%u recovered=%u returned=%u\n",
        hp.cut[0],hp.cut[1],hp.cut[2],hp.cut[3],hp.cut[4],hp.guards,hp.owner_us,
        hp.paired,hp.joined,hp.estimate,hp.admit,hp.recovered,hp.returned);
    for(unsigned i=0;i<h04.count;i++)
        console_printf("air71-h04: n=%u elapsed_us=%u\n",(uint64_t)i+1,h04.at[i]);
    console_printf("air71-h04: count=%u paint_us=%u gate_us=%u\n",
        (uint64_t)h04.count,h04.paint,h04.gate);
    console_printf("air71-hmark: v=1 steps=%u\n",(uint64_t)hm_step);
    console_printf("air71-hreset: phase=%u edges=%u low=%u settle=%u presence=%u first_cmd=%u icis=%u\n",
        (uint64_t)hr.phase,(uint64_t)hr.edges,hr.low,hr.settle,(uint64_t)hr.state,
        (uint64_t)hr.command,(uint64_t)hr.status);
    console_printf("air71-hdmi: v=4 pci=6,2,6 reads=%u icis_ack=%u max_us=%u complete=%u valid=1 state=%u wake=0 maps=%u retired=%u reset=%u sets=%u restored=1\n",
        (uint64_t)total-(hwake.commands+1)/2,(uint64_t)total-(hr.edges==2),
        hdmi_capture.longest,(uint64_t)hdmi_capture.complete,(uint64_t)(hr.edges?1:hwake.final),
        (uint64_t)maps,(uint64_t)maps,(uint64_t)(hr.edges==2),
        (uint64_t)(hwake.commands+1)/2);
}
