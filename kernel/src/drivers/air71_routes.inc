/* v13, after v12 handback. Never arm an event or change a signal path.
 * Each batch starts and ends with the verified root revision reply. */
enum { R_CAP,R_COUNT,R_LIST,R_SEL,R_PINCAP,R_DEFAULT,R_PIN,R_SENSE,R_UNSOL,
       R_STREAM,R_FORMAT,R_OUT,R_IN0,R_IN1,R_IN2,R_WORDS };
struct cs71_image { unsigned wake[7],gpio[8],node[37][R_WORDS]; };
static struct cs71_image routes[3];
static unsigned batches,sets,temporary,returned;
static bool tag_owed;

#ifdef SRVROS_AIR71_CRST
static bool link_live;
static bool link_command(unsigned n,unsigned op,unsigned *reply);
#endif
static bool route_read(unsigned n,unsigned op,unsigned *v) {
    switch(op){
    case 0xf0009: case 0xf000c: case 0xf000e: case 0xf0011:
    case 0xf0100: case 0xf0200: case 0xf0600: case 0xf0700: case 0xf0800:
    case 0xf0900: case 0xf1500: case 0xf1600: case 0xf1700: case 0xf1800:
    case 0xf1900: case 0xf1a00: case 0xf1c00: case 0xa0000:
    case 0xb8000: case 0xba000: case 0xb0000: case 0xb2000:
    case 0xb0001: case 0xb2001: case 0xb0002: case 0xb2002:
#ifdef SRVROS_AIR71_CRST
        if(link_live)return n && n<=36 && link_command(n,op,v) && *v!=UINT32_MAX;
#endif
        return n && n<=36 && cs71_transfer(n,op,v) && *v!=UINT32_MAX;
    default:return false;
    }
}

static bool route_amp(unsigned n,unsigned payload,unsigned cap,unsigned *out) {
    unsigned left,right=0;
    if(!route_read(n,0xb2000|payload,&left) || left>255 ||
       ((cap&1) && (!route_read(n,0xb0000|payload,&right) || right>255)))return false;
    *out=left|(right<<8);
    return true;
}

static bool route_node(unsigned n,unsigned *w) {
    if(!route_read(n,0xf0009,&w[R_CAP]))return false;
    unsigned cap=w[R_CAP],type=(cap>>20)&15;
    if((n<=15 && type>1) || (n>=16 && n<=34 && type!=4))return false;
    if(cap&256){
        if(!route_read(n,0xf000e,&w[R_COUNT]) || !w[R_COUNT] || w[R_COUNT]>3 ||
           !route_read(n,0xf0200,&w[R_LIST]))return false;
        for(unsigned i=0;i<w[R_COUNT];i++){
            unsigned id=(w[R_LIST]>>(8*i))&255;
            if(id<2 || id>36)return false;
        }
        if(w[R_COUNT]>1 && (!route_read(n,0xf0100,&w[R_SEL]) || w[R_SEL]>=w[R_COUNT]))return false;
    }
    if(type==4){
        if(!route_read(n,0xf000c,&w[R_PINCAP]) || !route_read(n,0xf1c00,&w[R_DEFAULT]) ||
           !route_read(n,0xf0700,&w[R_PIN]) || w[R_PIN]>255)return false;
        if((w[R_PINCAP]&4) && !route_read(n,0xf0900,&w[R_SENSE]))return false;
    }
    if((cap&128) && (!route_read(n,0xf0800,&w[R_UNSOL]) || (w[R_UNSOL]&~0xbfU)))return false;
    if(type<2 && (!route_read(n,0xf0600,&w[R_STREAM]) || w[R_STREAM]>255 ||
                  !route_read(n,0xa0000,&w[R_FORMAT]) || w[R_FORMAT]>65535))return false;
    if((cap&4) && !route_amp(n,0x8000,cap,&w[R_OUT]))return false;
    if(cap&2)for(unsigned i=0;i<(w[R_COUNT]?w[R_COUNT]:1);i++)
        if(!route_amp(n,i,cap,&w[R_IN0+i]))return false;
    return true;
}

static bool route_same(unsigned pass) {
    for(unsigned i=0;i<7;i++)if(routes[0].wake[i]!=routes[pass].wake[i])return false;
    for(unsigned i=0;i<8;i++)if(routes[0].gpio[i]!=routes[pass].gpio[i])return false;
    for(unsigned n=2;n<=36;n++)for(unsigned i=0;i<R_WORDS;i++)
        if(routes[0].node[n][i]!=routes[pass].node[n][i])return false;
    return true;
}

