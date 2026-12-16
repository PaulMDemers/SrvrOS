/* A run may cross a sector or a fragmented directory chain. Plan the
 * complete insertion and its space requirements before dirtying media. */
struct insertion {
    struct entry *parent;
    uint16_t units[260];
    uint64_t slots[22]; /* up to 20 LFN fragments, alias and end marker */
    uint8_t raw[32];
    unsigned count,found,last,grow,charge;
    bool end;
    unsigned marker;
    char path[SRV_PATH_MAX];
};

static bool utf16_name(const char *name,struct insertion *p) {
    unsigned n=length(name),used=0;
    if(!n || n>SRV_NAME_MAX || name[n-1]=='.' || name[n-1]==' ') return false;
    const uint8_t *s=(const uint8_t *)name;
    while(*s) {
        unsigned c=*s++,extra=0;
        if(c>=128) {
            if(c<194 || c>244) return false;
            extra=c<224?1:c<240?2:3;
            c&=0x7f>>(extra+1);
            for(unsigned i=0;i<extra;i++) {
                if((*s&192)!=128) return false;
                c=(c<<6)|(*s++&63);
            }
            if((extra==2 && c<2048) || (extra==3 && c<65536)) return false;
        }
        if(!valid_char(c) || (c>=0xd800 && c<=0xdfff) || c==0xffff || c>0x10ffff) return false;
        if(c>=65536) {
            c-=65536;
            p->units[used++]=0xd800+(c>>10);
            c=0xdc00+(c&1023);
        }
        p->units[used++]=c;
    }
    if(used>255) return false;
    p->count=(used+12)/13;
    if(used%13) p->units[used++]=0;
    while(used%13) p->units[used++]=0xffff;
    return true;
}

static unsigned upper_alias(unsigned c) {
    if(c>='a' && c<='z') return c-32;
    return (c>='A' && c<='Z') || (c>='0' && c<='9')?c:'_';
}
static void numbered_alias(const char *name,unsigned number,uint8_t *raw) {
    const char *dot=NULL;
    for(const char *s=name;*s;s++) if(*s=='.') dot=s;
    for(unsigned i=0;i<11;i++) raw[i]=' ';
    unsigned digits=1;
    for(unsigned x=number;x>=10;x/=10) digits++;
    unsigned n=0;
    for(const char *s=name;*s && s!=dot && n<7-digits;s++)
        if(*s!=' ' && *s!='.') raw[n++]=upper_alias((uint8_t)*s);
    if(!n) raw[n++]='_';
    raw[n++]='~';
    for(unsigned i=digits;i;i--) { raw[n+i-1]='0'+number%10;number/=10; }
    if(dot) for(unsigned i=0;i<3 && dot[i+1];i++) raw[8+i]=upper_alias((uint8_t)dot[i+1]);
    raw[12]=0;
}
static bool alias_equal(const uint8_t *a,const uint8_t *b) {
    for(unsigned i=0;i<11;i++) if(lower(a[i])!=lower(b[i])) return false;
    return true;
}
static bool available_alias(struct volume *v,struct insertion *p) {
    char display[13];
    if(!short_name(p->raw,display)) return false;
    if(!p->parent->parent && alias_equal(v->label,p->raw)) return false;
    for(struct entry *e=v->head;e;e=e->next) {
        if(e->parent!=p->parent) continue;
        if(alias_equal(e->raw,p->raw) ||
           same_name(display,e->path+length(p->parent->path)+1)) return false;
    }
    return true;
}

/* Scan only live slots. After a zero marker stale entries must remain hidden.
 * Fixed FAT12/16 roots can fill their last slot but cannot grow. */
static bool find_run(struct volume *v,struct insertion *p) {
    unsigned c=p->parent->first,need=p->count+1,budget=SLOT_LIMIT;
    uint8_t buf[512];
    for(;;) {
        unsigned left=c?v->g.unit:v->g.roots*32;
        uint64_t pos=c?offset(v,c):v->g.fixed;
        p->last=c;
        while(left) {
            unsigned n=left>sizeof buf?sizeof buf:left;
            if(!block_read(v->device,pos,buf,n)) return false;
            for(unsigned i=0;i<n;i+=32) {
                if(!budget) return false;
                budget--;
                if(!p->end && !buf[i]) { p->end=true;p->marker=p->found+1; }
                if(!p->end && buf[i]!=0xe5) { p->found=0;continue; }
                p->slots[p->found++]=pos+i;
                if(p->end) p->charge++;
                if(p->found==need+(unsigned)p->end) {
                    if(p->end) p->charge--; /* old end marker already counted */
                    return true;
                }
            }
            left-=n;pos+=n;
        }
        if(!c) break;
        c=link_at(v,c);
        if(c>v->g.clusters+1) break;
    }
    if(p->end) p->charge--;
    if(p->found==need) { p->end=false;return true; }
    if(!p->last) return false;
    unsigned missing=need-p->found,per=v->g.unit/32;
    p->grow=(missing+per-1)/per;
    p->end=missing%per!=0;
    p->charge+=missing+p->end;
    return true;
}

