/* ext2/3/4 HTree major hashes. Arithmetic wraps at 32 bits. Each input
 * group uses the remaining byte count for padding, including partial words. */
static void dx_half(unsigned state[4],const unsigned x[8]) {
    static const uint8_t order[3][8]={{0,1,2,3,4,5,6,7},{1,3,5,7,0,2,4,6},{3,7,2,6,1,5,0,4}};
    static const uint8_t rotate[3][4]={{3,7,11,19},{3,5,9,13},{3,9,11,15}};
    unsigned a=state[0],b=state[1],c=state[2],d=state[3];
    for(unsigned r=0;r<3;r++) for(unsigned i=0;i<8;i++) {
        unsigned f=r==0?((b&c)|(~b&d)):r==1?((b&c)|(b&d)|(c&d))+0x5a827999u:
                     (b^c^d)+0x6ed9eba1u;
        unsigned y=a+f+x[order[r][i]],s=rotate[r][i%4];
        a=d;d=c;c=b;b=(y<<s)|(y>>(32-s));
    }
    state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;
}
static void dx_tea(unsigned state[4],const unsigned x[8]) {
    unsigned a=state[0],b=state[1],sum=0;
    for(unsigned i=0;i<16;i++) {
        sum+=0x9e3779b9u;
        a+=((b<<4)+x[0])^(b+sum)^((b>>5)+x[1]);
        b+=((a<<4)+x[2])^(a+sum)^((a>>5)+x[3]);
    }
    state[0]+=a;state[1]+=b;
}
static unsigned dx_hash(struct volume *v,unsigned version,const uint8_t *name,unsigned len) {
    bool positive=version>=3 || v->unsigned_hash;
    unsigned kind=version%3,hash;
    if(!kind) {
        unsigned a=0x12a3fe2d,b=0x37abe8f9;
        for(unsigned i=0;i<len;i++) {
            unsigned byte=positive?name[i]:(int8_t)name[i];
            unsigned t=b+(a^(byte*7152373u));
            if(t>>31) t-=0x7fffffff;
            b=a;a=t;
        }
        hash=a<<1;
    } else {
        unsigned state[4]={0x67452301,0xefcdab89,0x98badcfe,0x10325476};
        if(v->hash_seed[0]|v->hash_seed[1]|v->hash_seed[2]|v->hash_seed[3])
            for(unsigned i=0;i<4;i++) state[i]=v->hash_seed[i];
        while(len) {
            unsigned x[8],pad=len*0x01010101u;
            for(unsigned i=0;i<(kind==1?8u:4u);i++) {
                x[i]=pad;
                for(unsigned j=0;j<4 && len;j++,len--,name++) {
                    unsigned byte=positive?*name:(int8_t)*name;
                    x[i]=(x[i]<<8)+byte;
                }
            }
            if(kind==1) dx_half(state,x);else dx_tea(state,x);
        }
        hash=state[kind==1];
    }
    hash&=~1u;
    return hash==0xfffffffeu?hash-2:hash;
}

/* The first key is implicit. Odd boundaries continue a collision from
 * the preceding leaf, so an even query starts in the first such leaf. */
struct dx_path { unsigned version,root,node,index,leaf; };
static unsigned dx_select(const uint8_t *table,unsigned hash) {
    unsigned i=0;
    while(i+1<le16(table+2) && le32(table+8*(i+1))<=hash) i++;
    return i;
}
static bool dx_route(struct volume *v,struct inode *dir,const char *name,
                     uint8_t *buf,struct dx_path *path) {
    if(!read_block(v,dir->map[0],buf) || buf[28]>5 || buf[30]>1 ||
       !ext4_dx_header(v,dir,buf,32)) return false;
    path->version=buf[28];
    unsigned hash=dx_hash(v,path->version,(const uint8_t *)name,length(name));
    path->root=dx_select(buf+32,hash);
    unsigned b=le32(buf+36+8*path->root);
    if(!b || b>=dir->count) return false;
    path->node=0;path->index=path->root;
    if(buf[30]) {
        path->node=b;
        if(!read_block(v,dir->map[b],buf) || !ext4_dx_header(v,dir,buf,8)) return false;
        path->index=dx_select(buf+8,hash);
        b=le32(buf+12+8*path->index);
        if(!b || b>=dir->count) return false;
    }
    path->leaf=b;
    return true;
}
static bool dx_store(struct volume *v,struct inode *dir,unsigned logical,uint8_t *buf) {
    unsigned off=logical?8:32;
    if(v->metadata_csum) {
        unsigned crc=jbd_crc32c(dir->seed,buf,off+8*le16(buf+off+2));
        put32(buf+v->unit-8,0);
        put32(buf+v->unit-4,ext4_number_crc(ext4_number_crc(crc,0),0));
    }
    return store_block(v,dir->map[logical],buf);
}

