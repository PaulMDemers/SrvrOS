/* Optional private Linux process. Run the pinned STA implementation only
 * through supervised receive and detach. The PCI image, register banks, clock
 * and DMA addresses below are entirely local. No payload leaves the model. */
#include <srvros/sha256.h>
#include "pro112_d11_address.h"
#ifdef NDEBUG
#error Vendor startup requires assertions
#endif

enum { NORMAL, NO_IDLE, BAD_DESCRIPTOR, LOST_ROUTE, FINISH_UP, OWNER_NOT_READY,
       MISSING_PLL, INIT_CLOCK, INIT_TX, UP_CLOCK, UP_ROUTE, UP_SWAP, DENY_PHY,
       FINAL_GATE, DENY_RADIO, RADIO_CLOCK, DENY_CHANNEL, CHANNEL_ROUTE,
       CHANNEL_MAC, LISTEN_SWAP, LISTEN_TX, FINAL_CLOCK,
       DMA_BATCH, DMA_EMPTY, DMA_EXPIRE, TX_STUCK, DOWN_ROUTE, DETACH_ROUTE, RX_STUCK, RX_PAST,
       /* Inputs 30..33 are the original held-producer relocation cases. */
       RX_LATE=34, RX_FULL, RX_LATE_ONLY, RX_MISSING, RX_HEADER, RX_STRAY,
       RX_NINTH, RX_LATE_MISSING, RX_DESCRIPTOR, RX_OVERRUN,
       RX_WRONG_HALF, RX_WRONG_PAGE, RX_WRONG_LATE, RX_EXCHANGE,
       RX_STALE_FIRST, RX_STALE_MIXED, RX_STALE_LATE, RX_STALE_FULL, RX_STALE_SAME };
enum { RECLAIM_AT=109, DOWN_OPS=148, TEARDOWN_OPS=151 };
extern const char *fixture_stage;
void fixture_visit(unsigned);
static bool (*batch_listen)(void);
static bool (*batch_delay)(uint64_t);
static struct sha256_state teardown;
static unsigned shutdown_ops;
static unsigned radio_reads;
static bool listening;
static unsigned init_end,pll_reads;
static uint16_t indexed[2][65536];
static struct sha256_state transcript;
static uint8_t banks[4][8192],fixed_regs[32768];
static unsigned ready,fault,interrupt_at,critical,requests,clock_reads,elapsed,queue_ops;
static bool stopped,interrupted,phy_pending;

static uint64_t vendor_now(void) {
    if(fault==FINAL_CLOCK && listening && result->mac_listen)rx_session->regs[0x1e0/4]=0;
    return elapsed;
}
static bool vendor_delay(uint64_t us) {
    if(result->step==21 && result->published)return batch_delay(us);
    if(us>3000000-elapsed)return false;
    elapsed+=us;
    return true;
}
static bool vendor_listen(void) {
    assert(fault>=FINAL_GATE && !listening && radio_reads==2 && result->rx_gate==3);
    assert(result->step==20 && rx_session->startup==PRO112_CHANNEL && pro112_rx_radio_valid(rx_session));
    assert(result->ring_valid && result->ring_heads==15 && result->tx_idle==15);
    assert(!rx_session->attempted && rx_session->regs[MAC_CTL]==0x40020403);
    if(fault>=DMA_BATCH)assert(batch_listen());
    listening=true;
    if(fault==LISTEN_SWAP) {
        uint32_t *ring=(void *)(bus->pool+(result->initial_base-bus->physical));
        unsigned tmp=ring[2];ring[2]=ring[6];ring[6]=tmp;
    }
    if(fault==LISTEN_TX)rx_session->regs[0x208/4]+=16;
    return true;
}

/* Only the supervised continuation can leave the pre-DMA gate. */
static void replay_ready(void) {
    volatile uint32_t *d=rx_session->regs;
    assert((fault==FINAL_GATE || fault>=DMA_BATCH) && listening && result->step==21 && result->rx_gate==4);
    assert(rx_session->startup==PRO112_RECEIVE && !rx_session->attempted && !result->attempted);
    assert(result->mac_before==0x40020403 && result->mac_listen==0x40120403);
    assert(d[MAC_CTL]==result->mac_listen && d[0x1e0/4]==0x20000 && d[0x224/4]==0x9000);
    assert(result->held==1 && result->verified==POSTED && pro112_rx_staged(rx_session));
    check_session();
    if(fault>=DMA_BATCH)return;
    assert(restore_filter(d) && result->filter_restored && d[MAC_CTL]==0x40020403);
    check_session();
    stopped=true;
    __builtin_longjmp(escape,1);
}

