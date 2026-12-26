#include "dma_fixture.h"
#include <srvros/msi.h>
#include <srvros/device_watch.h>
#include "../kernel/src/arch/x86_64/lapic.h"

bool msi_test_masked=true;
static unsigned bits, eois;
static uint8_t current;

struct endpoint {
    struct pci_claim claim;
    struct dma_domain domain;
    struct msi_route route;
    struct msi_request request;
    struct vtd_ticket ticket;
    unsigned calls;
    bool deny, stuck;
    struct device_watch *during;
};

bool lapic_vector_snapshot(uint8_t vector,struct lapic_vector_state *out) {
    assert(vector>=MSI_FIRST && vector<MSI_FIRST+MSI_COUNT);
    out->bits=vector==current ? bits : 0;
    return true;
}
void lapic_send_eoi(void) { ++eois; bits=0; }

static bool serve(void *ctx) {
    struct endpoint *e=ctx;
    assert(bits==1 && current==e->request.target.vector);
    assert(!msi_quiesce(&e->route) && !msi_retire(&e->route));
    ++e->calls;
    if (e->during) assert(device_watch_poll(e->during,15)==WATCH_BLOCKED);
    return !e->deny;
}
static bool stopped(void *ctx) {
    struct endpoint *e=ctx;
    assert(!msi_quiesce(&e->route) && !msi_retire(&e->route));
    if (e->stuck) bits=2;
    return !e->deny;
}

static bool guard(void *ctx,uint16_t id) {
    struct endpoint *e=ctx;
    return id==e->request.target.source;
}
static bool ready(void *ctx) { return ctx!=NULL; }
static bool unused_map(void *ctx,const struct dma_mapping *map) {
    (void)ctx; (void)map;
    return false;
}
static bool unused_sync(void *ctx,const struct dma_mapping *map,bool device) {
    (void)device;
    return unused_map(ctx,map);
}
static void bind_domain(struct endpoint *e) {
    const struct dma_provider io={e,guard,guard,unused_map,unused_sync,ready,ready,unused_map,ready,NULL};
    assert(dma_domain_open(&e->domain,&e->claim,&io,32));
    assert(dma_msi_ready(&e->claim,DMA_MSI_ENABLE));
    assert(!dma_msi_ready(&e->claim,DMA_MSI_QUIESCE) && !dma_msi_ready(&e->claim,DMA_MSI_RETIRE));
}

static void setup(struct endpoint *e,unsigned n) {
    const struct pci_device *p=devices+n;
    assert(pci_claim_open(&e->claim,&p,1));
    e->request=(struct msi_request){&e->claim,{requester_id(p),n+1,MSI_FIRST+n,n},
                                   &e->ticket,e,serve,stopped};
    assert(!msi_reserve(&e->route,&e->request));
    bind_domain(e);
    msi_test_masked=false;
    assert(!msi_reserve(&e->route,&e->request));
    msi_test_masked=true;
    e->request.target.source^=1;
    assert(!msi_reserve(&e->route,&e->request));
    e->request.target.source^=1;
    current=MSI_FIRST+n;
    bits=2;
    assert(!msi_reserve(&e->route,&e->request));
    bits=0;
    assert(msi_reserve(&e->route,&e->request));
    assert(!msi_reserve(&e->route,&e->request) && msi_live(&e->route));
    assert(!pci_claim_detach(&e->claim,&e->domain));
    volatile uint32_t *cfg=pci_ecam_config32(p->bus,p->device,p->function,0);
    cfg[0]=(uint32_t)p->device_id<<16 | p->vendor_id;
    cfg[1]=0x10u<<16 | 0x402;
    cfg[0x34/4]=0x40;
    cfg[0x40/4]=0x800005;
    cfg[0x44/4]=0xfee00010+32*n;
    struct pci_device alias=*p;
    assert(!pci_claim_msi_switch(&e->claim,&e->route,&alias,n,true));
    const unsigned words[]={0,1,0x34/4,0x40/4,0x44/4,0x48/4,0x4c/4};
    for (unsigned i=0;i<sizeof words/sizeof *words;i++) {
        unsigned j=words[i];
        uint32_t old=cfg[j];
        cfg[j]^=1;
        assert(!pci_claim_msi_switch(&e->claim,&e->route,p,n,true));
        assert(cfg[j]==(old^1));
        cfg[j]=old;
    }
    assert(msi_switch(&e->route,p,true) && cfg[0x40/4]==0x810005);
    assert(!msi_switch(&e->route,p,true));
    assert(msi_switch(&e->route,p,false) && cfg[0x40/4]==0x800005);
    assert(!msi_switch(&e->route,p,false));
    struct msi_route copy=e->route;
    assert(!msi_live(&copy) && !msi_quiesce(&copy));
}

static void deliver(struct endpoint *e,bool serviced) {
    current=e->request.target.vector;
    unsigned before=e->calls,done=eois;
    bits=1;
    msi_dispatch(current);
    assert(!bits && eois==done+1 && e->calls==before+serviced);
}

