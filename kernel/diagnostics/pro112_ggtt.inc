/* Pro11,2 private observer. Full 2 MiB table of 32-bit Haswell
 * GGTT entries. Never dereference a decoded page or program a translation. */
#include <srvros/pmm.h>
#include "pro112_layout.h"
enum { LIVE=FRAME112_PAGES, FENCED=8704, APERTURE=65536, TABLE_PAGES=512, FULL=TABLE_PAGES*1024, RUN_LIMIT=128,
       STOLEN=0x7ba00000, TOP=0x7fa00000, TABLE=0x7b800000 };
static uint32_t entries112[FULL];
struct segment {
    unsigned present, stolen, duplicate, live_alias, breaks;
    uint64_t first,last,cache_mask;
};
struct ggtt_audit {
    struct segment part[4];
    unsigned runs, upper_longest, upper_start;
    uint64_t candidate, aperture_hash;
    bool rechecked;
    unsigned reads, passes, unique, longest, start;
    bool reserved_ram, reserved_table;
    uint64_t hash;
};
static bool bridge(const struct observation *o) {
    const struct pci_device *h=pci_find_by_class(6,0);
    return identity(o) && h && !h->bus && !h->device && !h->function &&
        pci_read_config32(h,0)==0x0d048086 && pci_read_config32(h,8)==0x06000008 &&
        pci_read_config32(h,0x50)==0x211 && pci_read_config32(h,0xb0)==(STOLEN|1) &&
        pci_read_config32(h,0xb4)==(TABLE|1) && pci_read_config32(h,0xbc)==(TOP|1) &&
        pci_read_config32(o->gpu,0x50)==0x211 && pci_read_config32(o->gpu,0x5c)==(STOLEN|1);
}
/* The validated Limine map must explicitly cover the whole range. */
static bool covered(const struct limine_memmap_response *m,uint64_t start,uint64_t end) {
    uint64_t next=start;
    for (unsigned i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        uint64_t stop=e->base+e->length;
        if (stop<=start || e->base>=end) continue;
        if (e->type!=LIMINE_MEMMAP_RESERVED || e->base>next || stop<=next ||
            (next!=start && e->base!=next)) return false;
        next=stop;
    }
    return next>=end;
}
static bool expected_plane(const struct snapshot *s) {
    if (s->pipe || s->ddi!=0x82010006 || s->conf!=0xc0000008 ||
        s->source!=0x0b3f0707 || s->plane[0]!=0x98000400 || s->plane[1] ||
        s->plane[2]!=11776 || s->plane[3] || s->plane[4] || s->plane[5] ||
        s->fence[0]!=1 || s->fence[1]!=0x021ff05b) return false;
    for (unsigned i=2;i<64;i+=2) if (s->fence[i]&1) return false;
    return true;
}
static uint32_t read_entry(unsigned i) {
#ifdef PRO112_HOST
    extern uint32_t pro112_test_pte(unsigned);
    return pro112_test_pte(i);
#else
    return *(volatile const uint32_t *)(WINDOW+4096*COUNT(pages)+4*i);
#endif
}
/* The decoded address is a numeric exclusion, not proof of DMA identity. */
static uint64_t decoded(uint32_t v) {
    return (v&0xfffff000ull)|((v&0x7f0ull)<<28);
}
static bool available(uint64_t base) {
    /* The PMM deliberately limits observation to 4096 frames per IRQ guard. */
    for (unsigned i=0;i<RAM112_PAGES;i+=4096) {
        unsigned count=RAM112_PAGES-i;
        if (!pmm_frames_have_tag(base+4096ull*i,count>4096 ? 4096 : count,PMM_FRAME_FREE)) return false;
    }
    return true;
}
static uint64_t find_candidate(const struct limine_memmap_response *m) {
    static uint8_t referenced[TABLE/4096/8];
    for (unsigned i=0;i<COUNT(referenced);i++) referenced[i]=0;
    for (unsigned i=0;i<FULL;i++) {
        uint32_t v=entries112[i];
        uint64_t page=decoded(v)/4096;
        if ((v&1) && page<TABLE/4096) referenced[page/8]|=1u<<(page%8);
    }
    for (unsigned n=0;n<m->entry_count;n++) {
        const struct limine_memmap_entry *e=m->entries[n];
        if (e->type!=LIMINE_MEMMAP_USABLE || e->base>=TABLE) continue;
        uint64_t base=(e->base+0x1fffff)&~0x1fffffull;
        if (!base) base=0x200000;
        uint64_t end=e->base+e->length;
        if (end>TABLE) end=TABLE;
        for (;base+RAM112_PAGES*4096<=end;base+=0x200000) {
            unsigned page=base/4096, i=0;
            for (;i<RAM112_PAGES;i++) if (referenced[(page+i)/8]&(1u<<((page+i)%8))) break;
            if (i==RAM112_PAGES && available(base)) return base;
        }
    }
    return 0;
}
/* Exact raw runs, split at the aperture boundary. Step is in 4 KiB pages.
 * Split at the low address wrap so the host can reconstruct raw words. */
