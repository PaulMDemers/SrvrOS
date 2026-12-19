/* v24 only. APs and the GT lease have retired. The BSP stays active.
 * Never access the switched domain while waiting for power. */
static struct {
    unsigned writes,frames[2],routes;
    uint64_t us,tsc,c2,c3,down,up;
    bool off,on,restored;
} wp;

static bool wp_route(struct vendor_lease *v){
    bool clean=true;
    uint32_t r[14];
    if(wp.routes>=2 || v->h.mapped || !vendor_owned(v,2))return false;
    for(unsigned g=PANEL_A;g<=PANEL_EDP_CTL;g++){
        if(!panel_page(v->panel,g,r,&clean) || !clean)return false;
        if(g==PANEL_A){
            if(r[0]!=0x40000000 || r[1]!=0x98000400 || r[2]!=0x1600 ||
               r[3] || r[4] || r[5] || r[6]!=air_boot.plane)return false;
            wp.frames[wp.routes]=r[7];
        }else if(g==PANEL_B || g==PANEL_C){
            if(r[0]!=0x40000000 || r[1] || r[2] || r[3])return false;
        }else if(g==PANEL_TRANS_A){
            if(r[0]!=0x30000 || r[1]!=0x055502ff || r[2] || r[3])return false;
        }else if(g==PANEL_EDP_DDI){
            if(r[0]!=0x82200000 || r[1]!=0x05db0555 || r[2]!=0x031f02ff)return false;
        }else if(r[0]!=0xc0000000)return false;
    }
    wp.routes++;
    unsigned delta=wp.frames[1]-wp.frames[0];
    return vendor_owned(v,2) && (wp.routes==1 || (delta && delta<=6));
}

static uint64_t wp_counter(unsigned index){
#ifdef TEST_AIR71_VENDOR
    return mock_wp_counter(index);
#else
    unsigned lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(index):"memory");
    return ((uint64_t)hi<<32)|lo;
#endif
}

/* Never treat the transfer helper's zero (invalid) as proof of OFF.
 * Requests must be exact and every physical indication must agree. */
static bool wp_wait(struct well_io *io,bool up,uint64_t *elapsed){
    uint64_t start=timer_monotonic_us();
    unsigned stable=0;
    for(unsigned j=0;j<256;j++){
        if(!io->owned(io->ctx))return false;
        bool match=true;
        for(unsigned i=0;i<4;i++){
            uint32_t x=io->read(io->ctx,i);
            if((x&0xbfffffffU)!=((up && i==1)?0x80000000U:0))return false;
            if(((x>>30)&1)!=up)match=false;
        }
        *elapsed=timer_monotonic_us()-start;
        if(*elapsed>=1000)return false;
        stable=match?stable+1:0;
        if(stable==2)return io->owned(io->ctx);
    }
    return false;
}

static bool wp_window(struct well_io *io){
    uint64_t start=timer_monotonic_us(),t=wp_counter(0x10);
    uint64_t c2=wp_counter(0x60d),c3=wp_counter(0x3f8);
    bool delay=timer_delay_us(500);
    wp.c3=wp_counter(0x3f8)-c3;
    wp.c2=wp_counter(0x60d)-c2;
    wp.tsc=wp_counter(0x10)-t;
    wp.us=timer_monotonic_us()-start;
    uint64_t check;
    return delay && wp.us>=500 && wp.us<1000 &&
           wp.tsc>=1400*wp.us && wp.tsc<=1800*wp.us &&
           wp.c2<=wp.tsc && wp.c3<=wp.tsc-wp.c2 && wp_wait(io,false,&check);
}

/* The driver owns the last request. Issue one clear and one set.
 * Even a timeout or rejected counter sample must take the restore path.
 * Never retry a disputed store or write through a lost alias. */
