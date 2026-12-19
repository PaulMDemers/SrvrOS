/* v12 power phase, also required by v13. Post-EFI, after retirement, not the passive audio audit.
 * HDA 1.0a 3.4 and 7.3. Power queries use GETs, never touch DMA or wake
 * status. The completed PIO result is consumed, not replayed. */
static struct {
    unsigned last,reply,commands,stores,stage;
    uint64_t start;
    uint32_t power[2][25];
    bool uncertain;
} cs71;

static bool cs71_quiet_state(unsigned command,unsigned state) {
    struct air_audio_point a={0};
    struct air_link l={0};
    return air_audio_command_guard_mode(pch.dev,pch.root,true,command,true) &&
           air_audio_sample(&a) && air_link_sample(pch.dev,&a,&l) &&
           codec_signature(&a,&l,cs71.last,cs71.reply,state) &&
           bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi &&
           timer_monotonic_us()-cs71.start<100000;
}

static bool cs71_quiet_at(unsigned command) {return cs71_quiet_state(command,1);}
static bool cs71_quiet(void) { return cs71_quiet_at(6); }

static void cs71_status(uint16_t value) {
#ifdef TEST_CODEC
    mock_status(value);
#else
    *(volatile uint16_t *)(AIR_PCH_VA+0x68)=value;
#endif
    cs71.stores++;
}

static bool cs71_transfer(unsigned node,unsigned op,unsigned *answer) {
    if(node>36 || op>0xfffff || !cs71_quiet())return false;
    if(!(op&0x80000)){
#ifdef SRVROS_AIR71_ROUTES
        if(node!=17 || (op!=0x7083e && op!=0x70800) ||
           cs71.last!=0x11f0800 || cs71.reply!=(op==0x7083e?0u:62u))return false;
#else
        return false;
#endif
    }
    unsigned cmd=(node<<20)|op;
    cs71.uncertain=true;
    cs71_status(2); /* acknowledge only the just-verified valid PIO result */
    if(air_audio_read(0x68,2)!=0 || air_audio_read(0x4c,1) || air_audio_read(0x5c,1))return false;
    *(volatile uint32_t *)(AIR_PCH_VA+0x60)=cmd;
    cs71.stores++;
    if(air_audio_read(0x60,4)!=cmd || air_audio_read(0x68,2)!=0 ||
       bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi)return false;
    uint64_t start=timer_monotonic_us();
    cs71_status(1);
    cs71.commands++;
    for(unsigned i=0;i<100000;i++){
        unsigned status=air_audio_read(0x68,2);
        if(timer_monotonic_us()-start>=5000 || status>2)return false;
        if(status==2){
            cs71.last=cmd;
            cs71.reply=air_audio_read(0x64,4);
            if(!cs71_quiet())return false;
            cs71.uncertain=false;
            *answer=cs71.reply;
            return true;
        }
        __asm__ volatile("pause");
    }
    return false; /* no retries, forced busy clear or link reset */
}

static bool cs71_get(unsigned node,unsigned op,unsigned *answer) {
    if(node>36 || (op!=0xf0009 && op!=0xf0500 && op!=0xf0000 && op!=0xf0002 &&
       op!=0xf0004 && op!=0xf0005 && op!=0xf2000))return false;
    return cs71_transfer(node,op,answer);
}

#ifdef SRVROS_AIR71_ROUTES
#include "air71_routes.inc"
#endif

static bool cs71_measure(void) {
    unsigned v;
    cs71.stage=2;
    if(!cs71_get(0,0xf0000,&v) || v!=0x10134208 ||
       !cs71_get(0,0xf0002,&v) || v!=0x100300 ||
       !cs71_get(0,0xf0004,&v) || v!=0x10001 ||
       !cs71_get(1,0xf0005,&v) || (v&255)!=1 ||
       !cs71_get(1,0xf2000,&v) || v!=0x106b7d00 ||
       !cs71_get(1,0xf0004,&v) || v!=0x20023)return false;
    cs71.stage=3;
    /* Query the AFG first, then verify this board's power-capable nodes. */
    for(unsigned i=0;i<2;i++){
        if(i && !timer_delay_us(1000))return false;
        for(unsigned n=1;n<=36;n++){
            if(!i && n>1 && (!cs71_get(n,0xf0009,&v) || v==UINT32_MAX ||
                !!(v&0x400)!=(n<=24)))return false;
            if(n>24)continue;
            if(!cs71_get(n,0xf0500,&v))return false;
            cs71.power[i][n]=v;
            if((v&~0x6ffu) || (v&15)>4 || ((v>>4)&15)>4)return false;
        }
    }
    cs71.stage=4;
    return true;
}

__attribute__((noinline)) bool air71_codec_query(void) {
    uint64_t pa=0;
    if(cs71.stage || !codec_candidate || codec_candidate!=pch.dev || !pch.complete ||
       pch.uncertain || pch.mapped || pch.owed || !intel_vcs1_rtc_complete() ||
       !bootstrap_smi_supported() || bootstrap_smi_count(BOOT_SMI_START)!=air_boot.seed_smi ||
       !air_audio_guard(pch.dev,pch.root,false) || vmm_virt_to_phys(AIR_PCH_VA,&pa)){
        console_write("air71-codec: refused before lease\n");
        return true;
    }
    cs71.stage=1;
    cs71.start=timer_monotonic_us();
    cs71.last=0xf0002;
    cs71.reply=0x100300;
    if(!vmm_map_page(AIR_PCH_VA,AIR_PCH_PA,VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE))
        return !vmm_virt_to_phys(AIR_PCH_VA,&pa);
    bool good=cs71_measure();
    if(cs71.stores){
        unsigned revision;
        if(cs71.uncertain || !cs71_get(0,0xf0002,&revision) || revision!=0x100300 ||
           !cs71_quiet())return false;
    }
    if(vmm_current_address_space()!=pch.root || !vmm_virt_to_phys(AIR_PCH_VA,&pa) ||
       pa!=AIR_PCH_PA || !vmm_unmap_page(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA ||
       vmm_virt_to_phys(AIR_PCH_VA,&pa) || !air_audio_guard(pch.dev,pch.root,false))return false;
    console_printf("air71-codec: v=1 stage=%u gets=%u stores=%u retired=1 complete=%u d3=0\n",
        (uint64_t)cs71.stage,(uint64_t)cs71.commands,(uint64_t)cs71.stores,(uint64_t)good);
    if(good)for(unsigned n=1;n<=24;n++)
        console_printf("air71-power: node=%u first=%u second=%u\n",
                       (uint64_t)n,(uint64_t)cs71.power[0][n],(uint64_t)cs71.power[1][n]);
#ifdef SRVROS_AIR71_ROUTES
    if(good)return air71_route_query();
#endif
    return true;
}