static void startup_pci(unsigned off,bool write,unsigned *v) {
    if(write) {
        switch(off) {
        case 0x80:assert(*v==0x18000000 || *v==0x18001000 || *v==0x18003000);break;
        case 0x70:
            assert(*v==window+0x100000);
            wrapper_window=*v;
            break;
        case 0x94:assert(requests==55 && *v==0x200);break;
        case 0xb4:assert(requests==77 && *v==0x123c10);break;
        default:assert(0);
        }
    } else {
        switch(off) {
        case 0:case 8:*v=bus->read(off);break;
        case 0x80:*v=window;break;
        case 0xd4:*v=0x400;break;
        case 0x94:assert(requests==54);*v=0;break; /* Synthetic initial mask. */
        case 0xb4:*v=0x123c10;break;
        default:assert(0);
        }
    }
}

/* Use the adapter's actual producer guard, including coherent allocation
 * and packet ownership checks. Only the extended model may continue. */
static void first_producer(unsigned tail) {
    volatile uint32_t *d=(void *)bus->regs;
    unsigned low=d[0x228/4],index=d[0x224/4];
    assert(starting && result->step==9 && result->active==POSTED && !result->held);
    assert(result->rx_maps==POSTED && result->map_count==POSTED && !result->tx_maps);
    assert(low==bus->physical+0x19000 && tail==low+4096 && d[0x220/4]==0x036c0851);
    assert(predicted_iova(d[0x220/4],low,d[0x22c/4],4096)==bus->physical+0x19000);
    assert(ring_inventory() && result->ring_live==6 && result->ring_prior==4);
    unsigned bases[4],room=0;
    for(unsigned i=0;i<4;i++) {
        volatile uint32_t *tx=d+0x200/4+16*i;
        assert(tx[0]==0x03780841 && idle_at(tx,0)==(fault!=NO_IDLE));
        bases[i]=tx[2];
        assert(predicted_iova(tx[0],tx[2],tx[3],4096)==bases[i]);
    }
    assert(idle_at(d+0x220/4,0)==(fault!=NO_IDLE));
    uint32_t *ring=(void *)(bus->pool+(low-bus->physical));
    for(unsigned i=0;i<POSTED;i++) {
        const uint32_t *p=ring+4*i;
        assert(!p[0] && p[1]==2048 && p[3]==0x80000000);
        assert(inside(p[2],bus->physical,bus->capacity,2048));
        /* Compare the device format with an independently allocated OSL
         * packet, including low word bits 31 and 30. */
        uint64_t addr=predicted_iova(p[1],p[2],p[3],2048);
        assert(buffers[i].direction==2 && buffers[i].mapping.length==2048);
        assert(addr==buffers[i].mapping.pa);
    }
    if(fault==BAD_DESCRIPTOR)ring[4*(POSTED-1)+2]=ring[2];
    if(fault==LOST_ROUTE)fixture_lose_route();
    check_session();
    assert(handle_queue_write((uintptr_t)bus->regs+0x224,4,tail));
    check_session();
    assert(result->held==1 && result->requested==tail && d[0x224/4]==index);
    assert(result->initial_base==low && result->initial_index==index);
    assert(owned_tx_heads(bases,&room)==15 && room>=32);
    if(fault==BAD_DESCRIPTOR)
        assert(result->refused==BAD_QUEUE && !result->verified && result->fill_slot==POSTED-1);
    else assert(!result->refused && result->verified==POSTED && result->fill_check==6);
    if(fault>=FINISH_UP) {
        assert(rx_session->startup==PRO112_HELD);
        if(fault==INIT_CLOCK)d[0x1e0/4]=2;
        if(fault==INIT_TX)d[0x208/4]+=16;
        return;
    }
    stopped=true;
    bus->watch_stop();
    __builtin_longjmp(escape,1);
}

