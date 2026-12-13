#include <stddef.h>
#include <srvros/intel_bdw_vm.h>
#include <srvros/intel_bdw_rcs_seed.h>
#include <srvros/intel_bdw_bcs_context.h>
#include <srvros/intel_bdw_bcs_flush.h>

/* Broadwell, legacy 32-bit PPGTT. Cross-check the register pairs against
 * Linux v6.12 intel_lrc.c gen8_rcs_offsets and intel_lrc_reg.h. Page 0
 * is the ring, 1 the engine HWSP, 2..3 private leaves, 4..5 indirect batch/save,
 * 6..25 render context (timeline HWSP then state), 26 leaf, 27..30 PDs,
 * 31 result. Never GGTT-bind the page tables or the result page. */
enum { PAGE_WORDS = 1024, CTX = 6, PT = BDW_VM_LEAF0, PD = BDW_VM_PD0, RESULT = 31 };
struct render_words {
    struct intel_bdw_rcs_indirect indirect;
    uint32_t ring[BCS_FLUSH_DWORDS], state[69];
    uint32_t leaf, directory;
    uint64_t descriptor;
};

static void render_state(struct render_words *w,uint32_t ring,uint32_t pdp0,uint32_t id)
{
    uint32_t *s = w->state;
    static const uint16_t pairs[] = {
        0x2244,0x2034,0x2030,0x2038,0x203c,0x2168,0x2140,
        0x2110,0x211c,0x2114,0x2118,0x21c0,0x21c4,0x21c8
    };
    s[1] = 0x1100101b; /* posted LRI, 14 pairs */
    for (unsigned i=0; i<14; ++i) s[2+2*i] = pairs[i];
    s[3] = 0x000f0009; /* first use, no inherited context restore */
    s[7] = sizeof w->ring;
    s[9] = ring;
    s[11] = 1;
    s[27] = w->indirect.pointer;
    s[29] = 0x17u << 6;
    s[33] = 0x11001011;
    s[34] = 0x23a8;
    for (unsigned i=0; i<8; ++i) s[36+2*i] = 0x228c-4*i;
    for (unsigned i=0; i<4; ++i) s[39+4*i] = pdp0 + (3-i)*4096;
    s[65] = 0x11000001;
    s[66] = 0x20c8;
    s[68] = 0x05000000;
    /* Valid, force restore, legacy32, Gen8 L3/LLC coherent, privileged. */
    w->descriptor = ((uint64_t)id << 32) | (ring + CTX*4096) | 0x12d;
}

static bool encode(const struct bdw_render_config *c, struct render_words *w)
{
    if (!c || c->first != BDW_RENDER_FIRST || !c->context_id || c->context_id > 0x1fffff ||
        c->physical < 0x100000 || (c->physical & 4095) ||
        c->physical > 0x8b800000ull - BDW_RENDER_BYTES ||
        !intel_bdw_rcs_indirect_build(c->first,BDW_RENDER_PAGES,&w->indirect) ||
        !intel_bdw_ppgtt_barrier(BDW_BARRIER_RCS,BDW_VM_RESULT,c->marker,w->ring)) return false;
    const uint32_t ring = c->first << 12;
    render_state(w,ring,c->physical+PD*4096,c->context_id);
    /* Initially only the result page is present. Both levels use private PAT entry 3. */
    w->leaf = (c->physical + RESULT*4096) | 0x1b;
    w->directory = (c->physical + PT*4096) | 0x1b;
    return true;
}

static uint32_t word(const struct render_words *w, unsigned i)
{
    unsigned page = i / PAGE_WORDS, offset = i % PAGE_WORDS;
    if (!page && offset < BCS_FLUSH_DWORDS) return w->ring[offset];
    if (page == 4 && offset < 32) return w->indirect.words[offset];
    if (page == CTX+1 && offset < 69) return w->state[offset];
    if (page == PT && offset == 4) return w->leaf;
    if (page == PD && offset == 2*(BDW_VM_BASE>>21)) return w->directory;
    if (page == PD && offset == 2*((BDW_VM_BASE>>21)+1))
        return w->directory-(PT-BDW_VM_LEAF1)*4096;
    if (page == PD && offset == 2*((BDW_VM_BASE>>21)+2))
        return w->directory-(PT-BDW_VM_LEAF2)*4096;
    return 0;
}

static bool valid(const struct bdw_render_config *c, const volatile void *base)
{
    uintptr_t p=(uintptr_t)base, q=(uintptr_t)c;
    return p && !(p & 4095) && p <= UINTPTR_MAX-BDW_RENDER_BYTES &&
        q && !(q & 7) && q <= UINTPTR_MAX-sizeof(*c) &&
        (q+sizeof(*c)<=p || p+BDW_RENDER_BYTES<=q);
}

bool intel_bdw_render_build(const struct bdw_render_config *c, volatile void *base, uint64_t *descriptor)
{
    struct render_words w = {0};
    uintptr_t p=(uintptr_t)base, q=(uintptr_t)c, d=(uintptr_t)descriptor;
    if (!valid(c,base) || !d || (d & 7) || d>UINTPTR_MAX-8 ||
        (d<p+BDW_RENDER_BYTES && p<d+8) || (d<q+sizeof(*c) && q<d+8) ||
        !encode(c,&w)) return false;
    volatile uint32_t *ram = base;
    for (unsigned i=0; i<BDW_RENDER_BYTES/4; ++i) ram[i]=word(&w,i);
    *descriptor=w.descriptor;
    return true;
}

