/* Host-only PCI owner. No PCI device, persistent state or device DMA.
 * Optional local STA runs use only the recorded ROM and fabricated MMIO. */
#ifdef NDEBUG
#error This test requires assertions
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_PRO112_ATTACH_MODEL
/* Host-only hooks. MMIO requests pass through adapter validation.
 * Descriptor storage is host-only. Packet mapping always aborts. */
#ifdef PRO112_PRIVATE
#include <sys/mman.h>
#include <unistd.h>
#define osl_dma_alloc_consistent host_ring_alloc
#define osl_dma_free_consistent host_ring_free
#define osl_dma_map unused_dma_map
#define osl_malloc checked_malloc
#define osl_mfree checked_mfree
#define osl_writew checked_writew
#define osl_readw checked_readw
#define osl_readl checked_readl
#endif
#define osl_writel checked_writel
#include "../kernel/diagnostics/bcm4360_sta.c"
#include "../kernel/diagnostics/pro112_admission.h"
#include "test_pro112_d11_guard.h"
#include "test_pro112_d11_recovery.h"
#ifndef PRO112_PRIVATE
#include "test_pro112_rp03.inc"
#endif
#include "test_pro112_restore.inc"
#undef osl_writel
#undef osl_dma_alloc_consistent
#undef osl_dma_free_consistent
#undef osl_dma_map
#undef osl_malloc
#undef osl_mfree
#undef osl_writew
#undef osl_readw
#undef osl_readl
#include "pro112_query.h"

enum { CC=0x18000000, WRAP=0x18100000, ROM=0x1810a000, ID=0x15034360 };
static const unsigned baseline[64]={
    [0]=0x43a014e4,[1]=0x08100402,[2]=0x02800003,[3]=0x40,[4]=0xa0600004,[6]=0xa0400004,
    [11]=0x0134106b,[13]=0x48,[15]=0x100,[0x48/4]=0xfe035801,[0x4c/4]=0x4108,
    [0x58/4]=0x806805,[0x68/4]=0x44ac09,[0x70/4]=WRAP+4096,[0x80/4]=CC+4096,
    [0xac/4]=0x20010,[0xb4/4]=0x00123c10,[0xbc/4]=0x10110143
};
static unsigned cfg[64],rom[76];
#ifndef PRO112_PRIVATE
static unsigned expected_revision;
#endif
static _Alignas(4096) uint8_t regs[32768],ram[2097152],pool[4194304];
static struct sta_result report;
static unsigned switches,restores,denied_reads,denied_writes,first_bank;
static bool seen[76];
static unsigned pcie_writes,cc_writes,pi_reads;
static bool pi_model;
static uint16_t pi_word;
static bool missing,stall,fail_restore;
/* Host-only shadow fixture. Bound to the 234 halfwords seen in the
 * STA replay (Linux SSB_SPROMSIZE_WORDS_R11). No real calibration data. */
enum { SHADOW=0x3800, WORDS=234 };
static bool board_model,visited[WORDS];
static unsigned shadow_reads;
/* Script three independent read results. Never feed a write back. */
static bool ctl_model;
static uint32_t ctl_input[3];
static unsigned ctl_reads,ctl_matches,echoes;
static bool echo_mode;
static const unsigned boundary[]={0,234,454,518};
/* A model of a same-value store only. The next read remains independent. */
static bool echo_allowed(uintptr_t p,unsigned n,uint32_t value) {
    return echo_mode && !missing && ctl_model && board_model && pi_model && pi_word==0x3801 &&
        cfg[1]==baseline[1] && cfg[0x80/4]==CC && p==(uintptr_t)regs+0x28 && n==4 &&
        cc_writes<3 && ctl_reads==cc_writes+1 && shadow_reads==boundary[ctl_reads] &&
        value==ctl_input[cc_writes] && !memcmp(regs+0x28,&value,4);
}
#ifdef PRO112_PRIVATE
/* Replay the denied-read stream first. Compare every later BAR request
 * against it, including both selectors and all 16/32-bit write values.
 * Collapse each status poll run to one slot, checking its length
 * separately. No requested write supplies data to a later read. */
enum { REQUESTS=105 };
struct request {
    unsigned primary,secondary,off,width,value;
    bool write;
};
static struct request reference[REQUESTS];
static bool tracing,inject_pmu;
static unsigned cursor,poll_runs,poll_length,clear_at;
static uint32_t pmu_input,offered;
static unsigned verified_stores;
/* Separate, fresh-process comparison. Only the hosted query executable
 * can run it. Count requests independently of completed array stores. */
static bool compare_echo,suppress_echo;
static unsigned suppressed,bar_events,pci_events;
static bool echo_guard;
static void echo_bar(uintptr_t p,unsigned n,bool write,unsigned value) {
    if(!compare_echo)return;
    assert(result && p>=(uintptr_t)regs && p-(uintptr_t)regs<sizeof regs);
    /* Leave the captured EROM bytes out of the request log. */
    if(cfg[32]==ROM) {
        assert(!write && n==4 && p-(uintptr_t)regs<sizeof rom);
        assert(value==rom[(p-(uintptr_t)regs)/4]);
        value=0;
    }
    printf("BAR %u %u %u %x %x %c%u %x %x\n",result->step,++bar_events,pci_events,
           cfg[32],cfg[28],write?'W':'R',n,(unsigned)(p-(uintptr_t)regs),value);
}
void osl_writew(uint16_t value,volatile uint16_t *p) {
    echo_bar((uintptr_t)p,2,true,value);
    offered=value;
    unsigned before=result->writes;
    checked_writew(value,p);
    if(result->writes!=before) {
        assert(result->writes==before+1 && *p==value);
        verified_stores++;
    }
}
/* Separate from the trace-only baseline. Mirror only the two halfwords
 * at object selector 0x10000 in private scratch. The baseline refuses
 * register stores. The staged comparison separately checks array writes. */
enum { PATTERN_START=87, CONTROL=0x04000400 };
struct pattern_trial {
    uint16_t words[2],original[2];
    unsigned step,fault,control;
    unsigned lose_restore,attempted;
    bool final_read;
    bool drop,deny_control;
};
static struct pattern_trial *pattern;
/* Only the second reset, after a successful scratch comparison.
 * A denied status read returns all ones. Scripted status and control
 * responses are independent of the requests, which remain denied. */
enum reset_reply { UNREADABLE, ALREADY_CLEAR, ASSERT_THEN_CLEAR };
struct reset_trial {
    enum reset_reply reply;
    unsigned cap,phy,clear_at,index,polls,run,limit;
    bool stopped;
};
static struct reset_trial *reset_test;
/* Track the single post-version allocation separately from the client's
 * earlier objects. Never use a synthetic free to hide a missing release. */
static const uint16_t phy_addresses[]={
    0x739,0x73a,0x725,0x729,0x721,0x728,0x720,0x408,0x417,0x416,0x00b
};
enum { PHY_PAIRS=sizeof phy_addresses/sizeof *phy_addresses };
struct phy_trial {
    void *block;
    bool obtained;
    unsigned bytes,requests,frees,step,deny_mask,required;
    uint16_t data[PHY_PAIRS];
};
/* No packet mapping service is available to the private replay. */
unsigned osl_dma_map(void *os,void *va,unsigned n,int dir,void *pkt,void *map) {
    assert(false);
}

enum { PHY_PEAK=38224, CLIENT_BYTES=304, CLIENT_PEAK=PHY_PEAK+16+CLIENT_BYTES };
struct wrapper_trial {
    uint32_t status[2];
    unsigned capacity,supplied,samples,requests;
    void *block;
    bool obtained;
};
static struct wrapper_trial *wrapper;
static struct phy_trial *exchange;
#include "test_pro112_policy.inc"
static struct query_dma *query;
static unsigned query_cut;
/* The Ubuntu observation is a separate host control. Never pass it to
 * the freestanding owner as a pre-attachment sample. */
static bool query_ubuntu_chipcontrol;
static uint32_t query_chipcontrol_read=UINT32_MAX;
static bool intercepting;
static uint32_t query_reply;
static unsigned query_cc,query_d11,query_clock,query_cr4,query_detach;

static bool dma_register(uintptr_t p) {
    uintptr_t off=p-(uintptr_t)regs;
    return query && cfg[0x80/4]==CC+4096 && off>=0x200 && off<0x380;
}

static void audit_query_access(uintptr_t p,unsigned n,bool write) {
    static const unsigned detach[]={0x3064,0x3068,0x308c};
    uintptr_t off=p-(uintptr_t)regs;
    if(dma_register(p) && (!intercepting || n!=4))timeout(BAD_QUEUE,result->last_reg);
    if(result->step==13) {
        if(write || n!=4 || query_detach>=3 || off!=detach[query_detach])
            timeout(BAD_REG,result->last_reg);
        query_detach++;
        return;
    }
    if(result->step!=2 || off>=sizeof regs)timeout(BAD_REG,result->last_reg);
    if(!write || intercepting)return;
    bool control=off==0x1408 || off==0x1800;
    if(cfg[32]==CC && cfg[28]==WRAP)query_cc++;
    else if(cfg[32]==CC+4096 && cfg[28]==WRAP+4096) {
        if(control)query_clock++;
        else query_d11++;
    } else if(cfg[32]==CC+8192 && cfg[28]==WRAP+8192 && control)query_cr4++;
    else timeout(BAD_REG,result->last_reg);
}

/* Keep the replay cursor and its independent expected replies. Neither
 * a scripted reply nor a driver store should touch the DMA aperture. */
static void probe_reply(unsigned off,unsigned value,unsigned n) {
    if(dma_register((uintptr_t)regs+off)) {
        assert(intercepting && n==4 && value==query_reply);
    } else memcpy(regs+off,&value,n);
}

static uint32_t isolate_probe(volatile uint32_t *p,bool write,uint32_t value) {
    unsigned off=(uintptr_t)p-(uintptr_t)regs;
    unsigned width=query_cut==query->reads+query->writes+1?2:4;
    if(bus->master || result->attempted || result->mastered || result->active ||
       result->map_count || result->published || window!=cfg[0x80/4] ||
       !query_probe(query,cfg[1]&0xffff,window,cfg[0x70/4],result->step,off,width,write,&value))
        timeout(BAD_QUEUE,off);
    query_reply=value;
    intercepting=true;
    /* Run the adapter's budget, alignment, bounds and script checks,
     * without ever entering its volatile load/store or queue path. */
    if(!reg_ok((uintptr_t)p,4,write,value))timeout(BAD_QUEUE,off);
    intercepting=false;
    return value;
}
uint32_t osl_readl(volatile uint32_t *p) {
    uint32_t value=dma_register((uintptr_t)p)?isolate_probe(p,false,0):checked_readl(p);
    echo_bar((uintptr_t)p,4,false,value);
    if(query && cfg[32]==CC && (uintptr_t)p==(uintptr_t)regs+0x28) {
        assert(cfg[28]==WRAP && result->step==2 && result->reads==96 && !result->writes);
        assert(value==(query_ubuntu_chipcontrol?0:0x12340000));
        query_chipcontrol_read=value;
    }
    return value;
}
#include "test_pro112_descriptors.inc"
#include "test_pro112_base_probe.inc"
void *osl_malloc(void *os,unsigned n) {
    if(desc && desc->requests)return checked_malloc(os,n);
    if(probe_script && wrapper->samples==2)return probe_vector(os,n);
    if(wrapper && wrapper->samples) {
        assert(wrapper->samples==1 && !wrapper->requests && n==CLIENT_BYTES);
        assert(used==PHY_PEAK && exchange->required==used);
        wrapper->requests++;
        void *block=checked_malloc(os,n);
        assert((block!=NULL)==(wrapper->capacity>=CLIENT_PEAK));
        if(block) {
            assert(used==CLIENT_PEAK && block==pool+PHY_PEAK+16);
            for(unsigned i=0;i<n;i++)assert(!((uint8_t *)block)[i]);
        } else assert(used==PHY_PEAK);
        wrapper->obtained=block!=NULL;
        wrapper->block=block;
        return block;
    }
    unsigned prior=used;
    void *ptr=checked_malloc(os,n);
    if(exchange && reset_test->index==reset_test->limit) {
        assert(!exchange->requests);
        exchange->requests++;
        /* The host pool is aligned, with a 16-byte allocation header. */
        exchange->required=((prior+31u)&~15u)+n;
        assert((ptr!=NULL)==(exchange->required<=bus->capacity));
        exchange->bytes=n;
        exchange->obtained=ptr!=NULL;
        exchange->block=ptr;
    }
    return ptr;
}
void osl_mfree(void *os,void *ptr,unsigned n) {
    if(exchange) {
        if(ptr && ptr==exchange->block)exchange->frees++;
        if(probe_script && ptr) {
            if(ptr==wrapper->block)probe_script->client_frees++;
            for(unsigned i=0;i<probe_script->acquired;i++)
                if(ptr==probe_script->vector[i])probe_script->freed++;
        }
        assert(ptr && n && result->allocated>=n);
        unsigned before=result->allocated;
        checked_mfree(os,ptr,n);
        assert(result->allocated==before-n);
    } else checked_mfree(os,ptr,n);
}
static void inspect_allocation(void) {
    struct phy_trial *x=exchange;
    unsigned type=(reset_test->phy>>8)&15;
    unsigned bytes=type==8?1536:type==10?3296:2336;
    assert(x->requests==1 && x->bytes==bytes);
    if(wrapper) {
        assert(x->block && x->required==PHY_PEAK && wrapper->requests==1);
        if(probe_script && !report.timed_out) {
            assert(x->frees==1 && probe_script->client_frees==1);
            assert(probe_script->freed==probe_script->acquired);
            assert(!report.allocated && !report.timers);
            if(!desc) {
                assert(report.error==19);
                assert(report.peak==CLIENT_PEAK+VECTOR_SPACE*probe_script->acquired);
            }
        } else if(query_cut) {
            /* Later cuts may already hold descriptor and vector storage. */
            assert(report.timed_out && wrapper->block && report.allocated && !x->frees);
            assert(((uint32_t *)x->block)[-1]==bytes);
            assert(((uint32_t *)wrapper->block)[-1]==CLIENT_BYTES);
        } else if(wrapper->block) {
            assert(!x->frees && report.peak==CLIENT_PEAK);
            assert(((uint32_t *)x->block)[-1]==bytes);
            assert(((uint32_t *)wrapper->block)[-1]==CLIENT_BYTES);
        } else {
            assert(x->frees==1 && !((uint32_t *)x->block)[-1]);
            assert(report.peak==PHY_PEAK && !report.allocated);
        }
        return;
    }
    assert(!x->frees);
    if(x->block) {
        assert(report.peak==x->required);
        assert(((uint32_t *)x->block)[-1]==bytes);
        assert((uint8_t *)x->block+bytes==pool+report.peak);
    }
    if(!report.timed_out)assert(report.allocated==(x->block?bytes:0));
}
/* Script a read only after its matching address request. Only the
 * complete policy replay stores the selector in the host array. */