static bool deny_msi(void *ctx) {
    struct endpoint *e=ctx;
    assert(!msi_live(&e->route));
    return !e->deny;
}

static void watched(void) {
    struct endpoint e[4]={0};
    struct device_watch watches[4]={0};
    for (unsigned i=0;i<4;i++) {
        struct endpoint *p=e+i;
        setup(p,i);
        const struct vtd_requester *r=&p->request.target;
        struct watch_target target={p->domain.generation,r->source,r->domain,r->vector,r->interrupt_index};
        struct device_watch wrong[4]={0};
        for (unsigned j=0;j<4;j++) {
            struct watch_target bad=target;
            if (j==0) bad.domain++;
            if (j==1) bad.vector++;
            if (j==2) bad.interrupt_index++;
            if (j==3) bad.vector=bad.interrupt_index=0;
            assert(device_watch_start(wrong+j,bad,10,5,12,deny_msi,p));
            assert(!dma_watch_bind(&p->domain,wrong+j));
        }
        assert(device_watch_start(watches+i,target,10,5,12,deny_msi,p));
        assert(dma_watch_bind(&p->domain,watches+i));
        assert(!dma_msi_ready(&p->claim,DMA_MSI_RESERVE));
        assert(msi_switch(&p->route,devices+i,true));
        deliver(p,true);
    }
    for (unsigned i=1;i<4;i++) {
        struct endpoint *p=e+i;
        if (i==3) p->during=watches+i;
        else {
            p->deny=i==2;
            assert(device_watch_poll(watches+i,15)==(p->deny?WATCH_UNCERTAIN:WATCH_BLOCKED));
            assert(!msi_live(&p->route) && pci_claim_state(&p->claim)==PCI_ATTACHED);
        }
        deliver(p,i==3);
        assert(pci_claim_state(&p->claim)==PCI_QUARANTINED);
        assert(!msi_live(&p->route) && !msi_quiesce(&p->route) && !msi_retire(&p->route));
        deliver(p,false);
        deliver(e,true);
    }
    assert(e->calls==4);
    puts("PASS watched MSI identity, expiry before and during service, EOI and peer continuity");
}

int main(int argc,char **argv) {
    memory_setup();
    if (argc==2 && !strcmp(argv[1],"watch")) { watched(); return 0; }
    assert(argc==1);
    static struct endpoint all[MSI_COUNT];
    while (device_count<MSI_COUNT) {
        devices[device_count]=(struct pci_device){.bus=1,.device=device_count,.vendor_id=0x1234};
        device_count++;
    }
    struct endpoint *peer=all;
    setup(peer,0);
    for (unsigned n=1;n<MSI_COUNT;++n) {
        struct endpoint *e=&all[n];
        setup(e,n);
        assert(dma_domain_drain(&e->domain));
        assert(!msi_switch(&e->route,devices+n,true) && msi_live(&e->route));
        assert(!dma_domain_close(&e->domain) && dma_domain_state(&e->domain)==DMA_DRAINED);
        if (n==1) {
            e->deny=true;
            deliver(e,true);
        } else if (n==2) {
            bits=2;
            assert(!msi_quiesce(&e->route));
            bits=0;
        } else if (n==3) {
            e->stuck=true;
            assert(!msi_quiesce(&e->route));
            bits=0;
        } else {
            deliver(e,true);
            assert(msi_quiesce(&e->route));
            if (n==4) deliver(e,false);
            struct vtd_ticket *t=&e->ticket;
            *t=(struct vtd_ticket){.self=t,.state=VTD_CONFIRMED,.attempts=1,.polls=2,
                                    .target=e->request.target};
            switch (n) {
            case 5: t->target.domain++; break;
            case 6: t->target.source++; break;
            case 7: t->target.vector++; break;
            case 8: t->target.interrupt_index++; break;
            case 9: t->state=VTD_RETAINED; break;
            case 10: t->self=&peer->ticket; break;
            case 11: t->attempts=2; break;
            case 12: t->polls=0; break;
            case 13: bits=1; break;
            case 14: e->deny=true; break;
            }
            assert(msi_retire(&e->route)==(n==15));
            bits=0;
        }
        assert(!msi_live(&e->route));
        if (n!=15) {
            assert(pci_claim_state(&e->claim)==PCI_QUARANTINED);
            assert(!pci_claim_detach(&e->claim,&e->domain));
        } else {
            assert(dma_domain_close(&e->domain) && pci_claim_release(&e->claim));
            const struct pci_device *p=devices+n;
            assert(pci_claim_open(&e->claim,&p,1));
            bind_domain(e);
            e->ticket=(struct vtd_ticket){0};
            assert(!msi_reserve(&e->route,&e->request));
        }
        deliver(e,false);
        deliver(peer,true);
        assert(msi_live(&peer->route));
    }
    assert(peer->calls==15);
    current=MSI_FIRST;
    assert(!msi_quiesce(&peer->route) && pci_claim_state(&peer->claim)==PCI_QUARANTINED);
    puts("PASS dedicated MSI service, LAPIC EOI, failed drains, ticket identity, late delivery and peer continuity");
}
