/* Diagnostic only. Physical addresses here are inert descriptor test values,
 * never DMA mappings. Do not advance indices or enable PCI bus mastering. */
#include <srvros/pmm.h>
enum { CTL_PAGES=4, CTL_PAD=64, CTL_DEPTH=64, CTL_TX=40, CTL_RX=24,
       CTL_INPUT=2, CTL_REPLY=3, CTL_BYTES=4 };
struct control_trial {
    uint64_t pa;
    volatile uint8_t *mem;
    uint8_t request[2*CTL_TX];
};
static uint64_t control_addr(const struct control_trial *c,unsigned page) {
    return c->pa+page*PMM_FRAME_SIZE+CTL_PAD;
}
static void control_put64(uint8_t *dst,uint64_t value) {
    for(unsigned i=0;i<8;i++) dst[i]=(uint8_t)(value>>(8*i));
}
static void control_pack(struct control_trial *c) {
    /* v5 IOCTLRESP_BUF_POST and IOCTLPTR_REQ. All unused fields zero. */
    uint8_t *post=c->request,*get=post+CTL_TX;
    post[0]=0x0b; post[4]=1; post[8]=CTL_BYTES;
    control_put64(post+16,control_addr(c,CTL_REPLY));
    get[0]=9; get[4]=0xfe; get[5]=0xff; get[8]=1; /* GET_VERSION */
    get[12]=1; get[14]=CTL_BYTES; get[16]=CTL_BYTES;
    control_put64(get+24,control_addr(c,CTL_INPUT));
}
_Static_assert(CTL_DEPTH*CTL_TX+2*CTL_PAD<=PMM_FRAME_SIZE &&
               CTL_DEPTH*CTL_RX+2*CTL_PAD<=PMM_FRAME_SIZE,"control ring size");
static bool control_image(struct control_trial *c,bool initialize) {
    const unsigned lengths[]={CTL_DEPTH*CTL_TX,CTL_DEPTH*CTL_RX,CTL_BYTES,CTL_BYTES};
    for(unsigned page=0;page<CTL_PAGES;page++) {
        volatile uint8_t *p=c->mem+page*PMM_FRAME_SIZE;
        for(unsigned i=0;i<PMM_FRAME_SIZE;i++) {
            unsigned off=i-CTL_PAD;
            uint8_t byte=off<lengths[page]?0:0xa5;
            if(!page && off<sizeof c->request) byte=c->request[off];
            if(initialize) p[i]=byte;
            else if(p[i]!=byte) return false;
        }
    }
    return true;
}

/* Single transaction per reset. This parser has no live DMA consumer yet. */
static inline bool control_complete(const uint8_t *entry,unsigned size,
        const volatile uint8_t *reply,unsigned capacity,bool *pending,uint32_t *version) {
    static const uint8_t expected[20]={[0]=12,[4]=1,[12]=4,[14]=1,[16]=1};
    if(!*pending || size!=CTL_RX || capacity!=CTL_BYTES) return false;
    for(unsigned i=0;i<sizeof expected;i++) if(entry[i]!=expected[i]) return false;
    uint32_t result=0;
    for(unsigned i=0;i<CTL_BYTES;i++) result|=(uint32_t)reply[i]<<(8*i);
    *version=result;
    *pending=false;
    return true;
}

static bool control_layout(const struct pci_device *d,const struct bcm_v5_interface *b) {
    static const uint32_t known[]={0x269bc0,0x269e90,0x269f38,0x269fe0,0x269fec};
    if(!v5_fenced(d) || !v5_header_matches(&b->header) || (b->info[13]&0xffff)!=42 ||
       tcm_read(b->header.htod) || tcm_read(b->header.dtoh)) return false;
    for(unsigned i=0;i<5;i++) if(b->info[i]!=known[i]) return false;
    for(unsigned i=0;i<14;i++) if(tcm_read(b->header.rings+4*i)!=b->info[i]) return false;
    return true;
}
static bool control_check(const struct pci_device *d,const struct bcm_v5_interface *b,
                          const struct control_trial *c,bool installed) {
    if(!control_layout(d,b)) return false;
    for(unsigned i=0;i<V5_COMMON;i++) {
        const struct bcm_v5_ring *q=&b->common[i];
        bool active=installed && (i==0 || i==2);
        uint64_t addr=active?control_addr(c,i/2):0;
        uint32_t geometry=active?(CTL_DEPTH | ((i?CTL_RX:CTL_TX)<<16)):0;
        if(tcm_read(q->descriptor) || tcm_read(q->descriptor+4)!=geometry ||
           tcm_read(q->descriptor+8)!=(uint32_t)addr || tcm_read(q->descriptor+12)!=(addr>>32) ||
           tcm_read(q->write_index) || tcm_read(q->read_index)) return false;
    }
    return v5_fenced(d);
}
static bool control_prepare(const struct pci_device *d,const struct bcm_v5_interface *b,
                            struct control_trial *c) {
    if(!control_check(d,b,c,false) || !drained(d)) return false;
    c->pa=pmm_alloc_frames_tagged(CTL_PAGES,PMM_FRAME_DMA);
    if(!c->pa || c->pa>(1ULL<<39)-CTL_PAGES*PMM_FRAME_SIZE ||
       !pmm_frames_have_tag(c->pa,CTL_PAGES,PMM_FRAME_DMA)) return false;
    c->mem=pmm_phys_to_virt(c->pa);
    if(!c->mem) return false;
    control_pack(c);
    control_image(c,true);
    if(!control_image(c,false) || !control_check(d,b,c,false)) return false;
    unsigned touched=0;
    for(unsigned i=0;i<2;i++) {
        if(!control_layout(d,b)) break;
        uint32_t pos=b->common[2*i].descriptor;
        uint64_t addr=control_addr(c,i);
        touched++;
        tcm_write(pos+8,(uint32_t)addr);
        tcm_write(pos+12,addr>>32);
        tcm_write(pos+4,CTL_DEPTH | ((i?CTL_RX:CTL_TX)<<16));
    }
    bool echo=touched==2 && control_check(d,b,c,true);
    while(touched && control_layout(d,b)) {
        uint32_t pos=b->common[2*--touched].descriptor;
        tcm_write(pos+4,0);
        tcm_write(pos+8,0);
        tcm_write(pos+12,0);
    }
    bool clear=!touched && control_check(d,b,c,false);
    console_printf("bcm43602-control: pages=4 depth=64 tx=40 rx=24 bytes=4 echo=%u withdrawn=%u published=0\n",
        (uint64_t)echo,(uint64_t)clear);
    return echo && clear;
}
static bool control_release(const struct pci_device *d,struct control_trial *c,bool stopped) {
    bool intact=c->mem && pmm_frames_have_tag(c->pa,CTL_PAGES,PMM_FRAME_DMA) &&
                control_image(c,false);
    bool safe=stopped && intact && drained(d) && v5_fenced(d);
    if(safe) {
        for(unsigned i=0;i<CTL_PAGES*PMM_FRAME_SIZE;i++) c->mem[i]=0;
        for(unsigned i=0;i<CTL_PAGES*PMM_FRAME_SIZE;i++) if(c->mem[i]) safe=false;
    }
    bool freed=false;
    if(safe && v5_fenced(d)) {
        pmm_free_frame_range(c->pa,CTL_PAGES);
        freed=pmm_frames_have_tag(c->pa,CTL_PAGES,PMM_FRAME_FREE);
    }
    console_printf("bcm43602-control: intact=%u scrubbed=%u freed=%u\n",
        (uint64_t)intact,(uint64_t)safe,(uint64_t)freed);
    return freed;
}
