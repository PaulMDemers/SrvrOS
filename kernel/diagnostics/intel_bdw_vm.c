#include <srvros/intel_bdw_vm.h>

/* Single-owner, never-submitted private tables. No MMIO callback and no
 * path to firmware's GGTT. Only the frame subrange enters the allocator. */
static const uint64_t empty[BDW_VM_FRAME_PAGES];
static const unsigned leaves[]={BDW_VM_LEAF0,BDW_VM_LEAF1,BDW_VM_LEAF2};
enum { PAGE=4096, ENTRIES=512, FLAGS=0x1b, FIRST=BDW_VM_FRAME/PAGE };
_Static_assert(FIRST%ENTRIES + BDW_VM_FRAME_PAGES <= 3*ENTRIES,"private frame must fit");

static bool lease(struct bdw_vm *v)
{
    const struct bdw_render_config *c=v->source;
    return v->self==v && v->state==BDW_VM_BUSY && c && v->base && v->held && v->flush &&
        v->config.marker==v->owner && v->held(v->ctx) &&
        v->state==BDW_VM_BUSY && c->physical==v->config.physical &&
        c->first==v->config.first && c->marker==v->owner &&
        c->context_id==v->config.context_id &&
        v->frame+BDW_VM_FRAME_PAGES*4096ull==c->physical;
}

static bool fault(struct bdw_vm *v)
{
    if (v->mapping.serial) (void)scanout_space_quarantine(&v->space,&v->mapping);
    v->state=BDW_VM_FAULT;
    return false;
}

static volatile uint64_t *table(struct bdw_vm *v,unsigned page)
{
    return (volatile uint64_t *)((unsigned char *)v->base+page*PAGE);
}

/* Check the actual directory and all leaf words, including the unmapped
 * edges, the result page and the other three empty PDPs. Never follow a
 * possibly corrupted physical pointer into arbitrary RAM. */
static bool walk(struct bdw_vm *v,unsigned pages)
{
    if (pages>BDW_VM_FRAME_PAGES || !lease(v)) return false;
    for (unsigned n=0;n<4;++n) {
        volatile uint64_t *pd=table(v,BDW_VM_PD0+n);
        for (unsigned i=0;i<ENTRIES;++i) {
            unsigned j=i-(BDW_VM_BASE>>21);
            uint64_t expected=!n && j<3 ? (v->config.physical+leaves[j]*PAGE)|FLAGS : 0;
            if (pd[i]!=expected) return false;
        }
    }
    for (unsigned n=0;n<3;++n) {
        volatile uint64_t *pt=table(v,leaves[n]);
        for (unsigned i=0;i<ENTRIES;++i) {
            unsigned va=BDW_VM_BASE/PAGE+n*ENTRIES+i, offset=va-FIRST;
            uint64_t expected=va==BDW_VM_RESULT/PAGE ? (v->config.physical+31*PAGE)|FLAGS :
                              offset<pages ? (v->frame+offset*PAGE)|FLAGS : 0;
            if (pt[i]!=expected) return false;
        }
    }
    return lease(v);
}

bool intel_bdw_vm_open(struct bdw_vm *v,const struct bdw_render_config *c,uint64_t descriptor,
                       void *base,uint64_t frame,void *ctx,bool (*held)(void *),bool (*flush)(void *,uint32_t))
{
    if (!v || v->self || v->state!=BDW_VM_NEW || !ctx || !held || !flush || !c || !base ||
        frame<0x100000 || frame>=0x8b800000ull || (frame&4095) ||
        frame+BDW_VM_FRAME_PAGES*4096ull!=c->physical ||
        !held(ctx) || !intel_bdw_render_verify(c,base,descriptor)) return false;
    v->self=v;
    v->state=BDW_VM_BUSY;
    v->config=*c;
    v->source=c;
    v->owner=c->marker;
    v->base=base;
    v->frame=frame;
    v->descriptor=descriptor;
    v->ctx=ctx;
    v->held=held;
    v->flush=flush;
    if (!walk(v,0) || !scanout_space_open_gpu_transferred(&v->space,&v->pool,v->owner,
        (struct scanout_space_range){FIRST,BDW_VM_FRAME_PAGES},empty)) return fault(v);
    v->state=BDW_VM_READY;
    return true;
}

static bool update(struct bdw_vm *v,bool bind)
{
    unsigned pages=v->mapping.pages;
    if (!pages || pages>BDW_VM_FRAME_PAGES || v->mapping.first!=FIRST ||
        !walk(v,bind ? 0 : pages)) return fault(v);
    for (unsigned done=0;done<pages;) {
        unsigned index=FIRST%ENTRIES+done, slot=index%ENTRIES;
        unsigned leaf=leaves[index/ENTRIES];
        volatile uint64_t *pt=table(v,leaf);
        if (!lease(v)) return fault(v);
        while (slot<ENTRIES && done<pages) {
            uint64_t entry=(v->frame+done*PAGE)|FLAGS;
            if (pt[slot]!=(bind ? 0 : entry) ||
                !scanout_space_verify_original(&v->space,&v->mapping,done,0)) return fault(v);
            pt[slot++]=bind ? entry : 0;
            ++v->stores;
            ++done;
        }
        if (!lease(v) || !v->flush((unsigned char *)v->base+leaf*PAGE,PAGE) || !lease(v))
            return fault(v);
    }
    if (!walk(v,bind ? pages : 0)) return fault(v);
    return true;
}