static bool phy_request(unsigned off,unsigned n,bool write) {
    unsigned i=exchange->step/2;
    assert(i<PHY_PAIRS && n==2 && write==(exchange->step%2==0));
    exchange->step++;
    if(write) {
        assert(off==0x3fc && offered==phy_addresses[i]);
        return policy_reply(off,n,true,0);
    }
    assert(off==0x3fe);
    if(exchange->deny_mask&(1u<<i))return false;
    memcpy(regs+off,&exchange->data[i],2);
    return true;
}
static bool clock_replay;
static struct d11_guard *active_guard;
static unsigned delay_overrun;
static void guard_delay(uint64_t us) {
    if(stall)d11_stop(active_guard,D11_ABORT);
    if(!d11_delay(active_guard,us) || !d11_advance(active_guard,delay_overrun))
        timeout(DELAY_FAILED,(unsigned)us);
}
static bool clock_request(unsigned phase,unsigned off,unsigned n,bool write);
static bool reset_request(unsigned off,unsigned n,bool write) {
    struct reset_trial *t=reset_test;
    unsigned i=t->index;
    if(clock_replay && i==1)return clock_request(1,off,n,write);
    /* Only the explicit exchange fixture may continue beyond the version.
     * All other replays stop at the first attempted access. */
    assert(i<=t->limit);
    if(i==t->limit) {
        if(exchange)return phy_request(off,n,write);
        unsigned type=(t->phy>>8)&15;
        assert(write && (n==2 || n==4));
        if(type==11)assert(off==0x3fc && n==2 && offered==0x739);
        t->stopped=true;
        timeout(BAD_REG,off);
    }
    /* In the middle of the sequence the driver retries deassertion
     * in groups of poll, clear request, poll, control read. */
    static const unsigned start[]={0x15c,0x1500,0x1408,0x1804,0x1408,0x1408,0x1804,0x1800,0x1800};
    static const unsigned retry[]={0x1804,0x1800,0x1804,0x1800};
    static const unsigned finish[]={0x1408,0x1408,0x120,0x1e0,0x1e0,0x1e0,0x3e0};
    unsigned end=t->limit-sizeof finish/sizeof *finish;
    bool store=false;
    unsigned value=0;
    /* With a scripted IOCTL of 5 the driver checks RESETCTRL before
     * polling. IOST 0x1008 also removes bit 13 from its clock stores. */
    if(scripted() && i==3 && !access_test->reset_reads) {
        assert(off==0x1800 && !write && n==4);
        access_test->reset_reads++;
        return policy_reply(off,n,false,0);
    }
    if(i<sizeof start/sizeof *start) {
        assert(off==start[i]);
        store=i==4 || i==7;
        value=i==4?0x2007:1;
    } else if(i<end) {
        assert(off==retry[(i-9)%4]);
        store=(i-9)%4==1;
    } else {
        unsigned j=i-end;
        assert(off==finish[j]);
        store=j==0 || j==2 || j==4;
        if(j==0)value=0x2005;
        else if(j==2)value=CONTROL;
        else value=scripted()?2:UINT32_MAX;
    }
    assert(n==(off==0x3e0?2:4) && write==store);
    if(scripted() && off==0x1408)value&=~0x2000u;
    if(write)assert(offered==value);
    if(off==0x1804) {
        t->polls++;
        if(++t->run<(t->clear_at?t->clear_at:501))return false;
        t->run=0;
    }
    t->index++;
    if(write)return policy_reply(off,n,true,0);
    if(off==0x15c)value=t->cap;
    else if(off==0x3e0) {
        if(phy_test)assert(result->reads+result->writes+suppressed+omitted_pll_ops()==456 && t->phy==phy_test->version);
        value=t->phy;
    }
    else if(off==0x1804 && t->clear_at)value=0;
    else if(off==0x1800 && t->reply!=UNREADABLE)value=i==8 && t->reply==ASSERT_THEN_CLEAR;
    else if(off==0x1500)return policy_reply(off,n,false,0x1008);
    else if(off==0x1408)return policy_reply(off,n,false,i==5?7:5);
    else if(off==0x1e0)return policy_reply(off,n,false,i==18?0x20002:0);
    else return false;
    memcpy(regs+off,&value,n);
    return true;
}
static bool pattern_request(uintptr_t p,unsigned n,bool write) {
    struct pattern_trial *t=pattern;
    unsigned off=p-(uintptr_t)regs;
    assert(!missing && cfg[1]==baseline[1] && p==(uintptr_t)regs+off);
    assert(cfg[0x80/4]==CC+4096 && cfg[0x70/4]==WRAP+4096);
    unsigned step=t->step++;
    if(step<36) {
        /* Six pairs: save, test A, check A, test B, check B, restore.
         * Each halfword is preceded by a selector request and a read. */
        if(step%3!=2) {
            assert(n==4 && off==0x160 && write==(step%3==0));
            if(write)assert(offered==0x10000);
            return policy_reply(off,n,write,0x10000);
        }
        unsigned pair=step/6,lane=(step/3)%2;
        assert(n==2 && off==0x164+2*lane && write==(pair%2!=0));
        if(write) {
            static const uint16_t tests[][2]={{0x55aa,0xaa55},{0xaa55,0x55aa}};
            uint16_t expected=pair==5?t->original[lane]:tests[pair/2][lane];
            assert(offered==expected);
            if(pair==5) {
                /* A store reaching the emulated aperture need not have
                 * propagated to the selected internal object. */
                assert(!(t->attempted&(1u<<lane)));
                t->attempted|=1u<<lane;
                if(t->lose_restore&(1u<<lane))return false;
            }
            t->words[lane]=(uint16_t)offered;
            return policy_reply(off,n,true,0);
        }
        uint16_t value=t->words[lane];
        if(pair && t->fault==pair-1+lane) {
            if(t->drop)return false;
            value^=1;
        }
        memcpy(regs+off,&value,2);
        return true;
    }
    if(step==36) {
        assert(write && n==4 && off==0x18c && !offered);
        return policy_reply(off,n,true,0);
    }
    if(step==37) {
        assert(!write && n==4 && off==0x120);
        if(t->deny_control)return false;
        memcpy(regs+off,&t->control,4);
        return true;
    }
    if(reset_test)return reset_request(off,n,write);
    if(step==38)assert(!write && n==4 && off==0x15c);
    t->final_read=!write && n==2 && off==0x3e0;
    return false;
}
static bool trace_request(uintptr_t p,unsigned n,bool write) {
    if(clock_replay && cursor==38) {
        assert(p>=(uintptr_t)regs && p-(uintptr_t)regs<sizeof regs);
        return clock_request(0,p-(uintptr_t)regs,n,write);
    }
    if(pattern && cursor==PATTERN_START)return pattern_request(p,n,write);
    assert(cursor<REQUESTS && (n==2 || n==4));
    unsigned off=p-(uintptr_t)regs,bank=cfg[0x80/4];
    assert(!missing && cfg[1]==baseline[1] && p==(uintptr_t)regs+off);
    struct request *r=&reference[cursor];
    if(!pattern && !inject_pmu && !clear_at)
        *r=(struct request){bank,cfg[0x70/4],off,n,write?offered:0,write};
    assert(r->primary==bank && r->secondary==cfg[0x70/4]);
    assert(r->off==off && r->width==n && r->write==write);
    if(off==0x1804) {
        assert(!write && n==4 && bank==CC+4096 && cfg[0x70/4]==WRAP+4096);
        poll_length++;
        if(poll_length<(clear_at?clear_at:501))return false;
        poll_runs++;
        poll_length=0;
        cursor++;
        if(!clear_at)return false;
        memset(regs+off,0,4);
        return true;
    }
    assert(!poll_length);
    if(cursor<5) {
        const unsigned offsets[]={0x58,0x5c,0x600,0x600,0x608};
        assert(bank==CC && n==4 && off==offsets[cursor]);
        assert(write==(cursor<2 || cursor==3));
        if(cursor<2)assert(!offered);
    }
    if(n==2) {
        assert(bank==CC+4096 && (off==0x164 || off==0x166));
        if(write)assert(offered==(off==0x164?0x55aa:0xaa55));
    }
    if(write)assert(offered==(cursor==3?(pmu_input|0x200):r->value));
    unsigned index=cursor++;
    if(inject_pmu && index==2) {
        memcpy(regs+0x600,&pmu_input,4);
        return true;
    }
    return false;
}
#include "test_pro112_stages.inc"
#endif
void osl_writel(uint32_t value,volatile uint32_t *p) {
#ifdef PRO112_PRIVATE
    offered=value;
    echo_bar((uintptr_t)p,4,true,value);
    if(dma_register((uintptr_t)p)) {
        isolate_probe(p,true,value);
        return;
    }
    unsigned before=result->writes;
    unsigned bit=loss_trial?loss_bit(bar_events):0;
    if(bit) {
        assert(compare_echo && query && have_ht && result->step==2 && pci_events==62);
        assert(cfg[32]==CC && cfg[28]==WRAP && !bus->master && !result->map_count);
        assert(loss_seen==bit-1);
        loss_seen|=bit;
        if(loss_mask&bit) {
            /* Preserve the original budget, address, width, selector and
             * value checks. Skip just the assignment in this RAM model. */
            assert(reg_ok((uintptr_t)p,4,true,value) && result->writes==before);
            suppressed++;
            return;
        }
    }
#endif
    if(pi_model && pi_word==0x3801 && cfg[0x80/4]==CC && (uintptr_t)p==(uintptr_t)regs+0x28) {
        unsigned reads=ctl_model?ctl_reads:denied_reads;
        assert(cc_writes<3 && reads==cc_writes+1);
        assert(shadow_reads==boundary[reads]);
        assert(value==(ctl_model?ctl_input[cc_writes]:UINT32_MAX));
#ifdef PRO112_PRIVATE
        if(query) {
            assert(cfg[28]==WRAP && result->step==2 && result->reads==330 && !result->writes);
            assert(shadow_reads==WORDS && value==query_chipcontrol_read);
            if(suppress_echo) {
                assert(compare_echo && bar_events==331 && pci_events==30 && !suppressed && !echoes);
                assert(!bus->master && !result->attempted && !result->map_count && !result->published);
                assert(sysconf(_SC_PAGESIZE)==4096 && !((uintptr_t)regs&4095));
                assert(!echo_guard && mprotect(regs,4096,PROT_READ)==0);
                echo_guard=true;
                /* Keep the adapter's budget and exact equality check.
                 * Omit only the volatile assignment to the RAM array. */
                assert(reg_ok((uintptr_t)p,4,true,value) && echoes==1 && cc_writes==1);
                assert(!result->writes && !verified_stores);
                suppressed++;
                ctl_matches++;
                return;
            }
        }
#endif
        ctl_matches++;
    }
    checked_writel(value,p);
#ifdef PRO112_PRIVATE
    if(bit) {
        assert(result->writes==before+1);
        pmu_deliver(&effects,(unsigned)((uintptr_t)p-(uintptr_t)regs),value);
    }
    if(result->writes!=before) {
        assert(result->writes==before+1 && *p==value);
        verified_stores++;
    }
#endif
}
static const unsigned fields[]={4,0x2c,0xac,0x604,0x190};
/* Two fixed-window passes on Pro11,2 release 21bf9ac3928b0a4e. */
static const unsigned measured[]={0x58680001,0xa4d,3,0x10a22b11,0x23};
static unsigned values[sizeof measured/sizeof *measured];
static bool available(unsigned i) {
    if(i==3)return (values[0]&0x10000000) && !(values[2]&0x40);
    if(i==4)return values[0]&0x40000000;
    return true;
}
static void fixture_board(void) {
    board_model=true;
    /* Release 06d536d5505f3b15. Only observed identity fields, no
     * calibration, MAC or real CRC. Leave all other bytes erased. */
    const uint16_t pair[]={0x0112,0x106b},header[]={0x0634,0x2420};
    memcpy(regs+SHADOW+2*2,pair,sizeof pair);
    memcpy(regs+SHADOW+2*64,header,sizeof header);
    regs[SHADOW+2*233]=11;
}
/* Same byte update as bcm4331_probe.c. Only the host shadow is populated.
 * The synthetic payload has no usable calibration or station identity. */
