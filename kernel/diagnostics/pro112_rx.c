#include "pro112_rx.h"
#include "pro112_admission.h"
#include "../src/pci_claim_internal.h"

/* One producer update covers both ranges. No refill, TX or access to
 * the STA allocator. Only the low DMA address becomes an IOVA. The high
 * D11 word still requires independent validation on the physical bridge. */
enum { SOURCE=0x200, INPUT=18, PAGE=4096, PACKETS=256, SLOT=2048,
       RX_CTL=0x036c0851, OFFSET=(RX_CTL&0xfe)>>1,
       BYTES=PACKETS*SLOT, DATA=0x4000000, HIGH=0x80000000 };
_Static_assert(PACKETS*16==PAGE,"one descriptor page");

static bool block_source(void *ctx,uint16_t id) {
    struct pro112_supervisor *s=ctx;
    return id==SOURCE && s->job.target.source==id && !s->job.target.vector &&
        vtd_queue_block(&s->ticket,&s->job,&s->io,&s->block);
}
static bool block_from_watch(void *ctx) {
    struct pro112_supervisor *s=ctx;
    return s->watch && device_watch_state(&s->watch->state)==WATCH_TRIPPING &&
        s->watch->state.target.domain==s->job.target.domain && block_source(s,SOURCE);
}

bool pro112_watch_start(struct pro112_supervisor *s,struct watch_target t,uint64_t now,
                        uint64_t gap,uint64_t limit) {
    return s && s->watch && t.generation && t.requester==SOURCE && !t.vector &&
        !t.interrupt_index && s->job.target.source==SOURCE && s->job.target.domain==t.domain &&
        !s->job.target.vector && !s->job.target.interrupt_index &&
        device_watch_state(&s->watch->state)==WATCH_OFF &&
        vtd_queue_block_ready(&s->ticket,&s->job,&s->io,&s->block) &&
        device_watch_start(&s->watch->state,t,now,gap,limit,block_from_watch,s);
}

/* The independent PCI lease covers both ends of RP03. Check the route
 * and card without relying on the STA heap, window selectors or IRQ owner. */
static bool config_path(const struct pci_device *c,const struct pci_device *b) {
    return c && b && c->bus==2 && !c->device && !c->function &&
        !b->bus && b->device==28 && b->function==2 &&
        c->vendor_id==0x14e4 && c->device_id==0x43a0 &&
        b->vendor_id==0x8086 && b->device_id==0x8c14 &&
        pci_read_config32(b,0)==0x8c148086 && pci_read_config32(b,0x18)==0x20200 &&
        pci_read_config32(b,0x20)==0xa060a040 &&
        pci_read_config32(c,0)==0x43a014e4 && pci_read_config32(c,8)==0x02800003 &&
        pci_read_config32(c,0x10)==0xa0600004 && !pci_read_config32(c,0x14) &&
        pci_read_config32(c,0x18)==0xa0400004 && !pci_read_config32(c,0x1c) &&
        pci_read_config32(c,0x2c)==0x0134106b && pci_read_config32(c,0x3c)==0x100;
}
static bool config_owned(void *ctx,uint16_t id) {
    struct pro112_supervisor *s=ctx;
    return id==SOURCE && s->config_owned(s->config_ctx,id) && config_path(s->card,s->port);
}

static bool retain(struct pro112_rx *p) {
    /* A stale client handle must not veto the armed supervisor. The
     * broker authenticates the original stop key against its own epoch. */
    if (p->supervisor->key.generation) dma_cutoff_trip(&p->supervisor->key);
    dma_domain_quarantine(&p->domain);
    if (p->claim->generation==p->claim_epoch) pci_claim_quarantine(p->claim);
    return false;
}

static bool post(void *,const struct sta_bus *,const struct sta_result *,const unsigned *);
static bool finish(void *,const struct sta_result *,uint8_t [8][2048]);
static bool single_batch(const struct sta_bus *bus) {
    return bus && bus->batch && bus->batch->ctx && bus->batch->post==post &&
        bus->batch->finish==finish && bus->single_batch && bus->before_listen &&
        !bus->master && !bus->scan && !bus->focused && !bus->hold && !bus->probe && !bus->link &&
        !bus->proof && !bus->personal && !bus->discovery_only && !bus->beacon && !bus->target &&
        !bus->scan_turn && !bus->connect_turn && !bus->prepare_peer && !bus->join &&
        bus->base==0xa0600000 && bus->ram_base==0xa0400000;
}

