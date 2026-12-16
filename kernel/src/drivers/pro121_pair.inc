/* Two software reservations in the existing Broadwell interval registry.
 * The only writable translation array is embedded ordinary RAM. No hardware
 * I/O callbacks, no cache invalidation and no path to an actual GGTT store. */
#include <srvros/scanout_space.h>

enum { PAIR_FIRST=P121_APERTURE, PAIR_STEP=P121_SPAN+P121_ALIGN,
       PAIR_WORDS=2*P121_SPAN, PAIR_FENCE=8704*4096 };
_Static_assert(P121_PRIVATE_BANDS==2*P121_BANDS && P121_SPAN==4160,"Retina pair");
_Static_assert(!(PAIR_FIRST%P121_ALIGN) && !(PAIR_STEP%P121_ALIGN) &&
               PAIR_FIRST+PAIR_STEP+P121_SPAN<P121_MAX_TABLE-1,"outside guard");

static struct {
    const struct private_trial *owner;
    const uint64_t *baseline;
    struct scanout_interval parent[2],loan[2];
    uint64_t gate,parent_id[2],loan_id[2],original[PAIR_WORDS];
    volatile uint64_t shadow[PAIR_WORDS];
    unsigned mapped,checked,restored;
    bool retired;
} pair;

static struct scanout_space_range pair_range(unsigned slot) {
    return (struct scanout_space_range){PAIR_FIRST+slot*PAIR_STEP,P121_SPAN};
}
static unsigned pair_index(unsigned i) {
    return pair_range(i/P121_SPAN).first+i%P121_SPAN;
}
static bool pair_registered(const struct scanout_interval *node,unsigned slot) {
    return scanout_interval_held(node,0xc0000000,0xb0000000,0x10000000,PAIR_FENCE,pair_range(slot));
}
static bool pair_held(const struct private_trial *t) {
    if(pair.owner!=t || pair.retired || t->watch.baseline!=pair.baseline ||
       !scanout_boot_gate_held(t,pair.gate) || t->watch.drift || t->watch.hits)return false;
    for(unsigned i=0;i<2;i++) {
        const struct scanout_interval *p=&pair.parent[i],*l=&pair.loan[i];
        if(!pair_registered(p,i) || !pair_registered(l,i) ||
           !pair.parent_id[i] || !pair.loan_id[i] || p->serial!=pair.parent_id[i] ||
           l->serial!=pair.loan_id[i] || p->driver!=t || l->driver!=t ||
           p->lender || l->lender!=p || p->sealed || l->sealed || p->firmware || l->firmware ||
           p->address_pages!=P121_MAX_TABLE || l->address_pages!=P121_MAX_TABLE)return false;
    }
    for(unsigned i=0;i<P121_PRIVATE_BANDS;i++) {
        const struct private_band *b=&t->band[i];
        const struct scanout_memory_hold *h=&b->hold[1];
        if(!scanout_memory_hold_live(h) || h->memory.object!=&b->memory ||
           h->lifetime!=&pair.loan[i/P121_BANDS] || h->physical!=b->base ||
           b->base!=t->watch.base[i] || b->pages!=bdw_band_pages(BDW_PANEL_PRO121,i%P121_BANDS) ||
           h->bytes!=4096ull*b->pages || b->base+h->bytes!=t->watch.end[i])return false;
    }
    return true;
}

/* Model one present, WB-backed page per slot. The low bit is a marker in
 * this RAM model, not an admitted native encoding or a visibility proof. */
static uint64_t pair_word(const struct private_trial *t,unsigned i) {
    unsigned band=i/P121_SPAN*P121_BANDS,page=i%P121_SPAN;
    for(unsigned j=0;j<P121_BANDS;j++) {
        const struct private_band *b=&t->band[band+j];
        if(page<b->pages)return (b->base+4096ull*page)|1;
        page-=b->pages;
    }
    return 0;
}

