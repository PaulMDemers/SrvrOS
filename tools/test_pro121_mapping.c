/* Host-only model for the Pro12,1. No PCI, GPU command, PMM or MMIO backend.
 * Real memory holds, interval loans and Broadwell publication/rollback core.
 * Each case runs in a fresh process: quarantined resources are never reset. */
#include <srvros/intel_bdw_boot_scanout.h>
#include <srvros/scanout_memory.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { SLOT=65536, LAST=1048575, FENCE=8704*4096, WORDS=512,
       RIGHTS=BDW_PAGE_REQUIRED|BDW_PAGE_ALIAS_RANGE_EXCLUSIVE };
static const uint64_t mmio=0xc0000000, aperture=0xb0000000, bytes=0x10000000;
static const uint64_t inherited=0x80001000, ram=0x02000000; /* fictitious frames */
static const struct scanout_space_range one={SLOT,1};
struct rollback {
    const struct scanout_interval *loan;
    uint64_t epoch,serial,before,after;
    unsigned slot;
};
static struct model {
    struct rollback restore;
    struct scanout_memory memory;
    struct scanout_memory_pool pool;
    struct scanout_memory_token token;
    struct scanout_memory_hold hold;
    struct scanout_interval owner,loan;
    struct display_access_token display;
    struct bdw_boot_page_source source;
    struct bdw_boot_page page;
    uint64_t pte[LAST+1],cache,front[WORDS],private[WORDS],ticks,serial,parent_serial,epoch;
    unsigned rights,stores,posts,reads,releases;
    bool allocated;
    const char *mode;
} m;

static bool fault(const char *s) {return !strcmp(m.mode,s);}
static uint64_t original(unsigned i) {
    /* The captured alias boundaries, with synthetic distinct middle pages. */
    return (inherited+(i<16383?4096ull*i:0))|1;
}
static uint64_t pixel(unsigned i) {return 0xc01d000000000000ull+i;}
static uint64_t marker(unsigned i) {return 0x7123456700000000ull+i;}
static bool unchanged(void) {
    for(unsigned i=0;i<=LAST;i++)if(m.pte[i]!=original(i))return false;
    for(unsigned i=0;i<WORDS;i++)if(m.front[i]!=pixel(i))return false;
    return true;
}
static uint64_t allocate(void *ctx,uint32_t n) {
    assert(ctx==&m && n==1 && !m.allocated);
    m.allocated=true;
    return ram;
}
static bool valid(void *ctx,uint64_t pa,uint32_t n) {
    return ctx==&m && n==1 && m.allocated && pa==ram;
}
static bool release(void *ctx,uint64_t pa,uint32_t n) {
    assert(valid(ctx,pa,n) && !m.releases && !m.hold.active);
    m.allocated=false;
    ++m.releases;
    return true;
}
static uint64_t now(void *ctx) {assert(ctx==&m);return ++m.ticks;}
/* This is a temporary unseeded loan. The permanent seed predicate
 * scanout_interval_driver_gpu_loan_held deliberately does not apply. */
static bool registered(const struct scanout_interval *loan) {
    return loan->serial==m.serial && m.serial && m.owner.serial==m.parent_serial &&
        loan->lender==&m.owner && m.owner.driver==&m && loan->driver==&m &&
        !m.owner.sealed && !m.owner.firmware && !loan->firmware &&
        loan->address_pages==LAST+1 && m.owner.address_pages==LAST+1 &&
        scanout_interval_held(&m.owner,mmio,aperture,bytes,FENCE,one) &&
        scanout_interval_held(loan,mmio,aperture,bytes,FENCE,one);
}
/* Bind the reverse exchange to this exact loan before permitting the
 * forward exchange. Neither a cached receipt nor a PTE grants ownership. */
