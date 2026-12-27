/* Synthetic vendor calls for sta_prepare. Use the actual OSL allocation,
 * mapping and producer hooks. No private object or hardware access. */
#include <assert.h>
#include <string.h>
extern const char *fixture_stage;
extern struct sta_revision fixture_board;
void fixture_visit(unsigned stage);
#define FAULT(s) (!strcmp(fixture_stage,s))
static int fixture_core;
static void *fixture_wl,*fixture_os;
static struct packet *fixture_packet[POSTED];
static uint32_t *fixture_ring[5];
static unsigned long fixture_base[5];

bool wlc_chipmatch(uint16_t vendor,uint16_t id) { return vendor==0x14e4 && id==0x43a0; }
void *wlc_attach(void *wl,uint16_t vendor,uint16_t id,unsigned unit,bool pio,void *os,
                 void *bar,unsigned type,void *ctx,unsigned *error) {
    assert(wlc_chipmatch(vendor,id) && !unit && !pio && type==PCI && !*error);
    assert(ctx==bus && bar==bus->regs && os==session_os);
    assert(osl_pci_bus(os)==2 && osl_pci_slot(os)==0);
    fixture_visit(2);
    replay_stage(2,os);
    fixture_wl=wl;
    fixture_os=os;
    for(unsigned i=0;i<5;i++) {
        unsigned size=0;
        fixture_ring[i]=osl_dma_alloc_consistent(os,4096,i?12:15,&size,fixture_base+i);
        assert(fixture_ring[i] && size==4096);
        if(!i && FAULT("attach"))osl_delay(50);
    }
    return &fixture_core;
}
void *wlc_wlcif_get_by_index(void *core,unsigned index) {
    assert(core==&fixture_core && !index);
    return fixture_wl;
}
int wlc_ioctl(void *core,int op,void *data,int bytes,void *iface) {
    assert(core==&fixture_core && iface==fixture_wl);
    unsigned *v=data;
    switch(op) {
    case GET_REVINFO:
        fixture_visit(3);
        replay_stage(3,fixture_os);
        assert(bytes==sizeof fixture_board);
        *(struct sta_revision *)data=fixture_board;
        if(FAULT("revision"))((struct sta_revision *)data)->board=0x112;
        return 0;
    case 140: v[0]=1;return FAULT("bands-error")?-1:0;
    case 217:
        v[0]=FAULT("no-channels")?0:1;
        v[1]=FAULT("default24")?6:FAULT("default") || FAULT("unlisted")?36:FAULT("dfs")?52:161;
        if(FAULT("mistune")) { v[0]=2;v[2]=36; }
        return 0;
    case 30: assert(*v==161 && !FAULT("default") && !FAULT("default24"));return FAULT("tune-error")?-1:0;
    case 37:
        assert(bytes==4 && rx_session->startup==PRO112_UP_RETURN);
        *v=FAULT("disabled");
        return FAULT("radio-error")?-1:0;
    case 29:
        assert(bytes==12 && result->powered && rx_session->startup==PRO112_POWER);
        v[0]=FAULT("default24")?6:FAULT("default") || FAULT("mistune")?36:FAULT("dfs")?52:161;
        v[1]=FAULT("target")?36:v[0];
        if(!FAULT("partial"))v[2]=FAULT("scanning")?36:0;
        return FAULT("channel-error")?-1:0;
    default: assert(0);return -1;
    }
}
int wlc_iovar_setint(void *core,const char *name,int value) {
    assert(core==&fixture_core && !strcmp(name,"mpc") && !value);
    return FAULT("mpc-error")?-1:0;
}
unsigned wlc_intrsoff(void *core) { assert(core==&fixture_core);return 0; }
void wlc_intrsrestore(void *core,unsigned mask) { assert(core==&fixture_core && !mask); }
static void queue_requests(unsigned first,unsigned end) {
    volatile uint32_t *d=(void *)bus->regs;
    for(unsigned i=first;i<end;i++) {
        struct query_op op=startup_queue_op(i,fixture_base);
        volatile uint32_t *p=d+op.off/4;
        if(!op.write)assert(osl_readl(p)==op.value);
        else {
            osl_writel(op.value,p);
            if((op.off&31)==12 && !FAULT("no-idle")) {
                /* Synthetic hardware loads the pointer from the base. */
                p[-2]=p[-1]&0xffff;
                p[1]=0x20000000|p[-2];
            }
        }
    }
}
void wlc_reset(void *core) {
    if(stopping) {
        assert(core==&fixture_core && result->step==12 && rx_session->retired);
        volatile uint32_t *d=rx_session->regs;
        for(unsigned i=0;i<4;i++) {
            volatile uint32_t *tx=d+0x200/4+i*16;
            osl_writel(2,tx);
            osl_writel(0,tx);
            if(i!=3 || !FAULT("down-tx"))tx[4]&=0xffff;
        }
        if(FAULT("down-producer"))osl_writel(result->requested,d+0x224/4);
        osl_writel(0,d+0x220/4);
        return;
    }
    assert(core==&fixture_core && result->step==8);
    queue_requests(0,RESET_OPS);
}
void wlc_init(void *core) {
    assert(core==&fixture_core && starting && result->step==9);
    if(FAULT("startup-selector")) {
        osl_pci_write_config(fixture_os,0x80,4,0x18000000);
        assert(0);
    }
    volatile uint32_t *d=(void *)bus->regs;
    d[0x1e0/4]=FAULT("no-clock")?2:FAULT("dead-clock")?0xdeadbeef:0x20002;
    queue_requests(RESET_OPS,START_OPS-1);
    if(FAULT("startup"))osl_delay(50);
    for(unsigned i=0;i<POSTED;i++) {
        struct packet *p=fixture_packet[i]=osl_pktget(fixture_os,2048);
        assert(p);
        uint32_t *desc=fixture_ring[0]+4*i;
        desc[1]=2048;
        desc[2]=osl_dma_map(fixture_os,p->data+p->start,2048,2,p,NULL);
        desc[3]=0x80000000;
        assert(desc[2]);
    }
    if(FAULT("tx-busy"))fixture_ring[1][0]=1;
    osl_writel(3,d+MAC_CTL);
    queue_requests(START_OPS-1,START_OPS);
    assert(result->held==1 && result->verified==POSTED && !result->published);
    if(FAULT("repeat-producer"))osl_writel(result->requested,d+0x224/4);
    if(FAULT("early-unmap"))osl_dma_unmap(fixture_os,fixture_ring[0][2],2048,2);
    if(FAULT("init-clock"))d[0x1e0/4]=2;
    if(FAULT("init-tx"))d[0x208/4]+=16;
    if(FAULT("init-swap")) {
        uint32_t *ring=fixture_ring[0],old=ring[2];
        ring[2]=ring[6];ring[6]=old;
    }
    assert(d[0x224/4]==(FAULT("no-idle")?0:(fixture_base[0]&0xffff)));
}
int wlc_up(void *core) {
    assert(core==&fixture_core);
    fixture_visit(7);
    wl_init(fixture_wl);
    assert(result->init_returned && rx_session->startup==PRO112_INIT_RETURN);
    volatile uint32_t *d=(void *)bus->regs;
    d[0x1e0/4]=FAULT("up-clock")?0:0x20000;
    if(FAULT("up-rx"))d[0x224/4]+=16;
    if(FAULT("up-secondary"))d[0x260/4]=1;
    if(FAULT("up-extra-tx"))d[0x300/4]=1;
    if(FAULT("up-tx"))fixture_ring[1][0]=1;
    return 0;
}
unsigned wlc_down(void *core) {
    assert(core==&fixture_core);
    fixture_visit(12);
    if(FAULT("down-count"))result->completed--;
    assert(!wl_reset(fixture_wl));
    for(unsigned i=0;i<POSTED;i++) {
        if(i==POSTED-1 && FAULT("down-missing"))break;
        if(i==POSTED-1 && FAULT("down-rx"))rx_session->regs[0x230/4]^=16;
        if(i==POSTED-1 && FAULT("down-remap"))
            osl_dma_map(fixture_os,NULL,2048,2,fixture_packet[i],NULL);
        if(!i && FAULT("down-order"))osl_dma_unmap(fixture_os,fixture_ring[0][6],2048,2);
        osl_dma_unmap(fixture_os,fixture_ring[0][4*i+2],2048,2);
        if(i!=POSTED-1 || !FAULT("down-packet"))osl_pktfree(fixture_os,fixture_packet[i],false);
    }
    return FAULT("down-pending");
}
unsigned wlc_detach(void *core) {
    assert(core==&fixture_core);
    fixture_visit(13);
    replay_stage(13,fixture_os);
    if(FAULT("detach"))osl_delay(50);
    for(unsigned i=0;i<(FAULT("leak")?4u:5u);i++)
        osl_dma_free_consistent(fixture_os,fixture_ring[i],4096,fixture_base[i]);
    return FAULT("detach-pending");
}

/* Single-batch operations cannot enter scan, DPC or transmit service. */
bool wlc_isr(void *core,bool *want) { assert(0);return false; }
bool wlc_intrsupd(void *core) { assert(0);return false; }
bool wlc_dpc(void *core,bool bounded,struct sta_dpc_info *info) { assert(0);return false; }
bool wlc_sendpkt(void *core,void *packet,void *iface) { assert(0);return false; }
void wlc_intrson(void *core) { assert(0); }
void *wlc_pub(void *core) { assert(0);return NULL; }
int wlc_set(void *core,int op,int value) { assert(0);return -1; }
int wlc_iovar_getint(void *core,const char *name,int *value) { assert(0);return -1; }
