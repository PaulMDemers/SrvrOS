/* Read-only Air6,2 extension to the inherited display survey. Never follow
 * a GGTT entry. A vacant range is an observation, not an allocation. */
#include <srvros/pmm.h>
#include <srvros/heap.h>

enum {
    TILE_PAGES = 6144 * 904 / 4096, TABLE_WORDS = 524288,
    SLOT = 0x14000000 / 4096, STEP = 2048, CHUNK = STEP * 4096,
};
_Static_assert(TILE_PAGES == 1356 && TILE_PAGES < STEP, "Air6,2 X tile geometry");
struct backing {
    uint32_t gc, base, table, top, tile, arb, passes, maps, words, checks, extra;
    uint32_t present, stolen, contiguous, first, occupied[2], enabled;
    uint64_t end, fence[32], ram, free, elapsed[2];
    bool used[512]; /* 8 MiB chunks below 4 GiB referenced by present PTEs */
    const char *result;
};

static bool memory_type(uint64_t base,uint64_t end,uint64_t type) {
    const struct limine_memmap_response *m=memmap_request.response;
    unsigned matches=0;
    if(!m || !m->entries || m->entry_count>4096 || base>=end)return false;
    for(unsigned i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if(!e || !e->length || e->base>UINT64_MAX-e->length)return false;
        if(e->base>=end || e->base+e->length<=base)continue;
        if(e->type!=type || e->base>base || e->base+e->length<end)return false;
        matches++;
    }
    return matches==1;
}

static bool bridges(struct survey *s,struct backing *b,bool initial) {
    const struct pci_device *host=pci_find_by_class(6,0),*pch=pci_find_by_class(6,1);
    if(!valid(s) || !host || host->bus || host->device || host->function ||
       !pch || pch->bus || pch->device!=31 || pch->function ||
       pci_read_config32(host,0)!=0x0a048086 || pci_read_config32(pch,0)!=0x9c438086)return false;
    uint32_t gc=pci_read_config16(host,0x50);
    uint32_t base=pci_read_config32(host,0xb0)&0xfff00000;
    uint32_t table=pci_read_config32(host,0xb4)&0xfff00000;
    uint32_t top=pci_read_config32(host,0xbc)&0xfff00000;
    if(initial){b->gc=gc;b->base=base;b->table=table;b->top=top;}
    unsigned gms=(gc>>3)&31;
    if(gc!=b->gc || base!=b->base || table!=b->table || top!=b->top ||
       pci_read_config16(s->gpu,0x50)!=gc || (pci_read_config32(s->gpu,0x5c)&0xfff00000)!=base ||
       ((gc>>8)&3)!=2 || !gms || gms>16 || !base || !table || top>APERTURE)return false;
    b->end=base+((uint64_t)gms<<25);
    return b->end<=top && table+0x200000ull<=top &&
        (table>=b->end || table+0x200000ull<=base);
}

static bool panel(const struct sample *r) {
    return r->wells[0]==0xc0000000 && r->wells[1]==0x40000000 &&
        r->wells[2]==0x40000000 && r->wells[3]==0x40000000 &&
        r->conf==0xc0000018 && r->ddi==0x82200000 && r->htotal==0x063f059f &&
        r->vtotal==0x039d0383 && r->vblank==r->vtotal && r->source==0x059f0383 &&
        r->control==0xd8004400 && r->stride==6144 && !r->linear && !r->surface &&
        !r->offset && !r->live;
}

static bool checkpoint(struct survey *s,struct backing *b) {
    struct sample r;
    if(!bridges(s,b,false) || !sample(s,&r) || !panel(&r))return false;
    b->checks++;
    return true;
}

/* One temporary page beyond the five pipe pages. Limit each mapping to
 * the 32 fence pairs, TILECTL, or one of the 512 read-only table pages. */
static uint32_t backing_word(struct backing *b,unsigned off) {
    b->words++;
#ifdef AIR62_SCANOUT_TEST
    return mock_read(off);
#else
    return *(volatile const uint32_t *)(WINDOW+4096*N(pages)+(off&4095));
#endif
}

static bool inspect(struct backing *b,unsigned page,uint32_t *snapshot,bool compare) {
    if(page==0x101000) {
        uint32_t value=backing_word(b,page);
        if(!compare)b->tile=value;
        return value!=UINT32_MAX && value==b->tile;
    }
    if(page==0x100000) {
        for(unsigned i=0;i<32;i++) {
            unsigned off=page+8*i;
            uint32_t hi=backing_word(b,off+4),lo=backing_word(b,off);
            if(hi==UINT32_MAX || lo==UINT32_MAX || hi!=backing_word(b,off+4))return false;
            uint64_t pair=((uint64_t)hi<<32)|lo;
            if(!compare){b->fence[i]=pair;b->enabled+=lo&1;}
            if(pair!=b->fence[i])return false;
        }
        return true;
    }
    unsigned start=(page-0x200000)/4;
    for(unsigned i=start;i<start+1024;i++) {
        uint32_t word=backing_word(b,0x200000+i*4);
        if(word==UINT32_MAX || (compare && snapshot[i]!=word))return false;
        if(compare)continue;
        snapshot[i]=word;
        for(unsigned j=0;j<2;j++)
            if(i-SLOT-j*STEP<STEP && word)b->occupied[j]++;
        if(!(word&1))continue;
        uint64_t pa=(word&0xfffff000ull)|((word&0x7f0ull)<<28);
        if(pa<0x100000000ull)b->used[pa/CHUNK]=true;
        if(i>=TILE_PAGES)continue;
        if(!i)b->first=word;
        b->present++;
        if(pa>=b->base && pa<b->end)b->stolen++;
        if(word==(uint64_t)b->first+4096*i)b->contiguous++;
    }
    return true;
}