static bool profile(const struct pro112_rx *p) {
    const struct pci_device *c=p->card,*b=p->port;
    if (p->bus->batch!=&p->batch || p->batch.ctx!=p || !single_batch(p->bus) ||
        p->bus->pool!=p->pool || p->bus->capacity!=p->capacity ||
        p->bus->physical!=p->pool_base || (volatile uint32_t *)p->bus->regs!=p->regs ||
        p->claim->generation!=p->claim_epoch || p->owner->generation!=p->input_epoch ||
        !pci_claim_pair(p->claim,c,b) || !config_path(c,b)) return false;
    unsigned command=pci_read_config16(c,4);
    return (command==0x402 || command==0x406) && (p->switching || !!(command&4)==p->master) &&
        pci_read_config32(c,0x58)==0x806805 && pci_read_config32(c,0x70)==0x18101000 &&
        pci_read_config32(c,0x80)==0x18001000 && pci_read_config32(b,0x80)==0x9005;
}

static bool supervised(const struct pro112_rx *p) {
    return p->watch==p->supervisor->watch &&
        (!p->watching || device_watch_state(&p->watch->state)==(p->watch_closed?WATCH_DONE:WATCH_LIVE));
}

static bool guard(void *ctx,uint16_t id) {
    struct pro112_rx *p=ctx;
    const struct dma_cutoff *key=&p->supervisor->key;
    return id==SOURCE && supervised(p) && !key->attempted && (!key->generation || key->generation==p->domain.generation) &&
        ioapic_hold_check(p->owner) && ioapic_hold_check(&p->input) &&
        profile(p) && p->platform.guard(p->platform.ctx,id) &&
        supervised(p) && !key->attempted && profile(p) &&
        ioapic_hold_check(&p->input) && ioapic_hold_check(p->owner);
}

static bool attach(void *ctx,uint16_t id) {
    struct pro112_rx *p=ctx;
    return id==SOURCE && p->platform.attach(p->platform.ctx,id);
}
static bool map(void *ctx,const struct dma_mapping *m) {
    struct pro112_rx *p=ctx;
    return ((m->iova==p->base && m->bytes==PAGE && m->direction==DMA_TO_DEVICE) ||
            (m->iova==DATA && m->bytes==BYTES && m->direction==DMA_FROM_DEVICE)) &&
        p->platform.map(p->platform.ctx,m);
}
static bool sync_buffer(void *ctx,const struct dma_mapping *m,bool device) {
    struct pro112_rx *p=ctx;
    return p->platform.sync(p->platform.ctx,m,device);
}
static bool unmap(void *ctx,const struct dma_mapping *m) {
    struct pro112_rx *p=ctx;
    return p->platform.unmap(p->platform.ctx,m);
}
static bool detach(void *ctx) {
    struct pro112_rx *p=ctx;
    return p->platform.detach(p->platform.ctx);
}
static bool change_master(struct pro112_rx *p,bool enable) {
    p->switching=true;
    bool ok=dma_provider_master(&p->domain,p->card,enable);
    p->switching=false;
    if (ok) p->master=enable;
    return ok;
}
static bool idle(const struct pro112_rx *p) {
    volatile uint32_t *q=p->regs+0x220/4;
    return q[0]==RX_CTL && q[1]==(p->base&0xffff) && q[2]==p->base &&
           q[3]==HIGH && q[4]==(0x20000000|(p->base&0xffff)) && !(q[5]&0xf0000000);
}
/* Read the owner's D11 aperture directly under the PCI and IRQ lease.
 * STA may drop its request (bit 1) before returning from wlc_up. Require
 * the status bit itself on both sides of the idle queue observations. */