static bool pair_begin(struct private_trial *t,uint64_t base,uint64_t end) {
    const struct pro121_watch *w=&t->watch;
    if(pair.owner || t->phase!=3 || t->scanned!=1 || t->verified!=P121_PRIVATE_BANDS ||
       w->hits || w->drift || w->passes!=4 || w->entries!=P121_MAX_TABLE || !w->baseline ||
       !base || end<=base || end>0xb0000000 || end-base!=0x4000000)return false;
    uint64_t ref=w->baseline[0];
    if((ref&4095)!=1 || ref-1<base || ref-1>=end || w->baseline[P121_MAX_TABLE-1]!=ref)return false;
    for(unsigned i=0;i<P121_PRIVATE_BANDS;i++) {
        struct private_band *b=&t->band[i];
        if(!scanout_memory_hold_live(&b->hold[1]) || b->hold[1].lifetime ||
           b->hold[1].physical!=b->base || b->pages!=bdw_band_pages(BDW_PANEL_PRO121,i%P121_BANDS) ||
           !private_validate(b,b->base,b->pages))return false;
        for(unsigned j=0;j<i;j++)
            if(b->base<t->watch.end[j] && t->watch.base[j]<b->base+4096ull*b->pages)return false;
    }
    /* Pin all original words before any simulated forward exchange. */
    for(unsigned i=0;i<PAIR_WORDS;i++) {
        uint64_t old=w->baseline[pair_index(i)];
        if(old!=ref)return false;
        pair.original[i]=old;
        pair.shadow[i]=old;
    }
    if(!scanout_interval_protect_boot_framebuffer(0xc0000000,0xb0000000,0x10000000,PAIR_FENCE))
        return false;
    pair.owner=t;
    pair.baseline=w->baseline;
    pair.gate=scanout_boot_gate_enter(t,0xc0000000,0xb0000000,0x10000000,PAIR_FENCE);
    if(!pair.gate)return false;
    for(unsigned i=0;i<2;i++) {
        if(!scanout_interval_claim_driver_gpu_only(&pair.parent[i],t,0xc0000000,0xb0000000,
               0x10000000,PAIR_FENCE,8ull*P121_MAX_TABLE,pair_range(i)) ||
           !scanout_interval_borrow_driver(&pair.loan[i],&pair.parent[i],t,pair_range(i)))return false;
        pair.parent_id[i]=pair.parent[i].serial;
        pair.loan_id[i]=pair.loan[i].serial;
    }
    for(unsigned i=0;i<P121_PRIVATE_BANDS;i++)t->band[i].hold[1].lifetime=&pair.loan[i/P121_BANDS];
    return pair_held(t);
}

static bool pair_forward(struct private_trial *t,unsigned limit) {
    if(!pair_held(t) || limit>PAIR_WORDS || pair.mapped || pair.restored)return false;
    for(unsigned i=0;i<limit;i++) {
        uint64_t next=pair_word(t,i);
        if(!next || next==pair.original[i] || pair.shadow[i]!=pair.original[i] ||
           pair.baseline[pair_index(i)]!=pair.original[i])return false;
        pair.shadow[i]=next;
        pair.mapped++;
    }
    /* Independent readback in physical band order. */
    for(unsigned b=0;b<P121_PRIVATE_BANDS;b++) {
        if(!pair_held(t))return false;
        const struct scanout_memory_hold *h=&t->band[b].hold[1];
        for(uint64_t offset=0;offset<h->bytes;offset+=4096) {
            if(pair.checked>=limit || pair.shadow[pair.checked]!=((h->physical+offset)|1))return false;
            pair.checked++;
        }
    }
    return pair.checked==PAIR_WORDS;
}

static bool pair_restore(struct private_trial *t) {
    if(!pair_held(t) || pair.restored || pair.mapped>PAIR_WORDS)return false;
    for(unsigned n=pair.mapped;n;n--) {
        unsigned i=n-1;
        if(pair.shadow[i]!=pair_word(t,i) || pair.baseline[pair_index(i)]!=pair.original[i])
            return false;
        pair.shadow[i]=pair.original[i];
        pair.restored++;
    }
    for(unsigned i=0;i<PAIR_WORDS;i++)
        if(pair.shadow[i]!=pair.original[i] || pair.original[i]!=pair.baseline[pair_index(i)])
            return false;
    if(!pair_held(t) || pair.restored!=pair.mapped)return false;
    for(unsigned n=2;n;n--) {
        unsigned i=n-1;
        scanout_interval_release(&pair.loan[i]);
        scanout_interval_release(&pair.parent[i]);
        if(pair_registered(&pair.loan[i],i) || pair_registered(&pair.parent[i],i))return false;
    }
    if(!scanout_boot_gate_leave(t,pair.gate))return false;
    for(unsigned i=0;i<P121_PRIVATE_BANDS;i++)t->band[i].hold[1].lifetime=NULL;
    for(unsigned i=0;i<PAIR_WORDS;i++)pair.shadow[i]=pair.original[i]=0;
    pair.baseline=NULL;
    pair.retired=true;
    return true;
}

static bool pair_rehearse(struct private_trial *t,uint64_t base,uint64_t end) {
    if(!pair_begin(t,base,end))return false;
    bool complete=pair_forward(t,PAIR_WORDS);
    return pair_restore(t) && complete;
}
static bool pair_retired(const struct private_trial *t) {
    return pair.owner==t && pair.retired && pair.mapped==PAIR_WORDS &&
           pair.checked==PAIR_WORDS && pair.restored==PAIR_WORDS;
}
#ifndef PRO121_PRIVATE_TEST
static void pair_report(const struct private_trial *t) {
    console_printf("pro121-pair: ram_model=1 first=%u second=%u pages=%u mapped=%u checked=%u restored=%u retired=%u gpu_writes=0 hardware_owner=0 flips=0\n",
        (uint64_t)PAIR_FIRST,(uint64_t)(PAIR_FIRST+PAIR_STEP),(uint64_t)P121_SPAN,
        (uint64_t)pair.mapped,(uint64_t)pair.checked,(uint64_t)pair.restored,(uint64_t)pair_retired(t));
}
#endif