/* Append logical blocks and replace only pointer/extent metadata. The
 * existing leaves keep their physical addresses throughout the edit. */
static struct inode *dx_grow(struct volume *v,struct inode *old,unsigned add,uint8_t *buf) {
    if(v->fc_capture) return fc_grow(v,old,add);
    unsigned n=old->count+add;
    if(add>MAP_LIMIT-v->mapped || add*v->unit>DIRECTORY_LIMIT-v->dir_bytes) return NULL;
    struct inode *f=new_map(v,n,true);
    if(!f) return NULL;
    *f=*old;
    f->count=n;f->size=n*v->unit;
    f->indirect=v->ext4?0:pointer_blocks(n,v->unit/4);
    for(unsigned i=0;i<old->count;i++) f->map[i]=old->map[i];
    uint8_t *raw=kmalloc(v->isize);
    bool ok=raw && (!v->ext4 || ext4_plan(v,f,old->count)) && add+f->indirect<=v->free &&
        meta_read(v,inode_pos(v,f->number),raw,v->isize) &&
        write_map(v,f,NULL,0,old->count,raw,buf) && save_inode(v,f,raw) &&
        retire(v,old,false,old->count);
    kfree(raw);
    if(!ok) { kfree(f);return NULL; }
    for(struct entry *e=v->head;e;e=e->next) if(e->inode==old) e->inode=f;
    kfree(old);
    v->mapped+=add;v->dir_bytes+=add*v->unit;
    return f;
}

/* The temporary table has one extra entry while a full node splits. */
static void dx_insert(uint8_t *table,unsigned after,unsigned hash,unsigned logical) {
    unsigned n=le16(table+2);
    for(unsigned i=n;i>after+1;i--) {
        put32(table+8*i,le32(table+8*i-8));
        put32(table+8*i+4,le32(table+8*i-4));
    }
    put32(table+8*(after+1),hash);
    put32(table+8*(after+1)+4,logical);
    put16(table+2,n+1);
}
static bool dx_publish(struct volume *v,struct inode *dir,struct dx_path path,
                       unsigned boundary,unsigned leaf,uint8_t *buf,uint8_t *other) {
    unsigned off=path.node?8:32;
    uint8_t *table=buf+off;
    dx_insert(table,path.index,boundary,leaf);
    unsigned n=le16(table+2);
    if(n<=le16(table)) return dx_store(v,dir,path.node,buf);
    /* Promoting the root needs one interior node. Splitting an existing
     * interior node moves the right half and adds a separator to the root. */
    unsigned left=path.node?n/2:0,right=n-left;
    unsigned limit=(v->unit-8)/8-v->metadata_csum;
    if(right>limit) return false;
    unsigned pivot=le32(table+left*8);
    zero(other,v->unit);
    put16(other+4,v->unit);
    for(unsigned i=0;i<right*8;i++) other[8+i]=table[left*8+i];
    put16(other+8,limit);put16(other+10,right);
    /* Ext2 verifies journal targets against both the old and new trees.
     * Flush newly allocated blocks as payload before publishing the map. */
    if(uses_jbd(v)) {
        if(!dx_store(v,dir,leaf+1,other)) return false;
    } else if(!payload(v,dir->map[leaf+1],other)) return false;
    if(!path.node) {
        zero(buf+34,v->unit-34);
        buf[30]=1;
        put16(buf+34,1);put32(buf+36,leaf+1);
    } else {
        zero(table+left*8,v->unit-off-left*8);
        put16(table+2,left);
        if(!dx_store(v,dir,path.node,buf) || !read_block(v,dir->map[0],buf) ||
           !ext4_dx_header(v,dir,buf,32) || le16(buf+34)>=le16(buf+32)) return false;
        dx_insert(buf+32,path.root,pivot,leaf+1);
    }
    return dx_store(v,dir,0,buf);
}

