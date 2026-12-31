/* CPU0, IRQ exclusion. A file's open content object is its identity across
 * descriptors and fork. Cache operations that can yield hold the storage
 * owner, never the snapshot-read bypass. Group adjacent dirty pages into
 * bounded runs so a growing log doesn't publish metadata for every frame. */
#define CACHE_PAGE 65536ull
#define CACHE_RUN (16*CACHE_PAGE)
#define CACHE_SLOTS 16
#define CACHE_THRESHOLD (8*CACHE_RUN)

/* A reverse mapping exists only while a user PTE points at a file frame.
 * Keep these outside the private frame table: eviction must reach every
 * address space, including sleeping processes and partially torn down images. */
struct file_alias {
    struct file_alias *next;
    struct process *process;
    uint64_t page,frame;
};
static struct file_alias *pinned_aliases;

struct cache_run {
    struct file_alias *aliases;
    struct process_file_content *owner;
    uint8_t *bytes;
    uint64_t base,used;
    uint16_t present,dirty;
};
static struct cache_run file_cache[CACHE_SLOTS];
static uint64_t cache_clock;
static uint8_t gap_zeros[CACHE_RUN];

static void revoke_aliases(struct file_alias **link,struct process *p,uint64_t lo,uint64_t hi) {
    while (*link) {
        struct file_alias *a=*link;
        if (p && (a->process!=p || a->page<lo || a->page>=hi)) {
            link=&a->next;
            continue;
        }
#if !defined(SRVROS_PROCESS_HOST_TEST) || defined(SRVROS_CACHE_HOST_TEST)
        uint64_t frame;
        if (!vmm_unmap_file_page(a->process->address_space,a->page,&frame) ||
            frame!=a->frame) __builtin_trap(); /* Never recycle an aliased frame. */
        if (p) process_futex_invalidate_page(p,a->page);
#endif
        *link=a->next;
        kfree(a);
    }
}

static void forget_file_aliases(struct process *p,uint64_t lo,uint64_t hi) {
    for (unsigned i=0;i<CACHE_SLOTS;i++) revoke_aliases(&file_cache[i].aliases,p,lo,hi);
    revoke_aliases(&pinned_aliases,p,lo,hi);
}

static void cache_revoke(struct process_file_content *c) {
    for (unsigned i=0;i<CACHE_SLOTS;i++) if (file_cache[i].owner==c)
        revoke_aliases(&file_cache[i].aliases,NULL,0,0);
}

static bool cache_eligible(const struct vfs_node *node,uint64_t size) {
    return size>CACHE_THRESHOLD && exfat_range_supported(node);
}

static void cache_drop(struct process_file_content *c) {
    for (unsigned i=0;i<CACHE_SLOTS;i++) if (file_cache[i].owner==c) {
        revoke_aliases(&file_cache[i].aliases,NULL,0,0);
        vmm_file_release(file_cache[i].bytes,CACHE_RUN);
        file_cache[i]=(struct cache_run){0};
    }
    c->cursor=(struct file_cursor){0};
}

#if !defined(SRVROS_PROCESS_HOST_TEST) || defined(SRVROS_PRESSURE_HOST_TEST) || defined(SRVROS_CACHE_HOST_TEST)
/* The caller owns filesystem admission. No writeback, pinned mappings or
 * transient backing may be disturbed just to start another process. */
static uint64_t reclaim_clean_run(void) {
    struct cache_run *oldest = NULL;
    for (unsigned i=0; i<CACHE_SLOTS; ++i) {
        struct cache_run *r=&file_cache[i];
        if (!r->owner || !r->bytes || r->dirty || r->aliases || r->owner->failed ||
            r->owner->dirty || r->owner->writeback.active) continue;
        if (!oldest || r->used < oldest->used) oldest=r;
    }
    if (!oldest) return 0;
    vmm_file_release(oldest->bytes, CACHE_RUN);
    *oldest=(struct cache_run){0};
    return CACHE_RUN/PAGE_SIZE;
}
#endif