static uint8_t shadow_crc(const uint8_t *data,unsigned bytes) {
    assert(bytes<=2*WORDS);
    uint8_t crc=0xff;
    for(unsigned i=0;i<bytes;i++) {
        crc^=data[i];
        for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^((crc&1)?0xab:0);
    }
    return crc;
}
enum { SHORT_OK=1, MEDIUM_OK=2, FULL_OK=4 };
static void synthetic_shadow(unsigned mask,bool erased,uint16_t signature,bool full_only) {
    memset(regs+SHADOW,0,2*WORDS);
    fixture_board();
    uint8_t *data=regs+SHADOW;
    data[0]=erased?0xff:1;
    data[1]=erased?0xff:0;
    data[128]=(uint8_t)signature;
    data[129]=(uint8_t)(signature>>8);
    bool populated=false;
#ifdef PRO112_PRIVATE
    populated=desc && !desc->empty_mac;
#endif
    /* Local synthetic address, R11 words 72..74, before computing CRC. */
    if(populated) { data[145]=2;data[148]=1; }
    if(full_only) {
        /* Cross-check the plain fixture independently of the owner. The
         * 220-word fallback footer is absent even at word 219. */
        uint16_t station[3];
        memcpy(station,data+2*72,sizeof station);
        assert(station[0]==(populated?0x0200:0) && !station[1] && station[2]==(populated?1:0));
        for(unsigned i=2*75;i<2*233;i++)assert(!data[i]);
    }
    /* Shortest first. A deliberately damaged prefix is still covered
     * by the enclosing checksum. No nested footers in the plain R11 case. */
    const unsigned lengths[]={64,220,WORDS},revision[]={3,9,11};
    for(unsigned i=full_only?2:0;i<3;i++) {
        unsigned last=2*lengths[i]-1;
        data[last-1]=revision[i];
        data[last]=shadow_crc(data,last)^0xff;
        if(!(mask&(1u<<i)))data[last]^=1;
    }
    if(full_only && mask==FULL_OK && !erased && signature==0x0634)
        assert(data[466]==11 && data[467]==(populated?0x43:0xd5));
    for(unsigned i=0;i<3;i++)
        assert((shadow_crc(data,2*lengths[i])==0x9f)==!!(mask&(1u<<i)));
}

static unsigned read_cfg(unsigned off) {
#ifdef PRO112_PRIVATE
    if(access_test) {
        unsigned v=policy_read(off);
        if(compare_echo)printf("PCI %u %u %u %x %x\n",result->step,bar_events,access_test->cfg_reads,off,v);
        return v;
    }
#endif
    return missing ? UINT32_MAX : cfg[off/4];
}
static bool write_cfg(unsigned off,unsigned value) {
#ifdef PRO112_PRIVATE
    if(query && result && off!=0x80 && off!=0xac && off!=0x70 && off!=0xd4)
        timeout(BAD_CFG,off);
    if(access_test) {
        access_test->cfg_writes++;
        if(echo_guard) {
            /* Stay read-only until STA asks to remap this RAM page. */
            assert(suppressed==1 && bar_events==331 && pci_events==30);
            assert(result && off==0x80 && value==CC+4096 && cfg[32]==CC && cfg[28]==WRAP);
            assert(mprotect(regs,4096,PROT_READ|PROT_WRITE)==0);
            echo_guard=false;
        }
        if(compare_echo && result)
            printf("CFG %u %u %u %x %x\n",result->step,bar_events,++pci_events,off,value);
        if(off==0xd4)return policy_d4(value);
    }
#endif
    if(missing || cfg[1]!=baseline[1] || (value&4095))return false;
    if(off==0xac || (board_model && off==0x70)) {
        /* STA's legacy secondary window aliases a PCIe capability on Gen2. */
        if(value-WRAP>=8*4096)return false;
        cfg[0x70/4]=value;
    } else if(off==0x80) {
        if(value-CC>=5*4096 && value!=ROM)return false;
        cfg[off/4]=value;
        memset(regs,0xff,4096);
        if(pi_model && value==CC+0x3000)memcpy(regs+0x800,&pi_word,2);
        if(value==ROM)memcpy(regs,rom,sizeof rom);
        if(value==CC) {
            /* Reselecting the aperture repopulates its backing page.
             * Keep only this pass's pending ChipControl sample. */
            if(ctl_model && ctl_reads==cc_writes+1 && ctl_reads<=3)
                memcpy(regs+0x28,&ctl_input[cc_writes],4);
            unsigned id=ID,ptr=ROM;
            memcpy(regs,&id,4);
            memcpy(regs+0xfc,&ptr,4);
            if(board_model)for(unsigned i=0;i<5;i++)
                if(available(i))memcpy(regs+fields[i],&values[i],4);
        }
    } else return false;
    switches++;
    return true;
}
static bool readable(uintptr_t p,unsigned n,bool write) {
    if(missing || write || cfg[1]!=baseline[1])return false;
    uintptr_t off=p-(uintptr_t)regs;
    if(pi_model && board_model && cfg[0x80/4]==CC+0x3000 && n==2 && off==0x800) {
        pi_reads++;
        return true;
    }
    if(board_model && n==2 && off>=SHADOW && off<SHADOW+2*WORDS && !(off&1) &&
       available(4) && !(values[4]&0x80000010) && (values[4]&7)==3) {
        if(ctl_model) {
            assert(ctl_reads==cc_writes+1 && ctl_reads<=3);
            assert(shadow_reads<boundary[ctl_reads]);
            assert((off-SHADOW)/2==shadow_reads-boundary[cc_writes]);
        }
        visited[(off-SHADOW)/2]=true;
        shadow_reads++;
        return true;
    }
    if(n!=4)return false;
    if(ctl_model && board_model && cfg[0x80/4]==CC && off==0x28) {
        assert(ctl_reads<3 && cc_writes==ctl_reads && shadow_reads==boundary[ctl_reads]);
        memcpy(regs+off,&ctl_input[ctl_reads],4);
        ctl_reads++;
        return true;
    }
    if(board_model && cfg[0x80/4]==CC)
        for(unsigned i=0;i<5;i++)if(off==fields[i])return available(i);
    if(off==0x3000 || off==0x30fc)return true;
    if(cfg[0x80/4]==ROM && off<sizeof rom) {
        seen[off/4]=true;
        return true;
    }
    return cfg[0x80/4]==CC && (off==0 || off==0xfc);
}
#ifdef PRO112_PRIVATE
/* Compressed, bounded script following the eleven PHY pairs. Values on
 * WRITE are expected requests only. No request updates the read model. */
enum poll_action { SAMPLE, WRITE_REQUEST, DENY_READ, STOP };
struct poll_event {
    enum poll_action action;
    unsigned off,value,count;
};
/* Synthetic radio data indexed by the two denied selector requests.
 * No physical identity or revision is inferred from these inputs. */
struct radio_trial {
    uint16_t word[2];
    unsigned supplied;
};
static bool radio_matches(struct radio_trial radio) {
    return (radio.supplied&2) && radio.word[1]==PRO_RADIO_ID;
}
struct poll_trial {
    struct radio_trial radio;
    /* Three 16-command passes with up to six events per command. */
    struct poll_event events[32+3*16*6];
    bool return_d11;
    unsigned d11_step;
    unsigned length,index,reads,writes,denials;
};
static struct poll_trial *polling;
/* Outside the complete policy replay, deny stores and supply only
 * the two explicitly scripted radio reads. */
