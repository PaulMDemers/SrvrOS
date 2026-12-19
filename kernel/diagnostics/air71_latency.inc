/* Air7,1 only. Offsets from this unit's PCI capture. Check identity and
 * capability headers before reading data. No BAR access or status clears. */
static const struct latency_target {
    uint32_t bdf,id,pm,express,ltr;
} targets[]={
    {0x0018,0x160c8086,0x50,0x70,0x000},
    {0x00d8,0x9ca08086,0x50,0x00,0x000},
    {0x00e0,0x9c908086,0xa0,0x40,0x000},
    {0x00e1,0x9c928086,0xa0,0x40,0x000},
    {0x00e2,0x9c948086,0xa0,0x40,0x000},
    {0x00e4,0x9c988086,0xa0,0x40,0x000},
    {0x00e5,0x9c9a8086,0xa0,0x40,0x000},
    {0x0200,0x157014e4,0x48,0xac,0x1b0},
    {0x0300,0x43a014e4,0x48,0xac,0x1b0},
    {0x0400,0x2001106b,0x40,0x70,0x148},
    {0x0500,0x156b8086,0x80,0xc0,0x600},
    {0x0600,0x156b8086,0x80,0xc0,0x000},
    {0x0618,0x156b8086,0x80,0xc0,0x000},
    {0x0620,0x156b8086,0x80,0xc0,0x000},
    {0x0628,0x156b8086,0x80,0xc0,0x000},
    {0x0630,0x156b8086,0x80,0xc0,0x000},
    {0x0700,0x156a8086,0x80,0xc0,0x600},
};
#define LATENCY_COUNT (sizeof(targets)/sizeof(targets[0]))
static struct latency_point {
    uint64_t start,end,irtl;
#ifdef SRVROS_AIR71_CONSTRAINTS
    uint32_t frame,plane;
    struct {uint32_t device,cap,link,buses;} port[LATENCY_COUNT];
#endif
    uint32_t flags[LATENCY_COUNT],limits[LATENCY_COUNT];
} latency[4];
static unsigned latency_count,latency_fault;

static bool latency_device(struct latency_point *point,unsigned i) {
    const struct latency_target *t=&targets[i];
    const struct pci_device *dev=NULL;
    for(unsigned j=0;j<pci_device_count();j++) {
        const struct pci_device *d=pci_device_at(j);
        if(!d)return false;
        if(((unsigned)d->bus<<8|d->device<<3|d->function)==t->bdf) {
            if(dev)return false;
            dev=d;
        }
    }
    if(!dev || pci_read_config32(dev,0)!=t->id ||
       pci_read_config8(dev,t->pm)!=1)return false;
    uint16_t pm=pci_read_config16(dev,t->pm+4),cmd=pci_read_config16(dev,4);
    if(pm==0xffff || cmd==0xffff)return false;
    /* D state, bus master, PME enable/status, Transactions Pending,
     * ASPM control and LTR enable. Pending is not an LTR message. */
    unsigned bits=(pm&3)|(cmd&4)|((pm>>5)&8)|((pm>>11)&16);
    if(t->express) {
        unsigned e=t->express;
        uint32_t h=pci_read_config32(dev,e);
        uint16_t status=pci_read_config16(dev,e+10);
        if((h&255)!=16 || status==0xffff)return false;
        bits|=status&32;
        if(t->bdf!=0x18) { /* Display audio is an integrated v1 endpoint. */
            uint16_t link=pci_read_config16(dev,e+16),ctl=pci_read_config16(dev,e+40);
            uint32_t cap=pci_read_config32(dev,e+36);
            if(((h>>16)&15)!=2 || link==0xffff || ctl==0xffff ||
               cap==UINT32_MAX || !(cap&2048))return false;
#ifdef SRVROS_AIR71_CONSTRAINTS
            /* Never infer residency from Link Status. Device Capabilities
             * describes acceptable latency only for endpoints. */
            unsigned type=(h>>20)&15;
            unsigned role=i<=6?4:i==10?5:i>=11 && i<=15?6:0;
            if(type!=role)return false;
            uint32_t dc=pci_read_config32(dev,e+4),lc=pci_read_config32(dev,e+12);
            uint16_t ls=pci_read_config16(dev,e+18);
            uint32_t buses=role?pci_read_config32(dev,0x18):0;
            if(dc==UINT32_MAX || lc==UINT32_MAX || ls==0xffff || buses==UINT32_MAX ||
               pci_read_config32(dev,0)!=t->id)return false;
            point->port[i].device=dc;
            point->port[i].cap=lc;
            point->port[i].link=link|((uint32_t)ls<<16);
            point->port[i].buses=buses&0xffffff;
#endif
            bits|=((link&3)<<6)|((ctl&1024)>>2);
        }
    }
    if(t->ltr) {
        uint32_t header,raw;
        if(!pci_read_extended_config32(dev,t->ltr,&header) || (header&0xfffff)!=0x10018 ||
           !pci_read_extended_config32(dev,t->ltr+4,&raw) ||
           (raw&0xe000e000) || ((raw>>10)&7)>5 || (raw>>26)>5)return false;
        point->limits[i]=raw;
    }
    point->flags[i]=bits;
    return true;
}

static bool latency_scan(struct latency_point *p,bool post) {
    if(admission.vm || pci_device_count()!=26)return false;
    p->start=timer_monotonic_us()-backstop.last;
    p->irtl=read64(0x60a);
    for(unsigned i=0;i<LATENCY_COUNT;i++) {
        if(!latency_device(p,i)){latency_fault=targets[i].bdf;return false;}
    }
#ifdef SRVROS_AIR71_CONSTRAINTS
    extern bool air71_pipe_sample(uint32_t *,uint32_t *);
    if(!post && !air71_pipe_sample(&p->frame,&p->plane))return false;
#endif
    p->end=timer_monotonic_us()-backstop.last;
    return (post || p->end<800000) && p->end>=p->start && p->end-p->start<=5000;
}

static bool latency_snapshot(void) {
    if(latency_count>=4 || !latency_scan(&latency[latency_count],false))return false;
    latency_count++;
    return true;
}

static void latency_print(const char *prefix,const struct latency_point *p,unsigned after) {
#ifdef SRVROS_AIR71_CONSTRAINTS
    if(p->plane){
        console_printf("air71-pipe: after=%u frame=%u plane=%u\n",
            (uint64_t)after,(uint64_t)p->frame,(uint64_t)p->plane);
        for(unsigned i=2;i<LATENCY_COUNT;i++)
            console_printf("air71-pcie: bdf=%u dev=%u cap=%u link=%u buses=%u\n",
                (uint64_t)targets[i].bdf,(uint64_t)p->port[i].device,(uint64_t)p->port[i].cap,
                (uint64_t)p->port[i].link,(uint64_t)p->port[i].buses);
    }
#endif
    console_printf("%s after=%u us=%u,%u irtl=%u\n",prefix,(uint64_t)after,p->start,p->end,p->irtl);
    for(unsigned i=0;i<LATENCY_COUNT;i++) {
        if(i%5==0)console_write(prefix);
        console_printf(" %u,%u,%u",(uint64_t)targets[i].bdf,
                       (uint64_t)p->flags[i],(uint64_t)p->limits[i]);
        if(i%5==4 || i+1==LATENCY_COUNT)console_write("\n");
    }
}

static void latency_report(void) {
    console_printf("ap-latency: v=1 points=%u fault=%u\n",(uint64_t)latency_count,(uint64_t)latency_fault);
    for(unsigned n=0;n<latency_count;n++)
        latency_print("ap-latency:",&latency[n],n==0?0:n==1?8:n==2?24:32);
}
