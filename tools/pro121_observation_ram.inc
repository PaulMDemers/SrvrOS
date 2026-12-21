/* Host and VM only. Input is the EFI fixture plus a separately generated display
 * view. No frame allocator, framebuffer data, submission or mapping writer. */
#include "../kernel/diagnostics/pro121_efi_fixture.h"
#include "../kernel/src/drivers/pro121_fences.h"

enum observation_fault {
    REMOTE_RING=23, REMOTE_NVS, LAST_FLAG, FIRST_RING, LAST_RING,
    LATE_CHANGE, SHORT_READ, PSR_CHANGE, PCI_CHANGE, CPU_CHANGE, LOST_FENCE,
    BAD_GUARD, EFI_DIFFERENCE, REQUESTER_DRIFT, PENDING, CACHE_DRIFT, CPU_ALIAS
};
#if defined(PRO121_STREAMLINED) && !defined(PRO121_STREAM_VM)
#define PRO121_CONSOLIDATION_TEST
enum { DRIFT_WALK=40, TORN_WALK=46, LAST_WALK_FAULT=51 };
static unsigned injected;
#endif
struct ram_view {
    struct intel_backing_endpoint endpoint;
    unsigned page,opened,closed,walks,checkpoints;
    uint32_t requester[11];
    uint64_t time;
    bool scanning;
};
static bool ram_endpoint(void *ctx,struct intel_backing_endpoint *out) {
    struct ram_view *v=ctx;
    *out=v->endpoint;
    if(fault_case==PCI_CHANGE && v->walks==5)out->config[3]^=0x100000;
    return true;
}
static bool ram_open(void *ctx,uint32_t page) {
    struct ram_view *v=ctx;
    assert(!v->page && page && !(page&4095));
    v->page=page;
    v->opened++;
    if(v->scanning && page==0x800000)v->walks++;
    return true;
}
static bool ram_close(void *ctx) {
    struct ram_view *v=ctx;
    assert(v->page);
    v->page=0;
    v->closed++;
    return true;
}
static uint64_t ram_clock(void *ctx) {
    struct ram_view *v=ctx;
    return ++v->time;
}
static bool ram_read(void *ctx,uint32_t off,uint32_t *out) {
    struct ram_view *v=ctx;
    assert(v->page==(off&~4095u) && !(off&3));
    if(off>=0x800000) {
        unsigned i=(off-0x800000)/8;
        assert(i<P121_MAX_TABLE);
        uint64_t pte=0x90001001ull+4096ull*(i<16383?i:0);
#ifdef PRO121_CONSOLIDATION_TEST
        /* One remote entry changes only during this walk. The torn case
         * changes only the second high dword of the high-low-high read. */
        if(v->walks && i==700000) {
            if(fault_case==DRIFT_WALK+v->walks-1 && !(off&4)) {
                pte^=2;
                injected++;
            }
            if(fault_case==TORN_WALK+v->walks-1 && (off&4) && ++injected==2)
                pte^=1ull<<32;
        }
#endif
        if(v->walks==6) {
            if(fault_case==REMOTE_RING && i==8192)pte=0x90001001ull+4096ull*P121_RING_FIRST;
            if(fault_case==REMOTE_NVS && i==8192)pte=0x201001;
            if(fault_case==LAST_FLAG && i==P121_MAX_TABLE-1)pte^=2;
            if(fault_case==FIRST_RING && i==P121_RING_FIRST)pte^=4096;
            if(fault_case==LAST_RING && i==P121_RING_END-1)pte^=4096;
            if(fault_case==SHORT_READ && i==P121_MAX_TABLE-1)return false;
        }
        if(fault_case==LATE_CHANGE && v->walks==4 && i==P121_APERTURE+10)pte^=2;
        /* Stable for all six display walks, different from the EFI view. */
        if(fault_case==EFI_DIFFERENCE && i==5000)pte^=2;
        *out=(uint32_t)(pte>>((off&4)?32:0));
        return true;
    }
    switch(off) {
    case 0x45400:case 0x45404:case 0x45408:case 0x4540c:*out=0xc0000000;break;
    case 0x100000:*out=1;break;
    case 0x100004:*out=0x021ff04f;break;
    case 0x1082c0:*out=0x93f00001;break;
    case 0x6f800:*out=0x100001;break;
    case 0x6f840:*out=fault_case==PSR_CHANGE && v->walks==5?0:0x4000000;break;
    case 0x6001c:case 0x70180:case 0x70188:return model_words(off,1,out);
    default:*out=0;break;
    }
    return true;
}
#include "../kernel/src/drivers/pro121_stream.h"
/* Simulated platform facts. Require four matching PCI snapshots around
 * the two watched checkpoints, independently of the backing endpoint. */
