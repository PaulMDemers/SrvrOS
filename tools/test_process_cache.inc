/* Real process cache and descriptor operations with a faultable range disk. */
static uint8_t *cache_disk;
static unsigned cache_reads,cache_writes;
static int range_fault;

bool exfat_range_supported(const struct vfs_node *node) {
    return cache_disk && node==&fixture_node;
}
uint64_t exfat_range_limit(const struct vfs_node *node) {
    assert(exfat_range_supported(node));
    return 40*CACHE_RUN;
}
int64_t exfat_range(const struct vfs_node *node,struct file_cursor *cursor,
    enum file_range_op op,uint64_t pos,void *data,uint64_t count) {
    (void)cursor;
    assert(pos<=node->size && count<=CACHE_RUN && pos+count<=exfat_range_limit(node));
    if (range_fault) return range_fault;
    if (op==RANGE_READ) {
        assert(pos+count<=node->size);
        memcpy(data,cache_disk+pos,count);cache_reads++;
    } else if (op==RANGE_WRITE) {
        memcpy(cache_disk+pos,data,count);cache_writes++;
        if (pos+count>node->size) fixture_node.size=pos+count;
    } else fixture_node.size=pos;
    return 0;
}

static void cache_regression(void) {
    clear_process(&subject);opening=fixture_exists=true;
    struct vfs_node *node=&fixture_node;
    cache_disk=calloc(40,CACHE_RUN);assert(cache_disk);
    node->size=32*CACHE_RUN;
    for (unsigned i=0;i<32;i++) cache_disk[i*CACHE_RUN]=i+1;
    int reader=process_open_node(&subject,node);
    int writer=process_file_open_write(&subject,node->path,SRV_OPEN_WRITE|SRV_OPEN_READ);
    assert(reader==3 && writer==4 && process_read_cached(subject.files[reader].handle));
    struct process_file_content *c=content_find(node->path);
    assert(c && c->cached && !c->data && !c->capacity);
    uint8_t b[4];
    fail_alloc=true;
    assert(process_file_read(&subject,reader,b,1)==SRV_ERR_NOMEM);
    fail_alloc=false;
    assert(process_file_read(&subject,reader,b,1)==1 && b[0]==1);
    assert(process_file_pread(&subject,reader,b,1,0)==1 && b[0]==1 && cache_reads==1);
    c->writeback.active=true;
    assert(!reclaim_clean_run());
    c->writeback.active=false;
    assert(reclaim_clean_run()==CACHE_RUN/PAGE_SIZE && !reclaim_clean_run());
    cache_reads=0;
    assert(process_file_pread(&subject,reader,b,1,0)==1 && b[0]==1 && cache_reads==1);
    for (unsigned i=0;i<CACHE_SLOTS;i++) {
        uint8_t v=i+90;
        assert(process_file_pwrite(&subject,writer,&v,1,i*CACHE_RUN+1)==1);
    }
    assert(!cache_writes && cache_reads==CACHE_SLOTS && !reclaim_clean_run());
    range_fault=SRV_ERR_NOSPC;
    assert(process_file_pread(&subject,reader,b,1,20*CACHE_RUN)==SRV_ERR_NOSPC);
    assert(c->dirty && !c->failed && !cache_writes);
    assert(process_file_read(&subject,reader,b,1)==1 && b[0]==90);
    range_fault=0;
    assert(process_file_pread(&subject,reader,b,1,20*CACHE_RUN)==1 && b[0]==21);
    assert(cache_writes==CACHE_SLOTS);
    for (unsigned i=0;i<CACHE_SLOTS;i++) {
        assert(cache_disk[i*CACHE_RUN]==i+1 && cache_disk[i*CACHE_RUN+1]==i+90);
    }
    uint64_t edge=33*CACHE_RUN;
    assert(process_file_pwrite(&subject,writer,(uint8_t *)"ABCD",4,edge-2)==4);
    assert(process_file_pread(&subject,reader,b,4,edge-2)==4 && !memcmp(b,"ABCD",4));
    assert(!process_file_flush(&subject,writer) && !memcmp(cache_disk+edge-2,"ABCD",4));
    assert(process_file_truncate(&subject,writer,INT64_MAX)==SRV_ERR_FBIG);
    /* Keep a dirty prefix, discard dirty suffix pages without a write,
     * then evict and reload the partial EOF page. */
    assert(process_file_pwrite(&subject,writer,(uint8_t *)"Z",1,edge-2)==1);
    assert(process_file_pwrite(&subject,writer,(uint8_t *)"Y",1,edge+CACHE_RUN)==1);
    range_fault=SRV_ERR_NOSPC;
    assert(!process_file_truncate(&subject,writer,edge+2));
    assert(process_file_truncate(&subject,writer,edge-1)==SRV_ERR_NOSPC);
    assert(c->size==edge+2);
    range_fault=0;
    assert(!process_file_truncate(&subject,writer,edge-1));
    assert(!process_file_truncate(&subject,writer,edge+2));
    assert(process_file_pread(&subject,reader,b,4,edge-2)==4 && !memcmp(b,"Z\0\0\0",4));
    assert(!process_file_close(&subject,reader) && !process_file_close(&subject,writer));
    assert(node->size==edge+2 && !memcmp(cache_disk+edge-2,"Z\0\0\0",4));
    for (unsigned i=0;i<CACHE_SLOTS;i++) assert(!file_cache[i].owner && !file_cache[i].bytes);
    free(cache_disk);cache_disk=NULL;node->size=0;opening=false;
    puts("process-cache: PASS bounded eviction, hits, failed writeback, shared reads, EOF and shrink/regrow");
}