bool pro112_rx_staged(struct pro112_rx *p) {
    if (!p || !p->session || !p->admitted || !p->result || p->detached || p->posted ||
        p->retired || !guard(p,SOURCE)) return false;
    uint32_t clock=p->regs[0x1e0/4];
    if (!(clock&0x20000) || clock==UINT32_MAX || clock==0xdeadbeef || !idle(p)) return false;
    for (unsigned i=0;i<4;i++) {
        volatile uint32_t *q=p->regs+0x200/4+i*16;
        uint32_t addr=p->tx_base[i],index=addr&0xffff;
        if (!addr || q[0]!=0x03780841 || q[1]!=index || q[2]!=addr || q[3]!=HIGH ||
            q[4]!=(0x20000000|index) || (q[5]&0xf0000000)) return false;
    }
    /* No fifth TX or secondary RX engine may become active. Do not
     * accept unmapped banks as idle on this Pro profile. */
    if (p->result->aux_writes || (p->regs[0x300/4]&1) || (p->regs[0x340/4]&1)) return false;
    for (unsigned i=1;i<6;i++) {
        volatile uint32_t *q=p->regs+0x220/4+i*16;
        const unsigned *first=p->result->aux[i-1];
        if ((first[0]&1) || (first[4]>>28) || (first[5]>>28)) return false;
        for (unsigned j=0;j<6;j++) if (first[j]==UINT32_MAX || q[j]!=first[j]) return false;
    }
    return p->regs[0x1e0/4]==clock && guard(p,SOURCE);
}
bool pro112_rx_radio_valid(const struct pro112_rx *p) {
    const struct sta_result *r=p->result;
    return r->up && r->powered && !r->radio_error && !r->radio && !r->mpc_error &&
        !r->tune_error && !r->channel_error && !r->scan_channel && p->channel &&
        r->channel==p->channel && r->target_channel==p->channel &&
        (!r->requested_channel || r->requested_channel==p->channel);
}
static bool grant_ready(struct pro112_rx *p) {
    if (!p->session) return idle(p);
    const struct sta_result *r=p->result;
    return p->startup==PRO112_RECEIVE && pro112_rx_radio_valid(p) && pro112_rx_staged(p) &&
        r->mac_before==p->mac && r->mac_listen==(p->mac|(1u<<20)) &&
        p->regs[0x120/4]==r->mac_listen && guard(p,SOURCE);
}
/* Attachment can consume the entire CPU0 shutdown budget even if
 * CPU1 has just started its independent watch. Check both gates. */
static bool recovery_ready(const struct pro112_rx *p) {
    if (!p->watch) return true;
    if (!p->watch->clock || !p->watch->polls) return false;
    uint64_t now=p->watch->clock();
    return now && now<p->watch->deadline;
}
static bool start(void *ctx) {
    struct pro112_rx *p=ctx;
    struct pro112_supervisor *s=p->supervisor;
    if (p->watch) {
        if (!p->watching) return false;
    } else if (!p->platform.start(p->platform.ctx)) return false;
    return guard(p,SOURCE) && s->job.target.source==SOURCE && !s->job.target.vector &&
        config_owned(s,SOURCE) && (p->watch ||
            vtd_queue_block_ready(&s->ticket,&s->job,&s->io,&s->block)) &&
        guard(p,SOURCE) && grant_ready(p) && recovery_ready(p) && change_master(p,true);
}
/* A reader can advance after the last sampled completion, but it
 * cannot rewind, split a descriptor or pass the single posted batch. */
static bool reader_stopped(const struct pro112_rx *p) {
    const struct sta_result *r=p->result;
    unsigned reader=p->regs[0x230/4];
    unsigned bytes=(reader-r->initial_index)&0xffff;
    return r->initial_base==p->base && r->initial_index==(p->base&0xffff) &&
        r->stopped && reader==r->stopped_reader && !(reader&0xf0000000) &&
        !(bytes&15) && bytes/16>=r->completed && bytes/16<=PACKETS &&
        !p->regs[0x220/4] && !(p->regs[0x234/4]&0xf0000000);
}
static bool drain(void *ctx) {
    struct pro112_rx *p=ctx;
    /* Revoke the grant even if the reader did not acknowledge stop.
     * Never convert a posted count or a Command readback into a return. */
    if (!change_master(p,false) || !p->posted || !reader_stopped(p) ||
        !p->platform.drain(p->platform.ctx) || !guard(p,SOURCE) || !reader_stopped(p)) return false;
    return dma_complete(&p->domain,p->data_ticket) && dma_complete(&p->domain,p->ring_ticket);
}