/* The running Linux pin overrides are not the pre-driver configuration.
 * Match the complete native rows, including the other consumer of DAC 02.
 * Read 11 last so the final command before the SET is its zero F08h. */
static unsigned tag_reads;
static bool inactive_path(void) {
    static const struct {
        unsigned id,words[R_WORDS];
    } expected[]={
        {2,{[R_CAP]=0xd043d,[R_OUT]=0xffff}},
        {16,{[R_CAP]=0x40058d,[R_COUNT]=1,[R_LIST]=2,[R_PINCAP]=0x1c,
             [R_DEFAULT]=0x002b4020,[R_OUT]=0xc2c2}},
        {18,{[R_CAP]=0x400501,[R_COUNT]=1,[R_LIST]=3,[R_PINCAP]=0x50,
             [R_DEFAULT]=0x90100110,[R_PIN]=0x40}},
        {17,{[R_CAP]=0x400581,[R_COUNT]=1,[R_LIST]=2,[R_PINCAP]=0x54,
             [R_DEFAULT]=0x400000f0}}
    };
    if(!route_same(1))return false;
    for(unsigned i=0;i<sizeof expected/sizeof expected[0];i++)
        for(unsigned k=0;k<R_WORDS;k++)
            if(routes[0].node[expected[i].id][k]!=expected[i].words[k])return false;
    for(unsigned i=0;i<sizeof expected/sizeof expected[0];i++){
        unsigned live[R_WORDS]={0};
        if(!route_node(expected[i].id,live))return false;
        for(unsigned k=0;k<R_WORDS;k++)if(live[k]!=expected[i].words[k])return false;
    }
    return true;
}

#ifdef SRVROS_AIR71_RESTART
#include "air71_restart.inc"
#endif

static bool tag_trial(void) {
    unsigned before=cs71.commands,reply;
    bool eligible=inactive_path();
    tag_reads=cs71.commands-before;
    if(!eligible || tag_reads!=29 || timer_monotonic_us()-cs71.start>=20000)return false;
    /* 708h, enable=0 throughout. Only the captured zero tag is restorable.
     * If command completion is ambiguous, do not send a blind rollback. */
    tag_owed=true;
    sets++;
    if(!cs71_transfer(17,0x7083e,&reply) || !route_read(17,0xf0800,&temporary))return false;
    if(temporary==0){tag_owed=false;return false;}
    if(temporary!=62)return false;
    bool accepted=reply==0;
#ifdef SRVROS_AIR71_RESTART
    if(accepted && !air71_controller_cycle())return false;
#endif
    sets++;
    if(!cs71_transfer(17,0x70800,&reply) || reply ||
       !route_read(17,0xf0800,&returned) || returned)return false;
    tag_owed=false;
    return accepted;
}

static bool route_sample(unsigned pass,unsigned group) {
    unsigned v;
    if(!cs71_get(0,0xf0000,&v) || v!=0x10134208 ||
       !cs71_get(1,0xf2000,&v) || v!=0x106b7d00)return false;
    if(group==3)return tag_trial();
    if(!group){
        unsigned *wake=routes[pass].wake;
        wake[0]=pci_read_config16(pch.dev,0x54);
        wake[1]=air_audio_read(8,4);
        wake[2]=air_audio_read(0xc,2);
        wake[3]=air_audio_read(0xe,2);
        wake[4]=air_audio_read(0x20,4);
        wake[5]=air_audio_read(0x24,4);
        wake[6]=air_audio_read(0x5d,1);
        if(wake[0]!=8 || wake[1]!=1 || wake[2] || wake[3]!=1 ||
           wake[4] || wake[5] || wake[6]!=1)return false;
        static const unsigned op[]={0xf0011,0xf1500,0xf1600,0xf1700,0xf1800,0xf1900,0xf1a00,0xf0800};
        for(unsigned i=0;i<8;i++)if(!route_read(1,op[i],&routes[pass].gpio[i]))return false;
    }
    static const unsigned limits[]={2,10,20,37};
    for(unsigned n=limits[group];n<limits[group+1];n++)
        if(!route_node(n,routes[pass].node[n]))return false;
    return true;
}