static int64_t cache_write_run(struct process_file_content *c,uint64_t pos,
    uint8_t *data,uint64_t length) {
    int64_t rc=exfat_range(c->node,&c->cursor,RANGE_WRITE,pos,data,length);
    if (rc<0) {
        if (rc==SRV_ERR_IO) c->failed=true;
        return rc;
    }
    if (pos+length>c->committed_size) c->committed_size=pos+length;
    return 0;
}

static int64_t cache_fill_gap(struct process_file_content *c,uint64_t end) {
    while (end>c->committed_size) {
        uint64_t count=end-c->committed_size;
        if (count>CACHE_RUN) count=CACHE_RUN;
        int64_t rc=cache_write_run(c,c->committed_size,gap_zeros,count);
        if (rc<0) return rc;
    }
    return 0;
}

static int64_t cache_drain(struct process_file_content *c) {
    /* Drain in file order, including dirty windows older than the victim.
     * This prevents publishing a zero gap over a still-cached earlier append. */
    for (;;) {
        struct cache_run *r=NULL;
        for (unsigned i=0;i<CACHE_SLOTS;i++) {
            struct cache_run *p=&file_cache[i];
            if (p->owner==c && p->dirty && (!r || p->base<r->base)) r=p;
        }
        if (!r) return cache_fill_gap(c,c->size);
        while (r->dirty) {
            unsigned first=__builtin_ctz((unsigned)r->dirty),last=first+1;
            while (last<16 && (r->dirty & (1u<<last))) last++;
            uint64_t pos=r->base+first*CACHE_PAGE,end=r->base+last*CACHE_PAGE;
            if (end>c->size) end=c->size;
            int64_t rc=cache_fill_gap(c,pos);
            if (rc<0) return rc;
            rc=cache_write_run(c,pos,r->bytes+first*CACHE_PAGE,end-pos);
            if (rc<0) return rc;
            r->dirty &= ~((1u<<last)-1u);
        }
    }
}

static int64_t cache_flush(struct process_file_content *c) {
    if (c->failed) return SRV_ERR_IO;
    if (c->writeback.active) return SRV_ERR_BUSY;
    c->writeback.active=true;
    /* Close the write window before the first backend service turn.
     * The next store must fault and dirty the page again after sync. */
    if (c->dirty) cache_revoke(c);
    int64_t rc=cache_drain(c);
    c->writeback.active=false;
    if (!rc) c->dirty=false;
    return rc;
}

static int64_t cache_page(struct process_file_content *c,uint64_t pos,bool replace,
    struct cache_run **out) {
    uint64_t base=pos & ~(CACHE_RUN-1);
    struct cache_run *r=NULL;
    for (unsigned i=0;i<CACHE_SLOTS;i++) {
        struct cache_run *p=&file_cache[i];
        if (p->owner==c && p->base==base) {r=p;break;}
        if (!p->owner || !r || (r->owner && p->used<r->used)) r=p;
    }
    if (r->owner!=c || r->base!=base) {
        /* One file with a full or failing volume must not strand the other
         * slots. Leave its dirty pages resident and try a different owner. */
        unsigned skipped=0;
        while (r->dirty) {
            int64_t rc=cache_flush(r->owner);
            if (!rc) break;
            if (r->owner==c) return rc;
            struct cache_run *next=NULL;
            for (unsigned i=0;i<CACHE_SLOTS;i++) {
                struct cache_run *p=&file_cache[i];
                if (p->owner==r->owner) skipped |= 1u<<i;
                if (!(skipped & (1u<<i)) && (!next || p->used<next->used)) next=p;
            }
            if (!next) return rc;
            r=next;
        }
        revoke_aliases(&r->aliases,NULL,0,0);
        /* Use dedicated frame-backed windows. No user PTE aliases heap data. */
        if (!r->bytes) r->bytes=vmm_file_extend(
            PROCESS_MAX_READ_FILES+PROCESS_MAX_WRITE_FILES+(r-file_cache),NULL,0,CACHE_RUN);
        if (!r->bytes) return SRV_ERR_NOMEM;
        r->owner=c;r->base=base;r->present=r->dirty=0;
    }
    r->used=++cache_clock;
    unsigned page=(pos-base)/CACHE_PAGE;
    if (!(r->present & (1u<<page))) {
        uint64_t start=base+page*CACHE_PAGE;
        uint8_t *dst=r->bytes+page*CACHE_PAGE;
        if (!replace) {
            uint64_t n=start<c->committed_size?c->committed_size-start:0;
            if (n>CACHE_PAGE) n=CACHE_PAGE;
            if (n) {
                int64_t rc=exfat_range(c->node,&c->cursor,RANGE_READ,start,dst,n);
                if (rc<0) return rc;
            }
            for (uint64_t j=n;j<CACHE_PAGE;j++) dst[j]=0;
        }
        r->present |= 1u<<page;
    }
    *out=r;
    return 0;
}