/* Prepare the live, fenced translation before handing it to CPU1.
 * Never fall back to CPU0 queue writes if the handshake fails. */
static bool handoff(struct pro112_rx *p) {
    struct pro112_supervisor *s=p->supervisor;
    if (!guard(p,SOURCE) || !p->platform.start(p->platform.ctx) || !guard(p,SOURCE)) return false;
    struct watch_target t={p->domain.generation,SOURCE,s->job.target.domain,0,0};
    if (!p->watch->arm || !p->watch->arm(s,t)) return false;
    p->watching=true;
    struct device_watch *w=&p->watch->state;
    const struct dma_cutoff_ops emergency={s,NULL,config_owned};
    return device_watch_state(w)==WATCH_LIVE && w->target.domain==t.domain &&
        w->ctx==s && w->block==block_from_watch && dma_watch_bind(&p->domain,w) &&
        dma_cutoff_arm(&p->domain,&s->key,p->card,&emergency);
}

static bool close_supervised(struct pro112_rx *p) {
    struct pro112_cpu_watch *w=p->watch;
    struct dma_cutoff *stop=&p->supervisor->key;
    enum dma_recovery_result status=dma_recovery_begin(stop,w->clock,w->deadline,w->polls);
    while (status==DMA_RECOVERY_WAIT) {
        /* drain verifies the stopped reader and returns both tickets.
         * Do not hold the Command transition lock while waiting for CPU1. */
        status=dma_recovery_poll(stop,true);
        if (status==DMA_RECOVERY_WAIT) {
            if (w->wait_step && !w->wait_step(p->supervisor)) return false;
            __asm__ volatile("pause":::"memory");
        }
    }
    p->watch_closed=status==DMA_RECOVERY_DRAINED && device_watch_state(&w->state)==WATCH_DONE;
    return p->watch_closed;
}

static bool transition(struct pro112_rx *p,bool enable) {
    if (!enable && p->watch) return close_supervised(p);
#ifndef SRVROS_DMA_HOST_TEST
    uint64_t flags;
    __asm__ volatile("pushfq;popq %0;cli":"=r"(flags)::"memory");
#endif
    bool ok=enable ? ((!p->watch || handoff(p)) && dma_domain_start(&p->domain)) :
                     dma_domain_drain(&p->domain);
#ifndef SRVROS_DMA_HOST_TEST
    if (flags&(1u<<9)) __asm__ volatile("sti":::"memory");
#endif
    return ok;
}

static bool reserve_ring(void *ctx,const struct dma_request *r) {
    struct pro112_rx *p=ctx;
    if (p->ring_ticket || r->iova!=p->base || r->bytes!=PAGE || r->direction!=DMA_TO_DEVICE)
        return false;
    p->ring_ticket=r->ticket;
    return true;
}
static bool publish(void *ctx,const struct dma_request *r) {
    struct pro112_rx *p=ctx;
    unsigned n;
    if (!p->ring_ticket || p->data_ticket || r->iova!=DATA || r->bytes!=BYTES ||
        r->direction!=DMA_FROM_DEVICE || !dma_domain_pending(&p->domain,&n) || n!=2 ||
        !dma_domain_seal(&p->domain) || !guard(p,SOURCE) || !grant_ready(p)) return false;
    p->data_ticket=r->ticket;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!recovery_ready(p) || !supervised(p)) return false;
    p->regs[0x224/4]=p->base+PAGE;
    if (!supervised(p)) return false;
    unsigned tail=p->regs[0x224/4];
    p->posted=tail==p->base+PAGE || tail==((p->base+PAGE)&0xffff);
    return p->posted;
}

/* The owner programs one RX profile, with a 40-byte header. Leave
 * the length clear and seed only the payload area. An all-zero payload
 * must be distinguishable from an untouched allocation. */
