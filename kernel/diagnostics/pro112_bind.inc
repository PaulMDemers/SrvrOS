/* Boot CPU only. The journal is the immutable, retired observer snapshot.
 * No device address, store callback or hardware publication path. */
enum { SLOT112=0x14000000/4096, WORDS112=((LIVE+1023)/1024)*1024 };
_Static_assert(SLOT112>(unsigned)APERTURE && APERTURE>FENCED && SLOT112%1024==0 &&
               SLOT112+WORDS112<FULL, "upper GGTT slot and neighbor bounds");
static struct {
    uint64_t candidate, generation, original;
    unsigned used;
    /* Include the preceding word, unused portion of page six and next word. */
    uint32_t copy[WORDS112+2];
} lease112;

static uint64_t hash112(const uint32_t *words,unsigned count) {
    uint64_t hash=14695981039346656037ull;
    for (unsigned i=0;i<count;i++)
        for (unsigned j=0;j<4;j++)
            hash=(hash^((words[i]>>(8*j))&255))*1099511628211ull;
    return hash;
}

static bool plan112(const struct ggtt_audit *a,const struct snapshot *s) {
    uint64_t base=a->candidate;
    if (lease112.candidate || !base || base%2097152 || base>TABLE-LIVE*4096 ||
        !a->rechecked || !a->reserved_ram || !a->reserved_table ||
        a->passes!=2 || !a->runs || a->runs>RUN_LIMIT ||
        !expected_plane(s) || s->plane[6] || s->plane[7] ||
        hash112(entries112,FULL)!=a->hash) return false;
    for (unsigned i=0;i<FULL;i++) {
        uint32_t word=entries112[i];
        uint64_t pa=decoded(word);
        if (!(word&1) || (pa>=base && pa<base+LIVE*4096ull)) return false;
        if (i<FENCED && word!=STOLEN+i*4096+1) return false;
        if (i>=APERTURE && word!=entries112[0]) return false;
    }
    lease112.candidate=base;
    lease112.original=a->hash;
    for (unsigned i=0;i<COUNT(lease112.copy);i++)
        lease112.copy[i]=entries112[SLOT112-1+i];
    return true;
}

static bool matches112(unsigned n) {
    for (unsigned i=0;i<COUNT(lease112.copy);i++) {
        uint32_t expected=i && i<=n ? lease112.candidate+(i-1)*4096+1 : entries112[SLOT112-1+i];
        if (lease112.copy[i]!=expected) return false;
    }
    return true;
}

static bool apply112(uint64_t generation,unsigned n) {
    if (!generation || !lease112.candidate || lease112.generation || lease112.used ||
        n>LIVE || !matches112(0)) return false;
    lease112.generation=generation;
    while (lease112.used<n) {
        unsigned i=lease112.used++;
        lease112.copy[i+1]=(uint32_t)lease112.candidate+4096*i+1;
    }
    return matches112(n);
}

static bool undo112(uint64_t generation) {
    if (!generation || lease112.generation!=generation || lease112.used>LIVE ||
        !matches112(lease112.used)) return false;
    while (lease112.used) {
        unsigned i=--lease112.used;
        lease112.copy[i+1]=entries112[SLOT112+i];
    }
    if (!matches112(0)) return false;
    lease112.generation=0;
    return true;
}

/* Called with the verified PMM ticket outside the IRQ guard. */
bool pro112_bind_begin(uint64_t base,uint64_t generation) {
    if (!lease112.candidate) return true;
    if (base!=lease112.candidate || !apply112(generation,LIVE/2) ||
        !undo112(generation) || !apply112(generation,LIVE) ||
        apply112(generation,1) || undo112(generation^(1ull<<63))) return false;
    console_printf("pro112-bind: v=1 mode=ram first=%u pages=%u base=%x ticket=%u partial=%u bound=%x ownership=0 gpu_writes=0\n",
        (uint64_t)SLOT112,(uint64_t)LIVE,base,generation,(uint64_t)(LIVE/2),
        hash112(lease112.copy,COUNT(lease112.copy)));
    return true;
}

bool pro112_bind_end(uint64_t base,uint64_t generation) {
    if (!lease112.candidate) return true;
    if (base!=lease112.candidate || lease112.used!=LIVE ||
        hash112(entries112,FULL)!=lease112.original || !undo112(generation)) return false;
    console_printf("pro112-unbind: mode=ram ticket=%u restored=%u checked=%u hash=%x gpu_writes=0\n",
        generation,(uint64_t)LIVE,(uint64_t)COUNT(lease112.copy),
        hash112(lease112.copy,COUNT(lease112.copy)));
    lease112.candidate=0;
    return true;
}