/* After the hold, a 32-bit PHY/radio write selects a word and
 * supplies its data. Halfword data accesses use the last selector. */
static uint8_t *indirect(uint8_t *p,unsigned off,unsigned n,bool write,unsigned v) {
    if(off!=0x3fc && off!=0x3fe && off!=0x3d8 && off!=0x3da)return p;
    uint16_t *words=indexed[off<0x3fc];
    if(off&2) {
        uint16_t address;
        assert(n==2);
        memcpy(&address,banks[1]+(off&~3u),2);
        return (uint8_t *)&words[address];
    }
    if(n==4 && write)words[v&0xffff]=v>>16;
    return p;
}

/* After retirement STA accesses the same queue registers the owner
 * stopped. Model the TX disabled status independently of the control
 * writes. In particular an idle engine need not acknowledge disable. */
static bool teardown_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value) {
    struct sta_result *r=result;
    unsigned k=++shutdown_ops;
    assert(fault>=DMA_BATCH && fault!=DMA_EXPIRE && rx_session->retired && rx_session->watch_closed);
    assert(r->published && r->stopped && r->fenced && r->filter_restored && !r->refused);
    assert(!pci && window==0x18001000 && wrapper_window==0x18101000 && !rx_session->master);
    assert((n==2 || n==4) && off<=sizeof fixed_regs-n && !(off&(n-1)));
    /* Withhold the last TX acknowledgement for the entire vendor poll. */
    bool stuck=fault==TX_STUCK && k>=68;
    unsigned op=stuck?(k<=1068?68:k-1000):k;
    assert(op<=TEARDOWN_OPS && r->step==(op<=DOWN_OPS?12u:13u));
    assert(r->active==(op<=RECLAIM_AT?POSTED:0) && r->active+r->unmaps==POSTED);
    assert(r->ring_frees==4 && r->detach_started==(op>DOWN_OPS));
    if(k==interrupt_at) { interrupted=true;return false; }
    uint8_t *p=(off<8192?banks[1]:fixed_regs)+off;
    if(off>=0x200 && off<0x380) {
        assert(n==4);
        p=(uint8_t *)bus->regs+off;
        if(op>=53 && op<=68) {
            unsigned i=(op-53)/4,phase=(op-53)%4;
            assert(off==0x200+i*64+(phase%2)*16 && write==!(phase%2));
            if(write) {
                assert(*value==(phase?0u:2u));
                if(phase && !(i==3 && fault==TX_STUCK))rx_session->regs[off/4+4]&=0xffff;
            }
        } else {
            assert(op==69 || op==70 || op==RECLAIM_AT);
            assert(write==(op==69) && off==(write?0x220u:0x230u));
            if(write)assert(!*value);
        }
    } else {
        assert((op<53 || op>70) && op!=RECLAIM_AT);
        p=indirect(p,off,n,write,*value);
    }
    if(write)memcpy(p,value,n);
    else memcpy(value,p,n);
    if(op>DOWN_OPS) {
        const struct request *last=script+length-3+op-DOWN_OPS-1;
        assert(!write && last->phase==13 && !last->pci && last->off==off && last->width==n);
    }
    const uint32_t event[]={r->step,off,n,write,*value,r->active,r->ring_frees,elapsed};
    sha256_append(&teardown,(const uint8_t *)event,sizeof event);
    if((fault==DOWN_ROUTE && op==RECLAIM_AT) || (fault==DETACH_ROUTE && op==TEARDOWN_OPS))
        fixture_lose_route();
    return true;
}

