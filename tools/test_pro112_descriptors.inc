/* Host-only extension of the scripted base probe. The Air allocator's
 * "physical" domain is an integer namespace in this process. No address
 * returned here is dereferenced or sent to any device. */
struct descriptor_trial {
    unsigned fail,requests,issued,peak_live,index,count,reads,writes;
    bool empty_mac;
    struct region live[10];
    struct { unsigned bank,off,width,value; bool write; } plan[124];
};
static struct descriptor_trial *desc;

static void *descriptor_alloc(void *os,unsigned n,uint16_t bits,unsigned *total,unsigned long *pa) {
    static const unsigned alignment[]={4,14,4,13,14,13,14,13,14,2};
    unsigned i=desc->requests++;
    assert(i<10 && bits==alignment[i] && n==(i==9?65536u:16384u));
    assert(bus->pool==pool && bus->physical==0x1000000 && bus->capacity==sizeof pool);
    assert(!bus->master && !result->active && !result->map_count && total && pa);
    if(desc->fail==i+1)return NULL;
    unsigned prior=used;
    void *v=host_ring_alloc(os,n,bits,total,pa);
    assert(v && *total==n && *pa==bus->physical+used-n);
    assert(!(*pa&((1u<<bits)-1)) && used<=sizeof pool && used-n>=prior+16);
    assert(v==pool+(used-n));
    for(unsigned j=0;j<n;j++)assert(!((uint8_t *)v)[j]);
    desc->live[i]=(struct region){*pa,n};
    desc->issued++;
    assert(desc->issued==result->ring_count);
    unsigned live=result->ring_count-result->ring_frees;
    if(live>desc->peak_live)desc->peak_live=live;
    return v;
}

/* The adapter checks the synthetic ID against the arena offset. Also
 * require a unique still-live receipt and immediate accounting. */
void osl_dma_free_consistent(void *os,void *v,unsigned n,unsigned long pa) {
    assert(desc && !bus->master);
    unsigned i=0;
    while(i<desc->issued && desc->live[i].pa!=pa)i++;
    assert(i<desc->issued && desc->live[i].length==n && n);
    unsigned before=result->allocated,freed=result->ring_frees;
    host_ring_free(os,v,n,pa);
    assert(result->allocated+n==before && result->ring_frees==freed+1);
    desc->live[i]=(struct region){0};
}

static void descriptor_op(unsigned bank,unsigned off,unsigned width,bool write,unsigned value) {
    unsigned i=desc->count++;
    assert(i<sizeof desc->plan/sizeof *desc->plan);
    desc->plan[i].bank=bank;
    desc->plan[i].off=off;
    desc->plan[i].width=width;
    desc->plan[i].value=value;
    desc->plan[i].write=write;
}
static void descriptor_plan(void) {
    unsigned bank=1;
#define DR(o,v) descriptor_op(bank,o,4,false,v)
#define DW(o,v) descriptor_op(bank,o,4,true,v)
    /* Three additional TX mask probes. No producer, enable or address
     * publication. Failures in allocation return before the next bank. */
    for(unsigned k=1;k<=3;k++) {
        if(desc->fail && desc->fail<=1+2*k)break;
        unsigned q=0x200+k*64;
        DR(0x1500,0x1008);
        DW(q+8,UINT32_MAX);DR(q+8,0);
        for(unsigned j=0;j<5;j++)DR(q,0);
        DW(q,0x30000);DR(q,0);DR(q,0);DW(q,0);
        DW(q+8,0xff0);DR(q+8,0);
    }
    if(desc->fail && desc->fail<=9)return;
    /* Independent replies, including a synthetic high then low. None
     * of these clock, reset or PHY values qualify hardware writes. */
    DR(0x15c,0);DR(0x1500,0x1008);DR(0x1408,0);DR(0x1804,0);
    DW(0x1408,scripted()?7:0x2007);DR(0x1408,0);DR(0x1804,0);DW(0x1800,1);DR(0x1800,1);
    DR(0x1804,0);DW(0x1800,0);DR(0x1804,0);DR(0x1800,0);
    DW(0x1408,scripted()?5:0x2005);DR(0x1408,0);DW(0x120,CONTROL);
    DR(0x1e0,scripted()?0:UINT32_MAX);DW(0x1e0,scripted()?2:UINT32_MAX);DR(0x1e0,scripted()?0x20002:UINT32_MAX);
    DR(0x120,CONTROL);DR(0x120,CONTROL);
    const unsigned phy[]={0x1c00173e,0x1739,0x173a,0x1fff1725,0x1729,0xffff1721,0x1728,0x03ff1720};
    for(unsigned i=0;i<sizeof phy/sizeof *phy;i++)DW(0x3fc,phy[i]);
    descriptor_op(bank,0x3fc,2,true,0x408);
    descriptor_op(bank,0x3fe,2,false,0);
    descriptor_op(bank,0x3fe,2,true,0);
    DW(0x3fc,0x417);DW(0x3fc,0x10416);
    descriptor_op(bank,0x3e6,2,true,0xf4);
    DR(0x1800,0);DR(0x1804,0);DW(0x1800,1);DR(0x1800,0);DW(0x1408,0);DR(0x1408,0);
    DR(0x3658,0);DW(0x3658,0);DR(0x3658,0);DR(0x365c,0);DW(0x365c,2);DR(0x365c,0);
    if(desc->empty_mac)return;
    bank=2;
    DR(0x1408,0);DR(0x1804,0);DW(0x1408,0x23);DR(0x1408,0);DR(0x1804,0);
    DW(0x1800,1);DR(0x1800,0);DW(0x1408,0x21);DR(0x1408,0);DR(4,0);
    DR(0x1800,0);DR(0x1804,0);DW(0x1800,1);DR(0x1800,0);DW(0x1408,0);DR(0x1408,0);
    bank=1;
    if(!desc->fail) {
        DR(0x1804,0);DW(0x1408,7);DR(0x1408,0);DR(0x1804,0);DW(0x1800,1);
        DR(0x1800,0);DW(0x1408,5);DR(0x1408,0);DW(0x120,CONTROL);DR(0x158,0);
        DR(0x1800,0);DR(0x1804,0);DW(0x1800,1);DR(0x1800,0);DW(0x1408,0);DR(0x1408,0);
    }
    DR(0x3064,0);DR(0x3068,0);DR(0x308c,0);
#undef DR
#undef DW
}
static bool descriptor_register(uintptr_t p,unsigned n,bool write) {
    unsigned i=desc->index++;
    assert(i<desc->count && !bus->master && !result->active && !result->map_count);
    unsigned bank=desc->plan[i].bank*4096;
    assert(cfg[1]==baseline[1] && cfg[32]==CC+bank && cfg[28]==WRAP+bank);
    assert(p==(uintptr_t)regs+desc->plan[i].off && n==desc->plan[i].width);
    assert(write==desc->plan[i].write);
    if(write) {
        assert(offered==desc->plan[i].value);
        desc->writes++;
    } else {
        memcpy(regs+desc->plan[i].off,&desc->plan[i].value,n);
        desc->reads++;
    }
    return true;
}