static const struct { unsigned off,width,value; bool store; } d11_sequence[]={
    {0x3e6,2,0,true},{0x3d8,2,0,true},{0x3da,2,0,false},
    {0x3d8,2,1,true},{0x3da,2,0,false},{0x120,4,0,false},
    {0x3fc,4,0x1c00173e,true},{0x3fc,4,0x1739,true},{0x3fc,4,0x173a,true},
    {0x3fc,4,0x1fff1725,true},{0x3fc,4,0x1729,true},{0x3fc,4,0xffff1721,true},
    {0x3fc,4,0x1728,true},{0x3fc,4,0x03ff1720,true},{0x3fc,2,0x408,true},
    {0x3fe,2,0,false},{0x3fe,2,0xfffd,true},
    {0x3fc,4,0x417,true},{0x3fc,4,0x10416,true}
};
enum { D11_STEPS=sizeof d11_sequence/sizeof *d11_sequence };
static bool wrapper_request(uintptr_t p,unsigned n,bool write) {
    unsigned i=wrapper->samples;
    if(i==2) {
        if(probe_script)return probe_register(p,n,write);
        /* Intercept the attempted queue access before reg_ok can approve
         * any load, store or queue handler. Only inspect its metadata. */
        bool wide=!(wrapper->supplied&2) || (wrapper->status[1]&0x1000);
        unsigned off=wide?0x228:0x220;
        assert(n==4 && write==wide && p==(uintptr_t)regs+off);
        reset_test->stopped=true;
        timeout(BAD_REG,off);
    }
    assert(i==wrapper->requests && (!i || wrapper->block));
    assert(!write && n==4 && p==(uintptr_t)regs+0x1500);
    wrapper->samples++;
    if(!(wrapper->supplied&(1u<<i)))return false;
    memcpy(regs+0x1500,&wrapper->status[i],4);
    return true;
}
static bool d11_request(uintptr_t p,unsigned n,bool write) {
    assert(cfg[0x80/4]==CC+4096 && cfg[0x70/4]==WRAP+4096);
    unsigned i=polling->d11_step;
    if(i==D11_STEPS) {
        if(wrapper)return wrapper_request(p,n,write);
        /* Stop before the first new wrapper read or any later allocation. */
        assert(!write && n==4 && p==(uintptr_t)regs+0x1500);
        reset_test->stopped=true;
        timeout(BAD_REG,0x1500);
    }
    polling->d11_step++;
    assert(p==(uintptr_t)regs+d11_sequence[i].off && n==d11_sequence[i].width);
    /* A zero synthetic PHY read replaces the refused 0xffff at step 15. */
    unsigned expected=scripted() && i==16?0:d11_sequence[i].value;
    assert(write==d11_sequence[i].store && (!write || offered==expected));
    if(d11_sequence[i].off==0x3da) {
        assert(i==2 || i==4);
        unsigned address=i==4?1:0;
        assert(d11_sequence[i-1].value==address);
        if(!(polling->radio.supplied&(1u<<address)))return false;
        if(phy_test) {
            assert(result->reads+result->writes+suppressed+omitted_pll_ops()==657+2*address);
            assert(polling->radio.word[address]==(address?PRO_RADIO_ID:phy_test->radio_revision));
        }
        memcpy(regs+0x3da,&polling->radio.word[address],2);
        return true;
    }
    if(write)return policy_reply(d11_sequence[i].off,n,true,0);
    assert(i==5 || i==15);
    return policy_reply(d11_sequence[i].off,n,false,i==5?CONTROL:0);
}
static bool poll_request(uintptr_t p,unsigned n,bool write) {
    struct poll_trial *t=polling;
    assert(!missing && cfg[1]==baseline[1]);
    if(t->return_d11 && t->index==t->length)return d11_request(p,n,write);
    assert(t->index<t->length);
    struct poll_event *e=&t->events[t->index];
    assert(p==(uintptr_t)regs+e->off && e->count);
    bool returned=e->off==0x3e6;
    assert(cfg[0x80/4]==(returned?CC+4096:CC) && cfg[0x70/4]==(returned?WRAP+4096:WRAP));
    assert(n==(returned?2:4) && write==(returned || e->action==WRITE_REQUEST));
    e->count--;
    if(!e->count)t->index++;
    if(e->action==STOP) {
        assert(t->index==t->length);
        reset_test->stopped=true;
        timeout(BAD_REG,e->off);
    }
    if(write) {
        assert(offered==e->value);
        return policy_reply(e->off,n,true,0);
    }
    if(e->action==DENY_READ)return false;
    if(e->off==0x190) {
        assert(readable(p,n,false) && !memcmp(regs+e->off,&e->value,4));
    } else memcpy(regs+e->off,&e->value,4);
    return true;
}
#endif
/* First denied access outside the expected ChipControl writebacks. */
static unsigned next_bank,next_offset,next_width,next_after;
static bool next_write;
static bool model_allowed(uintptr_t p,unsigned n,bool write) {
#ifdef PRO112_PRIVATE
    if(desc && probe_script->index==probe_script->count)return descriptor_register(p,n,write);
    if(exchange && exchange->step==2*PHY_PAIRS) {
        if(polling)return poll_request(p,n,write);
        assert(!write && n==4 && p==(uintptr_t)regs+0x190);
        assert(cfg[0x80/4]==CC && cfg[0x70/4]==WRAP);
        reset_test->stopped=true;
        timeout(BAD_REG,0x190);
    }
#endif
    bool allowed=readable(p,n,write);
#ifdef PRO112_PRIVATE
    if(tracing && cc_writes) {
        assert(cc_writes==1 && shadow_reads==WORDS && !allowed);
        if(scripted()) {
            if(access_test->prefix<PREFIX_OPS)return policy_prefix(p,n,write);
            return pattern_request(p,n,write);
        }
        if(stage)return staged_request(p,n,write);
        if(trace_request(p,n,write))return true;
    }
#endif
    return allowed;
}
static bool model_register(uintptr_t p,unsigned n,bool write) {
#ifdef PRO112_PRIVATE
    if(query)audit_query_access(p,n,write);
    if(access_test) {
        assert(!bus->master && !result->active && !result->map_count && cfg[1]==baseline[1]);
        if(access_test->trace && scripted())trace_access(p,n,write);
    }
    if(write && echo_allowed(p,n,offered)) {
        echoes++;
        cc_writes++;
        return true; /* ACCESS writes only the hosted register array. */
    }
#endif
    if(model_allowed(p,n,write))return true;
#ifdef PRO112_PRIVATE
    if(access_test && access_test->trace && !scripted())trace_access(p,n,write);
#endif
    if(ctl_model && !next_bank &&
       !(write && cfg[0x80/4]==CC && p==(uintptr_t)regs+0x28 && n==4)) {
        next_after=cc_writes;
        next_bank=cfg[0x80/4];
        next_offset=p-(uintptr_t)regs;
        next_width=n;
        next_write=write;
    }
    if(!denied_reads && !denied_writes)first_bank=cfg[0x80/4];
    if(write) {
        denied_writes++;
        if(cfg[0x80/4]==CC+0x3000 && p==(uintptr_t)regs+0x800 && n==2)pcie_writes++;
        if(cfg[0x80/4]==CC && p==(uintptr_t)regs+0x28 && n==4)cc_writes++;
    }
    else denied_reads++;
    return false;
}
static bool model_revision(const struct sta_revision *r) {
#ifdef PRO112_PRIVATE
    /* No accepted Pro revision. Never approve a first observation. */
    return false;
#else
    /* Only a test fixture supplies a revision. PCI subsystem is a candidate,
     * never proof of STA board identity. PHY and radio match one Ubuntu sample. */
    return pro112_classify_revision(r)==PRO112_PCI_ID && expected_revision &&
        r->boardrev==expected_revision && r->phy==11 && r->phyrev==1 && r->radio==0x42069000;
#endif
}
static uint64_t clock_us(void) { static uint64_t t;return t+=50; }
static bool delay_us(uint64_t us) {
#ifdef PRO112_PRIVATE
    if(active_guard)guard_delay(us);
#endif
    return !stall;
}
static struct sta_bus ops={
    .regs=regs,.ram=ram,.base=0xa0600000,.ram_base=0xa0400000,
    .pool=pool,.physical=0x1000000,.capacity=sizeof pool,
    .read=read_cfg,.write=write_cfg,.now=clock_us,.delay=delay_us
};
#include "test_pro112_admission.inc"
static struct {
    unsigned outstanding,timers,packets;
    bool claimed,restored,scrubbed,quarantined;
    enum pro112_rev_source source;
    bool observed;
} retirement;
static void reset_fixture(void) {
    /* Start an independent synthetic device lifetime. */
    memset(&retirement,0,sizeof retirement);
    inventory=observed;
    initial_status=inventory.port_device;
#ifdef PRO112_PRIVATE
    verified_stores=0;
    tracing=inject_pmu=false;
    cursor=poll_runs=poll_length=clear_at=0;
#endif
    memcpy(cfg,baseline,sizeof cfg);
    memset(regs,255,sizeof regs);
    memset(ram,255,sizeof ram);
    unsigned id=ID,ptr=ROM;
    memcpy(regs+0x3000,&id,4);
    memcpy(regs+0x30fc,&ptr,4);
    switches=restores=denied_reads=denied_writes=first_bank=0;
    pcie_writes=cc_writes=0;
    memcpy(values,measured,sizeof values);
    ctl_model=false;
    ctl_reads=ctl_matches=echoes=0;
    echo_mode=false;
    next_bank=next_offset=next_width=next_after=0;
    next_write=false;
    pi_reads=0;
    pi_model=false;
    board_model=false;
    shadow_reads=0;
    memset(visited,0,sizeof visited);
    memset(seen,0,sizeof seen);
    missing=stall=fail_restore=false;
#ifndef PRO112_PRIVATE
    expected_revision=0;
#endif
    memset(&report,0,sizeof report);
}
static bool attach_and_retire(void) {
    if(retirement.claimed)return false;
    retirement.claimed=true;
    authorized=true;
    bool approved=sta_attach(&ops,&report), restored=true;
    assert(!authorized);
    assert(!bus && !result && !session_os && !timers && !controller && !held_buffer);
    if(cfg[0x70/4]!=baseline[0x70/4]) {
        if(fail_restore || !write_cfg(0xac,baseline[0x70/4]))restored=false;
        restores++;
    }
    if(cfg[0x80/4]!=baseline[0x80/4]) {
        if(!write_cfg(0x80,baseline[0x80/4]))restored=false;
        restores++;
    }
#ifdef PRO112_PRIVATE
    if(exchange) {
        inspect_allocation();
        exchange->block=NULL;
    }
    if(wrapper)wrapper->block=NULL;
#endif
    assert(!used && !packets && !cached && !window && !data_buffer && !returned_data);
    for(unsigned i=0;i<5;i++)assert(!outer_escape[i]);
    retirement.outstanding=report.allocated;
    retirement.timers=report.timers;
    retirement.packets=report.packets;
    unsigned permitted=echoes,expected_rings=0;
#ifdef PRO112_PRIVATE
    if(stage)permitted+=stage->accepted;
    if(scripted()) {
        for(unsigned i=0;i<PREFIX_OPS;i++)if(!skip_pll(i))permitted+=prefix_ops[i].write;
        permitted+=access_test->writes;
    }
    if(probe_script)permitted+=probe_script->writes;
    if(desc) { permitted+=desc->writes;expected_rings=desc->issued; }
    if(query) {
        assert(permitted>=query->writes+suppressed);
        permitted-=query->writes+suppressed;
    }
    assert(report.writes==verified_stores);
#endif
    retirement.restored=restored && pci_profile() && !memcmp(cfg,baseline,sizeof cfg) &&
        report.ring_count==expected_rings && report.ring_frees==expected_rings &&
        !report.map_count && !report.rx_maps && !report.tx_maps && !report.active &&
        !report.up && !report.powered && report.writes==permitted;
    memset(pool,0,sizeof pool);
    memset(regs,0,sizeof regs);
    memset(ram,0,sizeof ram);
    static const uint8_t blank[sizeof pool];
    retirement.scrubbed=!memcmp(pool,blank,sizeof pool);
    /* Never use the queried board as its own approval. A completed
     * observation can be reviewed even when policy rejects the identity. */
    retirement.source=report.queried ? pro112_classify_revision(&report.rev) : PRO112_UNKNOWN;
    retirement.observed=report.transaction_clean && retirement.restored && retirement.scrubbed &&
        !report.attempted && !report.mastered && !report.published && !report.activation &&
        !report.received && !report.init_calls && !report.reset_calls;
    retirement.quarantined=!retirement.observed || !approved;
    assert(retirement.scrubbed);
    return !retirement.quarantined;
}
static bool run(unsigned bdf) {
    if(retirement.claimed || bdf!=inventory.endpoint_bdf || !pci_profile() || memcmp(cfg,baseline,sizeof cfg) ||
       !board_admitted())return false;
    bool ok=attach_and_retire();
#ifdef PRO112_PRIVATE
    if(query_cut) {
        /* Each injected interruption has its own process. Stop here after
         * owner cleanup, before the success-only script postconditions. */
        assert(!ok && query->stopped && query->reads+query->writes+1==query_cut);
        assert(report.timed_out && report.refused==BAD_QUEUE && report.refusals==1);
        assert(report.detail==query_expected(query_cut-1).off && report.step==2);
        assert(!report.attached && !report.queried && !report.detach_started);
        assert(!report.attempted && !report.mastered && !report.published && !report.map_count);
        assert(!report.active && !report.up && !report.powered && !report.transaction_clean);
        assert(!memcmp(cfg,baseline,sizeof cfg) && retirement.outstanding && retirement.scrubbed);
        assert(!retirement.observed && retirement.quarantined && !attach_and_retire());
        assert(!echo_guard && suppressed==suppress_echo);
        printf("PASS quarantined probe %u\n",query_cut);
        exit(0);
    }
#endif
    return ok;
}

#ifndef PRO112_PRIVATE
enum scenario { GOOD, AIR_BOARD, WRONG_BOARD, WRONG_VENDOR, WRONG_REV, WRONG_CORE, WRONG_PHY, WRONG_RADIO, SHADOW_ID, PCI_ID, PORT_DRIFT, AER_DRIFT,
    QUERY_FAIL, NO_IFACE, ATTACH_FAIL, PENDING, LEAK, STALL, QUERY_STALL, DETACH_STALL, BAD_PRIMARY, BAD_WRAP,
    BAD_ALIGN, BAD_CAP, MASTER_WRITE, OTHER_WINDOW, BAD_SIZE, BAD_MAP_END, BAD_RAM_END,
    MISALIGNED, ROM_END, ROM_WRITE, RAM_READ, UNLISTED, RESTORE_FAIL };
