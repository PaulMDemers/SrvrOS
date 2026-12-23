/* Two observations of the same unbound six allocations. No alias creation,
 * target dereference, address logging, cache flush or GPU permission. */
#if defined(SRVROS_PRO121_WAKE) || defined(PRO121_STREAMLINED)
#error The cache inventory requires the passive private-pair image
#endif
enum { CACHE_GROUPS=3, CACHE_VIEWS=9 };
struct cache_run {
    uint64_t base,epoch,serial;
    struct vmm_alias_observation leaf;
    unsigned checks;
};
struct cache_sample {
    struct cache_run run[P121_PRIVATE_BANDS];
    uint64_t root,begin,end;
    unsigned done,group,pages,strict,effective,reason,span,alias_pat,alias_rw,alias_user;
    bool complete;
};
static struct cache_sample census[2];

/* Shadow rehearsal starts at GPU pages 65536 and 69760. The shared
 * desktop uses 512 and 544 MiB. Include the partially shared last PTE
 * page in each case, and both translation control pages. */
static struct vmm_physical_span cache_target(unsigned group,unsigned slot) {
    if(group==2)return (struct vmm_physical_span){slot?0xc0101000:0xc0004000,1};
    unsigned first=group?pair_range(slot).first:(slot?139264:131072);
    unsigned page=first/512;
    return (struct vmm_physical_span){0xc0800000ull+4096ull*page,
        (first+P121_SPAN+511)/512-page};
}

static bool cache_holds(const struct private_trial *t,unsigned n) {
    if(n>1 || t->phase!=2+n || t->created!=6 || t->returned || t->watch.hits ||
       t->watch.drift || t->scanned!=n || t->verified!=6*n)return false;
    for(unsigned i=0;i<6;i++) {
        const struct private_band *b=&t->band[i];
        const struct scanout_memory_hold *h=&b->hold[n];
        if(!scanout_memory_hold_live(h) || h->memory.object!=&b->memory ||
           h->memory.epoch!=b->token.epoch || h->physical!=b->base ||
           h->bytes!=4096ull*b->pages || b->pages!=bdw_band_pages(BDW_PANEL_PRO121,i%3) ||
           !pmm_frames_have_tag(b->base,b->pages,PMM_FRAME_GENERAL))return false;
    }
    return true;
}

/* Intersect all eight PAT choices, recording effective UC separately.
 * An effective UC combination can still fail the strict PAT rule. */
static bool cache_masks(struct cache_sample *r,const struct x86_cache_snapshot *s,
                        struct vmm_physical_span span) {
    for(unsigned j=0;j<span.pages;j++) {
        unsigned strict=0,effective=0;
        for(unsigned i=0;i<8;i++) {
            unsigned m,p,e;
            if(!x86_cache_page(s,span.physical+4096ull*j,i,&m,&p,&e))return false;
            if(!e)effective|=1u<<i;
            if(!m && !p && !e)strict|=1u<<i;
        }
        r->strict&=strict;
        r->effective&=effective;
        ++r->pages;
    }
    return true;
}

static bool cache_same(const struct cache_sample *a,const struct cache_sample *b) {
    if(!a->complete || a->root!=b->root || b->begin<a->end ||
       a->strict!=b->strict || a->effective!=b->effective)return false;
    for(unsigned i=0;i<6;i++) {
        const struct cache_run *x=&a->run[i],*y=&b->run[i];
        if(x->base!=y->base || x->epoch!=y->epoch || x->serial>=y->serial ||
           x->leaf.pat_index!=y->leaf.pat_index || x->leaf.leaves!=y->leaf.leaves ||
           x->leaf.leaf_sizes!=y->leaf.leaf_sizes || x->leaf.no_execute!=y->leaf.no_execute ||
           x->leaf.pages!=y->leaf.pages || x->checks!=y->checks)return false;
    }
    return true;
}

static bool cache_finish(const struct private_trial *t,const struct pro121_cpu *cpu,
                         const struct x86_cache_snapshot *s,const struct x86_cache_io *io) {
    unsigned n=t->scanned;
    struct cache_sample *r=&census[n];
    r->strict=r->effective=255;
    for(;r->group<CACHE_GROUPS;r->group++) {
        struct vmm_physical_span q[2];
        for(unsigned i=0;i<2;i++) {
            q[i]=cache_target(r->group,i);
            if(q[i].pages!=(r->group==2?1:CACHE_VIEWS) || !cache_masks(r,s,q[i]))return false;
        }
        struct vmm_alias_inventory inventory={0};
        struct vmm_unmapped_detail d={0};
        if(!vmm_diagnostic_kernel_physical_unmapped(r->root,q,2,39,cpu->ram,cpu->count,&inventory,&d)) {
            r->reason=d.walk.reason;
            if(r->reason==VMM_ALIAS_PRESENT) {
                r->span=d.span;
                r->alias_pat=((d.entry>>3)&3)|(((d.entry>>(d.bytes==4096?7:12))&1)<<2);
                r->alias_rw=d.writable;
                r->alias_user=d.user;
            }
            return false;
        }
    }
    static struct x86_cache_snapshot after;
    if(r->done!=6 || r->pages!=38 || !r->strict || !cache_holds(t,n) ||
       !x86_cache_snapshot(&after,io) || !x86_cache_equal(s,&after) ||
       after.begin_us<s->end_us || after.end_us-r->begin>250000 ||
       !vmm_diagnostic_sole_kernel_root(r->root) || !p121_ring_held() ||
       (n && !cache_same(&census[0],r)))return false;
    r->end=after.end_us;
    r->complete=true;
    return true;
}

#ifndef PRO121_PRIVATE_TEST
static void cache_report(unsigned n,const struct x86_cache_snapshot *s) {
    const struct cache_sample *r=&census[n];
    console_printf("pro121-cache: checkpoint=%u signature=%u bits=%u pat=%u mtrrs=%u begin=%u end=%u\n",
        (uint64_t)n,(uint64_t)s->cpu.signature,(uint64_t)s->cpu.physical_bits,s->pat,
        (uint64_t)s->count,r->begin,r->end);
    for(unsigned i=0;i<r->done;i++) {
        const struct cache_run *b=&r->run[i];
        console_printf("pro121-cache: run=%u pages=%u leaves=%u sizes=%u nx=%u index=%u checks=%u wb=1 unique=1\n",
            (uint64_t)i,(uint64_t)b->leaf.pages,(uint64_t)b->leaf.leaves,(uint64_t)b->leaf.leaf_sizes,
            (uint64_t)b->leaf.no_execute,(uint64_t)b->leaf.pat_index,(uint64_t)b->checks);
    }
    if(!r->complete)
        console_printf("pro121-cache: refused group=%u reason=%u span=%u index=%u rw=%u user=%u\n",
            (uint64_t)r->group,(uint64_t)r->reason,(uint64_t)r->span,(uint64_t)r->alias_pat,
            (uint64_t)r->alias_rw,(uint64_t)r->alias_user);
    console_printf("pro121-cache: complete=%u runs=%u absent_groups=%u pages=%u strict=%u effective=%u writes=0 grant=0\n",
        (uint64_t)r->complete,(uint64_t)r->done,(uint64_t)r->group,(uint64_t)r->pages,
        (uint64_t)r->strict,(uint64_t)r->effective);
}
#endif