bool intel_bdw_render_verify(const struct bdw_render_config *c, const volatile void *base, uint64_t descriptor)
{
    struct render_words w = {0};
    if (!valid(c,base) || !encode(c,&w) || descriptor!=w.descriptor) return false;
    const volatile uint32_t *ram = base;
    for (unsigned i=0; i<BDW_RENDER_BYTES/4; ++i)
        if (ram[i]!=word(&w,i)) return false;
    return true;
}

bool intel_bdw_render_flush_observed(const struct bdw_render_config *c, const volatile void *base,
                                     uint64_t descriptor, const uint32_t restored[8])
{
    struct render_words w={0};
    if (!restored || !valid(c,base) || !encode(c,&w) || descriptor!=w.descriptor) return false;
    const volatile uint32_t *ram=base;
    const volatile uint32_t *save=ram+5*PAGE_WORDS, *result=ram+RESULT*PAGE_WORDS;
    /* These pages have no other writers in the single-use command image.
     * Hardware updates the context and HWSP separately. */
    for (unsigned i=0;i<PAGE_WORDS;++i) {
        uint32_t policy=i==64 ? 0x40400000u : i==80 ? 0x40600000u : 0;
        uint32_t expected=i==0 ? (uint32_t)c->marker : i==1 ? (uint32_t)(c->marker>>32) : 0;
        if (save[i]!=policy || result[i]!=expected || ram[i]!=word(&w,i) ||
            ram[4*PAGE_WORDS+i]!=word(&w,4*PAGE_WORDS+i)) return false;
    }
    for (unsigned i=0;i<8;++i) if (restored[i]!=0x40400000u) return false;
    return true;
}

/* The seed borrows the already initialized legacy directory pointers.
 * No seed instruction dereferences the private address space. PIPE_CONTROL
 * selects GGTT (DW1 bit 24) and posts on its own scratch cache line. */
static bool seed_encode(const struct bdw_rcs_seed *c,struct render_words *w)
{
    const uint32_t ring=BDW_SEED_FIRST*4096u;
    if (!c || !c->marker || c->marker==UINT64_MAX || !c->context_id ||
        c->context_id>0x1fffff || (c->pdp0&4095) || c->pdp0<0x100000 ||
        c->pdp0>0x8b800000ull-4*4096 ||
        !intel_bdw_rcs_indirect_build(BDW_SEED_FIRST,BDW_RENDER_PAGES,&w->indirect))
        return false;
    w->ring[0]=0x7a000004;
    w->ring[1]=0x011050a1;
    w->ring[2]=ring+BDW_SEED_SAVE*4096+BDW_SEED_MARKER;
    w->ring[4]=(uint32_t)c->marker;
    w->ring[5]=c->marker>>32;
    render_state(w,ring,c->pdp0,c->context_id);
    return true;
}

static bool seed_disjoint(const void *a,size_t n,const void *b,size_t m)
{
    uintptr_t p=(uintptr_t)a,q=(uintptr_t)b;
    return p && q && p<=UINTPTR_MAX-n && q<=UINTPTR_MAX-m && (p+n<=q || q+m<=p);
}

bool intel_bdw_seed_build(const struct bdw_rcs_seed *c,struct bdw_seed_image *image,uint64_t *desc)
{
    struct render_words w={0};
    if (!seed_disjoint(c,sizeof(*c),image,sizeof(*image)) ||
        !seed_disjoint(desc,sizeof(*desc),image,sizeof(*image)) ||
        !seed_disjoint(desc,sizeof(*desc),c,sizeof(*c)) || !seed_encode(c,&w)) return false;
    for (unsigned p=0;p<BDW_SEED_SPAN;++p)
        for (unsigned j=0;j<PAGE_WORDS;++j) image->page[p][j]=word(&w,p*PAGE_WORDS+j);
    *desc=w.descriptor;
    return true;
}

static bool seed_check(const struct bdw_rcs_seed *c,const struct bdw_seed_image *image,
                       uint64_t desc,bool executed)
{
    struct render_words w={0};
    if (!seed_disjoint(c,sizeof(*c),image,sizeof(*image)) || !seed_encode(c,&w) ||
        desc!=w.descriptor) return false;
    for (unsigned p=0;p<BDW_SEED_SPAN;++p) {
        /* The engine can update the HWSP and saved context on switch-out. */
        if (executed && (p==1 || p>=CTX)) continue;
        for (unsigned j=0;j<PAGE_WORDS;++j) {
            uint32_t expected=word(&w,p*PAGE_WORDS+j);
            if (executed && p==BDW_SEED_SAVE) {
                if (j==64) expected=0x40400000;
                if (j==80) expected=0x40600000;
                if (j==BDW_SEED_MARKER/4) expected=(uint32_t)c->marker;
                if (j==BDW_SEED_MARKER/4+1) expected=c->marker>>32;
            }
            if (image->page[p][j]!=expected) return false;
        }
    }
    return true;
}

bool intel_bdw_seed_verify(const struct bdw_rcs_seed *c,const struct bdw_seed_image *image,uint64_t desc)
{
    return seed_check(c,image,desc,false);
}

bool intel_bdw_seed_observed(const struct bdw_rcs_seed *c,const struct bdw_seed_image *image,
                             uint64_t desc,const uint32_t restored[8])
{
    if (!restored || !seed_check(c,image,desc,true)) return false;
    for (unsigned i=0;i<8;++i) if (restored[i]!=0x40400000u) return false;
    return true;
}