static enum scenario scenario;
static unsigned detaches,orphan_bytes;
enum { FAKE_REV=0x7a01 };
bool wlc_chipmatch(uint16_t vendor,uint16_t device) { return vendor==0x14e4 && device==0x43a0; }
void *wlc_attach(void *wl,uint16_t vendor,uint16_t id,unsigned unit,bool pio,void *os,
                 void *base,unsigned type,void *arg,unsigned *err) {
    assert(osl_pci_bus(os)==2 && !osl_pci_slot(os) && type==PCI && !pio);
    assert(osl_pci_read_config(os,0x2c,4)==0x0134106b && base==regs);
    assert(osl_reg_map(ops.base,sizeof regs)==regs && osl_reg_map(ops.ram_base,sizeof ram)==ram);
    assert(osl_readl((void *)(regs+0x3000))==ID && osl_readl((void *)(regs+0x30fc))==ROM);
    for(unsigned i=0;i<5;i++)osl_pci_write_config(os,0x80,4,CC+i*4096);
    for(unsigned i=0;i<8;i++)osl_pci_write_config(os,0xac,4,WRAP+i*4096);
    assert(cfg[0x70/4]==WRAP+7*4096 && osl_pci_read_config(os,0xac,4)==0x20010);
    osl_pci_write_config(os,0x80,4,CC);
    assert(osl_readl(base)==ID);
    osl_pci_write_config(os,0x80,4,ROM);
    for(unsigned i=0;i<76;i++)assert(osl_readl((void *)(regs+i*4))==rom[i]);
    assert(osl_readl((void *)(regs+0x3000))==ID && switches==15);
    assert(wl_init_timer(wl,NULL,NULL,"orphan"));
    struct packet *pkt=osl_pktget(os,256);
    assert(pkt);
    if(scenario!=LEAK)osl_pktfree(os,pkt,false);
    switch(scenario) {
    case STALL: stall=true;osl_delay(1);assert(false);break;
    case ATTACH_FAIL:
        if(orphan_bytes) {
            void *block=osl_malloc(os,orphan_bytes);
            assert(block);
            memset(block,0xa5,orphan_bytes);
            *err=17;
        } else *err=9;
        return NULL;
    case BAD_PRIMARY: osl_pci_write_config(os,0x80,4,CC+5*4096);break;
    case BAD_WRAP: osl_pci_write_config(os,0xac,4,WRAP+8*4096);break;
    case BAD_ALIGN: osl_pci_write_config(os,0x80,4,CC+1);break;
    case BAD_CAP: osl_pci_write_config(os,0xac,4,0x20010);break;
    case MASTER_WRITE: osl_pci_write_config(os,4,4,6);break;
    case OTHER_WINDOW: osl_pci_write_config(os,0x74,4,WRAP);break;
    case BAD_SIZE: osl_pci_write_config(os,0x80,2,CC);break;
    case BAD_MAP_END: assert(!osl_reg_map(ops.base+sizeof regs-1,2));break;
    case BAD_RAM_END: assert(!osl_reg_map(ops.ram_base+sizeof ram-1,2));break;
    case MISALIGNED: osl_readl((void *)(regs+1));break;
    case ROM_END: osl_readl((void *)(regs+sizeof rom));break;
    case ROM_WRITE: osl_writel(0,base);break;
    case RAM_READ: osl_readl((void *)ram);break;
    case UNLISTED: osl_readl((void *)(regs+0x3004));break;
    default: break;
    }
    assert(switches==15 && cfg[1]==baseline[1] && !memcmp(regs,rom,sizeof rom));
    return wl;
}
void *wlc_wlcif_get_by_index(void *core,unsigned i) { return scenario==NO_IFACE?NULL:core; }
int wlc_ioctl(void *core,int cmd,void *buf,int n,void *iface) {
    if(scenario==QUERY_STALL)timeout(POLL_TIMEOUT,result->step);
    assert(cmd==GET_REVINFO && n==sizeof(struct sta_revision) && iface==core);
    struct sta_revision r={.vendor=0x14e4,.device=0x43a0,.chip=0x4360,.bus=PCI,
        .chiprev=3,.core=42,.phy=11,.phyrev=1,.radio=0x42069000,
        .board=0x134,.board_vendor=0x106b,.boardrev=FAKE_REV};
    if(scenario==WRONG_BOARD)r.board=0x117;
    if(scenario==AIR_BOARD) { r.board=0x117;r.boardrev=0x2205; }
    if(scenario==WRONG_VENDOR)r.board_vendor=0x14e4;
    if(scenario==WRONG_REV)r.boardrev++;
    if(scenario==WRONG_CORE)r.core++;
    if(scenario==WRONG_PHY)r.phy++;
    if(scenario==WRONG_RADIO)r.radio++;
    if(scenario==SHADOW_ID || scenario==PCI_ID) {
        r.board=scenario==SHADOW_ID?0x112:0x134;
        r.boardrev=0x2420;
    }
    memcpy(buf,&r,sizeof r);
    return scenario==QUERY_FAIL;
}
unsigned wlc_detach(void *core) {
    if(scenario==PORT_DRIFT)inventory.port_device=0x10000e;
    if(scenario==AER_DRIFT)inventory.aer[1]^=1;
    detaches++;
    if(scenario==DETACH_STALL)timeout(POLL_TIMEOUT,result->step);
    return scenario==PENDING;
}
#include "test_pro112_query.inc"
static bool never_master(bool enable) { assert(false);return false; }
int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--inventory")) {
        /* Composite archive comparison only. Never enter the adapter. */
        _Static_assert(sizeof inventory==28*4 && sizeof cfg==64*4,"archive layout");
        if(fread(&inventory,sizeof inventory,1,stdin)!=1 ||
           fread(cfg,sizeof cfg,1,stdin)!=1 || getchar()!=EOF || ferror(stdin))return 2;
        return !pro112_inventory_matches(&inventory,cfg,64,inventory.port_device);
    }
    if(argc!=1)return 2;
    d11_guard_tests();
    recovery_tests();
    restore_tests();
    rp_tests();
    admission_tests();
    query_tests();
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    /* Plain R11 has no nested short-image footer at word 63. */
    for(unsigned i=25;i<64;i++)
        assert(!regs[SHADOW+2*i] && !regs[SHADOW+2*i+1]);
    assert(regs[SHADOW+128]==0x34 && regs[SHADOW+129]==0x06);
    assert(regs[SHADOW+130]==0x20 && regs[SHADOW+131]==0x24);
    for(unsigned i=66;i<72;i++)
        assert(!regs[SHADOW+2*i] && !regs[SHADOW+2*i+1]);
    assert(regs[SHADOW+467]==0xd5);
    for(unsigned i=0;i<8;i++)synthetic_shadow(i,false,0x0634,false);
    reset_fixture();
    fixture_board();
    assert(read_cfg(0x2c)==0x0134106b);
    const uint8_t ids[]={0x12,0x01,0x6b,0x10},identity[]={0x34,0x06,0x20,0x24};
    assert(!memcmp(regs+SHADOW+4,ids,sizeof ids));
    assert(!memcmp(regs+SHADOW+128,identity,sizeof identity));
    assert(regs[SHADOW+466]==11 && regs[SHADOW+467]==0xff);
    uintptr_t pi=(uintptr_t)regs+0x800;
    pi_model=true;
    pi_word=0x3456;
    assert(!readable(pi,2,false));
    assert(write_cfg(0x80,CC+0x3000));
    assert(readable(pi,2,false) && !memcmp(regs+0x800,&pi_word,2));
    assert(!readable(pi,2,true) && !readable(pi,4,false) && !readable(pi+2,2,false));
    assert(write_cfg(0x80,CC) && !readable(pi,2,false));
    uintptr_t p=(uintptr_t)regs+SHADOW;
    assert(!readable(p-2,2,false) && !readable(p+WORDS*2,2,false));
    assert(!readable(p+1,2,false) && !readable(p,4,false) && !readable(p,2,true));
    assert(readable(p,2,false) && readable(p+WORDS*2-2,2,false));
    const unsigned invalid[]={0,1,2,7,0x13,0x80000003};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
        values[4]=invalid[i];
        assert(!readable(p,2,false));
    }
    values[4]=measured[4];
    values[0]=1;
    assert(!readable(p,2,false));
    values[0]=measured[0];
    assert(write_cfg(0x70,WRAP+7*4096) && cfg[0x70/4]==WRAP+7*4096);
    assert(!write_cfg(0x70,WRAP+8*4096) && !write_cfg(0x70,WRAP+1));
    assert(write_cfg(0x80,CC));
    for(unsigned i=0;i<5;i++) {
        assert(readable((uintptr_t)regs+fields[i],4,false));
        assert(!readable((uintptr_t)regs+fields[i],4,true));
    }
    assert(!readable((uintptr_t)regs+0x28,4,false));
    reset_fixture();
    fixture_board();
    assert(write_cfg(0x80,CC));
    uintptr_t ctl=(uintptr_t)regs+0x28;
    ctl_model=true;
    ctl_input[0]=0x12345678;
    assert(!readable(ctl,4,true) && !readable(ctl,2,false) && !readable(ctl,1,false));
    assert(!readable(ctl-4,4,false) && !readable(ctl+0x3000,4,false));
    assert(write_cfg(0x80,CC+4096) && !readable(ctl,4,false));
    assert(write_cfg(0x80,CC));
    cfg[1]|=4;
    assert(!readable(ctl,4,false));
    cfg[1]=baseline[1];
    assert(!ctl_reads && readable(ctl,4,false) && !memcmp(regs+0x28,ctl_input,4));
    echo_mode=pi_model=true;
    pi_word=0x3801;
    shadow_reads=234;
    assert(echo_allowed(ctl,4,ctl_input[0]));
    regs[0x28]^=1;
    assert(!echo_allowed(ctl,4,ctl_input[0]));
    assert(write_cfg(0x80,CC+4096) && !echo_allowed(ctl,4,ctl_input[0]));
    assert(write_cfg(0x80,CC) && echo_allowed(ctl,4,ctl_input[0]));
    for(unsigned i=0;i<32;i++)assert(!echo_allowed(ctl,4,ctl_input[0]^(UINT32_C(1)<<i)));
    assert(!echo_allowed(ctl,2,ctl_input[0]) && !echo_allowed(ctl+4,4,ctl_input[0]));
    cfg[1]|=4;
    assert(!echo_allowed(ctl,4,ctl_input[0]));
    cfg[1]=baseline[1];
    shadow_reads--;
    assert(!echo_allowed(ctl,4,ctl_input[0]));
    shadow_reads++;
    cc_writes++;
    assert(!echo_allowed(ctl,4,ctl_input[0]));
    echo_mode=ctl_model=false;
    values[2]=0x40;
    assert(!readable((uintptr_t)regs+0x604,4,false));
    values[2]=measured[2];
    for(unsigned i=0;i<76;i++)rom[i]=0xfeed0000+i;
    reset_fixture();
    assert(!run(0x200) && !report.callbacks && !switches);
    synthetic_shadow(FULL_OK,false,0x0634,true);
    assert(board_admitted());
    regs[SHADOW+1]^=1;
    assert(!run(0x200) && !report.callbacks && !switches);
    regs[SHADOW+1]^=1;
    assert(!run(0x300) && !sta_prepare(&ops,&report));
    ops.master=never_master;
    assert(!sta_attach(&ops,&report));
    ops.master=NULL;
    assert(!sta_attach(&ops,&report) && !report.callbacks);
    regs[0x3000]^=1;
    assert(!run(0x200) && !report.callbacks);
    const unsigned changed[]={0,1,2,4,5,6,7,11,0x70/4,0x80/4,0xac/4,0xb4/4};
    for(unsigned i=0;i<sizeof changed/sizeof *changed;i++) {
        reset_fixture();
        synthetic_shadow(FULL_OK,false,0x0634,true);
        cfg[changed[i]]^=4;
        assert(!run(0x200) && !report.callbacks);
    }
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    assert(!run(0x200) && report.queried && detaches==1);
    /* First-contact observations are never approvals. Exercise both port
     * baselines, both candidate boards and the known Air tuple. */
    const enum scenario first[]={PCI_ID,SHADOW_ID,AIR_BOARD};
    for(unsigned n=0;n<6;n++) {
        reset_fixture();
        initial_status=inventory.port_device=n<3?0x10000e:0x11000e;
        synthetic_shadow(FULL_OK,false,0x0634,true);
        scenario=first[n%3];
        detaches=0;
        assert(!run(0x200) && retirement.observed && retirement.quarantined);
        assert(report.detach_started && report.detach_returned && detaches==1);
        assert(retirement.source==(scenario==PCI_ID?PRO112_PCI_ID:
               scenario==SHADOW_ID?PRO112_SHADOW_ID:PRO112_UNKNOWN));
        assert(report.rev.boardrev==(scenario==AIR_BOARD?0x2205:0x2420));
        assert(!report.writes && !report.map_count && !report.mastered);
    }
    puts("PASS six first-contact observations, clean detach without identity approval");
    for(scenario=GOOD;scenario<=RESTORE_FAIL;scenario++) {
        reset_fixture();
        synthetic_shadow(FULL_OK,false,0x0634,true);
        expected_revision=FAKE_REV;
        fail_restore=scenario==RESTORE_FAIL;
        detaches=0;
        assert(run(0x200)==(scenario==GOOD));
        assert(retirement.quarantined==(scenario!=GOOD));
        assert(retirement.outstanding==report.allocated && retirement.timers==report.timers &&
               retirement.packets==report.packets && retirement.scrubbed);
        {
            unsigned callbacks=report.callbacks;
            /* Rebuild even the identity bytes erased on retirement. */
            memcpy(regs+0x3000,&observed.chip_id,4);
            memcpy(regs+0x30fc,&observed.erom,4);
            synthetic_shadow(FULL_OK,false,0x0634,true);
            if(retirement.restored)assert(pci_profile() && board_admitted());
            assert(!run(0x200) && callbacks==report.callbacks);
        }
        bool interrupted=scenario==STALL || scenario==QUERY_STALL || scenario==DETACH_STALL;
        assert(detaches==(scenario!=STALL && scenario!=ATTACH_FAIL && scenario!=QUERY_STALL));
        assert(report.detach_started==(detaches==1));
        assert(report.detach_returned==(detaches==1 && scenario!=DETACH_STALL));
        if(interrupted)assert(!report.transaction_clean && !retirement.observed);
        if(scenario==PORT_DRIFT || scenario==AER_DRIFT || scenario==RESTORE_FAIL)
            assert(report.transaction_clean && !retirement.observed);
        if(scenario==PENDING || scenario==LEAK || scenario==QUERY_FAIL || scenario==NO_IFACE)
            assert(!report.transaction_clean && !retirement.observed);
        if(scenario==DETACH_STALL)assert(report.queried && !report.pending && report.step==13);
        if(scenario==QUERY_STALL)assert(report.attached && !report.queried && report.step==3);
        assert(restores==2 && !report.writes && report.reads==80);
        assert((memcmp(cfg,baseline,sizeof cfg)!=0)==fail_restore);
        assert(report.timed_out==interrupted);
        assert(report.pending==(scenario==PENDING));
        assert(report.packets==(scenario==LEAK));
        if(!interrupted)assert(report.reclaimed==1 && !report.timers);
        if(!interrupted && scenario!=LEAK)assert(!report.allocated);
        if(scenario>=BAD_PRIMARY && scenario<=BAD_SIZE)assert(report.refused==BAD_CFG);
        if(scenario==BAD_MAP_END || scenario==BAD_RAM_END)assert(report.refused==BAD_MAP);
        if(scenario>=MISALIGNED && scenario<=UNLISTED)assert(report.refused==BAD_REG);
        for(unsigned i=0;i<sizeof pool;i++)assert(!pool[i]);
    }
    /* Simulate the normal error 17 returns observed with three PHY sizes.
     * Leave the allocation outstanding in the driver receipt. */
    const unsigned sizes[]={1536,2336,3296};
    for(unsigned i=0;i<3;i++) {
        reset_fixture();
        synthetic_shadow(FULL_OK,false,0x0634,true);
        detaches=0;
        scenario=ATTACH_FAIL;
        orphan_bytes=sizes[i];
        pool[sizeof pool-1]=0xa5;
        assert(!run(0x200) && !detaches && report.error==17);
        assert(report.reclaimed==1 && !report.timers && report.allocated==orphan_bytes);
        assert(retirement.outstanding==orphan_bytes && retirement.restored &&
               retirement.scrubbed && retirement.quarantined && !pool[sizeof pool-1]);
    }
    orphan_bytes=0;
    puts("PASS error 17: 1536/2336/3296 bytes retained in receipts, full arena verified blank");
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    scenario=GOOD;
    expected_revision=FAKE_REV;
    assert(run(0x200));
    printf("PASS Pro11,2 synthetic admission, unknown revision rejection, %u attach cases and retry\n",RESTORE_FAIL+1);
}
#else
/* Legacy private negative scripts intentionally present missing devices
 * and malformed ROMs to the RAM adapter. Never return success on this path. */
static unsigned qualified_failures,invalid_fixtures;
static void replay_failure(void) {
    if(!missing && pci_profile() && board_admitted()) {
        assert(!run(0x200) && !report.attached && !report.queried);
        qualified_failures++;
        return;
    }
    assert(!run(0x200) && !report.callbacks);
    assert(!ops.master && !memcmp(cfg,baseline,sizeof cfg) && (missing || pci_profile()));
    assert(!attach_and_retire());
    invalid_fixtures++;
}
#include "test_pro112_d11_replay.inc"