static bool plan_name(struct volume *v,struct insertion *p,const char *path,
                      const struct entry *source) {
    unsigned n=length(path),start=n;
    if(n>=SRV_PATH_MAX) return false;
    while(start && path[start-1]!='/') start--;
    if(!start || start==n || vfs_lookup(path)) return false;
    copy(p->path,path);
    for(struct entry *e=v->head;e;e=e->next) {
        if(e!=source && same_name(e->path,path)) return false;
        if(e->directory && length(e->path)==start-1 && under(path,e->path)) p->parent=e;
    }
    if(!p->parent || (p->parent->raw[11]&1) ||
       (source && under(p->parent->path,source->path))) return false;
    const char *name=path+start;
    for(struct entry *e=v->head;e;e=e->next) {
        char existing[13];
        if(e->parent==p->parent && e!=source && short_name(e->raw,existing) &&
           same_name(existing,name)) return false;
    }
    if(!encode_name(name,p->raw) || !available_alias(v,p)) {
        if(!utf16_name(name,p)) return false;
        for(unsigned i=1;;i++) {
            if(i>NODE_LIMIT+1) return false;
            numbered_alias(name,i,p->raw);
            if(available_alias(v,p)) break;
        }
    }
    return find_run(v,p);
}

static void put_first(struct volume *v,uint8_t *raw,unsigned c) {
    if(v->bits==32) put16(raw+20,c>>16);
    put16(raw+26,c);
}
static unsigned allocate_directory(struct volume *v,const struct entry *parent) {
    unsigned c=2;
    while(c<=v->g.clusters+1 && link_at(v,c)) c++;
    if(c>v->g.clusters+1) return 0;
    uint8_t block[512]={0};
    if(parent) {
        for(unsigned i=0;i<2;i++) {
            uint8_t *d=block+i*32;
            for(unsigned j=0;j<11;j++) d[j]=j<=i?'.':' ';
            d[11]=16;
            put_first(v,d,i?(parent->parent?parent->first:0):c);
        }
    }
    for(unsigned i=0;i<v->g.unit;i+=512) {
        if(!store(v,offset(v,c)+i,block,512)) return 0;
        if(!i && parent) for(unsigned j=0;j<64;j++) block[j]=0;
    }
    set_link(v,c,end_marker(v));v->free--;
    return c;
}
static bool grow_directory(struct volume *v,struct insertion *p) {
    if(!p->grow) return true;
    for(unsigned i=0;i<p->grow;i++) {
        unsigned c=allocate_directory(v,NULL);
        if(!c) return false;
        set_link(v,p->last,c);p->last=c;
        for(unsigned j=0;j<v->g.unit && p->found<p->count+1+p->end;j+=32)
            p->slots[p->found++]=offset(v,c)+j;
    }
    return barrier(v) && flush_links(v);
}

static bool insert_name(struct volume *v,struct insertion *p,struct entry *e) {
    e->parent=p->parent;e->lfn=p->count;e->slot=p->slots[p->count];
    for(unsigned i=0;i<11;i++) e->raw[i]=p->raw[i];
    e->raw[12]=p->raw[12];
    uint8_t d[32]={0};
    /* Clear stale slots beyond the old end before exposing any of them. */
    if(p->marker) {
        for(unsigned i=p->marker;i<=p->count+p->end;i++)
            if(!store(v,p->slots[i],d,32)) return false;
        if(!barrier(v)) return false;
    }
    d[11]=15;d[13]=alias_sum(e->raw);
    for(unsigned i=0;i<p->count;i++) {
        unsigned seq=p->count-i;
        d[0]=seq|(i?0:64);
        for(unsigned j=0;j<13;j++) put16(d+positions[j],p->units[(seq-1)*13+j]);
        e->fragments[i]=p->slots[i];
        if(!store(v,e->fragments[i],d,32)) return false;
    }
    if(p->count && !barrier(v)) return false;
    return store(v,e->slot,e->raw,32) && barrier(v);
}

static bool retire_name(struct volume *v,const struct entry *e) {
    uint8_t deleted=0xe5;
    if(!store(v,e->slot,&deleted,1) || !barrier(v)) return false;
    for(unsigned i=0;i<e->lfn;i++)
        if(!store(v,e->fragments[i],&deleted,1)) return false;
    return !e->lfn || barrier(v);
}