static uint8_t initial_byte(unsigned slot,unsigned offset) {
    if (offset<OFFSET) return 0;
    return 1+(slot*131+offset)%255;
}

/* Translate a logical descriptor index to a slot in the private buffer.
 * The host experiment spreads each eight reads over eight distinct pages,
 * then uses their opposite halves. Neither mapping gains any permissions. */
static unsigned packet_slot(const struct pro112_rx *p,unsigned index) {
#ifdef SRVROS_DMA_HOST_TEST
    if (p->placement!=RX_LINEAR) {
        unsigned stripe=(index%8)*32+index/8;
        return stripe^(p->placement==RX_LOWER_FIRST?254u:255u);
    }
#else
    (void)p;
#endif
    return index;
}

/* Inspect the private mappings after bus mastering has stopped, the
 * provider has drained, both tickets have returned and both buffers
 * belong to the CPU. Never infer the amount written from the cursor. */
static bool inspect_batch(const struct pro112_rx *p,const uint32_t *ring,const uint8_t *data,
                          struct pro112_rx_changes *changes) {
    const struct sta_result *r=p->result;
    unsigned sampled=r->completed,final=((r->stopped_reader-r->initial_index)&0xffff)/16;
    if (sampled>final || final>PACKETS || (r->rx_after>>28)>2 ||
        ((r->rx_after-r->initial_index)&0xffff)!=sampled*16 ||
        (p->session && r->rx_ctl!=RX_CTL)) return false;
    unsigned changed=0;
    for (unsigned i=0;i<PACKETS;i++,ring+=4) {
        unsigned slot=packet_slot(p,i);
        const uint8_t *bytes=data+slot*SLOT;
        if (ring[0] || ring[1]!=SLOT || ring[2]!=DATA+slot*SLOT || ring[3]!=HIGH) return false;
        unsigned length=bytes[0]|((unsigned)bytes[1]<<8);
        if (i<final && (!length || length>SLOT-OFFSET)) return false;
        unsigned end=i<final?OFFSET+length:0;
        unsigned payload=0;
        for (unsigned j=0;j<SLOT;j++) {
            if (bytes[j]==initial_byte(slot,j)) continue;
            if (j>=end) return false;
            if (j>=OFFSET) payload++;
            changed++;
        }
        /* A length alone cannot attest to a packet write. Conservatively
         * refuse an indistinguishable payload or unexplained tail bytes. */
        if (i<final && !payload) return false;
    }
    *changes=(struct pro112_rx_changes){sampled,final-sampled,changed,true};
    return true;
}

