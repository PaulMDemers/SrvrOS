/* Private host only. The standalone inventory confirms +88 and +d4
 * on both boot paths. Keep these explicit inputs out of native policy. */
/* One Ubuntu D11 sample confirmed the PHY and both radio words.
 * Keep this host replay separate from native revision approval. */
enum { PRO_PHY_VERSION=0xcb01, PRO_RADIO_REV=4, PRO_RADIO_ID=0x2069 };
struct phy_input { uint16_t version,radio_revision; };
static const struct phy_input *phy_test;
struct access_trial {
    unsigned sprom,d4,current_d4,reads88,reads_d4,requests_d4,denied_cfg,unchanged;
    unsigned prefix,reads,writes,reset_reads,cfg_reads,cfg_writes;
    bool scripted,known,trace;
};
static struct access_trial *access_test;

/* Only the driver-facing replies change. Admission still checks the
 * original PCI and R11 fixtures, never these experimental values. */
struct board_trial {
    uint32_t subsystem;
    uint16_t product,vendor,revision;
    uint16_t image[WORDS];
    unsigned words,pci_reads;
};
static struct board_trial *board_test;

static bool scripted(void) { return access_test && access_test->scripted; }

/* Stream request metadata only. Read values never leave the fixture. */
static void trace_access(uintptr_t p,unsigned n,bool write) {
    assert(p>=(uintptr_t)regs && p-(uintptr_t)regs<sizeof regs);
    unsigned off=p-(uintptr_t)regs;
    printf("%x %x %c%u %x %x\n",cfg[32],cfg[28],write?'W':'R',n,off,write?offered:0);
}

static unsigned policy_read(unsigned off) {
    struct access_trial *a=access_test;
    assert(!missing && cfg[1]==baseline[1]);
    a->cfg_reads++;
    if(board_test && off==0x2c) {
        assert(a->scripted && result->step==2 && a->cfg_reads==25);
        assert(board_test->words==WORDS && shadow_reads==WORDS && !board_test->pci_reads);
        assert(cfg[off/4]==baseline[off/4]);
        board_test->pci_reads++;
        return board_test->subsystem;
    }
    if(off==0x88) {
        assert(!a->reads88);
        a->reads88++;
        return a->sprom;
    }
    if(off==0xd4) {
        assert(a->reads_d4<3 && a->requests_d4==(a->reads_d4==2));
        a->reads_d4++;
        return a->d4;
    }
    for(unsigned i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++)
        if(pro112_endpoint[i].offset==off)return cfg[off/4];
    assert(false);
}

/* Like the Air equality shortcut, this issues no store. Restrict it to
 * this one request between the second and third reads of an explicit
 * fixture value. A missing input or different value is still refused. */
static bool policy_d4(unsigned value) {
    struct access_trial *a=access_test;
    assert(!missing && cfg[1]==baseline[1] && !bus->master && !result->active);
    assert(a->reads_d4==2 && !a->requests_d4 && value==(a->d4 & ~0x6000u));
    a->requests_d4++;
    if(a->scripted && a->known && a->d4!=UINT32_MAX &&
       a->current_d4==a->d4 && value==a->current_d4) {
        a->unchanged++;
        return true;
    }
    a->denied_cfg++;
    return false;
}

/* Only consume exact requests on the ordinary host array. The reply is
 * independent of the last store, including the high/low reset sequence.
 * Do not learn a permission from a previously denied request. */
struct policy_op { unsigned off,value; bool write; };
#define PR(o,v) {o,v,false}
#define PW(o,v) {o,v,true}
static const struct policy_op prefix_ops[]={
    PW(0x58,0),PW(0x5c,0),PR(0x600,0),PW(0x600,0x200),PR(0x608,0),PR(0x1e0,0),
    PR(0x3660,0),PW(0x3660,2),PR(0x3660,0),
    PR(0x3664,0),PW(0x3664,0xc31),PR(0x3664,0),
    PR(0x3660,0),PW(0x3660,3),PR(0x3660,0),
    PR(0x3664,0),PW(0x3664,0x100e),PR(0x3664,0),
    PR(0x3600,0),PW(0x3600,0x400),PR(0x3600,0),
    PW(0x620,6),PW(0x628,0x200001),PW(0x660,6),PW(0x664,0x09048562),
    PW(0x660,14),PW(0x664,0x09048562),
    PR(0x3600,0),PW(0x3600,0x400),PR(0x3600,0),
    PR(0x61c,0),PW(0x61c,0x1ff),PW(0x61c,0x1ff),
    PR(0x21e0,0),PR(0x21e0,0),PW(0x21e0,0x10),PR(0x21e0,0),
    /* D11 primary and wrapper selected from this point. */
    PR(0x3088,0),PW(0x3088,0xa005a),PR(0x3088,0),
    PR(0x3008,0),PR(0x3008,0),PW(0x3008,4),PR(0x3008,0),
    PR(0x1160,0),PW(0x1160,0x02848180),PR(0x1160,0),
    PR(0x1164,0),PW(0x1164,3),PR(0x1164,0),
    PR(0x1408,0),PR(0x1804,0),PW(0x1408,7),PR(0x1408,7),PR(0x1804,0),
    PW(0x1800,1),PR(0x1800,1),PR(0x1804,0),PW(0x1800,0),PR(0x1804,0),PR(0x1800,0),
    PW(0x1408,5),PR(0x1408,5),PW(0x120,CONTROL),
    PR(0x1e0,0),PW(0x1e0,2),PR(0x1e0,0x20002)
};
#undef PW
#undef PR
enum { PREFIX_OPS=sizeof prefix_ops/sizeof *prefix_ops };