static bool reversible(void) {
    const struct rollback *r=&m.restore;
    return r->loan==&m.loan && r->serial==m.serial && r->epoch==m.epoch && r->slot==SLOT &&
        r->before==original(SLOT) && r->before==m.source.binding.original &&
        r->after==(m.hold.physical|1) && r->after!=r->before;
}
static bool held(void) {
    return reversible() && m.hold.lifetime==&m.loan && scanout_memory_hold_live(&m.hold) && m.hold.bytes==4096 && m.hold.physical==ram &&
        registered(&m.loan) &&
        display_access_pinned(&m.display) && m.epoch==m.source.binding.epoch &&
        m.rights==RIGHTS && m.source.binding.index==SLOT;
}
static bool peers(void *ctx,const struct bdw_boot_page_source *s,const struct scanout_interval *loan) {
    return ctx==&m && s==&m.source && loan==&m.loan && held() && !fault("peer-pending");
}
static bool proof(void *ctx,const struct bdw_boot_page_source *s,struct bdw_boot_page_proof *out) {
    if(ctx!=&m || s!=&m.source || !held())return false;
    *out=(struct bdw_boot_page_proof){.source=s,.driver=&m,.driver_range=&m.owner,
        .inherited_backing=inherited,.inherited_bytes=FENCE,.root=0x9000,.epoch=m.epoch,
        .index=SLOT,.rights=m.rights,.at=now(ctx),.plane=0x98000400,
        .live=fault("plane-moved")?4096:0};
    return true;
}
static bool read_pte(void *ctx,uint32_t offset,uint64_t *v) {
    assert(ctx==&m && held() && offset==0x800000+8*SLOT);
    *v=m.pte[SLOT];
    return true;
}
static enum intel_gt_write exchange(void *ctx,uint32_t offset,uint64_t expected,uint64_t next) {
    assert(ctx==&m && held() && offset==0x800000+8*SLOT && m.stores<2);
    assert(m.stores==m.posts && m.reads==m.stores+1);
    assert(expected==(m.stores?m.restore.after:m.restore.before));
    assert(next==(m.stores?m.restore.before:m.restore.after));
    if(fault("foreign") && m.stores==1)m.pte[SLOT]=0x3000001;
    if(m.pte[SLOT]!=expected)return GT_WRITE_NONE;
    m.pte[SLOT]=next;
    ++m.stores;
    if(fault("lost-epoch"))m.epoch++;
    if(fault("uncertain"))return GT_WRITE_UNCERTAIN;
    return GT_WRITE_DONE;
}
static enum intel_gt_write invalidate(void *ctx) {
    assert(ctx==&m && held() && m.posts+1==m.stores);
    return GT_WRITE_DONE;
}
static bool post(void *ctx) {
    assert(ctx==&m && held() && m.posts+1==m.stores);
    ++m.posts;
    if(fault("lost-post") && m.posts==2)return false;
    if(!((fault("stale-forward") && m.posts==1) || (fault("stale-restore") && m.posts==2)))
        m.cache=m.pte[SLOT];
    return true;
}
static bool translated(void *ctx,uint64_t va,uint64_t pair[2]) {
    assert(ctx==&m && held() && va==4096ull*SLOT && m.reads==m.posts);
    /* Independent model of cached translation. Never infer it from the PTE. */
    const uint64_t *data=m.cache==original(SLOT)?m.front:m.cache==(ram|1)?m.private:NULL;
    if(!data)return false;
    if(fault("middle-corrupt") && m.posts==2)m.front[200]^=1;
    for(unsigned i=0;i<WORDS;i++)if(data[i]!=(m.posts==1?marker(i):pixel(i)))return false;
    if(m.posts==2) {
        if(fault("guard-drift"))m.pte[LAST]^=4096;
        if(!unchanged())return false;
    }
    pair[0]=data[0];pair[1]=data[WORDS-1];
    ++m.reads;
    return true;
}

/* This is a simulated external grant. A native probe has no provider.
 * The registry only excludes software competitors after that grant. */
static bool admit(unsigned slot,uint64_t pa) {
    if(m.rights!=RIGHTS || slot!=SLOT || !m.epoch || !display_access_held(&m.display) ||
       !scanout_memory_hold_live(&m.hold) || pa!=m.hold.physical || m.hold.bytes!=4096 ||
       !pa || pa>=1ull<<32 || (pa&4095) || (pa>=inherited && pa<inherited+FENCE))return false;
    for(unsigned i=0;i<=LAST;i++)
        if((m.pte[i]&1) && (m.pte[i]&0x7ffffff000ull)==pa)return false;
    return unchanged();
}