static bool startup_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value) {
    assert(cursor==CLOCK_EVENTS-3 && selectors==SELECTORS && query_complete(&probes));
    assert(result->attached && result->queried && pro112_rx_revision(&result->rev));
    if(result->step==12 || result->step==13)return teardown_access(pci,off,n,write,value);
    assert(!result->refused && !result->published && !rx_session->attempted);
    /* Check the suffix separately so the wlc_up receipt stays exact. */
    if(result->step==10) {
        assert(fault>=FINAL_GATE && requests==30226 && radio_reads<2 && !stopped);
        assert(window==0x18001000 && wrapper_window==0x18101000);
        assert(!pci && !write && n==4 && off==0x120 && result->up && result->held==1);
        assert(rx_session->startup==(radio_reads?PRO112_POWER:PRO112_UP_RETURN));
        assert(result->powered==(radio_reads==1));
        memcpy(value,banks[1]+off,n);
        assert(*value==0x40020403);
        if(++radio_reads==1) {
            if(fault==DENY_RADIO)return false;
            if(fault==RADIO_CLOCK)rx_session->regs[0x1e0/4]=0;
        } else {
            if(fault==DENY_CHANNEL)return false;
            if(fault==CHANNEL_ROUTE)fixture_lose_route();
            if(fault==CHANNEL_MAC)rx_session->regs[MAC_CTL]^=1u<<26;
        }
        return true;
    }
    assert(result->step<=9 && ++requests<=30226 && !interrupted && !stopped);
    unsigned core=(window-0x18000000)/4096;
    bool queue=!pci && core==1 && off>=0x200 && off<0x380;
    if(result->held) {
        assert(fault>=FINISH_UP && core==1 && result->active==POSTED);
        if(pci || queue)return false;
    }
    if((pci || queue) && ++critical==interrupt_at && fault<DMA_BATCH) {
        interrupted=true;
        return false;
    }
    if(pci) {
        assert(n==4 && off<=252);
        startup_pci(off,write,value);
    } else {
        assert(off<32768 && (n==2 || n==4) && core<4 && wrapper_window==window+0x100000);
        uint8_t *p=(off<8192?banks[core]:fixed_regs)+off;
        if(result->held) {
            p=indirect(p,off,n,write,*value);
            /* The vendor supplied different words at this exact access.
             * Preserve each complete transcript. No later reply may
             * depend on the varying word before it is overwritten. */
            if(requests==21230) {
                assert(off==0x3fe && n==2 && write && p==(uint8_t *)&indexed[0][0x11]);
                if(fault==DENY_PHY)return false;
                phy_pending=true;
            } else if(phy_pending && p==(uint8_t *)&indexed[0][0x11]) {
                assert(write && requests==21501);
                phy_pending=false;
            }
        }
        if(!write) {
            memcpy(value,p,n);
            if(result->held && off==0x3664) {
                /* Modeled PLL words from the prior ChipCommon policy.
                 * Unknown inputs must stop before returning data. */
                uint32_t selector;
                memcpy(&selector,fixed_regs+0x3660,4);
                assert(n==4 && pll_reads<2 && selector==2+pll_reads);
                if(fault==MISSING_PLL)return false;
                *value=pll_reads++?0x100e:0xc31;
            }
            if(core==1 && off==0x1e0) {
                clock_reads++;
                if(ready && (*value&2))*value|=0x20000;
            }
        } else if(!queue || off!=0x224) {
            if(result->held && off==0x1e0) {
                assert(result->init_returned && *value==0x20000);
                /* Release the request bit. The owner status bit is a
                 * separate device input, never echoed from STA. */
                ((volatile uint32_t *)bus->regs)[off/4]&=~2u;
            }
            memcpy(p,value,n);
        }
    }
    /* Pin order, widths, both selectors, replies, writes and map timing
     * without emitting firmware, calibration or packet contents. */
    const uint32_t event[]={result->step,window,wrapper_window,pci,off,n,write,*value,
                            result->active,elapsed};
    sha256_append(&transcript,(const uint8_t *)event,sizeof event);
    if(queue) {
        unsigned long base=bus->physical;
        const unsigned long bases[]={base+0x19000,base+0x14000,base+0x28000,base+0x38000,base+0x48000};
        assert(n==4 && queue_ops<START_OPS && result->step==(queue_ops<RESET_OPS?8u:9u));
        struct query_op op=startup_queue_op(queue_ops++,bases);
        assert(off==op.off && write==op.write && *value==op.value);
        if(write) {
            if(off==0x224) { first_producer(*value);return true; }
            assert(!result->active && (off&0x1f)!=4);
            volatile uint32_t *d=(void *)bus->regs;
            d[off/4]=*value;
            if((off&0x1f)==12 && fault!=NO_IDLE) {
                unsigned index=d[off/4-1]&0xffff;
                d[off/4-2]=index;
                d[off/4+1]=0x20000000|index;
            }
        }
    }
    return true;
}

