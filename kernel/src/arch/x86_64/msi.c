#include "msi_pci.h"
#include "../../pci_claim_internal.h"
#include "lapic.h"

enum state { EMPTY, ACTIVE, SERVICING, CHECKING, QUIET, HELD, RETIRED };
struct slot {
    struct msi_route *key;
    struct msi_request request;
    uint64_t generation;
    enum state state;
    bool enabled;
};
static struct slot slots[MSI_COUNT];
static bool busy;

static bool masked(void) {
#ifdef SRVROS_MSI_HOST_TEST
    extern bool msi_test_masked;
    return msi_test_masked;
#else
    uint64_t flags;
    __asm__ volatile("pushfq;popq %0":"=r"(flags)::"memory");
    return !(flags&(1u<<9));
#endif
}

static bool apic(uint8_t vector,unsigned expected) {
    struct lapic_vector_state sample;
    return lapic_vector_snapshot(vector,&sample) && sample.bits==expected;
}

static bool attached(const struct slot *s) {
    uint16_t id;
    return s->key && s->key->generation==s->generation &&
        pci_claim_state(s->request.claim)==PCI_ATTACHED &&
        dma_msi_ready(s->request.claim,DMA_MSI_SERVICE) &&
        pci_claim_requester(s->request.claim,&id) && id==s->request.target.source;
}

static bool retain(struct slot *s) {
    if (s->key) pci_claim_quarantine(s->request.claim);
    s->state=HELD;
    return false;
}

static struct slot *lookup(const struct msi_route *key) {
    if (!key || !key->generation || key->generation>MSI_COUNT) return 0;
    struct slot *s=&slots[key->generation-1];
    return s->key==key && s->generation==key->generation ? s : 0;
}

static bool fresh(const struct vtd_ticket *t) {
    return t && !t->self && t->state==VTD_UNUSED && !t->last && !t->polls && !t->attempts;
}

bool msi_reserve(struct msi_route *key,const struct msi_request *r) {
    if (!masked() || busy || !key || key->generation || !r || !r->serve || !r->ctx ||
        !r->stopped || !fresh(r->ticket) || !r->target.domain) return false;
    uint8_t v=r->target.vector;
    uint16_t id;
    if (v<MSI_FIRST || v>=MSI_FIRST+MSI_COUNT || slots[v-MSI_FIRST].state!=EMPTY ||
        !pci_claim_requester(r->claim,&id) || r->target.source!=id || !apic(v,0)) return false;
    for (unsigned i=0;i<MSI_COUNT;i++) {
        const struct slot *s=&slots[i];
        if (s->key && (s->key==key || r->ticket==s->request.ticket ||
            r->target.interrupt_index==s->request.target.interrupt_index)) return false;
    }
    if (!dma_msi_ready(r->claim,DMA_MSI_RESERVE) || !pci_claim_pin_msi(r->claim,key,&r->target)) return false;
    struct slot *s=&slots[v-MSI_FIRST];
    key->generation=v-MSI_FIRST+1;
    *s=(struct slot){key,*r,key->generation,ACTIVE,false};
    if (!attached(s) || !apic(v,0)) return retain(s);
    return true;
}

bool msi_live(const struct msi_route *key) {
    if (!masked()) return false;
    struct slot *s=lookup(key);
    return s && s->state==ACTIVE && attached(s);
}

bool msi_switch(struct msi_route *key,const struct pci_device *device,bool enable) {
    if (busy || !msi_live(key)) return false;
    struct slot *s=lookup(key);
    if (s->enabled==enable) return false;
    const struct msi_request *r=&s->request;
    if (enable && !dma_msi_ready(r->claim,DMA_MSI_ENABLE)) return false;
    busy=true;
    bool ok=apic(r->target.vector,0) &&
            pci_claim_msi_switch(r->claim,key,device,r->target.interrupt_index,enable) &&
            s->state==ACTIVE && attached(s) && apic(r->target.vector,0);
    busy=false;
    if (!ok) return retain(s);
    s->enabled=enable;
    return true;
}

void msi_dispatch(uint8_t vector) {
    if (vector<MSI_FIRST || vector>=MSI_FIRST+MSI_COUNT) return;
    struct slot *s=&slots[vector-MSI_FIRST];
    bool owner=!busy;
    busy=true;
    if (!owner || !masked() || s->state!=ACTIVE || !apic(vector,1) || !attached(s)) {
        retain(s);
        lapic_send_eoi();
    } else {
        s->state=SERVICING;
        bool served=s->request.serve(s->request.ctx);
        lapic_send_eoi();
        if (!served || s->state!=SERVICING || !masked() || !apic(vector,0) || !attached(s))
            retain(s);
        else s->state=ACTIVE;
    }
    if (owner) busy=false;
}

static bool completed(const struct msi_request *r) {
    const struct vtd_ticket *t=r->ticket;
    return t->self==t && t->state==VTD_CONFIRMED && t->attempts==1 && t->polls &&
        r->target.source==t->target.source && r->target.domain==t->target.domain &&
        r->target.vector==t->target.vector && r->target.interrupt_index==t->target.interrupt_index;
}

static bool transition(struct msi_route *key,bool retire) {
    if (!masked() || busy) return false;
    struct slot *s=lookup(key);
    if (!s || s->state!=(retire ? QUIET : ACTIVE)) return false;
    const struct msi_request *r=&s->request;
    uint8_t v=r->target.vector;
    enum dma_msi_step step=retire ? DMA_MSI_RETIRE : DMA_MSI_QUIESCE;
    s->state=CHECKING;
    busy=true;
    bool ok=!s->enabled && attached(s) && dma_msi_ready(r->claim,step) &&
            apic(v,0) && (retire ? completed(r) : fresh(r->ticket)) &&
            r->stopped(r->ctx) && s->state==CHECKING && masked() && attached(s) &&
            dma_msi_ready(r->claim,step) && apic(v,0) && (retire ? completed(r) : fresh(r->ticket));
    busy=false;
    if (!ok) return retain(s);
    if (retire) {
        if (!pci_claim_unpin_msi(r->claim,key)) return retain(s);
        *s=(struct slot){.state=RETIRED};
        key->generation=0;
    } else s->state=QUIET;
    return true;
}

bool msi_quiesce(struct msi_route *key) { return transition(key,false); }
bool msi_retire(struct msi_route *key) { return transition(key,true); }