int main(int argc,char **argv) {
    assert(argc==2);
    m.mode=argv[1];
    for(unsigned i=0;i<=LAST;i++)m.pte[i]=original(i);
    for(unsigned i=0;i<WORDS;i++)m.front[i]=pixel(i);
    m.cache=original(SLOT);
    m.epoch=3;
    assert(display_access_acquire(121,&m.display));
    assert(scanout_interval_protect_boot_framebuffer(mmio,aperture,bytes,FENCE));
    struct scanout_memory_layout layout;
    assert(scanout_memory_layout(128,8,512,true,&layout) && layout.pages==1);
    struct scanout_memory_io io={&m,allocate,valid,release};
    assert(scanout_memory_create(&m.memory,&m.pool,121,&layout,1ull<<32,io,&m.token));
    struct scanout_memory_cpu cpu;
    assert(scanout_memory_cpu_begin(&m.memory,&m.token,&cpu) && cpu.physical==ram && cpu.bytes==4096);
    for(unsigned i=0;i<WORDS;i++)m.private[i]=marker(i);
    assert(scanout_memory_cpu_end(&m.memory,&cpu));
    assert(scanout_memory_hold_begin(&m.memory,&m.token,&m.hold));
    assert(!scanout_memory_cpu_begin(&m.memory,&m.token,&cpu));
    assert(!admit(SLOT,ram)); /* observer */
    for(unsigned bit=1;bit<=BDW_PAGE_ALIAS_RANGE_EXCLUSIVE;bit<<=1) {
        m.rights=RIGHTS^bit;
        assert(!admit(SLOT,ram));
    }
    m.rights=RIGHTS;
    assert(!admit(0,ram) && !admit(SLOT-1,ram) && !admit(LAST,ram) && !admit(SLOT+1,ram));
    assert(!admit(SLOT,inherited) && !admit(SLOT,1ull<<32));
    m.pte[LAST]=ram|3;
    assert(!admit(SLOT,ram));
    m.pte[LAST]=original(LAST);
    assert(admit(SLOT,ram));
    assert(scanout_interval_claim_driver_gpu_only(&m.owner,&m,mmio,aperture,bytes,FENCE,0x800000,one));
    assert(scanout_interval_borrow_driver(&m.loan,&m.owner,&m,one));
    m.serial=m.loan.serial;
    m.parent_serial=m.owner.serial;
    m.hold.lifetime=&m.loan;
    assert(registered(&m.loan) && !scanout_memory_hold_end(&m.hold));
    struct scanout_interval copy=m.loan,competitor={0};
    assert(!registered(&copy));
    assert(!scanout_interval_claim_gpu_only(&competitor,mmio,aperture,bytes,FENCE,0x800000,one));
    m.source=(struct bdw_boot_page_source){.object=&m.source,.driver_range=&m.owner,
        .inherited_backing=inherited,.inherited_bytes=FENCE,
        .binding={.driver=&m,.epoch=m.epoch,.root=0x9000,.mmio=mmio,.aperture=aperture,
            .aperture_bytes=bytes,.fence_end=FENCE,.display=m.display,.index=SLOT,
            .plane=0x98000400,.original=original(SLOT),.backing=m.hold.physical,
            .marker={marker(0),marker(WORDS-1)}}};
    struct bdw_boot_page_io page={&m,proof,now,read_pte,exchange,invalidate,post,NULL,peers,translated};
    m.restore=(struct rollback){&m.loan,m.epoch,m.serial,m.pte[SLOT],m.hold.physical|1,SLOT};
    assert(reversible());
    if(fault("wrong-restore"))m.restore.before^=4096;
    if(fault("no-post"))page.post_invalidate=NULL;
    if(fault("no-reader"))page.read_gpu=NULL;
    if(fault("stale-loan"))++m.serial;
    bool ok=intel_bdw_boot_page_in_loan(&m.page,&m.source,&page,&m.loan,false);
    bool clean=fault("wrong-restore") || fault("no-post") || fault("no-reader") || fault("stale-loan") || fault("peer-pending") || fault("plane-moved");
    if(ok!=fault("roundtrip"))fprintf(stderr,"%s state=%u reads=%u stores=%u posts=%u\n",
        m.mode,m.page.state,m.reads,m.stores,m.posts);
    assert(ok==fault("roundtrip"));
    if(ok || clean) {
        assert(unchanged() && m.cache==original(SLOT));
        assert(m.stores==(ok?2u:0u) && m.posts==m.stores && m.reads==(ok?3u:0u));
        assert(!display_access_pinned(&m.display));
        if(ok)assert(m.page.state==BDW_PAGE_RETURNED && m.source.consumed);
        scanout_interval_release(&m.loan);
        scanout_interval_release(&m.owner);
        assert(!scanout_interval_held(&m.owner,mmio,aperture,bytes,FENCE,one));
        m.hold.lifetime=NULL;
        assert(scanout_memory_hold_end(&m.hold) && scanout_memory_close(&m.memory,&m.token));
        assert(m.releases==1 && display_access_release(&m.display,true));
    } else {
        assert(m.stores && m.page.state==BDW_PAGE_RETAINED && !m.releases);
        assert(scanout_memory_hold_live(&m.hold) && display_access_pinned(&m.display));
        assert(registered(&m.loan) && !scanout_memory_hold_end(&m.hold));
        if(fault("stale-restore"))assert(m.pte[SLOT]==original(SLOT) && m.cache==(ram|1));
        if(fault("foreign"))assert(m.stores==1 && m.pte[SLOT]==0x3000001);
    }
    printf("PASS Pro12,1 simulated %s stores=%u releases=%u\n",m.mode,m.stores,m.releases);
    return 0;
}