static bool backing_page(struct survey *s,struct backing *b,bool *safe,unsigned page,
                         uint32_t *snapshot,bool compare) {
    uint64_t va=WINDOW+4096*N(pages),pa;
    if((page&4095) || (page!=0x100000 && page!=0x101000 && (page<0x200000 || page>=0x400000)) ||
       !valid(s) || vmm_virt_to_phys_in_space(s->root,va,&pa))return false;
    if(!vmm_map_page_in_space(s->root,va,MMIO+page,VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE)){
        *safe=false;return false;
    }
    b->maps++;
    bool ok=vmm_virt_to_phys_in_space(s->root,va,&pa) && pa==MMIO+page &&
        valid(s) && inspect(b,page,snapshot,compare);
    if(vmm_current_address_space()!=s->root || !vmm_unmap_page_in_space(s->root,va,&pa) ||
       pa!=MMIO+page || vmm_virt_to_phys_in_space(s->root,va,&pa))*safe=false;
    return ok && *safe;
}

static bool available(struct backing *b,uint64_t pa) {
    unsigned index=pa/CHUNK;
    return !b->used[index] && !b->used[index+1] &&
        memory_type(pa,pa+2*CHUNK,LIMINE_MEMMAP_USABLE) &&
        pmm_frames_have_tag(pa,2*STEP,PMM_FRAME_FREE);
}

static const char *survey_backing(struct survey *s,struct backing *b,bool *safe,uint32_t *snapshot) {
    if(!snapshot)return "scratch";
    if(s->pa!=APERTURE || s->kind!=LIMINE_MEMMAP_FRAMEBUFFER || s->pitch!=6144)return "layout";
    for(unsigned i=0;i<3;i++) {
        if(!panel(&s->row[i]))return "layout";
        if(i) {
            uint64_t dt=s->row[i].us-s->row[i-1].us;
            unsigned frames=s->row[i].frame-s->row[i-1].frame;
            if(dt<90000 || dt>250000 || frames<4 || frames>12)return "clock";
        }
    }
    if(!bridges(s,b,true))return "bridge";
    if(!memory_type(b->base,b->end,LIMINE_MEMMAP_RESERVED))return "reservation";
    for(unsigned pass=0;pass<2;pass++) {
        uint64_t start=timer_monotonic_us();
        if(!checkpoint(s,b))return "endpoint";
        uint32_t arb=reg(s,0,0);
        if(!pass)b->arb=arb;
        if(arb==UINT32_MAX || arb!=b->arb)return "arb";
        if(!backing_page(s,b,safe,0x100000,snapshot,pass) ||
           !backing_page(s,b,safe,0x101000,snapshot,pass))return "fences";
        for(unsigned page=0;page<512;page++) {
            if(!(page%32) && !checkpoint(s,b))return "endpoint";
            if(!backing_page(s,b,safe,0x200000+page*4096,snapshot,pass))return "table";
            if(timer_monotonic_us()-start>2000000)return "timeout";
        }
        if(!backing_page(s,b,safe,0x100000,snapshot,true) ||
           !backing_page(s,b,safe,0x101000,snapshot,true))return "fences";
        if(!checkpoint(s,b) || reg(s,0,0)!=arb)return "endpoint";
        b->elapsed[pass]=timer_monotonic_us()-start;
        if(!b->elapsed[pass] || b->elapsed[pass]>2000000)return "timeout";
        b->passes++;
    }
    b->free=pmm_free_frames();
    for(uint64_t pa=CHUNK;pa+2*CHUNK<=b->base && pa+2*CHUNK<=b->table;pa+=CHUNK) {
        if(available(b,pa)){b->ram=pa;break;}
    }
    if(b->present!=TILE_PAGES || b->stolen!=TILE_PAGES || b->contiguous!=TILE_PAGES ||
       (b->first&4095)!=1)return "front";
    /* X tiled, pitch in 128-byte units, 16 MiB firmware fence. */
    if(b->tile || (b->arb&(3u<<13)) || b->enabled!=1 || b->fence[0]!=0x00fff02f00000001ull)return "tiling";
    if(b->occupied[0] || b->occupied[1])return "occupied";
    if(b->free<2*STEP || !b->ram || !available(b,b->ram))return "ram";
    return "candidate";
}