static unsigned inventory(bool emit) {
    unsigned count=0;
    for (unsigned i=0;i<FULL;) {
        unsigned end=i<APERTURE ? APERTURE : FULL;
        uint32_t first=entries112[i];
        unsigned j=i+1,step=0;
        if (j<end && (first&1) && first<=UINT32_MAX-4096 &&
            entries112[j]==first+4096) step=1;
        while (j<end && first+4096ull*step*(j-i)==entries112[j]) j++;
        if (emit && count<RUN_LIMIT)
            console_printf("pro112-run: index=%u start=%u pages=%u raw=%x step=%u\n",
                (uint64_t)count,(uint64_t)i,(uint64_t)(j-i),(uint64_t)first,(uint64_t)step);
        count++;
        i=j;
    }
    return count;
}
static void summarize(struct ggtt_audit *a) {
    /* Track aliases only within the measured 64 MiB graphics reservation. */
    static uint8_t seen[(TOP-STOLEN)/4096];
    for (unsigned i=0;i<COUNT(seen);i++) seen[i]=0;
    unsigned gap=0;
    a->hash=14695981039346656037ull;
    for (unsigned i=0;i<FULL;i++) {
        uint32_t v=entries112[i];
        for (unsigned b=0;b<4;b++) a->hash=(a->hash^((v>>(8*b))&255))*1099511628211ull;
        if (i+1==APERTURE) a->aperture_hash=a->hash;
        if (i==APERTURE) gap=0;
        if (!(v&1)) {
            if (i>=APERTURE) {
                if (++gap>a->upper_longest) { a->upper_longest=gap; a->upper_start=i+1-gap; }
                continue;
            }
            if (i>=FENCED && ++gap>a->longest) { a->longest=gap; a->start=i+1-gap; }
            continue;
        }
        gap=0;
        struct segment *s=&a->part[i<LIVE ? 0 : i<FENCED ? 1 : i<APERTURE ? 2 : 3];
        /* As in haswell_backing_core.c, bit 11 is cache control. */
        uint64_t pa=decoded(v);
        if (!s->present) s->first=pa;
        else if (s->last+4096!=pa || !(entries112[i-1]&1)) s->breaks++;
        s->last=pa;
        s->present++;
        s->cache_mask|=1ull<<(((v>>1)&7)|((v>>8)&8));
        if (pa<STOLEN || pa>=TOP) continue;
        s->stolen++;
        unsigned index=(pa-STOLEN)/4096;
        if (seen[index]) s->duplicate++;
        else a->unique++;
        if (seen[index]==1) s->live_alias++;
        if (!seen[index]) seen[index]=i<LIVE ? 1 : 2;
    }
}
static const char *audit_ggtt(struct observation *o,const struct limine_memmap_response *m,
                              struct ggtt_audit *a) {
    if (!o->complete || !expected_plane(&o->s[1])) return "plane";
    if (!bridge(o)) return "bridge";
    a->reserved_ram=covered(m,STOLEN,TOP);
    a->reserved_table=covered(m,TABLE,STOLEN);
    const char *error=map_until(o,COUNT(pages)+TABLE_PAGES);
    if (error) return error;
    uint64_t start=timer_monotonic_us(),last=start;
    for (unsigned pass=0;pass<2;pass++) {
        struct snapshot s={0};
        if (!bridge(o) || !powered(&o->s[1],false)) return "changed";
        for (unsigned i=0;i<FULL;i++) {
            uint32_t v=read_entry(i);
            a->reads++;
            if (v==UINT32_MAX) return "ambiguous";
            if (!pass) entries112[i]=v;
            else if (v!=entries112[i]) return "unstable";
            if ((i&255)==255) {
                uint64_t now=timer_monotonic_us();
                if (now<last || now-start>1000000) return "timeout";
                last=now;
            }
        }
        if (!bridge(o) || sample(&s) || !same(&o->s[1],&s)) return "changed";
        if (!pass) a->candidate=find_candidate(m);
        else if (a->candidate) a->rechecked=available(a->candidate);
        a->passes++;
    }
    if (last==start) return "clock";
    summarize(a);
    a->runs=inventory(false);
    return "observed";
}
static void report_ggtt(const struct ggtt_audit *a,const char *status) {
    console_printf("pro112-ggtt: v=2 status=%s reads=%u passes=%u ram_reserved=%u table_reserved=%u hash=%x unique_stolen=%u gap_page=%u gap_pages=%u writes=0 ownership=0\n",
        status,(uint64_t)a->reads,(uint64_t)a->passes,(uint64_t)a->reserved_ram,
        (uint64_t)a->reserved_table,a->hash,(uint64_t)a->unique,(uint64_t)a->start,(uint64_t)a->longest);
    if (a->passes!=2 || !a->hash) return;
    console_printf("pro112-owner: runs=%u emitted=%u upper_gap_page=%u upper_gap_pages=%u aperture_hash=%x candidate=%x rechecked=%u reserved=0 pinned=0\n",
        (uint64_t)a->runs,(uint64_t)(a->runs>RUN_LIMIT ? RUN_LIMIT : a->runs),
        (uint64_t)a->upper_start,(uint64_t)a->upper_longest,a->aperture_hash,
        a->candidate,(uint64_t)a->rechecked);
    for (unsigned i=0;i<4;i++) {
        const struct segment *s=&a->part[i];
        console_printf("pro112-range: index=%u present=%u stolen=%u duplicate_stolen=%u live_alias_stolen=%u breaks=%u first=%x last=%x cache_mask=%x\n",
            (uint64_t)i,(uint64_t)s->present,(uint64_t)s->stolen,(uint64_t)s->duplicate,
            (uint64_t)s->live_alias,(uint64_t)s->breaks,s->first,s->last,s->cache_mask);
    }
    inventory(true);
}