static bool ram_requester(struct ram_view *v) {
    uint32_t pci[]={0x162b8086,0x100007,0x03000009,0x013f106b,0x90,
                    0xd005,0x2a401,0x03060013,0,0x400000,0x8000};
    if(fault_case==REQUESTER_DRIFT && v->checkpoints==5)pci[9]+=4096;
    if(fault_case==PENDING)pci[8]=256;
    if(pci[8] || pci[9]!=0x400000 || pci[10]!=0x8000)return false;
    if(v->checkpoints==3)memcpy(v->requester,pci,sizeof(pci));
    return !memcmp(v->requester,pci,sizeof(pci));
}
static bool ram_guard(struct ram_view *v) {
    uint32_t cpu,smi;
    if(!model_cpu(&cpu,&smi))return false;
    ++v->checkpoints;
    if(fault_case==CPU_CHANGE && v->checkpoints==6)smi++;
    bool fenced=!(fault_case==LOST_FENCE && v->checkpoints==6);
    bool cache_stable=!(fault_case==CACHE_DRIFT && v->checkpoints==4);
    bool unmapped=!(fault_case==CPU_ALIAS && v->checkpoints==2);
    return fenced && cache_stable && unmapped && cpu==0 && smi==5 &&
        !v->page && v->opened==v->closed && p121_ring_held() &&
        (v->checkpoints<3 || ram_requester(v));
}
static bool ram_observation(void) {
    static struct pro121_backing b;
    static struct pro121_scan scratch;
    static uint64_t table[P121_MAX_TABLE];
    struct pro121_efi_expected x={.nonce=1,.exited=2,.page=0x200000,.smi=5,.synthetic=true};
    struct intel_capture_result c={.status=INTEL_CAPTURE_OBSERVED,.active_planes=1,
        .mapped=INTEL_CAPTURE_PAGES,.mmio_base=0xc0000000,
        .fb={0xb0000000,2560,1600,10240,32,1,8,16,8,8,8,0}};
    c.before=c.after=(struct intel_capture_identity){.id=0x162b8086,.class_rev=0x03000009,
        .subsystem=0x013f106b,.pch=0x9cc38086,.command=7,.power_valid=1,
        .firmware_match=1,.mmio_safe=1,.bar={0xc0000004,0,0xb000000c,0}};
    for(unsigned i=0;i<4;i++)c.sample[0].well_after[i]=0xc0000000;
    c.sample[0].source[0]=0x09ff063f;
    c.sample[0].pipe[0][2]=0x98000400;
    c.sample[0].pipe[0][3]=10240;
    const uint32_t edp[]={0x0a9f09ff,0x066d063f,0x066d063f,0x82010006,0xc0000000};
    memcpy(c.sample[0].trans[3],edp,sizeof(edp));
    c.sample[1]=c.sample[0];
    struct ram_view v={.endpoint={.identity=c.after,
        .config={0x16048086,0x2c1,0x90000001,0x8f800001,0x94000001,0x2c1,0x90000001,1},
        .fb_pages=4000,.fb_entry_base=0xb0000000,.fb_entry_length=0x10000000,.fb_entry_type=7,
        .stolen_entry_base=0x90000000,.stolen_entry_length=0x4000000,.stolen_entry_type=1}};
    const struct intel_backing_io io={&v,ram_endpoint,ram_open,ram_close,ram_read,ram_clock};
    bool ok=false;
#ifdef PRO121_STREAM_VM
    /* Compare against the guest importer’s saved table without replacing it. */
    x.live.stolen=model.config(0x5c);
#else
    if(!pro121_collect(&model,&x) || x.live.aliases!=1032194)goto done;
#endif
    if(!pro121_read_for_scan(&b,&c,&io) || b.audit.stolen_base!=x.live.stolen)goto done;
    v.scanning=true;
    /* First pair covers layout. Preserve the four watched passes as two
     * checkpoints with no private bands. Compare each pair to the EFI table. */
    struct pro121_watch w={.baseline=table};
    for(unsigned pair=0;pair<3;pair++) {
        struct pro121_layout l;
        if(pair==1)w=(struct pro121_watch){.baseline=table};
        if(!ram_guard(&v) || !pro121_scan_watched(&l,&scratch,&b,&c,&io,&w) ||
           !ram_guard(&v) || !pro121_stream_pair(&l,&w,&b.audit,pair))goto done;
    }
    /* Exact synthetic layout includes the shared scratch runs, flag bits,
     * framebuffer padding and last guard. Never follow a translation. */
    if(fault_case==BAD_GUARD)table[P121_MAX_TABLE-1]^=2;
    for(unsigned i=0;i<P121_MAX_TABLE;i++)
        if(table[i]!=0x90001001ull+4096ull*(i<16383?i:0))goto done;
    if(v.walks!=6 || v.checkpoints!=6 || w.passes!=4)goto done;
#ifdef PRO121_LINEAR
    struct pro121_linear_result measured=pro121_measure_linear(table,&b.audit);
    assert(pro121_linear_ok(measured));
    /* A changed gap flag can pass classification but must fail equality. */
    table[5000]^=2;
    struct pro121_linear_result drift=pro121_measure_linear(table,&b.audit);
    assert(drift.accepted && !drift.unchanged && !pro121_linear_ok(drift));
    table[5000]^=2;
    table[P121_MAX_TABLE-1]^=2;
    struct pro121_linear_result guard=pro121_measure_linear(table,&b.audit);
    assert(!guard.accepted && !pro121_linear_ok(guard));
    table[P121_MAX_TABLE-1]^=2;
    assert(pro121_table_equal(table,P121_MAX_TABLE));
    for(unsigned n=0;n<4;n++) {
        struct pro121_linear_result bad=measured;
        if(n==0)bad.accepted=false;
        if(n==1)bad=drift;
        if(n==2)bad.end=bad.begin;
        if(n==3)bad.checked=bad.end;
        assert(!pro121_linear_ok(bad));
        if(fault_case==52+n){measured=bad;break;}
    }
    ok=pro121_linear_ok(measured);
#elif defined(PRO121_COMPARE)
    /* An unrelated gap flag passes the linear predicate but fails the
     * intervening full comparison. Grouping must never start in that case. */
    table[5000]^=2;
    struct pro121_comparison changed=pro121_compare(table,&b.audit);
    assert(changed.linear && !changed.unchanged && !changed.grouped_start && !pro121_compare_ok(changed));
    table[5000]^=2;
    struct pro121_comparison measured=pro121_compare(table,&b.audit);
    assert(pro121_compare_ok(measured));
    for(unsigned n=0;n<6;n++) {
        struct pro121_comparison bad=measured;
        if(n==0 || n==2)bad.linear=false;
        if(n==1 || n==2)bad.grouped=false;
        if(n==3)bad.unchanged=false;
        if(n==4)bad.linear_end=bad.begin;
        if(n==5)bad.end=bad.grouped_start;
        assert(!pro121_compare_ok(bad));
        if(fault_case==52+n){measured=bad;break;}
    }
    ok=pro121_compare_ok(measured);
#else
    ok=pro121_stream_classes(table,&b.audit);
#endif
done:
    assert(!v.page && v.opened==v.closed && p121_ring_held());
    pro121_clear_words(&b);
    pro121_stream_clear(table);
    if(ok)mock_printf("ram-survey: import=2 layout=2 watched=4 entries=1048576 private_frames=0\n");
    return ok;
}