bool intel_bdw_vm_bind(struct bdw_vm *v,unsigned pages,uint64_t *serial)
{
    if (!v || v->self!=v || v->state!=BDW_VM_READY || !serial || !pages ||
        pages>BDW_VM_FRAME_PAGES) return false;
    v->state=BDW_VM_BUSY;
    if (!lease(v) || !intel_bdw_render_verify(v->source,v->base,v->descriptor) ||
        !scanout_space_reserve(&v->space,v->owner,v->space.epoch,pages,16,&v->mapping) ||
        !scanout_space_expose(&v->space,&v->mapping)) return fault(v);
    if (!update(v,true)) return false;
    ++v->binds;
    v->state=BDW_VM_BOUND;
    *serial=v->mapping.serial;
    return true;
}

static bool bound(struct bdw_vm *v,uint64_t serial)
{
    return v && v->self==v && v->state==BDW_VM_BOUND && serial && serial==v->mapping.serial;
}

bool intel_bdw_vm_pin(struct bdw_vm *v,uint64_t serial,struct bdw_vm_pin *p)
{
    if (!bound(v,serial) || !p || p->vm) return false;
    for (unsigned i=0;i<4;++i) if (!v->pins[i]) {
        v->state=BDW_VM_BUSY;
        if (!walk(v,v->mapping.pages)) return fault(v);
        v->pins[i]=p;
        *p=(struct bdw_vm_pin){v,serial,i};
        v->state=BDW_VM_BOUND;
        return true;
    }
    return false;
}

static bool pinned(struct bdw_vm *v,const struct bdw_vm_pin *p)
{
    return p && bound(v,p->serial) && p->vm==v && p->slot<4 && v->pins[p->slot]==p;
}

bool intel_bdw_vm_translate(struct bdw_vm *v,const struct bdw_vm_pin *p,uint32_t va,uint64_t *pa)
{
    if (!pinned(v,p) || !pa || va<BDW_VM_FRAME || va-BDW_VM_FRAME>=v->mapping.pages*PAGE)
        return false;
    v->state=BDW_VM_BUSY;
    if (!walk(v,v->mapping.pages)) return fault(v);
    unsigned n=(va-BDW_VM_BASE)>>21;
    uint64_t entry=table(v,leaves[n])[(va>>12)&511];
    uint64_t address=(entry&~4095ull)+(va&4095);
    if ((entry&4095)!=FLAGS || address!=v->frame+(va-BDW_VM_FRAME) || !lease(v)) return fault(v);
    *pa=address;
    v->state=BDW_VM_BOUND;
    return true;
}

bool intel_bdw_vm_unpin(struct bdw_vm *v,struct bdw_vm_pin *p)
{
    if (!pinned(v,p)) return false;
    v->state=BDW_VM_BUSY;
    if (!lease(v)) return fault(v);
    v->pins[p->slot]=0;
    *p=(struct bdw_vm_pin){0};
    v->state=BDW_VM_BOUND;
    return true;
}

bool intel_bdw_vm_unbind(struct bdw_vm *v,uint64_t serial)
{
    if (!bound(v,serial)) return false;
    for (unsigned i=0;i<4;++i) if (v->pins[i]) return false;
    v->state=BDW_VM_BUSY;
    if (!update(v,false)) return false;
    /* The root was never installed. No device translation or request can
     * survive this mapping. Recheck the complete pre-bind image before reuse. */
    if (!intel_bdw_render_verify(v->source,v->base,v->descriptor) || !lease(v) ||
        !scanout_space_retire(&v->space,&v->mapping,SCANOUT_SPACE_RETIRE_ALL) ||
        !scanout_space_release(&v->space,&v->mapping)) return fault(v);
    v->mapping=(struct scanout_space_token){0};
    ++v->returns;
    v->state=BDW_VM_READY;
    return true;
}

bool intel_bdw_vm_close(struct bdw_vm *v)
{
    if (!v || v->self!=v || v->state!=BDW_VM_READY) return false;
    v->state=BDW_VM_BUSY;
    if (!lease(v) || !intel_bdw_render_verify(v->source,v->base,v->descriptor) ||
        !lease(v) || !scanout_space_close(&v->space,v->owner,v->space.epoch) ||
        v->space.state!=SPACE_CLOSED) return fault(v);
    v->state=BDW_VM_CLOSED;
    return true;
}
