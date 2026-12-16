/* BCM43602/1, station FWID 01-ea662a8c. All offsets are in card RAM.
 * No producer is advanced. Only control mode tests inert address fields.
 * The only exchange is the final power-management mailbox notification. */
enum { V5_SUBMIT=2, V5_COMPLETE=3, V5_COMMON=5, V5_INFO_BYTES=56,
       V5_DESC_BYTES=16, SBMBX=0x98, HOST_D3_INFORM=1, DEVICE_D3_ACK=1 };

struct bcm_v5_header { uint32_t shared,flags,htod,dtoh,rings; };
struct bcm_v5_ring {
    uint32_t descriptor,write_index,read_index;
    uint32_t tag,geometry,producer,consumer;
};
struct bcm_v5_interface {
    struct bcm_v5_header header;
    uint32_t info[14];
    struct bcm_v5_ring common[V5_COMMON];
};
struct bcm_span { uint32_t offset,length; };

static bool v5_fenced(const struct pci_device *d) {
    return pci_read_config16(d,COMMAND)==(MEMORY|0x400);
}

static bool v5_header_matches(const struct bcm_v5_header *h) {
    /* The pointers are rediscovered at boot. Restrict mailbox writes to
     * the exact layout observed in the successful startup capture. */
    return h->shared==0x1de30c && h->flags==0x20005 && h->htod==0x269ff8 &&
        h->dtoh==0x269ffc && h->rings==0x269b88 && tcm_read(LAST)==h->shared &&
        tcm_read(h->shared)==h->flags && tcm_read(h->shared+40)==h->htod &&
        tcm_read(h->shared+44)==h->dtoh && tcm_read(h->shared+48)==h->rings;
}

static bool v5_disjoint(const struct bcm_v5_interface *bus) {
    const struct bcm_v5_header *h=&bus->header;
    const uint32_t *w=bus->info;
    /* In v5 the low halfword at +52 counts all submissions, including
     * control and RX-post. Indices occupy four-byte slots in TCM. */
    unsigned n=w[13]&0xffff;
    if(n<V5_SUBMIT || n>512+V5_SUBMIT) return false;
    struct bcm_span spans[]={
        {h->shared,76},{h->htod,4},{h->dtoh,4},{h->rings,V5_INFO_BYTES},
        {w[0],V5_COMMON*V5_DESC_BYTES},{w[1],4*n},{w[2],4*n},
        {w[3],4*V5_COMPLETE},{w[4],4*V5_COMPLETE}
    };
    for(unsigned i=0;i<sizeof spans/sizeof spans[0];i++) {
        struct bcm_span a=spans[i];
        if(!ram_address(a.offset,a.length)) return false;
        for(unsigned j=0;j<i;j++) {
            struct bcm_span b=spans[j];
            if(a.offset<b.offset+b.length && b.offset<a.offset+a.length) return false;
        }
    }
    return true;
}

static bool v5_bind(const struct pci_device *d,struct bcm_v5_interface *bus) {
    const struct bcm_v5_header *h=&bus->header;
    uint32_t *w=bus->info;
    if(!v5_fenced(d) || !v5_header_matches(h)) return false;
    for(unsigned i=0;i<14;i++) w[i]=tcm_read(h->rings+4*i);
    console_printf("bcm43602-msg: table=%x sw=%x sr=%x cw=%x cr=%x submissions=%u\n",
        (uint64_t)w[0],(uint64_t)w[1],(uint64_t)w[2],(uint64_t)w[3],(uint64_t)w[4],(uint64_t)(w[13]&0xffff));
    if(!v5_disjoint(bus)) return false;
    /* Never follow the four optional DMA index addresses. */
    for(unsigned i=5;i<13;i++) if(w[i]) return false;
    for(unsigned pass=0;pass<2;pass++) {
        if(pass && !timer_delay_us(1000)) return false;
        if(!v5_fenced(d) || !v5_header_matches(h)) return false;
        for(unsigned i=0;i<14;i++) if(tcm_read(h->rings+4*i)!=w[i]) return false;
        for(unsigned i=0;i<V5_COMMON;i++) {
            unsigned group=i<V5_SUBMIT?1:3,slot=i<V5_SUBMIT?i:i-V5_SUBMIT;
            struct bcm_v5_ring *q=&bus->common[i];
            q->descriptor=w[0]+i*V5_DESC_BYTES;
            q->write_index=w[group]+4*slot;
            q->read_index=w[group+1]+4*slot;
            uint32_t tag=tcm_read(q->descriptor),geometry=tcm_read(q->descriptor+4);
            uint32_t producer=tcm_read(q->write_index)&0xffff;
            uint32_t consumer=tcm_read(q->read_index)&0xffff;
            if(!pass) {
                q->tag=tag;q->geometry=geometry;q->producer=producer;q->consumer=consumer;
                console_printf("bcm43602-queue: id=%u tag=%x geometry=%x write=%u read=%u\n",
                    (uint64_t)i,(uint64_t)tag,(uint64_t)geometry,(uint64_t)producer,(uint64_t)consumer);
            }
            if(tag!=q->tag || geometry!=q->geometry || tag==UINT32_MAX || geometry==UINT32_MAX ||
               producer || consumer || tcm_read(q->descriptor+8) || tcm_read(q->descriptor+12)) return false;
        }
    }
    return true;
}

static bool v5_shutdown(const struct pci_device *d,const struct bcm_v5_interface *bus) {
    const struct bcm_v5_header *h=&bus->header;
    if(!v5_fenced(d) || !v5_header_matches(h)) return false;
    uint32_t tx=tcm_read(h->htod),rx=tcm_read(h->dtoh);
    console_printf("bcm43602-msg: before_tx=%x before_rx=%x\n",(uint64_t)tx,(uint64_t)rx);
    if(tx || rx || !v5_fenced(d)) return false;
    tcm_write(h->htod,HOST_D3_INFORM);
    /* PCIe2 revision 9 needs two SBMBX strobes for one notification.
     * This is a firmware message only. PCI PMCSR stays in D0. */
    pci_write_config32(d,SBMBX,1);
    pci_write_config32(d,SBMBX,1);
    unsigned polls=0;
    while(polls<100) {
        if(!timer_delay_us(10000) || !v5_fenced(d) || !v5_header_matches(h)) return false;
        polls++;
        tx=tcm_read(h->htod);
        rx=tcm_read(h->dtoh);
        if((tx&~HOST_D3_INFORM) || (rx&~DEVICE_D3_ACK) || (!tx && rx)) break;
    }
    bool ack=!tx && rx==DEVICE_D3_ACK;
    if(ack && v5_fenced(d)) {
        tcm_write(h->dtoh,0);
        ack=tcm_read(h->dtoh)==0;
    } else ack=false;
    console_printf("bcm43602-msg: polls=%u tx=%x rx=%x ack=%u\n",
        (uint64_t)polls,(uint64_t)tx,(uint64_t)rx,(uint64_t)ack);
    return ack;
}

#include "bcm43602_control.inc"

static bool v5_exchange(const struct pci_device *d,struct bcm_v5_header header,struct control_trial *ctl) {
    struct bcm_v5_interface bus={.header=header};
    bool bound=v5_bind(d,&bus);
    bool prepared=bound && (!ctl || control_prepare(d,&bus,ctl));
    bool ack=prepared && v5_shutdown(d,&bus);
    bool fenced=v5_fenced(d);
    console_printf("bcm43602-msg: bound=%u shutdown_ack=%u fenced=%u\n",
        (uint64_t)bound,(uint64_t)ack,(uint64_t)fenced);
    return bound && ack && fenced;
}