static void version_case(unsigned cap,unsigned phy,enum reset_reply reply,unsigned clear_at) {
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=true;
    pi_word=0x3801;
    ctl_input[0]=query_ubuntu_chipcontrol?0:0x12340000;
    pmu_input=UINT32_MAX;
    echo_mode=scripted();
    struct pattern_trial t={.words={1,2},.original={1,2},.control=CONTROL};
    /* With status all ones each poll exhausts 501 reads. Control
     * independently determines how many deassertions are requested. */
    unsigned retries=reply==UNREADABLE?9:reply==ALREADY_CLEAR?0:1;
    struct reset_trial probe={.cap=cap,.phy=phy,.reply=reply,.clear_at=clear_at,
                              .limit=16+4*retries};
    pattern=&t;
    reset_test=&probe;
    if(desc) {
        assert(!run(0x200) && retirement.claimed);
    } else replay_failure();
    reset_test=NULL;
    pattern=NULL;
    if(scripted())assert(access_test->prefix==PREFIX_OPS && echoes==1 && t.attempted==3);
    else assert(cursor==PATTERN_START && poll_runs==20 && !poll_length);
    assert(!memcmp(t.words,t.original,sizeof t.words) && probe.index==probe.limit);
    assert(!probe.run && probe.polls==(2+2*retries)*(clear_at?clear_at:501));
    unsigned extra=(exchange?exchange->step/2:0)+(polling?polling->writes:0);
    if(scripted()) {
        assert(!denied_writes && !denied_reads && !ops.master);
        /* 19 object and 6 reset/clock stores precede PHY and OTP. */
        assert(access_test->writes==19+6+extra);
    } else {
        assert(denied_writes==58+retries+extra && !ops.master);
        assert(report.writes==(probe_script?probe_script->writes:0)+(desc?desc->writes:0));
    }
    if(desc) {
        assert(desc->index==desc->count);
        if(!scripted())assert(report.refused==BAD_REG && report.detail==0x28);
        assert(!report.timed_out && !report.packets && !report.pending && !report.active);
        assert(!report.map_count && !report.unmaps && !report.staged && !report.mastered);
        assert(!report.published && !report.up && !report.powered);
        assert(retirement.restored && retirement.scrubbed && retirement.quarantined);
        bool clean=scripted() && access_test->unchanged && !desc->fail && !desc->empty_mac;
        assert(retirement.observed==clean && report.transaction_clean==clean);
        return;
    }
    assert(report.refused==BAD_REG && report.detail==0x28 && !report.attached && !report.queried);
    assert(!report.packets && !report.pending && !memcmp(cfg,baseline,sizeof cfg));
    assert(shadow_reads==WORDS && ctl_matches==1 && cc_writes==1 && !pcie_writes);
    unsigned type=(phy>>8)&15;
    bool progressed=type==2 || (type>=4 && type<=7) || type==9 || type==11;
    if(exchange && !exchange->obtained)progressed=false;
    if(wrapper) {
        assert(progressed && polling->d11_step==D11_STEPS && radio_matches(polling->radio));
        assert(!report.ring_count && !report.map_count && !report.active && !report.staged);
        assert(!report.ring_frees && !report.unmaps && !restores);
        if(probe_script && probe_script->index==probe_script->count) {
            assert(wrapper->samples==2 && !probe.stopped && !report.timed_out);
            assert(report.error==19 && !report.allocated && !report.timers);
        } else if(wrapper->obtained) {
            assert(wrapper->samples==2 && probe.stopped && report.timed_out);
            assert(!report.error && report.allocated==28713 && report.timers==2);
        } else {
            assert(wrapper->samples==1 && !probe.stopped && !report.timed_out);
            assert(report.error==19 && !report.allocated && !report.timers);
        }
    } else if(polling && polling->return_d11) {
        assert(progressed && polling->d11_step==D11_STEPS);
        bool matched=radio_matches(polling->radio);
        assert(probe.stopped==matched && report.timed_out==matched);
        if(matched)assert(!report.error && report.allocated && report.allocated<=sizeof pool);
        else assert(report.error==17 && !report.timers && report.allocated==2336);
    } else {
        assert(probe.stopped==progressed && report.timed_out==progressed);
        if(progressed) {
            /* The adapter's nonlocal exit preserves interrupted counts.
             * run() drops references and scrubs the whole private arena. */
            assert(!report.error && report.allocated && report.allocated<=sizeof pool);
        } else {
            /* Two synthetic types return normally with outstanding bytes.
             * Preserve this evidence rather than treating the scrub as a free. */
            unsigned outstanding=type==8?1536:type==10?3296:0;
            if(exchange && !exchange->obtained)outstanding=0;
            assert(report.error==17 && !report.timers && report.allocated==outstanding);
        }
    }
    for(unsigned i=0;i<sizeof pool;i++)assert(!pool[i]);
}
static void exchange_case(unsigned phy,unsigned capacity,unsigned mask,uint16_t seed) {
    struct phy_trial trial={.deny_mask=mask};
    unsigned supplied=0;
    for(unsigned i=0;i<PHY_PAIRS;i++) {
        trial.data[i]=seed==0 || seed==UINT16_MAX?seed:seed^phy_addresses[i];
        if(!(mask&(1u<<i)))supplied++;
    }
    ops.capacity=capacity;
    exchange=&trial;
    version_case(0,phy,ASSERT_THEN_CLEAR,1);
    exchange=NULL;
    ops.capacity=sizeof pool;
    bool fit=capacity>=trial.required;
    if(!wrapper && capacity!=sizeof pool)assert(capacity==trial.required || capacity+1==trial.required);
    bool reached=fit && ((phy>>8)&15)==11;
    assert(trial.step==(reached?2*PHY_PAIRS:0));
    bool normal_return=polling && polling->return_d11 && !radio_matches(polling->radio);
    if(wrapper)normal_return=!wrapper->obtained;
    if(probe_script) {
        normal_return=probe_script->index==probe_script->count;
    }
    assert(report.timed_out==(reached && !normal_return));
    /* 337 reads through the control check, plus capability, version,
     * four poll completions and two reset-control replies. */
    unsigned reads=345+(reached?supplied:0)+(polling?polling->reads:0)+(probe_script?probe_script->reads:0)
                   +(desc?desc->reads:0);
    if(scripted()) {
        for(unsigned i=0;i<PREFIX_OPS;i++)if(!skip_pll(i))reads+=!prefix_ops[i].write;
        /* Object selectors, reset/clock replies, MAC and PHY. */
        assert(access_test->reads==12+7+2 && access_test->reset_reads==1);
        reads+=access_test->reads;
    } else assert(denied_reads==10072+(reached?PHY_PAIRS-supplied:0)+(polling?polling->denials:0));
    assert(report.reads+(query?query->reads:0)==reads);
    if(!fit)assert(report.error==17 && !report.allocated);
}
static void expect_poll(enum poll_action action,unsigned off,unsigned value,unsigned count) {
    struct poll_trial *t=polling;
    if(!count)return;
    assert(t->length<sizeof t->events/sizeof *t->events);
    t->events[t->length++]=(struct poll_event){action,off,value,count};
    if(action==SAMPLE)t->reads+=count;
    if(action==WRITE_REQUEST)t->writes+=count;
    if(action==DENY_READ)t->denials+=count;
}
static void resource_request(unsigned mask) {
    expect_poll(WRITE_REQUEST,0x620,8,1);
    expect_poll(SAMPLE,0x624,0,1);
    expect_poll(SAMPLE,0x618,0,1);
    expect_poll(WRITE_REQUEST,0x618,mask,1);
}
/* Zero PMU delay means already powered. Otherwise the delay counts
 * low samples including the initial check. Zero completion means busy
 * throughout the local test budget, not a controller timeout. */
static void poll_case(unsigned delay,unsigned ready,unsigned completion,bool denied,unsigned bit) {
    struct poll_trial trial={0};
    polling=&trial;
    assert(measured[4]==0x23);
    expect_poll(SAMPLE,0x190,measured[4],1);
    expect_poll(WRITE_REQUEST,0x190,0x33,1);
    /* A single-bit probe substitutes only the first sample in each
     * wait. When it matches the ready/clear value, use that directly. */
    if(delay) {
        expect_poll(SAMPLE,0x60c,bit,1);
        resource_request(0x100);
        expect_poll(SAMPLE,0x60c,0,delay-1);
        if(delay<2002)expect_poll(SAMPLE,0x60c,0x100,1);
        expect_poll(SAMPLE,0x10,bit,ready?ready-1:301);
        if(ready)expect_poll(SAMPLE,0x10,0x1000,1);
    }
    if(delay==2002) {
        /* Still unavailable on recheck. Observe the handback request
         * and stop before the first request in the D11 window. */
        expect_poll(SAMPLE,0x60c,0,1);
        resource_request(0);
        expect_poll(SAMPLE,0x10,ready?0x1000:0,ready?301:1);
        expect_poll(WRITE_REQUEST,0x190,0x23,1);
        expect_poll(STOP,0x3e6,0,1);
    } else {
        enum poll_action reply=denied?DENY_READ:SAMPLE;
        expect_poll(reply,0x60c,0x100,delay?3:4);
        expect_poll(reply,0x1c,0,3);
        expect_poll(WRITE_REQUEST,0x18,0x84000000,1);
        expect_poll(reply,0x18,0x80000000,completion?completion-1:4096);
        if(completion)expect_poll(SAMPLE,0x18,completion==1?bit:0,1);
        expect_poll(STOP,completion?0x10:0x18,0,1);
    }
    exchange_case(0xb01,sizeof pool,0,0x1234);
    assert(trial.index==trial.length);
    polling=NULL;
}
/* Only these fixtures are qualified for post-completion replay.
 * An exploratory 0x20000 layout caused SIGFPE in the host process. */
static bool otp_layout(unsigned layout) {
    return layout==0 || layout==64 || layout==128 || layout==256 || layout==512;
}
enum otp_fault { OTP_OK, STATUS_DENIED, READ_ERROR, STUCK_BUSY, DATA_DENIED };
/* Separate from the two scans before the OTP layout extension read.
 * The next sixteen commands select row 4 even for other allowed layouts. */