/* Keep the historical trace exact for the producer-only tests. The
 * extended fixture changes one artificial PHY reply before attachment.
 * The archived XOR pattern at +0x00b selects seven register groups and
 * is unsuitable for running the subsequent PHY initialization. */
static void model_phy(void) {
    unsigned found=0;
    for(unsigned i=1;i<length;i++) {
        const struct request *a=script+i-1;
        struct request *r=script+i;
        if(a->pci || a->off!=0x3fc || !a->write || a->value!=0xb || a->width!=2)continue;
        assert(r->core==0x18001000 && r->off==0x3fe && !r->write && r->width==2);
        assert(!found++ && r->value==0x123f);
        r->value=0x123b;
    }
    assert(found==1);
}

static void vendor_progress(unsigned id,const char *name) {
    fixture_progress(id,name);
    if(id==278) { /* wl_init has checked the return from wlc_init. */
        assert(result->init_returned && !init_end && rx_session->startup==PRO112_INIT_RETURN);
        init_end=requests;
    }
    if(id==12 || id==13) {
        assert(fault>=DMA_BATCH && result->fenced && result->filter_restored && rx_session->retired);
        assert(shutdown_ops==(id==12?0:DOWN_OPS) && result->active==(id==12?POSTED:0));
        if(id==13)assert(result->down_returned && !result->down_pending && !packets);
        fixture_visit(id);
    }
    if(id==10) {
        assert(result->up && result->up_returned && rx_session->startup==PRO112_UP_RETURN);
        if(fault>=FINAL_GATE)return;
        stopped=true;
        __builtin_longjmp(escape,1); /* No radio ioctl, DMA or detach. */
    }
}

static bool (*platform_watch)(int (*)(void *),void *,int *,struct sta_result *);
static bool return_watch(int (*fn)(void *),void *ctx,int *rc,struct sta_result *r) {
    bool ok=platform_watch(fn,ctx,rc,r);
    assert(ok && !*rc && r->init_returned && !r->up_returned && init_end==30163);
    if(fault==UP_CLOCK)rx_session->regs[0x1e0/4]=0;
    if(fault==UP_ROUTE)fixture_lose_route();
    if(fault==UP_SWAP) {
        uint32_t *ring=(void *)(bus->pool+(r->initial_base-bus->physical));
        unsigned tmp=ring[2];ring[2]=ring[6];ring[6]=tmp;
    }
    return true;
}

static void print_digest(struct sha256_state *state) {
    uint8_t digest[32];
    sha256_finish(state,digest);
    for(unsigned i=0;i<sizeof digest;i++)printf("%02x",digest[i]);
    puts("");
}

