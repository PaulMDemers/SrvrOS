#include <srvros/vtd_legacy.h>

enum { PAGE=4096, WORDS=512, FIXED=4, MAX_PAGES=1024, MAX_RANGES=256 };

static bool disjoint(uintptr_t first, size_t length, uintptr_t other, size_t size) {
    if (!size) return true;
    return other && size<=UINTPTR_MAX-other &&
        (other+size<=first || first+length<=other);
}

static bool span(uint64_t base, uint64_t bytes, uint64_t limit) {
    return base && bytes && !((base|bytes)&(PAGE-1)) && base<limit && bytes<=limit-base &&
           (base>=0xfef00000ull || base+bytes<=0xfee00000ull);
}

static bool overlap(uint64_t base, uint64_t bytes, uint64_t other, uint64_t length) {
    return base<other+length && other<base+bytes;
}

static bool validate(const struct vtd_layout *l) {
    if (!l || !l->arena || ((uintptr_t)l->arena & (PAGE-1)) ||
        l->physical_bits<32 || l->physical_bits>52 || l->pages<FIXED || l->pages>MAX_PAGES ||
        l->device_count>PCI_MAX_DEVICES || l->range_count>MAX_RANGES) return false;
    uintptr_t a=(uintptr_t)l->arena;
    size_t size=l->pages*PAGE;
    uint64_t limit=1ull<<l->physical_bits;
    if (size>UINTPTR_MAX-a || !span(l->physical,size,limit) ||
        !disjoint(a,size,(uintptr_t)l,sizeof *l) ||
        !disjoint(a,size,(uintptr_t)l->devices,l->device_count*sizeof *l->devices) ||
        !disjoint(a,size,(uintptr_t)l->ranges,l->range_count*sizeof *l->ranges)) return false;
    for (size_t i=0;i<l->device_count;++i) {
        const struct vtd_requester *dev=&l->devices[i];
        if (!dev->domain || (dev->vector && (dev->vector<32 || dev->vector==255)) ||
            (!dev->vector && dev->interrupt_index)) return false;
        for (size_t j=0;j<i;++j) {
            const struct vtd_requester *prior=&l->devices[j];
            if (prior->source==dev->source || prior->domain==dev->domain ||
                (dev->vector && prior->vector && (prior->vector==dev->vector ||
                 prior->interrupt_index==dev->interrupt_index))) return false;
        }
    }
    for (size_t i=0;i<l->range_count;++i) {
        const struct vtd_range *r=&l->ranges[i];
        const struct dma_mapping *m=&r->mapping;
        if (!span(m->iova,m->bytes,1ull<<48) || !span(m->physical,m->bytes,limit) ||
            m->bytes/PAGE>4096 || m->direction<DMA_TO_DEVICE || m->direction>DMA_BIDIRECTIONAL ||
            overlap(m->physical,m->bytes,l->physical,size)) return false;
        bool known=false;
        for (size_t j=0;j<l->device_count;++j)
            if (l->devices[j].source==r->source) known=true;
        if (!known) return false;
        for (size_t j=0;j<i;++j) {
            const struct dma_mapping *p=&l->ranges[j].mapping;
            if (overlap(m->physical,m->bytes,p->physical,p->bytes) ||
                (l->ranges[j].source==r->source && overlap(m->iova,m->bytes,p->iova,p->bytes)))
                return false;
        }
    }
    return true;
}

/* Only follow links just built in our cleared arena. Root and context
 * entries use bit zero, non-leaf translation entries use read and write. */
static uint64_t *child(const struct vtd_layout *l,size_t *used,uint64_t *entry,unsigned bits) {
    if (!*entry) {
        if (*used==l->pages) return 0;
        *entry=(l->physical+(*used)++*PAGE)|bits;
    }
    uint64_t address=*entry & ~4095ull;
    if ((*entry & 4095)!=bits || address<l->physical+FIXED*PAGE ||
        address>=l->physical+*used*PAGE) return 0;
    return l->arena+(address-l->physical)/sizeof(uint64_t);
}

static void clear(const struct vtd_layout *l) {
    for (size_t i=0;i<l->pages*WORDS;++i) l->arena[i]=0;
}

static size_t build(const struct vtd_layout *l, const struct vtd_requester *retire) {
    if (!validate(l)) return 0;
    clear(l);
    size_t used=FIXED;
    for (size_t i=0;i<l->device_count;++i) {
        const struct vtd_requester *dev=&l->devices[i];
        uint64_t *ctx=child(l,&used,&l->arena[2*(dev->source>>8)],1);
        if (!ctx) goto full;
        ctx+=2*(dev->source & 255);
        size_t first=used;
        uint64_t *top=child(l,&used,ctx,1);
        if (!top) goto full;
        ctx[1]=((uint64_t)dev->domain<<8)|2;
        if (dev->vector) {
            uint64_t *irq=l->arena+WORDS+2*dev->interrupt_index;
            irq[0]=((uint64_t)dev->vector<<16)|1;
            irq[1]=(1u<<18)|dev->source;
        }
        for (size_t j=0;j<l->range_count;++j) {
            if (l->ranges[j].source!=dev->source) continue;
            const struct dma_mapping *m=&l->ranges[j].mapping;
            for (uint64_t off=0;off<m->bytes;off+=PAGE) {
                uint64_t va=m->iova+off;
                uint64_t *table=top;
                for (unsigned shift=39;shift>12;shift-=9) {
                    table=child(l,&used,&table[(va>>shift)&511],3);
                    if (!table) goto full;
                }
                table[(va>>12)&511]=(m->physical+off)|m->direction;
            }
        }
        /* Generate a separate expected post-retirement image without
         * moving any peer table or recycling any page. Only the context
         * page is shared between requesters on a common bus. */
        if (dev==retire) {
            ctx[0]=ctx[1]=0;
            if (dev->vector) {
                uint64_t *irq=l->arena+WORDS+2*dev->interrupt_index;
                irq[0]=irq[1]=0;
            }
            for (size_t j=first*WORDS;j<used*WORDS;++j) l->arena[j]=0;
        }
    }
    return used;
full:
    clear(l);
    return 0;
}

size_t vtd_legacy_build(const struct vtd_layout *l) {
    return build(l,0);
}

size_t vtd_legacy_revoked(const struct vtd_layout *l, uint16_t source) {
    if (!validate(l)) return 0;
    for (size_t i=0;i<l->device_count;++i)
        if (l->devices[i].source==source) return build(l,&l->devices[i]);
    return 0;
}

bool vtd_legacy_batch(struct vtd_batch *batch, const struct vtd_requester *target,
                      uint64_t status, uint32_t token) {
    if (!batch || !status || status>>52 || (status&63) || !token ||
        (status>=0xfee00000 && status<0xfef00000)) return false;
    /* Context cache, IOTLB with both drains, interrupt cache, fenced wait. */
    struct vtd_batch out={{0x11,0,0xd2,0,4,0,((uint64_t)token<<32)|0x65,status}};
    if (target) {
        if (!target->domain || target->vector<32 || target->vector==255) return false;
        uint64_t did=(uint64_t)target->domain<<16;
        out.words[0]=((uint64_t)target->source<<32)|did|0x31;
        out.words[2]=did|0xe2;
        out.words[4]=((uint64_t)target->interrupt_index<<32)|0x14;
    }
    *batch=out;
    return true;
}