static bool route_batch(unsigned pass,unsigned group,bool *ok) {
    uint64_t pa=0;
    if(!air_audio_guard(pch.dev,pch.root,false) || vmm_virt_to_phys(AIR_PCH_VA,&pa))return false;
    if(!vmm_map_page(AIR_PCH_VA,AIR_PCH_PA,VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE))
        return false;
    cs71.start=timer_monotonic_us();
    *ok=route_sample(pass,group);
    unsigned revision;
    if(tag_owed || cs71.uncertain || !cs71_get(0,0xf0002,&revision) || revision!=0x100300 ||
       !cs71_quiet() || vmm_current_address_space()!=pch.root ||
       !vmm_virt_to_phys(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA ||
       !vmm_unmap_page(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA || vmm_virt_to_phys(AIR_PCH_VA,&pa) ||
       !air_audio_guard(pch.dev,pch.root,false))return false;
    batches++;
    return true;
}

static void route_report(unsigned pass) {
    const struct cs71_image *s=&routes[pass];
    console_printf("air71-route-wake: p=%u ctrl=",(uint64_t)pass);
    for(unsigned i=0;i<7;i++)console_printf(i?",%u":"%u",(uint64_t)s->wake[i]);
    console_write(" gpio=");
    for(unsigned i=0;i<8;i++)console_printf(i?",%u":"%u",(uint64_t)s->gpio[i]);
    console_write("\n");
    for(unsigned n=2;n<=36;n++){
        console_printf("air71-route: p=%u n=%u d=",(uint64_t)pass,(uint64_t)n);
        for(unsigned i=0;i<R_WORDS;i++)console_printf(i?",%u":"%u",(uint64_t)s->node[n][i]);
        console_write("\n");
    }
}

#ifdef SRVROS_AIR71_CRST
#include "air71_crst.inc"
#endif
__attribute__((noinline)) bool air71_route_query(void) {
    if(batches || cs71.stage!=4 || cs71.commands!=90 || cs71.stores!=270)return false;
    unsigned passes=0;
    bool ok=true,tested=false;
    for(unsigned p=0;p<3;p++){
        if(p==2){
            if(!route_batch(0,3,&tested))return false;
        }
        for(unsigned g=0;g<3;g++){
            if(!route_batch(p,g,&ok))return false;
            if(!ok)break;
        }
        if(!ok)break;
        passes++;
    }
    for(unsigned p=0;p<passes;p++)route_report(p);
    bool same=passes==3 && route_same(1) && route_same(2);
    console_printf("air71-routes: v=2 rechecks=%u passes=%u batches=%u commands=%u stores=%u sets=%u tag=%u returned=%u same=%u verified=%u d3=0\n",
        (uint64_t)tag_reads,(uint64_t)passes,(uint64_t)batches,(uint64_t)cs71.commands-90,(uint64_t)cs71.stores-270,
        (uint64_t)sets,(uint64_t)temporary,(uint64_t)returned,(uint64_t)same,(uint64_t)(same && tested));
#ifdef SRVROS_AIR71_RESTART
    if(tested)console_printf("air71-restart: v=1 cmd=6,2,0,2,6 writes=%u checks=%u us=%u retained=%u\n",
        (uint64_t)restart71.writes,(uint64_t)restart71.checks,restart71.elapsed,(uint64_t)restart71.tag);
#ifdef SRVROS_AIR71_CRST
    if(same && tested){
        if(!link_baseline()){
            console_write("air71-crst: refused native baseline mismatch\n");
            return true;
        }
        if(!air71_audio_step("Audio 82  Inhibiting DMA, resetting link and checking SDIN0\n"))return true;
#ifdef SRVROS_AIR71_D3HOT
        if(!air71_audio_step("D3hot  Guarded audio power cycle, then D0 recovery\n"))return false;
#endif
#ifdef SRVROS_AIR71_D3IDLE
        extern bool air71_d3_idle_begin(void);
        if(!air71_audio_step("Idle  Checking LAPIC and RTC before three C7s waits\n") ||
           !air71_d3_idle_begin())return true;
#endif
        if(!air71_link_reset()){
#ifdef SRVROS_AIR71_D3HOT
            air71_audio_halt();
            d3_report();
#endif
            air71_audio_halt();
            if(crst.stage>=1)s2_report();
            console_printf("air71-crst: HALTED stage=%u commands=%u low=%u settle=%u last=%u\n",
                (uint64_t)crst.stage,(uint64_t)crst.commands,crst.low,crst.settle,(uint64_t)crst.last);
            return false;
        }
    }
#endif
#endif
    return true;
}
