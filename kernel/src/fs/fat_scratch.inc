/* Transient journal for ordinary media. The locator is the first sector
 * of one of 32 deterministic clusters. Recovery can find it even when
 * the FAT mirrors disagree and the root directory is full. No locator
 * or body sector is ever allocated to the filesystem by this protocol. */
#define SCRATCH_PROBES 32u
#define SCRATCH_RUNS 28u

static unsigned probe_cluster(const struct volume *v,unsigned i) {
    unsigned n=v->g.clusters;
    if(i<8) return n+1-i;
    return 2+(unsigned)((uint64_t)(n-8)*(i-8)/24);
}
static uint32_t probe_sector(const struct volume *v,unsigned i) {
    return offset(v,probe_cluster(v,i))/v->g.sector;
}
static unsigned scratch_cluster(const struct volume *v,uint32_t sector) {
    return 2+((uint64_t)v->g.sector*sector-v->g.data)/v->g.unit;
}
static bool scratch_probe(const struct volume *v,unsigned c) {
    for(unsigned i=0;i<SCRATCH_PROBES;i++)
        if(probe_cluster(v,i)==c) return true;
    return false;
}
static bool scratch_tag(const uint8_t *p) {
    return identical(p,(const uint8_t *)"SRVRC002",8);
}

/* Inspect the raw allocation entries before treating a signature as a
 * locator. A file containing the same bytes must remain ordinary data. */
static bool raw_free(struct volume *v,unsigned c,bool *available) {
    uint8_t link[4];
    unsigned at=c*v->bits/8;
    *available=true;
    for(unsigned i=0;i<v->g.copies;i++) {
        uint64_t pos=i?v->g.mirror:v->g.table;
        if(!block_read(v->device,pos+at,link,v->bits==32?4:2)) return false;
        unsigned value=v->bits==32?le32(link)&0xfffffff:le16(link);
        if(v->bits==12) value=(value>>((c&1)*4))&0xfff;
        if(value) *available=false;
    }
    return true;
}

static bool scratch_decode(struct volume *v,const uint8_t *buf,uint32_t sector) {
    struct fat_journal *j=v->journal;
    const uint8_t *h=NULL;
    for(unsigned i=0;i<j->size;i+=j->size/2) {
        const uint8_t *half=buf+i;
        if(!blank(half+256,j->size/2-256)) return false;
        if(blank(half,256)) continue;
        if(!scratch_tag(half) || le32(half+8)!=j->identity || le32(half+20)!=sector ||
           le32(half+252)!=journal_crc(0,half,252) ||
           (h && !identical(h,half,256))) return false;
        h=half;
    }
    if(!h) return false;
    j->count=le32(h+12);
    j->digest=le32(h+16);
    j->locator=sector;
    unsigned runs=le32(h+24),used=0;
    if(!j->count || j->count>JOURNAL_LIMIT || !runs || runs>SCRATCH_RUNS ||
       !blank(h+28+runs*8,224-runs*8)) return false;
    uint64_t end=(v->g.data+(uint64_t)v->g.clusters*v->g.unit)/v->g.sector;
    unsigned previous=0;
    for(unsigned r=0;r<runs;r++) {
        uint32_t start=le32(h+28+r*8),n=le32(h+32+r*8);
        if(!n || n>1+2*j->count-used || start<v->g.data/v->g.sector ||
           (uint64_t)start+n>end || (used && start<=j->map[used-1])) return false;
        for(unsigned k=0;k<n;k++) {
            unsigned c=scratch_cluster(v,start+k);
            if(c!=previous) {
                bool available;
                if(!raw_free(v,c,&available) || !available) return false;
                previous=c;
            }
            if(start+k==offset(v,c)/v->g.sector && scratch_probe(v,c)) return false;
            j->map[used++]=start+k;
        }
    }
    return used==1+2*j->count;
}

static bool scratch_open(struct volume *v,uint8_t *buf) {
    if((v->g.copies==2 && !v->g.mirror) || v->g.clusters<SCRATCH_PROBES ||
       v->g.table_bytes>TABLE_LIMIT) return !v->writable;
    if(!block_read(v->device,0,buf,v->g.sector)) return false;
    unsigned identity=journal_crc(0,buf,v->g.sector);
    for(unsigned i=0;i<SCRATCH_PROBES;i++) {
        uint32_t sector=probe_sector(v,i);
        if(!block_read(v->device,(uint64_t)v->g.sector*sector,buf,v->g.sector)) return false;
        /* A deleted file may start with the magic. Require evidence of
         * a locator beyond the prefix before enforcing full validation. */
        bool first=scratch_tag(buf),second=scratch_tag(buf+v->g.sector/2);
        if(!first && !second) continue;
        const uint8_t *h=first?buf:buf+v->g.sector/2;
        if(!(first && second) && le32(h+8)!=identity && le32(h+20)!=sector) continue;
        bool available;
        if(!raw_free(v,probe_cluster(v,i),&available)) return false;
        if(!available) continue;
        if(v->pending) return false;
        v->journal=journal_alloc(v->g.sector);
        if(!v->journal) return false;
        v->journal->identity=identity;
        if(!scratch_decode(v,buf,sector)) return false;
        v->pending=true;
    }
    if(!v->pending && v->writable) {
        v->journal=journal_alloc(v->g.sector);
        if(!v->journal) return false;
        v->journal->identity=identity;
    }
    return true;
}

static bool scratch_available(struct volume *v,unsigned c) {
    unsigned bit=c-2;
    /* The live table includes new allocations. The bitmap excludes chains
     * being retired, which are still reachable until the commit is durable. */
    return !link_at(v,c) && !(v->seen[bit/8]&(1u<<(bit%8)));
}
static bool scratch_plan(struct volume *v,uint8_t *header) {
    struct fat_journal *j=v->journal;
    unsigned i=0;
    while(i<SCRATCH_PROBES && !scratch_available(v,probe_cluster(v,i))) i++;
    if(i==SCRATCH_PROBES) return false;
    j->locator=probe_sector(v,i);
    unsigned used=0,runs=0,needed=1+2*j->count;
    for(unsigned c=2;c<=v->g.clusters+1 && used<needed;c++) {
        if(!scratch_available(v,c)) continue;
        uint32_t start=offset(v,c)/v->g.sector;
        /* Keep all possible locators out of the body, even if a directory
         * sector or prior free-space contents resemble a commit marker. */
        for(unsigned s=scratch_probe(v,c);s<v->g.unit/v->g.sector && used<needed;s++) {
            uint32_t sector=start+s;
            if(!used || sector!=j->map[used-1]+1) {
                if(runs==SCRATCH_RUNS) return false;
                put32(header+28+runs*8,sector);
                runs++;
            }
            uint8_t *length=header+32+(runs-1)*8;
            put32(length,le32(length)+1);
            j->map[used++]=sector;
        }
    }
    if(used!=needed) return false;
    put32(header+20,j->locator);
    put32(header+24,runs);
    return true;
}

/* A recovered table must also leave every scratch sector free. */
static bool scratch_valid(struct volume *v) {
    struct fat_journal *j=v->journal;
    if(link_at(v,scratch_cluster(v,j->locator))) return false;
    for(unsigned i=0;i<1+2*j->count;i++)
        if(link_at(v,scratch_cluster(v,j->map[i]))) return false;
    return true;
}