static bool post(void *ctx,const struct sta_bus *bus,const struct sta_result *r,const unsigned *addresses) {
    struct pro112_rx *p=ctx;
    if (p->attempted) return false;
    p->attempted=true;
#ifdef SRVROS_DMA_HOST_TEST
    if (p->placement!=RX_LINEAR && (!p->session ||
        (p->placement!=RX_LOWER_FIRST && p->placement!=RX_UPPER_FIRST))) return retain(p);
#endif
    if (!p->admitted || bus!=p->bus || !r || (p->session && p->result!=r) || !pro112_rx_revision(&r->rev) || !addresses ||
        bus->batch!=&p->batch || !bus->single_batch || bus->master ||
        !bus->regs || (((uintptr_t)bus->regs|(uintptr_t)bus->pool|bus->physical)&3) ||
        bus->base!=0xa0600000 || bus->ram_base!=0xa0400000 ||
        !bus->pool || bus->capacity<PAGE || bus->capacity>UINT32_MAX-bus->physical ||
        !r->attempted || r->mastered || r->refused || r->timed_out || r->rx_gate!=4 ||
        !r->ring_valid || r->staged!=PACKETS || r->active!=PACKETS || r->tx_maps ||
        r->aux_holes || r->ring_heads!=15 || r->tx_idle!=15 ||
        (r->initial_base&(PAGE-1)) || r->initial_base<bus->physical ||
        r->initial_base-bus->physical>bus->capacity-PAGE || r->initial_base>=DATA ||
        r->requested!=r->initial_base+PAGE || r->initial_index!=(r->initial_base&0xffff) ||
        p->claim->generation!=p->claim_epoch || p->owner->generation!=p->input_epoch ||
        !guard(p,SOURCE)) return retain(p);
    if (p->session && (p->base!=r->initial_base || !grant_ready(p))) return retain(p);
    p->base=r->initial_base;
    p->result=r;
    const struct dma_provider io={p,guard,attach,map,sync_buffer,start,drain,unmap,detach,NULL};
    if (!dma_domain_open(&p->domain,p->claim,&io,32) ||
        !dma_alloc_buffer(&p->domain,&p->ring,p->base,PAGE,DMA_TO_DEVICE) ||
        !dma_alloc_buffer(&p->domain,&p->data,DATA,BYTES,DMA_FROM_DEVICE)) return retain(p);
    uint32_t *out=dma_cpu_address(&p->domain,&p->ring);
    uint8_t *data=dma_cpu_address(&p->domain,&p->data);
    if (!out || !data) return retain(p);
    const uint32_t *in=(const void *)(bus->pool+(p->base-bus->physical));
    for (unsigned i=0;i<PACKETS;i++,in+=4,out+=4) {
        if (in[0] || in[1]!=SLOT || in[2]!=addresses[i] || in[3]!=HIGH ||
            in[2]<bus->physical || in[2]-bus->physical>bus->capacity-SLOT) return retain(p);
        for (unsigned j=0;j<SLOT;j++) data[i*SLOT+j]=initial_byte(i,j);
        out[0]=0; out[1]=SLOT; out[2]=DATA+packet_slot(p,i)*SLOT; out[3]=HIGH;
    }
    const struct dma_cutoff_ops emergency={p->supervisor,block_source,config_owned};
    if ((!p->watch && !dma_cutoff_arm(&p->domain,&p->supervisor->key,p->card,&emergency)) ||
        !dma_sync_for_device(&p->domain,&p->ring) || !dma_sync_for_device(&p->domain,&p->data) ||
        !transition(p,true) ||
        !dma_submit(&p->domain,&p->ring,0,PAGE,DMA_TO_DEVICE,reserve_ring,p) ||
        !dma_submit(&p->domain,&p->data,0,BYTES,DMA_FROM_DEVICE,publish,p)) return retain(p);
    return true;
}

static bool finish(void *ctx,const struct sta_result *r,uint8_t samples[8][2048]) {
    struct pro112_rx *p=ctx;
    if (p->retired) return false;
    if (!r || r!=p->result || !p->posted || !transition(p,false) ||
        !r->published || r->refused || r->rx_error || !samples ||
        !dma_sync_for_cpu(&p->domain,&p->ring) || !dma_sync_for_cpu(&p->domain,&p->data))
        return retain(p);
    const uint32_t *ring=dma_cpu_address(&p->domain,&p->ring);
    uint8_t *bytes=dma_cpu_address(&p->domain,&p->data);
    struct pro112_rx_changes changes;
    if (!ring || !bytes || !guard(p,SOURCE) || !reader_stopped(p) ||
        !inspect_batch(p,ring,bytes,&changes) || !guard(p,SOURCE) || !reader_stopped(p))
        return retain(p);
    for (unsigned i=0;i<changes.sampled && i<8;i++) {
        const uint8_t *slot=bytes+packet_slot(p,i)*SLOT;
        unsigned end=OFFSET+slot[0]+((unsigned)slot[1]<<8);
        for (unsigned j=0;j<SLOT;j++) samples[i][j]=j<end?slot[j]:0;
    }
    /* Scrub packet storage while still CPU-owned, before PMM retirement. */
    volatile uint8_t *scrub=(volatile uint8_t *)bytes;
    for (unsigned i=0;i<BYTES;i++) scrub[i]=0;
    if (!dma_unmap_buffer(&p->domain,&p->data) || !dma_unmap_buffer(&p->domain,&p->ring) ||
        !dma_domain_close(&p->domain)) {
        for (unsigned i=0;i<8;i++)
            for (unsigned j=0;j<SLOT;j++) samples[i][j]=0;
        return retain(p);
    }
    p->changes=changes;
    p->retired=true;
    return true;
}

