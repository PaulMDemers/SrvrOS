/* Optional private Linux process. Run the pinned STA implementation only
 * through its first producer request. The PCI image, register banks, clock
 * and DMA addresses below are entirely local. No payload leaves the model. */
#include <srvros/sha256.h>
#ifdef NDEBUG
#error Vendor startup requires assertions
#endif

enum { NORMAL, NO_IDLE, BAD_DESCRIPTOR, LOST_ROUTE };
static struct sha256_state transcript;
static uint8_t banks[4][8192],fixed_regs[32768];
static unsigned ready,fault,interrupt_at,critical,requests,clock_reads,elapsed,queue_ops;
static bool stopped,interrupted;

static uint64_t vendor_now(void) { return elapsed; }
static bool vendor_delay(uint64_t us) {
    if(us>3000000-elapsed)return false;
    elapsed+=us;
    return true;
}
static bool deny_listen(void) { assert(0); }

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
 * and packet ownership checks. Never let the object finish wlc_up, enter
 * receive service or tear down an interrupted instance. */
static _Noreturn void first_producer(unsigned tail) {
    volatile uint32_t *d=(void *)bus->regs;
    unsigned low=d[0x228/4],index=d[0x224/4];
    assert(starting && result->step==9 && result->active==POSTED && !result->held);
    assert(result->rx_maps==POSTED && result->map_count==POSTED && !result->tx_maps);
    assert(low==0x1019000 && tail==low+4096 && d[0x220/4]==0x036c0851);
    assert(ring_inventory() && result->ring_live==6 && result->ring_prior==4);
    unsigned bases[4],room=0;
    for(unsigned i=0;i<4;i++) {
        volatile uint32_t *tx=d+0x200/4+16*i;
        assert(tx[0]==0x03780841 && idle_at(tx,0)==(fault!=NO_IDLE));
        bases[i]=tx[2];
    }
    assert(idle_at(d+0x220/4,0)==(fault!=NO_IDLE));
    uint32_t *ring=(void *)(bus->pool+(low-bus->physical));
    for(unsigned i=0;i<POSTED;i++) {
        const uint32_t *p=ring+4*i;
        assert(!p[0] && p[1]==2048 && p[3]==0x80000000);
        assert(inside(p[2],bus->physical,bus->capacity,2048));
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
    stopped=true;
    bus->watch_stop();
    __builtin_longjmp(escape,1);
}

static bool startup_access(bool pci,uintptr_t off,unsigned n,bool write,unsigned *value) {
    assert(cursor==CLOCK_EVENTS-3 && selectors==SELECTORS && query_complete(&probes));
    assert(result->attached && result->queried && pro112_rx_revision(&result->rev));
    assert(!result->refused && !result->published && !rx_session->attempted);
    assert(result->step<=9 && ++requests<=17287 && !interrupted && !stopped);
    unsigned core=(window-0x18000000)/4096;
    bool queue=!pci && core==1 && off>=0x200 && off<0x380;
    if((pci || queue) && ++critical==interrupt_at) {
        interrupted=true;
        return false;
    }
    if(pci) {
        assert(n==4 && off<=252);
        startup_pci(off,write,value);
    } else {
        assert(off<32768 && (n==2 || n==4) && core<4 && wrapper_window==window+0x100000);
        uint8_t *p=(off<8192?banks[core]:fixed_regs)+off;
        if(!write) {
            memcpy(value,p,n);
            if(core==1 && off==0x1e0) {
                clock_reads++;
                if(ready && (*value&2))*value|=0x20000;
            }
        } else if(!queue || off!=0x224)memcpy(p,value,n);
    }
    /* Pin order, widths, both selectors, replies, writes and map timing
     * without emitting firmware, calibration or packet contents. */
    const uint32_t event[]={result->step,window,wrapper_window,pci,off,n,write,*value,
                            result->active,elapsed};
    sha256_append(&transcript,(const uint8_t *)event,sizeof event);
    if(queue) {
        const unsigned long bases[]={0x1019000,0x1014000,0x1028000,0x1038000,0x1048000};
        assert(n==4 && queue_ops<START_OPS && result->step==(queue_ops<RESET_OPS?8u:9u));
        struct query_op op=startup_queue_op(queue_ops++,bases);
        assert(off==op.off && write==op.write && *value==op.value);
        if(write) {
            if(off==0x224)first_producer(*value);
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

bool vendor_start(struct sta_bus *ops,struct sta_result *r) {
    assert(scanf("%u%u%u",&ready,&fault,&interrupt_at)==3);
    assert(ready<=1 && fault<=LOST_ROUTE && interrupt_at<=80 && !(fault && interrupt_at));
    fixture_trace_init("recorded");
    assert(length==CLOCK_EVENTS && !cut);
    ops->now=vendor_now;
    ops->delay=vendor_delay;
    ops->before_listen=deny_listen;
    sha256_start(&transcript);
    assert(!sta_prepare(ops,r) && !r->up && !r->unmaps && !r->tx_maps);
    assert(r->ring_count==10 && r->ring_frees==4 && cursor==length-3);
    if(interrupt_at) {
        assert(interrupted && critical==interrupt_at && !stopped && !r->held);
        assert(r->refused==BAD_CFG || r->refused==BAD_REG);
        return true;
    }
    assert(queue_ops==START_OPS);
    assert(requests==(ready?13287:17287) && critical==80 && clock_reads==(ready?4:4004));
    assert(r->activation && r->bands==2 && r->channels==20 && !r->mpc_error && !r->tune_error);
    assert(r->step==9 && r->init_calls==1 && r->reset_calls==1 && r->active==POSTED);
    if(fault==LOST_ROUTE)assert(!stopped && r->refused==BAD_QUEUE && !r->held);
    else assert(stopped);
    uint8_t digest[32];
    sha256_finish(&transcript,digest);
    for(unsigned i=0;i<sizeof digest;i++)printf("%02x",digest[i]);
    puts("");
    return fault!=LOST_ROUTE;
}
