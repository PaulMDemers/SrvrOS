/* Read conventional PCI configuration only. Never follow a device pointer
 * outside configuration space, probe BAR sizing, acknowledge or wake a peer. */
struct p121_peer_id {uint32_t rid,id,revision,header;};
static const struct p121_peer_id p121_peers[]={
    {0x200,0x157014e4,0x04800000,0}, /* FaceTime */
    {0x700,0x156c8086,0x08800000,0}, /* Thunderbolt NHI */
    {0xe1,0x9c928086,0x060400e3,0x81},
    {0xe4,0x9c988086,0x060400e3,0x81},
    {0x500,0x156d8086,0x06040000,1},
    {0x600,0x156d8086,0x06040000,1},
    {0x00,0x16048086,0x06000009,0},
    {0xa8,0x9ce08086,0x08010203,0x80},
    {0xac,0x9ce68086,0x0c800003,0x80},
    {0xb0,0x9cba8086,0x07800003,0x80},
    {0xf8,0x9cc38086,0x06010003,0x80},
    {0xfe,0x9ca48086,0x11800003,0x00}
};
enum {P121_PEERS=sizeof(p121_peers)/sizeof(p121_peers[0])};
struct p121_peer_row {
    uint32_t resource;
    uint16_t command;
    uint8_t power,pending,msi,msix,masked,link;
    bool valid;
};
struct p121_peer_pass {
    uint64_t begin,end;
    struct p121_peer_row rows[P121_PEERS];
};

static bool p121_peer_read(const struct pci_device *d,const struct p121_peer_id *ref,
                           struct p121_peer_row *r) {
    /* 4 for unknown PM state, 2 for unavailable binary fields.
     * Resource is subsystem identity or bridge bus numbers, never a BAR. */
    *r=(struct p121_peer_row){.power=4,.pending=2,.msi=2,.msix=2,.masked=2,.link=2};
    if(pci_read_config32(d,0)!=ref->id || pci_read_config32(d,8)!=ref->revision ||
       pci_read_config8(d,14)!=ref->header)return false;
    bool bridge=ref->header&1;
    r->resource=pci_read_config32(d,bridge?0x18:0x2c);
    if(r->resource==UINT32_MAX)return false;
    if(bridge)r->resource&=0xffffff;
    uint32_t cs=pci_read_config32(d,4);
    r->command=cs&65535;
    if(r->command==65535 || (cs>>16)==65535)return false;
    unsigned off=(cs&0x100000)?pci_read_config8(d,0x34):0;
    uint64_t seen=0;
    while(off) {
        if(off<64 || off>252 || (off&3) || (seen&(1ull<<(off/4))))return false;
        uint32_t cap=pci_read_config32(d,off);
        unsigned id=cap&255,span=1;
        if(id==255)return false;
        if(id==1) {
            if(off>248 || r->power!=4 || !((cap>>16)&7) || ((cap>>16)&7)>3)return false;
            uint16_t pm=pci_read_config16(d,off+4);
            if(pm==65535)return false;
            r->power=pm&3;
            span=2;
        } else if(id==0x10) {
            unsigned type=(cap>>20)&15;
            if(off>244 || r->pending!=2 || !(cap&0xf0000) || ((cap>>16)&15)>2 ||
               type==2 || type==3 || type>10)return false;
            uint16_t status=pci_read_config16(d,off+10);
            if(status==65535)return false;
            r->pending=(status>>5)&1;
            span=3;
            if(type!=9 && type!=10) {
                if(off>236)return false;
                uint16_t link=pci_read_config16(d,off+18);
                if(link==65535)return false;
                r->link=(link>>11)&1;
                span=5;
            }
        } else if(id==5) {
            if(r->msi!=2)return false;
            span=3+((cap>>23)&1)+2*((cap>>24)&1);
            r->msi=(cap>>16)&1;
        } else if(id==0x11) {
            if(r->msix!=2)return false;
            span=3;
            r->msix=cap>>31;
            r->masked=(cap>>30)&1;
        }
        if(off+span*4>256)return false;
        uint64_t region=((1ull<<span)-1)<<(off/4);
        if(region&seen)return false;
        seen|=region;
        off=(cap>>8)&255;
    }
    return pci_read_config32(d,0)==ref->id && pci_read_config16(d,4)==r->command;
}

static void p121_peer_sample(struct p121_wake *w,struct p121_peer_pass *s) {
    if(!w->released || w->routes!=3 || w->retired!=P_COUNT || w->maps!=P_COUNT ||
       w->lease.pinned || !p121_irq_off() || !p121_gt_guard(w->g))return;
    s->begin=now(w);
    for(unsigned i=0;i<P121_PEERS;i++) {
        const struct p121_peer_id *ref=&p121_peers[i];
        for(uint64_t j=0;j<pci_device_count();j++) {
            const struct pci_device *d=pci_device_at(j);
            if(!d || (((unsigned)d->bus<<8)|(d->device<<3)|d->function)!=ref->rid)continue;
            s->rows[i].valid=p121_peer_read(d,ref,&s->rows[i]);
            break;
        }
    }
    if(p121_irq_off() && p121_gt_guard(w->g))s->end=now(w);
}

static void p121_peer_report(const struct p121_peer_pass *s,unsigned n) {
    console_printf("pro121-peer: pass=%u begin=%u end=%u count=%u writes=0 mmio=0 grant=0\n",
        (uint64_t)n,s->begin,s->end,(uint64_t)P121_PEERS);
    for(unsigned i=0;i<P121_PEERS;i++) {
        const struct p121_peer_row *r=&s->rows[i];
        console_printf("pro121-peer: rid=%u valid=%u sub_or_buses=%u cmd=%u pm=%u pending=%u training=%u msi=%u msix=%u masked=%u\n",
            (uint64_t)p121_peers[i].rid,(uint64_t)r->valid,(uint64_t)r->resource,(uint64_t)r->command,
            (uint64_t)r->power,(uint64_t)r->pending,(uint64_t)r->link,(uint64_t)r->msi,
            (uint64_t)r->msix,(uint64_t)r->masked);
    }
}