/* Model user translations with host addresses. No host mapping owns a frame. */
static struct model_alias {
    uint64_t root,va,frame,flags;
} aliases[32];
static bool refuse_pte;

static struct model_alias *translation(uint64_t root,uint64_t va) {
    for (unsigned i=0;i<32;i++) if (aliases[i].root==root && aliases[i].va==va) return &aliases[i];
    return NULL;
}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t frame,uint64_t flags) {
    assert(root && !translation(root,va) && (flags & VMM_PAGE_USER));
    if (refuse_pte) return false;
    struct model_alias *a=translation(0,0);
    assert(a);
    *a=(struct model_alias){root,va,frame,flags};
    return true;
}
bool vmm_protect_page_in_space(uint64_t root,uint64_t va,uint64_t flags) {
    struct model_alias *a=translation(root,va);
    assert(a);
    a->flags=flags;
    return true;
}

static void demand_regression(void) {
    static struct process peer;
    clear_process(&subject);
    clear_process(&peer);
    subject.address_space=1;
    peer.address_space=2;
    const uint64_t base=USER_MMAP_BASE;
    cache_disk=calloc(40,CACHE_RUN);
    assert(cache_disk);
    fixture_node.size=32*CACHE_RUN;
    struct process_file_content *c=content_acquire(&fixture_node,fixture_node.path,NULL,fixture_node.size);
    assert(c && c->cached);
    struct process_mmap_region *r=subject.mmap_regions;
    *r=(struct process_mmap_region){.used=true,.demand=true,.shared=c,.may_write=true,
        .base=base,.length=c->size,.protection=SRV_PROT_READ|SRV_PROT_WRITE};
    retain_region(r);
    peer.mmap_regions[0]=*r;
    retain_region(peer.mmap_regions);
    range_fault=SRV_ERR_IO;
    assert(!file_fault(&subject,base,false,false) && !translation(1,base));
    range_fault=0;
    refuse_pte=true;
    assert(!file_fault(&peer,base,true,false) && !c->dirty && !translation(2,base));
    refuse_pte=false;
    assert(!file_fault(&subject,base,false,true));
    assert(file_fault(&subject,base,false,false) && file_fault(&peer,base,false,false));
    struct model_alias *a=translation(1,base);
    assert(!reclaim_clean_run());
    assert(a && !(a->flags & VMM_PAGE_WRITABLE) && a->frame==translation(2,base)->frame);
    assert(file_fault(&subject,base,true,false) && (a->flags & VMM_PAGE_WRITABLE));
    *(uint8_t *)a->frame=42;
    range_fault=SRV_ERR_NOSPC;
    assert(content_flush(c)==SRV_ERR_NOSPC && !translation(1,base) && !translation(2,base));
    assert(c->dirty && !cache_disk[0]);
    range_fault=0;
    assert(!content_flush(c) && cache_disk[0]==42);
    assert(file_fault(&subject,base,false,false) && file_fault(&peer,base,false,false));
    for (unsigned i=1;i<=CACHE_SLOTS;i++)
        assert(file_fault(&subject,base+i*CACHE_RUN,false,false));
    assert(!translation(1,base) && !translation(2,base));
    assert(protect_views(&subject,base+PAGE_SIZE,base+2*PAGE_SIZE,SRV_PROT_NONE));
    assert(!file_fault(&subject,base+PAGE_SIZE,false,false));
    assert(subject.mmap_regions[1].offset==2*PAGE_SIZE);
    assert(file_fault(&subject,base+2*PAGE_SIZE,true,false));
    *(uint8_t *)translation(1,base+2*PAGE_SIZE)->frame=43;
    assert(!subject.mapping_count && !peer.mapping_count);
    forget_file_aliases(&subject,base,base+c->size);
    mmap_forget_range(&subject,base,c->size);
    mmap_forget_range(&peer,base,c->size);
    assert(c->refs==1 && !c->mapped_regions && !content_release(c));
    assert(cache_disk[2*PAGE_SIZE]==43);
    free(cache_disk);cache_disk=NULL;fixture_node.size=0;
    puts("demand: PASS failed fill/PTE, shared aliases, write upgrade, sync retry, eviction and splits");
}