struct extension_trial {
    struct radio_trial radio;
    uint32_t extension;
    uint16_t data;
    bool deny_extension;
    enum otp_fault fault;
    unsigned position;
};
static void extension_requests(unsigned layout,const struct extension_trial *x) {
    expect_poll(x->deny_extension?DENY_READ:SAMPLE,0x4c,x->extension,1);
    expect_poll(SAMPLE,0x190,measured[4],1);
    for(unsigned bit=0;bit<16;bit++) {
        expect_poll(WRITE_REQUEST,0x14,0,1);
        expect_poll(WRITE_REQUEST,0xf4,0,1);
        expect_poll(SAMPLE,0x1c,layout,1);
        expect_poll(WRITE_REQUEST,0x18,0x80000400|bit,1);
        if(bit==x->position && (x->fault==DATA_DENIED || x->fault==STUCK_BUSY)) {
            expect_poll(x->fault==DATA_DENIED?DENY_READ:SAMPLE,0x18,0x80000000,4096);
            expect_poll(STOP,0x18,0,1);
            return;
        }
        if(bit==x->position && x->fault==READ_ERROR) {
            expect_poll(SAMPLE,0x18,0x10000000,1);
            break;
        }
        expect_poll(SAMPLE,0x18,((x->data>>bit)&1u)<<29,1);
    }
    expect_poll(WRITE_REQUEST,0x190,measured[4],1);
    polling->return_d11=true;
    polling->radio=x->radio;
    assert(x->radio.supplied<=3);
    for(unsigned i=0;i<D11_STEPS;i++) {
        if(d11_sequence[i].store)polling->writes++;
        else polling->denials++;
    }
    unsigned supplied=(x->radio.supplied&1)+((x->radio.supplied>>1)&1);
    polling->reads+=supplied;
    polling->denials-=supplied;
}
static void otp_replay(unsigned layout,unsigned status,uint16_t first,enum otp_fault fault,
                       unsigned position,unsigned busy,const struct extension_trial *x) {
    assert(otp_layout(layout) && position<32 && busy<=4);
    struct poll_trial trial={0};
    polling=&trial;
    expect_poll(SAMPLE,0x190,measured[4],1);
    expect_poll(WRITE_REQUEST,0x190,0x33,1);
    expect_poll(SAMPLE,0x60c,0x100,4);
    expect_poll(SAMPLE,0x1c,layout,3);
    expect_poll(WRITE_REQUEST,0x18,0x84000000,1);
    expect_poll(SAMPLE,0x18,0,1);
    expect_poll(fault==STATUS_DENIED?DENY_READ:SAMPLE,0x10,status,1);

    /* Compare the zero-layout control with aligned 64-bit rows. Only
     * the control produces row ff. The fixture contains no OTP bytes. */
    unsigned row=layout?layout/64-1:0xff;
    bool second=fault==STATUS_DENIED || (status&0x100) || (first&0x1000) ||
                (fault==READ_ERROR && position<16);
    bool stalled=false;
    for(unsigned pass=0;pass<(second?2u:1u) && !stalled;pass++) {
        expect_poll(SAMPLE,0x190,measured[4],1);
        for(unsigned bit=0;bit<16;bit++) {
            unsigned column=(pass?0:0x30)+bit;
            expect_poll(WRITE_REQUEST,0x14,0,1);
            expect_poll(WRITE_REQUEST,0xf4,0,1);
            expect_poll(SAMPLE,0x1c,layout,1);
            expect_poll(WRITE_REQUEST,0x18,0x80000000|(row<<8)|column,1);
            bool target=16*pass+bit==position;
            if(target && (fault==STUCK_BUSY || fault==DATA_DENIED)) {
                expect_poll(fault==DATA_DENIED?DENY_READ:SAMPLE,0x18,0x80000000,4096);
                stalled=true;
                break;
            }
            expect_poll(SAMPLE,0x18,0x80000000,busy);
            bool error=target && fault==READ_ERROR;
            unsigned data=pass?0x5a5a:first;
            expect_poll(SAMPLE,0x18,error?0x10000000:((data>>bit)&1u)<<29,1);
            if(error)break;
        }
    }
    assert(stalled==(fault==STUCK_BUSY || fault==DATA_DENIED));
    if(x && !stalled)extension_requests(layout,x);
    else expect_poll(STOP,stalled?0x18:0x4c,0,1);
    if(wrapper) {
        unsigned samples=wrapper->capacity>=CLIENT_PEAK?2:1;
        for(unsigned i=0;i<samples;i++) {
            if(wrapper->supplied&(1u<<i))trial.reads++;
            else trial.denials++;
        }
    }
    unsigned version=phy_test?phy_test->version:PRO_PHY_VERSION;
    exchange_case(version,wrapper?wrapper->capacity:sizeof pool,0,0x1234);
    assert(trial.index==trial.length);
    polling=NULL;
}
static void otp_case(unsigned layout,unsigned status,uint16_t first,enum otp_fault fault,
                     unsigned position,unsigned busy) {
    otp_replay(layout,status,first,fault,position,busy,NULL);
}
static unsigned wrapper_stops,radio_errors;
static void radio_case(unsigned layout,uint16_t zero,uint16_t one,unsigned supplied) {
    const struct extension_trial x={.radio={.word={zero,one},.supplied=supplied}};
    otp_replay(layout,0,0,OTP_OK,0,0,&x);
    if(report.timed_out)wrapper_stops++;
    else if(report.error==17)radio_errors++;
}
static unsigned stopped_reads,stopped_writes,allocation_failures;
static void wrapper_case(unsigned first,unsigned second,unsigned supplied,unsigned capacity) {
    struct wrapper_trial trial={.status={first,second},.capacity=capacity,.supplied=supplied};
    unsigned rev=phy_test?phy_test->radio_revision:PRO_RADIO_REV;
    const struct extension_trial x={.radio={.word={rev,PRO_RADIO_ID},.supplied=3}};
    wrapper=&trial;
    otp_replay(256,0,0,OTP_OK,0,0,&x);
    wrapper=NULL;
    if(report.error==19)allocation_failures++;
    else if(report.last_reg==0x220)stopped_reads++;
    else if(report.last_reg==0x228)stopped_writes++;
}
static void pattern_case(uint32_t seed,unsigned fault,bool drop,uint32_t control,bool deny_control) {
    reset_fixture();
    synthetic_shadow(FULL_OK,false,0x0634,true);
    pi_model=ctl_model=tracing=true;
    pi_word=0x3801;
    ctl_input[0]=0x12340000;
    pmu_input=UINT32_MAX;
    struct pattern_trial t={.fault=fault,.drop=drop,.control=control,.deny_control=deny_control};
    memcpy(t.original,&seed,sizeof seed);
    memcpy(t.words,t.original,sizeof t.words);
    pattern=&t;
    replay_failure();
    pattern=NULL;
    assert(cursor==PATTERN_START && poll_runs==20 && !poll_length);
    assert(shadow_reads==WORDS && ctl_matches==1 && cc_writes==1 && !pcie_writes);
    bool advanced=!fault && !deny_control && (control&0x7fffffff)==CONTROL;
    if(fault) {
        bool first=fault<=2;
        assert(t.step==(first?18:30));
        assert(t.words[0]==(first?0x55aa:0xaa55) && t.words[1]==(first?0xaa55:0x55aa));
        assert(denied_writes==(first?42:48));
        assert(report.reads==(first?334u:336u)-drop);
    } else {
        assert(!memcmp(t.words,t.original,sizeof t.words));
        assert(advanced?(t.step==10090 && t.final_read):t.step==38);
        assert(denied_writes==(advanced?67:53) && report.reads==337u-deny_control);
    }
    assert(report.error==(advanced?17:14) && !report.writes && !report.timed_out);
    assert(report.refused==BAD_REG && report.detail==0x28 && !ops.master);
    assert(!report.attached && !report.queried && !report.allocated && !report.timers);
    assert(!report.packets && !report.pending && !memcmp(cfg,baseline,sizeof cfg));
    memset(&t,0,sizeof t);
}
#include "test_pro112_stage_cases.inc"
#include "test_pro112_base_cases.inc"
#include "test_pro112_board.inc"
#include "test_pro112_echo.inc"
int main(int argc,char **argv) {
    assert(fread(rom,1,sizeof rom,stdin)==sizeof rom && getchar()==EOF);
    assert(sta_matches(0x14e4,0x43a0) && !sta_matches(0x14e4,0x43ba));
    if((argc==10 || argc==11) && !strcmp(argv[1],"--pmu-views")) {
        const char *names[]={"split","frozen","shared","clear-update"};
        for(unsigned i=0;i<4;i++)
            if(!strcmp(argv[8],names[i]))pmu_view=(enum pmu_view)(i+1);
        assert(pmu_view);
        if(!strncmp(argv[9],"loss-",5)) {
            char extra;
            assert(argc==10 && sscanf(argv[9]+5,"%3u%c",&loss_mask,&extra)==1 && loss_mask<128);
            cc_clock=0x01030000;
            loss_trial=true;
        } else if(!strcmp(argv[9],"warm-ht"))cc_clock=0x20000;
        else if(!strcmp(argv[9],"warm-clock"))cc_clock=0x01030000;
        have_ht=(cc_clock&0x20000)!=0;
        warm_status=have_ht || !strcmp(argv[9],"warm-status");
        if(warm_status || !strcmp(argv[9],"warm"))pmu_value=0x01770381;
        else {
            unsigned seed;
            char extra;
            assert(sscanf(argv[9],"%2u%c",&seed,&extra)==1 && seed<68);
            static const uint32_t patterns[]={0,UINT32_MAX,0xaaaaaaaa,0x55555555};
            pmu_value=seed<4?patterns[seed]:((1u<<((seed-4)/2))^(seed&1?UINT32_MAX:0));
        }
        assert(argc==10 || warm_status);
        echo_case(argv,argc==11?argv[10]:NULL);
        assert(pmu_events==(have_ht?5u:8u));
        if(loss_trial) {
            assert(loss_seen==127);
            printf("EFFECTS %x %x %x %x %u\n",effects.resource,effects.timers,
                   effects.pll,effects.coefficients,effects.updates);
        }
        return 0;
    }
    if((argc==8 || argc==9) && !strcmp(argv[1],"--echo")) {
        echo_case(argv,argc==9?argv[8]:NULL);
        return 0;
    }
    if((argc==5 || argc==6) && !strcmp(argv[1],"--query-only")) {
        if(argc==6 && !strcmp(argv[5],"--chipcontrol-zero"))query_ubuntu_chipcontrol=true;
        else if(argc==6) {
            char extra;
            assert(sscanf(argv[5],"%u%c",&query_cut,&extra)==1 && query_cut && query_cut<=QUERY_OPS);
        }
        unsigned sprom,d4;
        read_ubuntu_pair(argv[2],&sprom,&d4);
        check_ubuntu_radio(argv[3]);
        struct query_dma isolated={0};
        query=&isolated;
        phy_case(sprom,d4,PRO_PHY_VERSION,PRO_RADIO_REV,false);
        assert(query_complete(query) && !intercepting && !ops.master);
        assert(ctl_reads==1 && ctl_matches==1 && cc_writes==1 && echoes==1);
        printf("PASS RAM ChipControl +0x28 read 96 and echo 331 = %08x (%s)\n",
               query_chipcontrol_read,query_ubuntu_chipcontrol?"Ubuntu runtime":"synthetic");
        assert(query_cc==118 && query_d11==71 && query_clock==19 && query_cr4==5 && query_detach==3);
        assert(report.reads==548 && report.writes==213 && !report.refusals);
        assert(retirement.observed && retirement.quarantined && !attach_and_retire());
        compare_ubuntu_sta(argv[4]);
        printf("PASS hosted one-shot attach/query/detach, isolated %u reads + %u writes, "
               "RAM BAR %u reads + %u writes, rings %u/%u, maps %u, native blocked\n",
               query->reads,query->writes,report.reads,report.writes,
               report.ring_count,report.ring_frees,report.map_count);
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--stages")) { stage_cases();return 0; }
    if(argc==2 && !strcmp(argv[1],"--access-policy")) { access_cases();return 0; }
    if(argc==3 && !strcmp(argv[1],"--ubuntu-pair")) { ubuntu_pair(argv[2]);return 0; }
    if((argc==3 || argc==4) && !strcmp(argv[1],"--phy-source")) {
        if(argc==4)check_ubuntu_radio(argv[3]);
        phy_cases(argv[2]);
        return 0;
    }
    if((argc==3 || argc==4) && !strcmp(argv[1],"--board-source")) {
        board_cases(argv[2],argc==4?argv[3]:NULL);
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--descriptors")) { descriptor_cases();return 0; }
    if(argc==2 && !strcmp(argv[1],"--base-probe")) { base_cases();return 0; }
    assert(argc==1);
    /* Sweep the index with synthetic low bits and with the actual low
     * bits from Pro11,2 release 82a48d83d0514a33 (two reads of 0x3801). */
    const uint16_t low[]={0x456,0x801};
    for(unsigned i=0;i<5+16*(sizeof low/sizeof *low);i++) {
        reset_fixture();
        if(i>=5) {
            pi_model=true;
            pi_word=(uint16_t)((((i-5)%16)<<12)|low[(i-5)/16]);
        }
        if(i>=3)fixture_board();
        missing=i==0;
        replay_failure();
        printf("private missing=%d error=%u peak=%u reads=%u writes=%u refused=%u detail=%x switches=%u restores=%u\n",
            missing,report.error,report.peak,report.reads,report.writes,report.refused,report.detail,switches,restores);
        if(missing)assert(!report.reads && !switches && !restores);
        else if(board_model) {
            unsigned covered=0;
            for(unsigned j=0;j<WORDS;j++)covered+=visited[j];
            printf("synthetic shadow reads=%u covered=%u denied=%u writes blocked=%u bank=%x\n",
                   shadow_reads,covered,denied_reads,denied_writes,first_bank);
            if(pi_model) {
                printf("PI input=%04x reads=%u blocked PI writes=%u\n",pi_word,pi_reads,pcie_writes);
                if(pi_word==0x3801)assert(ctl_matches==3);
                assert(pi_reads==1 && pcie_writes==((pi_word>>12)!=3));
                assert(first_bank==(pcie_writes?CC+0x3000:CC));
                assert(report.detail==(pcie_writes?0x800:0x28));
                assert(report.reads==613 && denied_reads==3 && denied_writes==3+pcie_writes);
                assert(cc_writes==3 && !restores && covered==WORDS && shadow_reads==518);
            } else {
                assert(report.reads==612 && report.error==1);
                assert(covered==WORDS && shadow_reads==518 && report.refused==BAD_REG);
                assert(first_bank==CC+0x3000 && report.detail==0x800 && !restores);
                assert(denied_reads==4 && denied_writes==4 && pcie_writes==1 && cc_writes==3);
            }
        } else {
            for(unsigned j=0;j<76;j++)assert(seen[j]);
            assert(report.refused==BAD_REG && first_bank==CC && report.detail==0x2c);
            assert(report.reads==89 && denied_reads==527 && denied_writes==4 && restores==1);
            assert(pcie_writes==1 && cc_writes==3);
            puts("PASS verified ROM covered, unmodelled reads and all MMIO writes denied");
        }
        assert(!report.attached && !report.queried && report.error && report.peak &&
            !report.allocated && !report.timers && !report.packets && !report.pending &&
            !report.timed_out && !report.writes && !memcmp(cfg,baseline,sizeof cfg));
    }
    /* Rotate the inputs so a stale value from a previous pass fails.
     * Each pass sees all single-set and single-clear bits plus four
     * constant patterns. Also exercise stable inputs across passes. */
    uint32_t patterns[68]={0,UINT32_MAX,0x55555555,0xaaaaaaaa};
    for(unsigned i=0;i<32;i++) {
        patterns[4+i]=UINT32_C(1)<<i;
        patterns[36+i]=~patterns[4+i];
    }
    for(unsigned i=0;i<72;i++) {
        reset_fixture();
        fixture_board();
        pi_model=true;
        pi_word=0x3801;
        ctl_model=true;
        for(unsigned j=0;j<3;j++)ctl_input[j]=patterns[i<68?(i+j)%68:i-68];
        replay_failure();
        assert(ctl_matches==3 && ctl_reads==3 && cc_writes==3 && denied_writes==3 && !denied_reads);
        assert(shadow_reads==518 && pi_reads==1 && !pcie_writes && !restores);
        assert(report.reads==616 && !report.writes && report.error==1);
        assert(first_bank==CC && report.refused==BAD_REG && report.detail==0x28);
        assert(!report.attached && !report.queried && !report.allocated && !report.timers &&
               !report.packets && !report.pending && !report.timed_out && !ops.master);
        assert(!memcmp(cfg,baseline,sizeof cfg));
        /* Same inputs, only the three equal-value writes change policy.
         * This deliberately malformed image remains a negative fixture. */
        reset_fixture();
        fixture_board();
        pi_model=ctl_model=echo_mode=true;
        pi_word=0x3801;
        for(unsigned j=0;j<3;j++)ctl_input[j]=patterns[i<68?(i+j)%68:i-68];
        replay_failure();
        assert(echoes==3 && report.writes==3 && !report.refused && !denied_writes);
        assert(report.reads==616 && shadow_reads==518 && ctl_matches==3 && !next_bank);
        assert(report.error==1 && !report.attached && !report.queried && !report.timed_out);
        assert(!report.allocated && !report.timers && retirement.restored && retirement.quarantined);
    }
    /* Valid synthetic R11 stops the search after the first writeback. */
    for(unsigned i=0;i<68;i++)for(unsigned allow=0;allow<2;allow++) {
        reset_fixture();
        synthetic_shadow(FULL_OK,false,0x0634,true);
        pi_model=ctl_model=true;
        echo_mode=allow;
        pi_word=0x3801;
        ctl_input[0]=patterns[i];
        assert(!run(0x200));
        assert(echoes==allow && report.writes==allow && shadow_reads==234 && ctl_matches==1);
        assert(next_after==1 && next_bank==CC && next_offset==0x58 && next_width==4 && next_write);
        assert(report.refused==BAD_REG && report.detail==(allow?0x58:0x28) && report.error==14);
        assert(!report.attached && !report.allocated && !report.timers && !report.timed_out);
        assert(retirement.scrubbed && retirement.restored && retirement.quarantined);
    }
    puts("PASS ChipControl RAM stores: 216 fallback echoes retain error 1, 68 R11 echoes reach +58 and error 14");
    puts("PASS ChipControl 72 replays, 234/220/64 words, 216 matching writes denied");
    /* Plain R11 pair, then all eight combinations of nested CRCs for
     * each signature and first-word state. Keep all write denials. */
    for(unsigned i=0;i<34;i++) {
        reset_fixture();
        bool plain=i<2;
        unsigned mask=plain?i*FULL_OK:(i-2)%8;
        bool erased=!plain && ((i-2)&8);
        bool legacy=!plain && ((i-2)&16);
        synthetic_shadow(mask,erased,legacy?0x5372:0x0634,plain);
        pi_model=ctl_model=true;
        pi_word=0x3801;
        for(unsigned j=0;j<3;j++)ctl_input[j]=0x12340000+j;
        replay_failure();
        unsigned passes=3;
        if(!erased && (mask&FULL_OK))passes=1;
        else if(!erased && (mask&MEDIUM_OK))passes=2;
        bool progressed=!erased && (passes==1?!legacy:passes==2?legacy:!!(mask&SHORT_OK));
        assert(shadow_reads==boundary[passes] && ctl_reads==passes);
        assert(cc_writes==passes && ctl_matches==passes && pi_reads==1 && !pcie_writes);
        assert(first_bank==CC && report.refused==BAD_REG && report.detail==0x28);
        if(progressed) {
            assert(next_after==passes && next_bank==CC && next_offset==0x58 && next_width==4 && next_write);
            assert(denied_writes>passes && report.error==14);
        } else {
            assert(!next_bank && !denied_reads && denied_writes==passes && report.error==1);
        }
        assert(!report.writes && !report.attached && !report.queried && !ops.master);
        assert(!report.allocated && !report.timers && !report.packets && !report.pending &&
               !report.timed_out && !memcmp(cfg,baseline,sizeof cfg));
    }
    puts("PASS 34 synthetic shadow replays, prefix checksums, signatures and erased first word");
    const unsigned clear_samples[]={1,2,500};
    for(unsigned i=0;i<69+sizeof clear_samples/sizeof *clear_samples;i++) {
        reset_fixture();
        synthetic_shadow(FULL_OK,false,0x0634,true);
        pi_model=ctl_model=true;
        pi_word=0x3801;
        ctl_input[0]=0x12340000;
        tracing=true;
        inject_pmu=i>0 && i<=68;
        pmu_input=inject_pmu?patterns[i-1]:UINT32_MAX;
        if(i>=69)clear_at=clear_samples[i-69];
        replay_failure();
        assert(cursor==REQUESTS && poll_runs==20 && !poll_length);
        assert(shadow_reads==WORDS && ctl_matches==1 && cc_writes==1 && !pcie_writes);
        assert(report.reads==330u+inject_pmu+(clear_at?20:0));
        assert(denied_reads==44u-inject_pmu+20*(clear_at?clear_at-1:501));
        assert(denied_writes==42 && !report.writes && report.error==14);
        assert(report.refused==BAD_REG && report.detail==0x28 && !report.timed_out);
        assert(!ops.master && !report.attached && !report.queried && !report.allocated);
        assert(!report.timers && !report.packets && !report.pending && !memcmp(cfg,baseline,sizeof cfg));
    }
    puts("PASS post-shadow baseline + 68 PMU replays, GPIO zeros, PMU OR 0x200, 20 poll runs, 3 clear points");
    assert(reference[83].off==0x120 && reference[83].write && reference[83].value==CONTROL);
    const uint32_t seed=0x56781234;
    for(unsigned fault=1;fault<=4;fault++) {
        pattern_case(seed,fault,false,CONTROL,false);
        pattern_case(seed,fault,true,CONTROL,false);
    }
    pattern_case(seed,0,false,CONTROL,true);
    pattern_case(seed,0,false,0,false);
    pattern_case(seed,0,false,UINT32_MAX,false);
    for(unsigned i=0;i<32;i++) {
        uint32_t changed=CONTROL^(UINT32_C(1)<<i);
        pattern_case(seed,0,false,changed,false);
        if(i<31)pattern_case(seed,0,false,changed|0x80000000,false);
    }
    const uint32_t seeds[]={seed,0,UINT32_MAX,0x55aaaa55,0xaa5555aa};
    for(unsigned i=0;i<sizeof seeds/sizeof *seeds;i++)pattern_case(seeds[i],0,false,CONTROL,false);
    puts("PASS 79 pattern trials, both readback pairs, restore and control mismatch paths");
    clock_cases();
    guard_cases();
    elapsed_cases();
    recovery_cases();
    for(unsigned i=0;i<68;i++) {
        version_case(patterns[i],0xffff,ASSERT_THEN_CLEAR,1);
        version_case(patterns[i],0x0b01,ASSERT_THEN_CLEAR,1);
    }
    const unsigned variants[]={0x0000,0x0001,0x00ff,0xf001};
    for(unsigned type=0;type<16;type++)
        for(unsigned i=0;i<4;i++)version_case(0,(type<<8)|variants[i],ASSERT_THEN_CLEAR,1);
    const unsigned status[]={0,1,2,500};
    for(unsigned mode=UNREADABLE;mode<=ASSERT_THEN_CLEAR;mode++)
        for(unsigned i=0;i<4;i++) {
            version_case(UINT32_MAX,0x0b01,mode,status[i]);
            version_case(UINT32_MAX,0xffff,mode,status[i]);
        }
    puts("PASS 224 capability, reset and PHY version cases, bounded post-version stop and retry");
    const unsigned types[]={8,10,11};
    for(unsigned i=0;i<3;i++) {
        unsigned phy=(types[i]<<8)|1;
        exchange_case(phy,sizeof pool,0,0x1234);
        unsigned peak=report.peak;
        assert(peak>1 && peak<sizeof pool);
        exchange_case(phy,peak-1,0,0x1234);
        exchange_case(phy,peak,0,0x1234);
    }
    for(unsigned i=0;i<4;i++) {
        unsigned phy=0xb00|variants[i];
        exchange_case(phy,sizeof pool,0,0);
        exchange_case(phy,sizeof pool,0,UINT16_MAX);
        exchange_case(phy,sizeof pool,0,0x5a5a);
        exchange_case(phy,sizeof pool,(1u<<PHY_PAIRS)-1,0);
        for(unsigned j=0;j<PHY_PAIRS;j++)exchange_case(phy,sizeof pool,1u<<j,0x1234);
    }
    version_case(0,0xffff,ASSERT_THEN_CLEAR,1);
    puts("PASS allocation boundaries, 11 PHY address/data pairs, denied reads and clean retry");
    poll_case(0,0,0,true,0);
    const unsigned completions[]={0,1,2,64,4096};
    for(unsigned i=0;i<5;i++)poll_case(0,0,completions[i],false,0);
    const unsigned delays[]={1,2,2000,2001,2002},ready[]={0,1,2,300,301};
    for(unsigned i=0;i<5;i++)
        for(unsigned j=0;j<5;j++)poll_case(delays[i],ready[j],2,false,0);
    for(unsigned i=0;i<32;i++)
        poll_case(i==8?0:1,i==12?1:2,i==31?2:1,false,UINT32_C(1)<<i);
    version_case(0,0xffff,ASSERT_THEN_CLEAR,1);
    puts("PASS 63 ChipCommon SROM, resource, OTP readiness and busy cases plus clean retry");
    assert(!otp_layout(0x20000) && !otp_layout(UINT32_MAX));
    for(unsigned i=0;i<68;i++)otp_case(256,patterns[i],0,OTP_OK,0,0);
    for(unsigned i=0;i<16;i++)otp_case(256,0,1u<<i,OTP_OK,0,1);
    for(unsigned i=0;i<32;i++)otp_case(256,i<16?0:0x100,0,READ_ERROR,i,0);
    const unsigned layouts[]={0,64,128,256,512};
    for(unsigned i=0;i<5;i++) {
        otp_case(layouts[i],0,0,OTP_OK,0,0);
        otp_case(layouts[i],0x100,0xffff,OTP_OK,0,4);
    }
    otp_case(256,0,0,STATUS_DENIED,0,0);
    const unsigned endpoints[]={0,31};
    for(unsigned i=0;i<2;i++) {
        otp_case(256,0x100,0,STUCK_BUSY,endpoints[i],0);
        otp_case(256,0x100,0,DATA_DENIED,endpoints[i],0);
    }
    version_case(0,0xffff,ASSERT_THEN_CLEAR,1);
    puts("PASS 131 OTP status, layout, value, read-error and bounded busy cases plus clean retry");
    for(unsigned i=0;i<5;i++) {
        for(unsigned j=0;j<68;j++) {
            struct extension_trial x={.extension=patterns[j]};
            otp_replay(layouts[i],0,0,OTP_OK,0,0,&x);
        }
        struct extension_trial denied={.deny_extension=true};
        otp_replay(layouts[i],0x100,0,OTP_OK,0,0,&denied);
    }
    for(unsigned i=0;i<16;i++) {
        struct extension_trial x={.extension=0x3ff,.data=1u<<i,.position=i};
        otp_replay(256,0x100,0,OTP_OK,0,0,&x);
        x.fault=READ_ERROR;
        otp_replay(256,0,0,OTP_OK,0,0,&x);
    }
    for(unsigned i=0;i<2;i++) {
        struct extension_trial x={.fault=DATA_DENIED,.position=i*15};
        otp_replay(256,0,0,OTP_OK,0,0,&x);
        x.fault=STUCK_BUSY;
        otp_replay(256,0,0,OTP_OK,0,0,&x);
    }
    version_case(0,0xffff,ASSERT_THEN_CLEAR,1);
    puts("PASS 381 OTP layout extension, command, fault and D11 handback cases plus clean retry");
    /* Independently vary address zero, then the low byte of address
     * one. Check the remaining bits, reversed order and missing reads. */
    for(unsigned i=0;i<256;i++) {
        radio_case(256,i,0x2069,3);
        radio_case(256,4,0x2000|i,3);
    }
    for(unsigned i=0;i<16;i++) {
        radio_case(256,4^(1u<<i),0x2069,3);
        radio_case(256,4,0x2069^(1u<<i),3);
    }
    for(unsigned i=0;i<5;i++) {
        for(unsigned mask=0;mask<4;mask++)radio_case(layouts[i],4,0x2069,mask);
        radio_case(layouts[i],0x2069,4,3);
        radio_case(layouts[i],UINT16_MAX,UINT16_MAX,3);
    }
    version_case(0,0xffff,ASSERT_THEN_CLEAR,1);
    assert(wrapper_stops==283 && radio_errors==291);
    printf("PASS D11 radio ID: %u wrapper stops, %u error 17 returns and clean retry\n",
           wrapper_stops,radio_errors);
    for(unsigned i=0;i<68;i++) {
        wrapper_case(patterns[i],0,3,sizeof pool);
        wrapper_case(patterns[i],0x1000,3,sizeof pool);
        wrapper_case(0,patterns[i],3,sizeof pool);
        wrapper_case(UINT32_MAX,patterns[i],3,sizeof pool);
    }
    const unsigned capacities[]={PHY_PEAK,CLIENT_PEAK-1,CLIENT_PEAK,CLIENT_PEAK+1,sizeof pool};
    for(unsigned i=0;i<5;i++)for(unsigned supplied=0;supplied<4;supplied++) {
        wrapper_case(0,0x1000,supplied,capacities[i]);
        wrapper_case(0x1000,0,supplied,capacities[i]);
    }
    version_case(0,0xffff,ASSERT_THEN_CLEAR,1);
    assert(stopped_reads==142 && stopped_writes==154 && allocation_failures==16);
    printf("PASS wrapper: %u reads and %u writes stopped, %u allocation failures and clean retry\n",
           stopped_reads,stopped_writes,allocation_failures);
    /* Replay the passive Pro IO status as a hypothesis after the synthetic
     * PHY exchange. Intercept the request before any queue handler. */
    wrapper_case(0x1008,0x1008,3,sizeof pool);
    assert(report.last_reg==0x228 && offered==UINT32_MAX && report.timed_out && !report.detach_started);
    assert(!report.transaction_clean && !retirement.observed && retirement.quarantined);
    assert(retirement.restored && retirement.scrubbed && !report.map_count && !report.mastered);
    printf("PASS Pro IOST 1008: intercepted +228 value=%08x before access\n",offered);
    assert(qualified_failures && invalid_fixtures);
    printf("PASS private negative scripts: %u qualified failures, %u isolated invalid fixtures\n",
           qualified_failures,invalid_fixtures);
}
#endif