static bool vendor_finish(struct pro112_rx *owner,struct sta_result *r,bool ok) {
    assert(requests==30226 && init_end==30163 && critical==80 && queue_ops==START_OPS);
    assert(!phy_pending && radio_reads==2 && listening && r->up && r->held==1 && r->rx_gate==4);
    assert(r->published && r->mastered && r->rx_tail==0x101a000 && r->map_count==POSTED);
    assert(!r->tx_maps && !r->refilled && !r->timed_out && r->ring_count==10);
    bool empty=fault==DMA_EMPTY || fault==RX_LATE_ONLY;
    bool clean=(fault==DMA_BATCH || empty || fault==RX_LATE || fault==RX_FULL) && !interrupt_at;
    assert(ok==(clean && !empty) && owner->detached==clean && interrupted==!!interrupt_at);
    if(fault==DMA_EXPIRE || fault==RX_STUCK || fault==RX_PAST || fault>=RX_MISSING) {
        assert(!shutdown_ops && !r->fenced && r->stopped==(fault==RX_PAST || fault>=RX_MISSING) && !owner->retired);
        assert(!r->down_returned && !r->detach_started && !r->unmaps && r->active==POSTED);
    } else {
        assert(r->fenced && r->stopped && r->filter_restored && owner->retired);
        assert(r->completed==(empty?0u:8u) && r->checked_frames==r->completed && r->received==!empty);
        unsigned late=fault==RX_FULL?248:fault==RX_LATE || fault==RX_LATE_ONLY;
        assert(r->stopped_reader==0x9000+(r->completed+late)*16);
        assert(owner->changes.verified && owner->changes.late==late && owner->changes.sampled==r->completed);
    }
    if(clean) {
        assert(shutdown_ops==TEARDOWN_OPS && r->reset_calls==2 && r->init_calls==1);
        assert(!r->refused && r->down_returned && r->detach_returned && !r->pending && !r->down_pending);
        assert(r->unmaps==POSTED && !r->active && r->ring_frees==10 && !r->allocated && !r->packets && !r->timers);
    } else {
        if(interrupt_at)assert(shutdown_ops==interrupt_at && r->refused==BAD_REG);
        else assert(r->refused==BAD_QUEUE);
        if(fault==TX_STUCK)assert(shutdown_ops==RECLAIM_AT+1000);
        if(fault==DOWN_ROUTE)assert(shutdown_ops==RECLAIM_AT);
        if(fault==DETACH_ROUTE)assert(shutdown_ops==TEARDOWN_OPS);
        bool reclaimed=fault!=TX_STUCK && shutdown_ops>RECLAIM_AT;
        assert(!r->detach_returned && r->detach_started==(reclaimed && shutdown_ops>DOWN_OPS));
        assert(r->active==(reclaimed?0:POSTED) && r->active+r->unmaps==POSTED && r->ring_frees==4);
    }
    print_digest(&transcript);
    if(clean)print_digest(&teardown);
    return fault!=DOWN_ROUTE && fault!=DETACH_ROUTE;
}