/* Host replies only. The fixed and banked views may share state.
 * Even an unchanged request must be observed and checked in each model. */
enum pmu_view { PMU_OFF, PMU_SPLIT, PMU_FROZEN, PMU_SHARED, PMU_CLEAR_UPDATE };
static enum pmu_view pmu_view;
static uint32_t pmu_value;
static unsigned pmu_events;
static bool warm_status,have_ht;
static uint32_t cc_clock;

#include "test_pro112_resources.h"
/* Seven bits in issue order. The control read at 344 is never dropped. */
static struct pmu_effects effects;
static bool loss_trial;
static unsigned loss_mask,loss_seen;
static unsigned loss_bit(unsigned request) {
    if(request>=338 && request<=343)return 1u<<(request-338);
    return request==345?64u:0u;
}

/* With ChipCommon HAVEHT already set, the hosted trace omits the
 * first PLL access group. Do not skip any of its operations piecemeal. */
enum { PLL_FIRST=6, RESOURCE_SELECT=21 };
static bool skip_pll(unsigned i) {
    return have_ht && i>=PLL_FIRST && i<RESOURCE_SELECT;
}
static unsigned omitted_pll_ops(void) {
    return have_ht?RESOURCE_SELECT-PLL_FIRST:0;
}

static void pmu_step(unsigned index,struct policy_op *op) {
    static const unsigned order[]={2,3,18,19,20,27,28,29};
    unsigned pos=pmu_events+(have_ht && pmu_events>=2?3:0);
    assert(pos<8 && order[pos]==index);
    bool fixed=op->off==0x3600;
    assert(fixed==(pmu_events>=2));
    if(pmu_events==2 && pmu_view==PMU_SPLIT)pmu_value=0;
    op->value=pmu_value;
    if(op->write) {
        op->value|=fixed?0x400u:0x200u;
        bool dropped=fixed && loss_trial && (loss_mask&64);
        if(!dropped && (pmu_view==PMU_SHARED || pmu_view==PMU_CLEAR_UPDATE)) {
            pmu_value=op->value;
            if(fixed && pmu_view==PMU_CLEAR_UPDATE)pmu_value&=~0x400u;
        }
    }
    pmu_events++;
}

static bool policy_prefix(uintptr_t p,unsigned n,bool write) {
    if(have_ht && access_test->prefix==PLL_FIRST)access_test->prefix=RESOURCE_SELECT;
    unsigned i=access_test->prefix++;
    assert(i<PREFIX_OPS && n==4);
    /* The first +d4 read affects this wrapper store before the driver
     * asks to clear OBFF. Toggle only LTR (bit 10) in the paired test. */
    struct policy_op expected=prefix_ops[i];
    if(expected.write && expected.off==0x1160) {
        assert(access_test->reads_d4==1 && !access_test->requests_d4);
        if(access_test->d4&0x400)expected.value=0x02838280;
    }
    unsigned bank=i<37?0:4096; /* first D11 event is the +3088 read */
    assert(cfg[32]==CC+bank && cfg[28]==WRAP+bank);
    assert(p==(uintptr_t)regs+expected.off && write==expected.write);
    if(pmu_view && (expected.off==0x600 || expected.off==0x3600))pmu_step(i,&expected);
    if(warm_status && i==4) {
        assert(pmu_events==2 && expected.off==0x608 && !write);
        expected.value=0x2e;
    }
    if(have_ht && i==5) {
        assert(expected.off==0x1e0 && !write);
        expected.value=cc_clock;
    }
    if(write)assert(offered==expected.value);
    else memcpy(regs+expected.off,&expected.value,4);
    return true;
}

/* Called only at validated steps in the pattern, reset, PHY and OTP
 * scripts. Keep the original deny path unchanged for all other cases. */
static bool policy_reply(unsigned off,unsigned n,bool write,unsigned reply) {
    if(!scripted())return false;
    assert(n==2 || n==4);
    if(write)access_test->writes++;
    else {
        memcpy(regs+off,&reply,n);
        access_test->reads++;
    }
    return true;
}