static bool wp_cycle(struct vendor_lease *v,struct well_io *io){
    struct well_record path={0};
    bool measured=false,raised=false;
    unsigned state;
    if(!well_step(io,&path,1,3) || !well_step(io,&path,3,2))goto restore;
    if(well_readback(io)!=2 || !vendor_owned(v,2) ||
       timer_monotonic_us()-v->start-hp.admit>=3000 ||
       !io->owned(io->ctx) || io->read(io->ctx,1)!=0xc0000000u)goto restore;
    wp.writes++;
    io->write(io->ctx,1,0x40000000);
    wp.off=wp_wait(io,false,&wp.down);
    if(wp.off)measured=wp_window(io);
    if(!io->owned(io->ctx))return false;
    uint32_t driver=io->read(io->ctx,1);
    if(driver==0 || driver==0x40000000u){
        wp.writes++;
        io->write(io->ctx,1,0x80000000u);
        raised=wp_wait(io,true,&wp.up);
    }
    /* A dropped driver request may leave all four requesters empty.
     * Only from positively confirmed OFF reassert the original BIOS
     * request once. Never count emergency recovery as a good pulse. */
    uint64_t check;
    if(!raised && wp_wait(io,false,&check) && vendor_owned(v,2) &&
       io->owned(io->ctx) && io->read(io->ctx,0)==0){
        io->write(io->ctx,0,0x80000000u);
        uint64_t start=timer_monotonic_us();
        for(unsigned n=0;n<256 && timer_monotonic_us()-start<1000;n++){
            if(!io->owned(io->ctx))break;
            if(well_readback(io)==1 && well_readback(io)==1){
                wp.restored=true;
                break;
            }
        }
        return false;
    }
restore:
    /* On timeout, restore covered BIOS ownership if ON is proved. */
    state=well_readback(io);
    if(state==2 && path.writes==2){
        if(!well_step(io,&path,2,3))return false;
        state=3;
    }
    if(state==3 && path.writes<4 && !well_step(io,&path,3,1))return false;
    wp.restored=well_readback(io)==1 && well_readback(io)==1;
    wp.on=raised;
    return wp.restored && measured && raised && path.writes==4 && wp.writes==2;
}

bool air71_well_pulse(struct vendor_lease *v){
    struct adapter *a=v->panel;
    const uint64_t pa=0xc0045000;
    uint64_t old;
    bool clean=true;
    if(wp.routes!=1 || wp.writes || hr.edges!=1 || hr.phase!=3 || hr.control ||
       hr.state || hr.wake || hr.status || !vendor_owned(v,2) ||
       !hda_unmap(&v->h) || vmm_virt_to_phys_in_space(a->cr3,HDA_VA,&old) ||
       !vendor_owned(v,2) || !backing_range_reserved(pa,4096) ||
       !intel_cache_probe_edp_uc_page(pa,0x45000,result.mmio_base) ||
       vmm_virt_to_phys(CAPTURE_VA,&old) ||
       !vmm_map_page_in_space(a->cr3,CAPTURE_VA,pa,
          VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE))return false;
    a->owned[0]=true;
    a->physical[0]=pa;
    struct well_map m={a,v->bits};
    struct well_io io={&m,well_owned,well_load,well_store};
#ifdef TEST_AIR71_VENDOR
    io.write=mock_wp_write;
#endif
    bool ok=wp_cycle(v,&io);
    if(!unmap_page(a,0) || vmm_virt_to_phys(CAPTURE_VA,&old) || !ok ||
       !vendor_owned(v,2) || !well_dependencies(a,&clean) || !clean ||
       !vendor_owned(v,2) || vmm_virt_to_phys_in_space(a->cr3,HDA_VA,&old) ||
       !vmm_map_page_in_space(a->cr3,HDA_VA,INTEL_HDA_BASE,
          VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITABLE))return false;
    v->h.mapped=true;
    return vendor_owned(v,2) && hr_sample(v) && !hr.control && !hr.state && !hr.status;
}