bool vendor_start(struct sta_bus *ops,struct sta_result *r) {
    assert(scanf("%u%u%u",&ready,&fault,&interrupt_at)==3);
    /* Relocate the OSL pool only in producer-only runs. No additional
     * mapping or DMA permission is given for these counterfactuals. */
    static const unsigned pools[]={0x41000000,0x81000000,0xc1000000,0xffef0000};
    if(fault>RX_PAST && fault<RX_LATE) {
        unsigned i=fault-RX_PAST-1;
        assert(i<sizeof pools/sizeof pools[0] && ready==1 && !interrupt_at);
        ops->physical=pools[i];
        fault=NORMAL;
    }
    assert(ready<=1 && fault<=RX_STALE_SAME);
    if(fault==DMA_BATCH)assert(interrupt_at<=TEARDOWN_OPS);
    else assert(interrupt_at<=80 && !(fault && interrupt_at));
    fixture_trace_init("recorded");
    assert(length==CLOCK_EVENTS && !cut);
    if(fault>=FINISH_UP) {
        assert(ready);
        model_phy();
        ops->progress=vendor_progress;
        platform_watch=ops->watch;
        ops->watch=return_watch;
    }
    ((volatile uint32_t *)ops->regs)[0x1e0/4]=ready && fault!=OWNER_NOT_READY?0x20002:2;
    if(fault>=DMA_BATCH) {
        if(fault==DMA_EMPTY)fixture_stage="empty";
        if(fault==DMA_EXPIRE)fixture_stage="expire";
        if(fault==RX_STUCK)fixture_stage="rx-stuck";
        if(fault==RX_PAST)fixture_stage="rx-past";
        static const char *const observation[]={"rx-late","rx-full","rx-late-only","rx-missing",
            "rx-header-only","rx-stray","rx-ninth","rx-late-missing","rx-descriptor","rx-overrun",
            "rx-wrong-half","rx-wrong-page","rx-wrong-late","rx-exchange",
            "rx-stale-first","rx-stale-mixed","rx-stale-late","rx-stale-full","rx-stale-same"};
        _Static_assert(sizeof observation/sizeof *observation==RX_STALE_SAME-RX_LATE+1,"observation cases");
        if(fault>=RX_LATE)fixture_stage=observation[fault-RX_LATE];
        batch_delay=ops->delay;
        batch_listen=ops->before_listen;
        sha256_start(&teardown);
    }
    ops->now=vendor_now;
    ops->delay=vendor_delay;
    ops->before_listen=vendor_listen;
    /* Separate owner model input. Do not copy the vendor shadow. */
    if(fault>=FINAL_GATE)((volatile uint32_t *)ops->regs)[MAC_CTL]=0x40020403;
    sha256_start(&transcript);
    bool ok=sta_prepare(ops,r);
    if(fault>=DMA_BATCH)return vendor_finish(ops->batch->ctx,r,ok);
    assert(!ok && !r->unmaps && !r->tx_maps);
    if(fault<FINAL_GATE)assert(!r->powered && !radio_reads);
    assert(r->ring_count==10 && r->ring_frees==4 && cursor==length-3);
    if(interrupt_at) {
        assert(interrupted && critical==interrupt_at && !stopped && !r->held);
        assert(r->refused==BAD_CFG || r->refused==BAD_REG);
        return true;
    }
    assert(queue_ops==START_OPS && !r->published && !r->attempted);
    assert(critical==80 && r->activation && r->bands==2 && r->channels==20);
    assert(!r->mpc_error && !r->tune_error && r->init_calls==1 && r->reset_calls==1);
    assert(r->active==POSTED && r->held==(fault!=LOST_ROUTE));
    assert(!phy_pending);
    if(fault==DENY_PHY) {
        assert(requests==21230 && r->refused==BAD_REG && r->detail==0x3fe && !r->init_returned);
        return true;
    }
    if(fault==MISSING_PLL) {
        assert(requests==13306 && r->refused==BAD_REG && r->detail==0x3664 && !r->init_returned);
        return true;
    }
    if(fault>=FINAL_GATE) {
        const struct pro112_rx *owner=ops->batch->ctx;
        bool power_failed=fault==DENY_RADIO || fault==RADIO_CLOCK;
        bool channel_failed=fault>=DENY_CHANNEL && fault<=CHANNEL_MAC;
        assert(init_end==30163 && requests==30226 && pll_reads==2 && r->up && r->up_returned);
        assert(radio_reads==(power_failed?1u:2u) && r->powered==!power_failed);
        assert(r->requested_channel==161 && r->verified==POSTED && !owner->attempted);
        assert(listening==(!power_failed && !channel_failed));
        if(listening) {
            assert(!r->radio_error && !r->radio && !r->channel_error && !r->scan_channel);
            assert(r->channel==161 && r->target_channel==161 && r->step==21);
        }
        assert(stopped==(fault==FINAL_GATE) && r->rx_gate==(stopped?4u:listening?3u:0u));
        assert(owner->startup==(stopped?PRO112_RECEIVE:listening?PRO112_CHANNEL:
                               power_failed?PRO112_UP_RETURN:PRO112_POWER));
        if(stopped)assert(!r->refused && r->filter_restored);
        else if(fault==DENY_RADIO || fault==DENY_CHANNEL)assert(r->refused==BAD_REG && r->detail==0x120);
        else assert(r->refused==BAD_QUEUE);
    } else if(fault<FINISH_UP || fault==OWNER_NOT_READY) {
        assert(requests==(ready?13287:17287) && clock_reads==(ready?4:4004));
        assert(r->step==9 && !r->init_returned && !r->up_returned && !r->up);
        if(fault==NORMAL && ready)assert(stopped && !r->refused);
        else assert(r->refused==BAD_QUEUE);
    } else {
        bool init_failed=fault==INIT_CLOCK || fault==INIT_TX;
        assert(pll_reads==2 && r->init_returned && !r->up_error && r->verified==POSTED);
        assert(requests==(init_failed?30163:30226) && r->up_returned==!init_failed);
        const struct pro112_rx *owner=ops->batch->ctx;
        assert(owner->startup==(init_failed?PRO112_HELD:fault==FINISH_UP?PRO112_UP_RETURN:PRO112_INIT_RETURN));
        assert(init_end==(init_failed?0u:30163u));
        if(fault==FINISH_UP)assert(stopped && r->up && r->step==10 && !r->refused);
        else assert(!stopped && !r->up && r->refused==BAD_QUEUE);
    }
    print_digest(&transcript);
    return fault!=LOST_ROUTE && fault!=UP_ROUTE && fault!=CHANNEL_ROUTE;
}