/* Match the captured Ubuntu query, separately from Air and the R11
 * shadow product. This observation alone cannot authorize attachment. */
bool pro112_rx_revision(const struct sta_revision *r) {
    return pro112_classify_revision(r)==PRO112_PCI_ID && r->boardrev==0x2420 &&
        r->phy==11 && r->phyrev==1 && !r->analog && !r->nvram && r->radio==0x42069000;
}

bool pro112_rx_admit(const struct sta_bus *bus) {
    if (!single_batch(bus)) return false;
    struct pro112_rx *p=bus->batch->ctx;
    if (bus->batch!=&p->batch || p->admitted || p->attempted) return false;
    p->bus=bus;
    p->pool=bus->pool;
    p->pool_base=bus->physical;
    p->capacity=bus->capacity;
    p->regs=(volatile uint32_t *)bus->regs;
    p->admitted=true;
    if (p->claim->generation!=p->claim_epoch || p->owner->generation!=p->input_epoch ||
        !pci_claim_pin_domain(p->claim,&p->domain) ||
        !ioapic_hold_join(&p->input,p->owner,INPUT,p->supervisor->peer_token) || !guard(p,SOURCE)) return retain(p);
    return true;
}

/* Check again before touching an active queue, including on timeout.
 * Losing ownership forbids further MMIO even if Command is still set. */
bool pro112_rx_check(const struct sta_bus *bus) {
    if (!bus || !bus->batch || !bus->batch->ctx || bus->batch->post!=post) return false;
    struct pro112_rx *p=bus->batch->ctx;
    if (!p->admitted || p->bus!=bus || p->retired || p->supervisor->key.attempted) return false;
    if (!guard(p,SOURCE)) return retain(p);
    return true;
}

struct pro112_rx *pro112_rx_session_begin(const struct sta_bus *bus,struct sta_result *r) {
    if (!r || !single_batch(bus) || !bus->watch || !bus->watch_stop) return NULL;
    struct pro112_rx *p=bus->batch->ctx;
    if (!p->watch || !pro112_rx_admit(bus)) return NULL;
    p->session=true;
    p->result=r;
    return p;
}

bool pro112_rx_session_check(struct pro112_rx *p) {
    if (!p || !p->session || p->detached || !p->admitted || p->supervisor->key.attempted)
        return false;
    /* After DMA detach its generation is gone. Never call back into the
     * retired provider. Check the outer ownership directly instead. */
    if (p->retired) {
        const struct sta_result *r=p->result;
        const struct pro112_rx_changes *c=&p->changes;
        return c->verified && c->sampled==r->completed && c->sampled<=PACKETS &&
            c->late<=PACKETS-c->sampled &&
            ((r->stopped_reader-r->initial_index)&0xffff)==(c->sampled+c->late)*16 &&
            p->watch_closed && supervised(p) && !p->master && !p->domain.generation &&
            pci_claim_state(p->claim)==PCI_CLAIMED && ioapic_hold_check(p->owner) &&
            ioapic_hold_check(&p->input) && profile(p);
    }
    return guard(p,SOURCE);
}

/* A vendor reset can exhaust its TX polls and still return success.
 * Verify stop independently, under the outer lease after DMA retirement. */
bool pro112_rx_stopped(struct pro112_rx *p) {
    if (!p || !p->retired || !p->posted || !pro112_rx_session_check(p)) return false;
    const struct sta_result *r=p->result;
    volatile uint32_t *rx=p->regs+0x220/4;
    if (!r->fenced || !r->filter_restored || !reader_stopped(p) ||
        rx[1]!=r->rx_tail || rx[2]!=p->base || rx[3]!=HIGH) return false;
    for (unsigned i=0;i<4;i++) {
        volatile uint32_t *tx=p->regs+0x200/4+i*16;
        uint32_t base=p->tx_base[i],index=base&0xffff;
        if (tx[0] || tx[1]!=index || tx[2]!=base || tx[3]!=HIGH ||
            tx[4]!=index || (tx[5]&0xf0000000)) return false;
    }
    for (unsigned i=1;i<6;i++) {
        if (i>=4 && (p->regs[0x200/4+i*16]&1)) return false;
        for (unsigned j=0;j<6;j++)
            if (rx[i*16+j]!=r->aux[i-1][j]) return false;
    }
    return pro112_rx_session_check(p);
}