/* User stores can reach the padding in the last mapped 4 KiB page.
 * It is neither file data nor the contents of a future zero-filled gap. */
static void cache_zero_padding(struct process_file_content *c) {
    if (!(c->size%PAGE_SIZE)) return;
    for (unsigned i=0;i<CACHE_SLOTS;i++) {
        struct cache_run *r=&file_cache[i];
        if (r->owner!=c || c->size<r->base || c->size>=r->base+CACHE_RUN) continue;
        uint64_t start=c->size-r->base;
        if (r->present & (1u<<(start/CACHE_PAGE)))
            for (uint64_t j=start;j<page_up(start);j++) r->bytes[j]=0;
        break;
    }
}

static int64_t cache_transfer(struct process_file_content *c,uint64_t pos,
    uint8_t *dst,const uint8_t *src,uint64_t length) {
    if (c->writeback.active) return SRV_ERR_BUSY;
    if (c->failed) return SRV_ERR_IO;
    uint64_t done=0;
    while (done<length) {
        uint64_t n=CACHE_PAGE-pos%CACHE_PAGE;
        if (n>length-done) n=length-done;
        struct cache_run *r;
        int64_t rc=cache_page(c,pos,src && n==CACHE_PAGE,&r);
        if (rc<0) return done?(int64_t)done:rc;
        uint8_t *data=r->bytes+(pos-r->base);
        if (src) {
            if (pos>c->size) cache_zero_padding(c);
            copy_bytes(data,src+done,n);
            r->dirty |= 1u<<((pos-r->base)/CACHE_PAGE);
            if (pos+n>c->size) c->size=pos+n;
            content_mutated(c);
        } else copy_bytes(dst+done,data,n);
        done+=n;pos+=n;
    }
    return (int64_t)done;
}

static int64_t cache_resize(struct process_file_content *c,uint64_t length) {
    if (c->failed) return SRV_ERR_IO;
    if (length==c->size) return 0;
    /* Never allocate the discarded suffix on disk. Even after an ENOSPC
     * eviction a caller can shrink back to a previously durable length. */
    if (length<c->committed_size) {
        int64_t rc=exfat_range(c->node,&c->cursor,RANGE_SHRINK,length,NULL,0);
        if (rc<0) {
            if (rc==SRV_ERR_IO) c->failed=true;
            return rc;
        }
        c->committed_size=length;
    }
    if (length>c->size) cache_zero_padding(c);
    if (!length) cache_drop(c);
    else if (length<c->size) for (unsigned i=0;i<CACHE_SLOTS;i++) {
        struct cache_run *r=&file_cache[i];
        if (r->owner!=c || r->base+CACHE_RUN<=length) continue;
        uint64_t keep=length>r->base?length-r->base:0;
        unsigned pages=(keep+CACHE_PAGE-1)/CACHE_PAGE;
        r->present &= (1u<<pages)-1u;
        r->dirty &= r->present;
        if (keep%CACHE_PAGE && (r->present & (1u<<(pages-1))))
            for (uint64_t j=keep;j<pages*CACHE_PAGE;j++) r->bytes[j]=0;
    }
    c->size=length;content_mutated(c);
    return 0;
}