struct dx_item { unsigned hash;const uint8_t *record; };
static bool dx_pack(struct volume *v,struct inode *dir,unsigned leaf,uint8_t *buf,
                    const struct dx_item *items,unsigned n,bool fresh) {
    zero(buf,v->unit);
    unsigned at=0;
    for(unsigned i=0;i<n;i++) {
        const uint8_t *p=items[i].record;
        unsigned bytes=record_size(p[6]),room=directory_space(v)-at;
        if(bytes>room) return false;
        for(unsigned j=0;j<p[6]+8u;j++) buf[at+j]=p[j];
        put16(buf+at+4,i+1==n?room:bytes);
        at+=bytes;
    }
    seal_directory(v,dir,buf);
    if(fresh && !uses_jbd(v)) return payload(v,dir->map[leaf],buf);
    return store_block(v,dir->map[leaf],buf);
}
static bool dx_split(struct volume *v,struct inode *dir,const char *name,
                     struct inode *child,uint8_t *buf) {
    struct dx_path path;
    bool ok=false;
    unsigned space=directory_space(v),bytes=record_size(length(name)),n=0;
    struct dx_item *items=kmalloc((space/12+1)*sizeof(*items));
    uint8_t *table=kmalloc(v->unit+8),*leaf=kmalloc(v->unit+bytes);
    if(!items || !table || !leaf || !dx_route(v,dir,name,table,&path) ||
       !read_block(v,dir->map[path.leaf],leaf)) goto done;
    record(v,leaf+v->unit,bytes,name,child->number,child->directory);
    if(child->link && v->types) leaf[v->unit+7]=7;
    for(unsigned pos=0;pos<space;) {
        const uint8_t *p=leaf+pos;
        if(space-pos<8) goto done;
        unsigned span=le16(p+4);
        if(span<8 || span%4 || span>space-pos) goto done;
        pos+=span;
        if(!le32(p)) continue;
        if(!p[6] || record_size(p[6])>span) goto done;
        bytes+=record_size(p[6]);
        items[n++]=(struct dx_item){dx_hash(v,path.version,p+8,p[6]),p};
    }
    items[n++]=(struct dx_item){dx_hash(v,path.version,leaf+v->unit+8,length(name)),leaf+v->unit};
    if(bytes<=space) {
        if(!dx_pack(v,dir,path.leaf,buf,items,n,false)) goto done;
    } else {
        /* A single leaf holds at most 341 live records. */
        for(unsigned i=1;i<n;i++) {
            struct dx_item t=items[i];
            unsigned j=i;
            while(j && items[j-1].hash>t.hash) { items[j]=items[j-1];j--; }
            items[j]=t;
        }
        unsigned mid=0,used=0;
        while(mid<n && used<bytes/2) used+=record_size(items[mid++].record[6]);
        if(!mid || mid==n || used>space || bytes-used>space) goto done;
        unsigned boundary=items[mid].hash+(items[mid-1].hash==items[mid].hash);
        unsigned off=path.node?8:32,new_leaf=dir->count;
        unsigned add=1+(le16(table+off)==le16(table+off+2));
        dir=dx_grow(v,dir,add,buf);
        if(!dir || !dx_pack(v,dir,path.leaf,buf,items,mid,false) ||
           !dx_pack(v,dir,new_leaf,buf,items+mid,n-mid,true) ||
           !dx_publish(v,dir,path,boundary,new_leaf,table,buf)) goto done;
    }
    if(!meta_read(v,inode_pos(v,dir->number),buf,v->isize)) goto done;
    if(child->directory) put16(buf+26,++dir->links);
    put32(buf+12,now());put32(buf+16,now());
    ok=save_inode(v,dir,buf);
done:
    kfree(items);kfree(table);kfree(leaf);
    return ok;
}