bool pro112_rx_session_end(struct pro112_rx *p,bool detached) {
    if (!p || !p->session || p->detached) return false;
    const struct sta_result *r=p->result;
    if (!detached || !r || !r->attached || !r->detach_started || !r->detach_returned ||
        r->pending || r->down_pending || r->timed_out ||
        r->refused || r->active || r->allocated || r->packets || r->timers ||
        r->ring_count!=r->ring_frees || r->map_count!=r->unmaps ||
        p->attempted!=r->attempted || p->attempted!=p->retired ||
        (p->attempted && (!r->down_returned || r->unmaps!=PACKETS || r->tx_maps ||
                          !r->stopped || !r->fenced || !r->filter_restored)) ||
        !pro112_rx_session_check(p)) return retain(p);
    p->detached=true;
    return true;
}

bool pro112_rx_release_input(struct pro112_rx *p) {
    if (!p || !(p->session ? p->detached : p->retired) || !p->input.generation ||
        p->claim->generation!=p->claim_epoch || pci_claim_state(p->claim)!=PCI_CLAIMED ||
        !ioapic_hold_leave(&p->input,p->owner)) return false;
    if (!pci_claim_unpin_domain(p->claim,&p->domain)) return retain(p);
    p->input_released=true;
    return true;
}

uint64_t pro112_rx_publish(struct pro112_rx *p,const struct wifi_service_provider *provider) {
    if (!p || p->batch.ctx!=p || !p->detached || !p->input_released || !p->networks.count) return 0;
    unsigned count=p->networks.count;
    p->networks.count=0;
    uint64_t id=0;
    if (provider && count<=8 && p->retired && p->changes.verified && count<=p->changes.sampled)
        id=wifi_service_publish_observations(provider,p->networks.rows,count);
    volatile uint8_t *bytes=(volatile uint8_t *)&p->networks;
    for (unsigned i=0;i<sizeof p->networks;i++) bytes[i]=0;
    return id;
}

bool pro112_rx_bind(struct pro112_rx *p,struct pci_claim *claim,const struct pci_device *card,
                    const struct pci_device *port,const struct ioapic_hold *owner,const struct dma_provider *io,
                    struct pro112_supervisor *s) {
    struct vtd_batch batch;
    if (s && s->watch && (!s->watch->arm || !s->watch->clock || !s->watch->deadline || !s->watch->polls ||
        device_watch_state(&s->watch->state)!=WATCH_OFF)) return false;
    if (!s || s->card || s->port || s->ticket.attempts || s->ticket.polls || s->ticket.last ||
        s->key.generation || s->key.attempted || s->ticket.self || s->ticket.state!=VTD_UNUSED ||
        !s->config_ctx || !s->config_owned || !s->block.arena || !s->block.publish ||
        !s->io.ctx || !s->io.guard || !s->io.read32 || !s->io.verify || !s->io.write_tail ||
        !s->io.sample || s->job.target.source!=SOURCE || !vtd_block_batch(&batch,&s->job)) return false;
    if (!p || p->batch.ctx || !owner || !io || !io->ctx || io->ctx==s->io.ctx || io->ctx==s->config_ctx ||
        !io->guard || !io->attach || !io->map ||
        !io->sync || !io->start || !io->drain || !io->unmap || !io->detach ||
        !pci_claim_pair(claim,card,port) || pci_claim_state(claim)!=PCI_CLAIMED) return false;
    s->card=card; s->port=port;
    p->supervisor=s;
    p->watch=s->watch;
    p->claim_epoch=claim->generation;
    p->input_epoch=owner->generation;
    p->claim=claim; p->card=card; p->port=port; p->owner=owner; p->platform=*io;
    p->batch=(struct sta_batch){p,post,finish};
    return true;
}
