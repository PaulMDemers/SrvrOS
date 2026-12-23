/* Synthetic CPU policy and aliases only. Never read or alter host MSRs. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL)
#error Host cache fixture only
#endif
#include <srvros/x86_cache.h>
#include <srvros/intel_ggtt_invalidate.h>
#include <srvros/intel_bdw_tlb.h>

#define MODEL_MMIO 0xc0000000ull
#define MODEL_MMIO_BYTES 0x1000000ull
#define MODEL_MASK(bytes) (((1ull<<39)-(bytes))|0x800ull)
/* Default WB, a UC hole covering the register and GGTT pages, and a spare
 * MTRR for interior faults. PAT 0 is WB and PAT 2 is UC. */
static struct x86_cache_snapshot cache_sample={
    .cpu={.vendor={0x756e6547,0x49656e69,0x6c65746e},.features=0x11000,.physical_bits=39},
    .status=CACHE_OBSERVED,.pat=0x0007040600000406ull,.def_type=0x806,
    .cap=2,.count=2,.base={MODEL_MMIO},.mask={MODEL_MASK(MODEL_MMIO_BYTES)}
};
static struct x86_cache_snapshot admitted_cache;
static bool dirty[2][DESK_TILES];
static unsigned dirty_count;
static uint64_t engine_cache[INTEL_BDW_TLB_ENGINES][2][DESK_PAGES];
/* Trusted inputs for this RAM-only fixture. No native provider supplies
 * either of these assurances. Loss blocks the next operation. */
static unsigned model_flushed=INTEL_BDW_TLB_MASK,model_retired=INTEL_BDW_TLB_MASK;
static bool engines_ready(void) {
    return model_flushed==INTEL_BDW_TLB_MASK && model_retired==INTEL_BDW_TLB_MASK;
}

static bool cache_uc(const struct x86_cache_snapshot *s,uint64_t p,unsigned pat) {
    unsigned m,t,e;
    return x86_cache_page(s,p,pat,&m,&t,&e) && m==0 && t==0 && e==0;
}
static bool cache_policy(const struct x86_cache_snapshot *s) {
    if(s->cpu.physical_bits!=39 ||
       !cache_uc(s,MODEL_MMIO+(INTEL_GGTT_INVALIDATE_REGISTER&~4095u),MODEL_UC))return false;
    for(unsigned i=0;i<INTEL_BDW_TLB_ENGINES;i++)
        if(!cache_uc(s,MODEL_MMIO+(intel_bdw_tlb_registers[i]&~4095u),MODEL_UC))return false;
    for(unsigned b=0;b<2;b++) {
        uint64_t table_base=MODEL_MMIO+0x800000+span(b).first*8ull;
        for(unsigned j=0;j<VIEWS;j++)
            if(!cache_uc(s,table_base+4096ull*j,slots[b].view[j].cache))return false;
        for(unsigned n=0;n<DESK_BANDS;n++) {
            unsigned m,t,e,checks;
            if(!x86_cache_range(s,pa[b][n],pages[n],slots[b].ram[n],&m,&t,&e,&checks) ||
               !checks || m!=6 || t!=6 || e!=6)return false;
        }
    }
    return true;
}
static bool cache_held(void) {
    return x86_cache_equal(&admitted_cache,&cache_sample) && cache_policy(&cache_sample);
}

/* Release 5867ae203e463aa4 reports PAT slots 0..3 for the inherited
 * spare and aperture. Replay only those PAT bytes over the synthetic UC
 * MTRR. This is not a measurement of the proposed MMIO pages. */
static void check_observed_pat(void) {
    struct x86_cache_snapshot s=cache_sample;
    s.pat=(s.pat&~0xffffffffull)|0x00070406ull;
    assert(!cache_policy(&s));
    unsigned checked=0;
    for(unsigned i=0;i<2*VIEWS+2;i++) {
        uint64_t p=MODEL_MMIO;
        if(i<2*VIEWS)p+=0x800000+span(i/VIEWS).first*8ull+(i%VIEWS)*4096ull;
        else if(i==2*VIEWS)p+=INTEL_GGTT_INVALIDATE_REGISTER&~4095u;
        else p+=intel_bdw_tlb_registers[0]&~4095u;
        unsigned m,t,e;
        assert(x86_cache_page(&s,p,2,&m,&t,&e) && m==0 && t==7 && e==0);
        assert(!cache_uc(&s,p,2) && cache_uc(&s,p,3));
        ++checked;
    }
    assert(checked==20);
    puts("PASS observed lower PAT replay on 20 synthetic UC pages, index 2 refused, 3 candidate only");
}

/* Test every interior MTRR position as well as the visible/tail boundaries.
 * Evaluate the mutated policy directly so a changed snapshot alone cannot
 * explain the refusal. */
static void model_cache_tests(void) {
    assert(cache_held());
    check_observed_pat();
    struct x86_cache_snapshot s=cache_sample;
    s.mask[1]=MODEL_MASK(4096ull);
    unsigned tested=0;
    for(unsigned b=0;b<2;b++)for(unsigned n=0;n<DESK_BANDS;n++)
        for(unsigned i=0;i<pages[n];i++) {
            s.base[1]=pa[b][n]+4096ull*i;
            assert(!cache_policy(&s));
            ++tested;
        }
    assert(tested==2*DESK_PAGES);
    s.base[1]=(uint32_t)pa[0][1]; /* same low word, different physical page */
    assert(cache_policy(&s));
    s=cache_sample;
    s.pat^=6; /* UC RAM */
    assert(!cache_policy(&s));
    s=cache_sample;
    s.pat|=6ull<<16; /* WB leaf on UC MMIO, even though effective UC */
    assert(!cache_policy(&s));
    s=cache_sample;
    s.mask[0]=0; /* UC leaf over default WB is insufficient */
    assert(!cache_policy(&s));
    s=cache_sample;
    s.cpu.physical_bits=38;
    assert(!cache_policy(&s));
    s=cache_sample;
    s.cpu.cr0=1ull<<30;
    assert(!cache_policy(&s));
    cache_sample.pat^=6ull<<56; /* Unused PAT entry still changes context. */
    assert(cache_policy(&cache_sample) && !cache_held());
    cache_sample=admitted_cache;
    assert(cache_held());
    puts("PASS 8320 single-page UC holes, six WB bands, 18 UC views, control pages and PAT drift");
}
