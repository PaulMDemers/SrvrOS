/* Pro11,2 private observer. Only the 256 MiB aperture's 32-bit Haswell
 * GGTT entries. Never dereference a decoded page or program a translation. */
enum { LIVE=5175, FENCED=8704, APERTURE=65536, TABLE_PAGES=64,
       STOLEN=0x7ba00000, TOP=0x7fa00000, TABLE=0x7b800000 };
static uint32_t entries112[APERTURE];
struct segment {
    unsigned present, stolen, duplicate, live_alias, breaks;
    uint64_t first,last,cache_mask;
};
struct ggtt_audit {
    struct segment part[3];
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
static void summarize(struct ggtt_audit *a) {
    /* Track aliases only within the measured 64 MiB graphics reservation. */
    static uint8_t seen[(TOP-STOLEN)/4096];
    for (unsigned i=0;i<COUNT(seen);i++) seen[i]=0;
    unsigned gap=0;
    a->hash=14695981039346656037ull;
    for (unsigned i=0;i<APERTURE;i++) {
        uint32_t v=entries112[i];
        for (unsigned b=0;b<4;b++) a->hash=(a->hash^((v>>(8*b))&255))*1099511628211ull;
        if (!(v&1)) {
            if (i>=FENCED && ++gap>a->longest) { a->longest=gap; a->start=i+1-gap; }
            continue;
        }
        gap=0;
        struct segment *s=&a->part[i<LIVE ? 0 : i<FENCED ? 1 : 2];
        /* As in haswell_backing_core.c, bit 11 is cache control. */
        uint64_t pa=(v&0xfffff000ull)|((v&0x7f0ull)<<28);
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
        for (unsigned i=0;i<APERTURE;i++) {
            uint32_t v=read_entry(i);
            a->reads++;
            if (v==UINT32_MAX) return "ambiguous";
            if (!pass) entries112[i]=v;
            else if (v!=entries112[i]) return "unstable";
            if ((i&255)==255) {
                uint64_t now=timer_monotonic_us();
                if (now<last || now-start>250000) return "timeout";
                last=now;
            }
        }
        if (!bridge(o) || sample(&s) || !same(&o->s[1],&s)) return "changed";
        a->passes++;
    }
    if (last==start) return "clock";
    summarize(a);
    return "observed";
}
static void report_ggtt(const struct ggtt_audit *a,const char *status) {
    console_printf("pro112-ggtt: v=1 status=%s reads=%u passes=%u ram_reserved=%u table_reserved=%u hash=%x unique_stolen=%u gap_page=%u gap_pages=%u writes=0 ownership=0\n",
        status,(uint64_t)a->reads,(uint64_t)a->passes,(uint64_t)a->reserved_ram,
        (uint64_t)a->reserved_table,a->hash,(uint64_t)a->unique,(uint64_t)a->start,(uint64_t)a->longest);
    if (a->passes!=2 || !a->hash) return;
    for (unsigned i=0;i<3;i++) {
        const struct segment *s=&a->part[i];
        console_printf("pro112-range: index=%u present=%u stolen=%u duplicate_stolen=%u live_alias_stolen=%u breaks=%u first=%x last=%x cache_mask=%x\n",
            (uint64_t)i,(uint64_t)s->present,(uint64_t)s->stolen,(uint64_t)s->duplicate,
            (uint64_t)s->live_alias,(uint64_t)s->breaks,s->first,s->last,s->cache_mask);
    }
}
