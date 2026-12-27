/* The PCI registry, I/O APIC holds, PMM, broker, STA queue path and
 * translation builder are real. No PCI hardware or published remapper. */
#include "dma_fixture.h"
#include "pro112_d11_address.h"
#include <srvros/vtd_legacy.h>
#include <srvros/irq_handlers.h>
#include "../kernel/diagnostics/pro112_rx.h"
#define SRVROS_IOAPIC_HOST_TEST
#include "../kernel/src/arch/x86_64/ioapic.c"

void test_sta_post(const struct sta_bus *,struct sta_result *,const unsigned *);
bool test_sta_close(uint8_t *,uint8_t *,uint8_t *);

enum { BASE=0x1008000, DATA=0x4000000, TABLE=0x8000000, PAGES=16, SIZE=2048 };
static uint32_t lines[256],regs[8192],addresses[256];
static uint8_t heap[1024*1024] __attribute__((aligned(4096)));
static uint64_t arena[PAGES*512] __attribute__((aligned(4096)));
static struct vtd_requester target={0x200,1,0,0};
static struct vtd_range maps[2];
static struct vtd_layout layout={arena,TABLE,PAGES,39,&target,1,maps,2};
static struct pci_claim claim;
static struct ioapic_hold owner;
static struct pro112_rx rx;
static struct sta_result result;
static unsigned mapped,starts,drains,unmaps;
static const char *test;
const char *fixture_stage;
#define STAGE(name) (!strcmp(fixture_stage,name))
static unsigned peer_calls,peer_completions;
static uint64_t peer_token;
static bool live;
static bool stop_at_irq;
static void stop_wifi(void);

/* Fixture only. GSI 18 is active-low level on vector 41, handled by
 * logical IRQ 9. The peer owns device acknowledgement and the generic
 * dispatcher owns EOI. Neither number is a native vector assignment. */
static bool peer_irq(void *context) {
    assert(context==&owner && ioapic_hold_check(&owner) && (lines[0x34]&REMOTE_IRR));
    assert(!irq_handler_remove(peer_token));
    ++peer_calls;
    if (stop_at_irq && peer_calls==1) stop_wifi();
    return true;
}
static void peer_done(void *context) {
    assert(context==&owner && !(lines[0x34]&REMOTE_IRR));
    assert(++peer_completions==peer_calls);
    if (rx.retired && rx.input.generation) assert(!pro112_rx_release_input(&rx));
}
static void deliver_peer(void) {
    assert(irq_handlers_dispatch(9));
    lines[0x34]&=~REMOTE_IRR; /* Simulate the LAPIC EOI broadcast. */
    if (rx.retired && rx.input.generation) {
        /* Remote IRR cleared by EOI, observed completion still pending. */
        assert(!pro112_rx_release_input(&rx));
    }
    irq_handlers_complete(9);
    irq_handlers_finish(9);
}
#define CASE(s) (!strcmp(test,s))

uint32_t ioapic_test_read(uint8_t reg) { return lines[reg]; }
void ioapic_test_write(uint8_t reg,uint32_t value) { (void)reg;(void)value;assert(0); }
static unsigned read_card(unsigned off) { return pci_read_config32(devices,off); }
#include "test_pro112_cutoff.inc"
/* Deterministic AP steps. The separate Q35 test exercises actual CPUs. */
static struct pro112_cpu_watch watch;
static unsigned fault;
static uint64_t bsp_time=10;
static bool arm(struct pro112_supervisor *s,struct watch_target t) {
    assert(s==&supervisor && !s->key.generation && !(read_card(4)&4));
    assert(t.generation==rx.domain.generation && t.domain==1 && t.requester==0x200);
    struct watch_target bad=t;
    bad.vector=97;
    assert(!pro112_watch_start(s,bad,10,5,12));
    if (CASE("live-watch-stale")) ++t.generation;
    assert(pro112_watch_start(s,t,10,5,12));
    if (CASE("live-watch-sta-grant-radio")) result.radio=1;
    if (CASE("live-watch-sta-grant-clock")) regs[0x1e0/4]=0;
    if (CASE("live-watch-sta-budget")) bsp_time=watch.deadline;
    if (CASE("live-watch-early")) __atomic_store_n(&fault,1,__ATOMIC_RELEASE);
    return true;
}
static unsigned waits;
static uint64_t bsp_now(void) { return bsp_time; }
static bool wait_step(struct pro112_supervisor *s) {
    assert(s==&supervisor && drains==1 && !unmaps && !(read_card(4)&4));
    assert(device_watch_state(&watch.state)==WATCH_CLOSING);
    assert(++waits<watch.polls && !pro112_rx_release_input(&rx));
    if (CASE("live-watch-sta-deadline")) { bsp_time=watch.deadline; return true; }
    if (CASE("live-watch-wait") || CASE("live-watch-deadline")) {
        deliver_peer();
        lines[0x34]|=REMOTE_IRR;
        assert(!irq_handler_remove(peer_token) && !dma_sync_for_cpu(&rx.domain,&rx.data));
        if (CASE("live-watch-deadline")) bsp_time=watch.deadline;
        if (waits==1) return true;
    }
    if (!CASE("live-watch-lost")) assert(device_watch_poll(&watch.state,12)==WATCH_DONE);
    return true; /* No invented success if the acknowledgement never came. */
}
static void stop_wifi(void) {
    assert(dma_cutoff_trip(&supervisor.key)==!CASE("live-watch-nopci"));
    if (supervisor.watch) {
        assert(!bells && !supervisor.key.blocked && device_watch_state(&watch.state)==WATCH_STOPPING);
        assert(device_watch_poll(&watch.state,11)==WATCH_BLOCKED);
        assert(supervisor.key.fenced==!CASE("live-watch-nopci"));
        assert(!!(read_card(4)&4)==CASE("live-watch-nopci"));
    } else assert(supervisor.key.fenced && supervisor.key.blocked);
    assert(lines[0x34]==(0xa029|REMOTE_IRR));
}
static bool listen(void) { return true; }
static bool delay(uint64_t us) {
    assert(us==10);
    if (CASE("stop-drift") || CASE("stop-trip")) {
        assert(read_card(4)==0x08100406 && !regs[0x220/4]);
        if (CASE("stop-trip")) assert(dma_cutoff_trip(&supervisor.key));
        else lines[0x34]^=1;
        regs[0x230/4]=0x8020;
        regs[0x234/4]=0xf0000000;
        return CASE("stop-trip");
    }
    return false;
}
static bool guard(void *ctx,uint16_t id) {
    if (rx.master && !rx.posted && CASE("live-watch-sta-publish-mac")) regs[0x120/4]=3;
    if (rx.master && !rx.posted && CASE("live-watch-sta-publish-clock")) regs[0x1e0/4]=0;
    return ctx==&layout && id==0x200;
}
#include "test_pro112_beacons.inc"
#include "test_pro112_placement.inc"
static bool map(void *ctx,const struct dma_mapping *m) {
    assert(ctx==&layout && mapped<2 && !starts);
    assert(pmm_frames_have_tag(m->physical,m->bytes/4096,PMM_FRAME_DMA_PINNED));
    maps[mapped++]=(struct vtd_range){0x200,*m};
    if (placed && mapped==1) reserve_old_backing();
    return true;
}
static bool sync_mapping(void *ctx,const struct dma_mapping *m,bool device) {
    assert(ctx==&layout && mapped==2 && (device?!starts:drains==1));
    assert(m->physical==maps[m->direction==DMA_FROM_DEVICE].mapping.physical);
    if (placed && m->direction==DMA_FROM_DEVICE) {
        observe_backing(m,device);
        /* Only the host can see packet identities and the physical fetch
         * source. Let the transport reject ordinary missing/stray writes. */
        if (wrong_tags || (matched && stale_fetches)) return false;
    }
    if (!device && m->direction==DMA_FROM_DEVICE) {
        if (CASE("live-watch-sta-rx-sync")) {
            uint8_t *data=pmm_phys_to_virt(m->physical);
            data[m->bytes-1]^=1;
        }
        if (CASE("live-watch-sta-rx-sync-reader")) regs[0x230/4]+=16;
    }
    return true;
}
static uint64_t *child_table(uint64_t entry) {
    unsigned long long pa=entry&~4095ull;
    assert(pa>=TABLE && pa<TABLE+sizeof arena);
    return arena+(pa-TABLE)/8;
}
static uint64_t leaf(unsigned long long address) {
    /* The requester is 02:00.0 in domain 1, with a four-level walk.
     * Reject out-of-width addresses before indexing. Otherwise a raw
     * D11 client tag would alias the same low leaf as the PCIe IOVA. */
    if (address>>48 || (arena[4]&4095)!=1 || arena[5]) return 0;
    uint64_t *ctx=child_table(arena[4]);
    if ((ctx[0]&4095)!=1 || ctx[1]!=0x102) return 0;
    uint64_t *page=child_table(ctx[0]);
    for (unsigned shift=39;shift>12;shift-=9) {
        uint64_t entry=page[(address>>shift)&511];
        if ((entry&4095)!=3) return 0;
        page=child_table(entry);
    }
    return page[(address>>12)&511];
}
/* Simulate the two transactions using device-visible addresses only.
 * Each descriptor page and packet slot must fit a single 4 KiB leaf. */
static void *translated_range(uint64_t entry,uint64_t iova,unsigned bytes,unsigned permission) {
    unsigned offset=iova&4095;
    if (!bytes || bytes>4096-offset || (entry&4095)!=permission) return NULL;
    return (uint8_t *)pmm_phys_to_virt(entry&~4095ull)+offset;
}
static void *device_range(uint64_t iova,unsigned bytes,unsigned permission) {
    return translated_range(leaf(iova),iova,bytes,permission);
}
static const uint32_t *device_ring(void) {
    volatile uint32_t *q=regs+0x220/4;
    return device_range(predicted_iova(q[0],q[2],q[3],4096),4096,1);
}
static uint8_t *device_slot(const uint32_t *desc) {
    if (!desc || desc[0] || desc[1]!=SIZE) return NULL;
    return device_range(predicted_iova(desc[1],desc[2],desc[3],SIZE),SIZE,2);
}
static void check_address_model(void) {
    for (unsigned bit=0;bit<32;bit++) {
        unsigned mask=1u<<bit;
        assert(predicted_iova(0,mask,0x80000000,1)==mask);
        assert(predicted_iova(0,DATA,0x80000000^mask,SIZE)==UINT64_MAX);
    }
    for (unsigned ae=1;ae<4;ae++)
        assert(predicted_iova(ae<<16,DATA,0x80000000,SIZE)==UINT64_MAX);
    assert(predicted_iova(0,0xfffff800,0x80000000,SIZE)==0xfffff800);
    assert(predicted_iova(0,0xfffff801,0x80000000,SIZE)==UINT64_MAX);
    assert(predicted_iova(0,DATA,0x80000000,0)==UINT64_MAX);
    assert(!leaf((1ull<<63)|DATA) && !leaf((1ull<<63)|rx.base));
    assert(!leaf((1ull<<48)|DATA) && !leaf((1ull<<32)|DATA) && !leaf(0x80000000|DATA));
    assert(!device_range(DATA,SIZE,1) && !device_range(rx.base,4096,2));
    assert(!device_range(DATA+SIZE+1,SIZE,2));
}
/* The CPU checks backing memory after revocation, without consulting
 * the simulated requester, its address decoder or its translation walk.
 * Synthetic DMA changes a short, distinct prefix per completed slot.
 * The two placements exchange halves of the same four physical pages. */
static bool rx_footprint(const uint8_t *bytes,unsigned half,unsigned completed) {
    if (completed!=4) return false;
    for (unsigned slot=0;slot<256;slot++) {
        unsigned i=slot/64;
        bool selected=(slot%64)==half;
        for (unsigned j=0;j<SIZE;j++) {
            unsigned expected=selected && j<32+i ? 0x10+i : 0xa5;
            if (bytes[slot*SIZE+j]!=expected) return false;
        }
    }
    return true;
}
static void placement_pair(uint32_t *ring,uint8_t *data,uint32_t packets) {
    for (unsigned half=0;half<2;half++) {
        /* Permute all slots bijectively so descriptor 0..3 selects
         * slots 0,64,128,192 or their adjacent partners. */
        for (unsigned i=0;i<256;i++) {
            unsigned slot=((i%4)*64+i/4)^half;
            ring[4*i+2]=packets+SIZE*slot;
        }
        uint32_t saved[1024];
        memcpy(saved,ring,sizeof saved);
        memset(data,0xa5,256*SIZE);
        assert(vtd_legacy_build(&layout));
        const uint32_t *descriptors=device_ring();
        assert(descriptors);
        for (unsigned i=0;i<4;i++) {
            uint8_t *slot=device_slot(descriptors+4*i);
            assert(slot);
            memset(slot,0x10+i,32+i);
        }
        assert(vtd_legacy_revoked(&layout,0x200) && !device_ring() && !device_slot(ring));
        assert(!memcmp(saved,ring,sizeof saved));
        assert(rx_footprint(data,half,4) && !rx_footprint(data,half^1,4) && !rx_footprint(data,half,3));
        unsigned changes[]={half*SIZE,half*SIZE+32,(half^1)*SIZE,256*SIZE-1};
        for (unsigned i=0;i<sizeof changes/sizeof *changes;i++) {
            data[changes[i]]^=1;
            assert(!rx_footprint(data,half,4));
            data[changes[i]]^=1;
        }
    }
}
/* Vary bits 31:30 independently for ring reads and packet writes.
 * Build unpublished images only. None of the alternative low-word
 * interpretations may alias a mapped page for the same transaction. */
static void address_matrix(void) {
    memory_setup();
    maps[0]=(struct vtd_range){0x200,{0x100000,0,4096,DMA_TO_DEVICE}};
    maps[1]=(struct vtd_range){0x200,{0x200000,0,128*4096,DMA_FROM_DEVICE}};
    uint32_t *q=regs+0x220/4;
    uint32_t *ring=pmm_phys_to_virt(maps[0].mapping.physical);
    uint8_t *data=pmm_phys_to_virt(maps[1].mapping.physical);
    for (unsigned r=0;r<4;r++) for (unsigned w=0;w<4;w++) {
        uint32_t base=0x1019000|(r<<30), packets=DATA|(w<<30);
        maps[0].mapping.iova=base;
        maps[1].mapping.iova=packets;
        assert(vtd_legacy_build(&layout));
        q[0]=0x036c0851; q[2]=base; q[3]=0x80000000;
        assert(device_ring()==ring);
        for (unsigned i=0;i<256;i++) {
            uint32_t *desc=ring+i*4;
            desc[0]=0; desc[1]=SIZE; desc[2]=packets+SIZE*i; desc[3]=0x80000000;
            assert(device_slot(desc)==data+SIZE*i);
            for (unsigned bits=1;bits<=3;bits++)
                assert(!leaf(desc[2]^(bits<<30)));
        }
        for (unsigned bits=1;bits<=3;bits++) {
            assert(!leaf(base^(bits<<30)));
            q[0]^=bits<<16;
            assert(!device_ring());
            q[0]^=bits<<16;
        }
        assert(vtd_legacy_revoked(&layout,0x200));
        assert(!device_ring() && !device_slot(ring));
        placement_pair(ring,data,packets);
    }
}
/* Model a retained read translation across reuse of the same ring IOVA.
 * Both images are unpublished. Revoke the scratch image before building
 * the current one, without changing the broker's two live mappings. */
static void cache_old_translation(void) {
    struct vtd_range prior[2]={maps[0],maps[1]};
    prior[0].mapping.physical=OLD_RING;
    struct vtd_layout previous=layout;
    previous.ranges=prior;
    assert(vtd_legacy_build(&previous));
    cached_leaf=leaf(rx.base);
    assert(cached_leaf==(OLD_RING|1) && device_ring()==pmm_phys_to_virt(OLD_RING));
    for (unsigned i=0;i<128;i++)
        assert(leaf(DATA+4096*i)==((maps[1].mapping.physical+4096*i)|2));
    assert(vtd_legacy_revoked(&previous,0x200) && !device_ring() && !leaf(rx.base));
    check_old_backing();
}
static bool start(void *ctx) {
    assert(ctx==&layout && !starts++ && mapped==2 && (read_card(4)&0xffff)==0x402);
    if (relocated) cache_old_translation();
    assert(vtd_legacy_build(&layout));
    for (unsigned i=0;i<512;i++) {
        if (i!=4) assert(!arena[i]);
        assert(!arena[512+i]); /* No remappable MSI. */
    }
    unsigned base=rx.base;
    assert(base==(CASE("live-watch-sta-vendor")?0x1019000:BASE));
    assert(leaf(base)==(maps[0].mapping.physical|1));
    assert(!leaf(base-4096) && !leaf(base+4096) && !leaf(DATA-4096) && !leaf(DATA+128*4096));
    for (unsigned i=0;i<128;i++) assert(leaf(DATA+4096*i)==((maps[1].mapping.physical+4096*i)|2));
    check_address_model();
    const uint32_t *ring=device_ring();
    assert(ring && ring==pmm_phys_to_virt(maps[0].mapping.physical));
    if (relocated) {
        assert(leaf(base)==(NEW_RING|1) && !leaf(OLD_RING) && !leaf(NEW_RING));
        assert((!memcmp(ring,previous_ring,sizeof previous_ring))==STAGE("rx-stale-same"));
    }
    const uint8_t *data=pmm_phys_to_virt(maps[1].mapping.physical);
    for (unsigned i=0;i<256;i++) {
        unsigned index=descriptor_at(i);
        const uint32_t *desc=ring+4*index;
        assert(!desc[0] && desc[1]==SIZE && desc[2]==DATA+SIZE*i &&
               desc[3]==0x80000000 && !leaf(addresses[index]));
        assert(device_slot(desc)==data+SIZE*i);
    }
    prepare_queue();
    if (CASE("drift-start")) lines[0x34]^=1;
    if (CASE("wrong-source")) devices[0].device_id^=1;
    return !CASE("lost-start");
}
static bool drain(void *ctx) {
    unsigned pending;
    assert(ctx==&layout && !drains++ && (read_card(4)&0xffff)==0x402);
    assert(dma_domain_pending(&rx.domain,&pending) && pending==2);
    if (CASE("live-watch-late")) bsp_time=watch.deadline;
    if (CASE("drift-drain")) lines[0x35]^=1u<<24;
    return !CASE("lost-drain");
}
static bool unmap(void *ctx,const struct dma_mapping *m) {
    assert(ctx==&layout && drains==1 && unmaps<2);
    if (!unmaps) {
        assert(m->direction==DMA_FROM_DEVICE);
        const uint8_t *p=pmm_phys_to_virt(m->physical);
        for (unsigned i=0;i<m->bytes;i++) assert(!p[i]);
        assert(vtd_legacy_revoked(&layout,0x200) && !child_table(arena[4])[0]);
        assert(!device_ring() && !leaf(DATA) && !leaf(DATA+128*4096-1));
    }
    ++unmaps;
    return !CASE("lost-unmap");
}
static bool detach(void *ctx) { return ctx==&layout && unmaps==2; }
#include "test_pro112_session.inc"

static void config(void) {
    memory_setup();
    /* Force the next DMA frame above both possible packet backings. */
    if (relocated) assert(pmm_alloc_frames((NEW_RING-OLD_RING)/4096)==OLD_RING);
    volatile uint32_t *card=pci_ecam_config32(2,0,0,0),*port=pci_ecam_config32(0,28,2,0);
    card[0]=0x43a014e4; card[1]=0x08100402; card[2]=0x02800003;
    card[0x10/4]=0xa0600004;card[0x18/4]=0xa0400004;card[0x70/4]=0x18101000;
    port[0x20/4]=0xa060a040;
    card[0x2c/4]=0x0134106b; card[0x3c/4]=0x100; card[0x58/4]=0x806805; card[0x80/4]=0x18001000;
    port[0]=0x8c148086; port[0x18/4]=0x20200; port[0x80/4]=0x9005;
    const struct pci_device *pair[]={devices,devices+1};
    assert(pci_claim_open(&claim,pair,2));
    ioapic=lines;max_redirection_entry=23;
    live=!strncmp(test,"live",4);
    stop_at_irq=CASE("live-trip") || CASE("live-watch-trip") || CASE("live-watch-nopci");
    lines[0x34]=live ? 0xa029 : 0x10000;
    if (CASE("live-edge")) lines[0x34]&=~IOAPIC_REDIR_TRIGGER_LEVEL;
    if (CASE("live-high")) lines[0x35]=1u<<24;
    if (CASE("live-vector")) lines[0x34]=0xa061;
    lines[0x36]=0x10000;
    assert(ioapic_hold_gsi(&owner,CASE("wrong-gsi")?19:18,lines[0x34],lines[0x35]));
    struct ioapic_hold copy=owner,second={0};
    assert(!ioapic_hold_join(&second,&copy,18,0));
    struct dma_provider io={&layout,guard,guard,map,sync_mapping,start,drain,unmap,detach,NULL};
    setup_supervisor();
    if (!strncmp(test,"live-watch",10)) {
        watch.arm=arm;
        watch.clock=bsp_now;
        watch.deadline=20;
        watch.polls=4;
        watch.wait_step=wait_step;
        watch.state.failure=&fault;
        supervisor.watch=&watch;
    }
    if ((live && !CASE("live-missing")) || CASE("masked-token")) {
        peer_token=irq_handler_register_observed(CASE("live-line")?10:9,peer_irq,
            CASE("live-unobserved")?NULL:peer_done,CASE("live-context")?(void *)&rx:&owner);
        assert(peer_token);
        supervisor.peer_token=peer_token;
        if (CASE("live-stale")) {
            assert(irq_handler_remove(peer_token));
            peer_token=irq_handler_register_observed(9,peer_irq,peer_done,&owner);
            assert(peer_token && supervisor.peer_token!=peer_token);
        }
        if (CASE("live-pending")) lines[0x34]|=REMOTE_IRR;
    }
    assert(!pro112_rx_bind(&rx,&claim,devices,devices+1,&owner,&io,NULL));
    supervisor.job.target.source++;
    assert(!pro112_rx_bind(&rx,&claim,devices,devices+1,&owner,&io,&supervisor));
    supervisor.job.target.source--;
    struct pci_device alias=*devices;
    assert(!pro112_rx_bind(&rx,&claim,&alias,devices+1,&owner,&io,&supervisor));
    assert(!pro112_rx_bind(&rx,&claim,devices+1,devices,&owner,&io,&supervisor));
    assert(pro112_rx_bind(&rx,&claim,devices,devices+1,&owner,&io,&supervisor));
    assert(!pro112_rx_bind(&rx,&claim,devices,devices+1,&owner,&io,&supervisor));
    if (CASE("rebind")) {
        assert(pci_claim_release(&claim) && pci_claim_open(&claim,pair,2));
    }
    if (CASE("wrong-bar")) card[0x14/4]=1;
    if (CASE("wrong-port")) port[0x20/4]^=0x100000;
    if (CASE("wrong-board")) card[0x2c/4]^=1;
    if (CASE("msi")) card[0x58/4]|=1u<<16;
    if (CASE("intx")) card[1]&=~0x400;
    if (!strncmp(test,"live-watch-sta-",15)) {
        fixture_stage=test+15;
        return;
    }
    uint32_t *ring=(void *)(heap+0x8000);
    for (unsigned i=0;i<256;i++) {
        ring[4*i+1]=SIZE;
        addresses[i]=ring[4*i+2]=0x1010000+i*SIZE;
        ring[4*i+3]=0x80000000;
    }
    if (CASE("address")) ring[1022]+=1;
    if (CASE("high")) ring[1023]=0;
    if (CASE("length")) ring[1021]++;
    regs[0x220/4]=0x036c0851;regs[0x224/4]=0x8000;regs[0x228/4]=BASE;
    regs[0x22c/4]=0x80000000;regs[0x230/4]=0x20008000;
    result=(struct sta_result){.initial_base=BASE,.initial_index=0x8000,.requested=BASE+4096,
        .staged=256,.active=256,.ring_valid=true,.rx_gate=4,.ring_heads=15,.tx_idle=15};
}
int main(int argc,char **argv) {
    assert(argc==2);
    test=argv[1];
    if (!strncmp(test,"beacon-",7)) {
        beacon_batch=true;
        test+=7;
        assert(!strncmp(test,"live-watch-sta-",15));
    }
    select_placement();
    if (CASE("d11-address")) { address_matrix();return 0; }
    config();
    struct sta_bus ops={.regs=(volatile uint8_t *)regs,.pool=heap,.capacity=sizeof heap,.physical=0x1000000,
        .base=0xa0600000,.ram_base=0xa0400000,.single_batch=true,.read=read_card,.delay=delay,.batch=&rx.batch,.before_listen=listen};
    struct sta_revision captured={.vendor=0x14e4,.device=0x43a0,.board=0x134,.board_vendor=0x106b,
        .boardrev=0x2420,.chip=0x4360,.chiprev=3,.core=42,.phy=11,.phyrev=1,.radio=0x42069000,.bus=1};
    assert(pro112_rx_revision(&captured));
    if (fixture_stage) {
        run_session(&ops,captured);
        check_networks();
        return 0;
    }
    result.rev=captured;
    if (CASE("wrong-revision")) result.rev.boardrev=0x2205;
    ops.single_batch=false;
    assert(!pro112_rx_admit(&ops));
    ops.single_batch=true;
    if (CASE("stale-hold"))
        assert(ioapic_hold_release(&owner) && ioapic_hold_gsi(&owner,18,0x10000,0));
    bool admitted=pro112_rx_admit(&ops);
    assert(!pro112_rx_admit(&ops));
    if ((live && !supervisor.watch && !CASE("live") && !stop_at_irq && !CASE("live-drift")) ||
        CASE("masked-token") || CASE("stale-hold")) {
        assert(!admitted && !mapped && !starts && !rx.attempted && !rx.input.generation);
        assert(pci_claim_state(&claim)==PCI_QUARANTINED && !(read_card(4)&4));
        if (peer_token) assert(irq_handler_remove(peer_token));
        return 0;
    }
    if (CASE("wrong-gsi") || CASE("wrong-bar") || CASE("wrong-port") ||
        CASE("wrong-board") || CASE("msi") || CASE("intx") || CASE("rebind")) {
        assert(!admitted && !mapped && !starts && !rx.attempted);
        assert(pci_claim_state(&claim)==(CASE("rebind")?PCI_CLAIMED:PCI_QUARANTINED));
        return 0;
    }
    assert(admitted && pro112_rx_check(&ops));
    if (CASE("shifted-heap")) ops.pool+=4096;
    assert(!ioapic_hold_release(&owner) && !ioapic_hold_release(&rx.input));
    if (live) assert(!irq_handler_remove(peer_token));
    test_sta_post(&ops,&result,addresses);
    if (CASE("wrong-revision") || CASE("address") || CASE("high") || CASE("length") || CASE("drift-start") || CASE("lost-start") ||
        CASE("no-pci-start") || CASE("no-unit-start") || CASE("busy-start") ||
        CASE("token-start") || CASE("queue-drift-start") || CASE("domain-start") ||
        CASE("live-watch-early") || CASE("live-watch-stale") || CASE("wrong-source") || CASE("shifted-heap")) {
        assert(!result.mastered && !result.published && regs[0x224/4]==0x8000 && !(read_card(4)&4));
        assert(pci_claim_state(&claim)==PCI_QUARANTINED);
        assert(!unmaps && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==(mapped?129:0));
        return 0;
    }
    assert(!bells && !publications && !supervisor.ticket.self && clock_tick);
    assert(result.mastered && result.published && regs[0x224/4]==BASE+4096 && (read_card(4)&0xffff)==0x406);
    unsigned count;
    assert(dma_domain_state(&rx.domain)==DMA_SEALED && dma_domain_pending(&rx.domain,&count) && count==2);
    assert(!dma_sync_for_cpu(&rx.domain,&rx.data) && !pro112_rx_release_input(&rx));
    assert(!ioapic_mask_gsi(18,true) && !ioapic_prepare_gsi(18,41,true,true));
    assert(!rx.batch.post(&rx,&ops,&result,addresses));
    if (terminal_case()) {
        independent_stop();
        assert(!pro112_rx_check(&ops));
        return 0;
    }
    uint8_t *bytes=pmm_phys_to_virt(maps[1].mapping.physical);
    bytes[0]=31;
    memset(bytes+40,0,31);
    bytes[SIZE]=(SIZE-40)&255;
    bytes[SIZE+1]=(SIZE-40)>>8;
    memset(bytes+SIZE+40,0,SIZE-40);
    bytes[2*SIZE-1]=19;
    result.completed=2; result.rx_after=0x20008020;
    regs[0x230/4]=(CASE("stuck") || CASE("stop-drift") || CASE("stop-trip"))?0x10008020:0x8020;
    if (CASE("live-watch-wait")) {
        /* Slot 2 is visible at stop only. It must never enter saved_rx. */
        uint8_t *late=device_slot(device_ring()+8);
        late[0]=37;
        memset(late+40,0,37);
        regs[0x230/4]=0x8030;
    }
    if (live) {
        assert(!ioapic_hold_release(&owner) && !irq_handler_remove(peer_token));
        lines[0x34]|=REMOTE_IRR;
        deliver_peer();
        assert(peer_completions==1 && ioapic_hold_check(&rx.input));
        if (stop_at_irq) {
            assert(!pro112_rx_check(&ops) && !pro112_rx_release_input(&rx));
            assert(!irq_handler_remove(peer_token) && !ioapic_hold_release(&owner));
            assert(bells==1 && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
            lines[0x34]|=REMOTE_IRR;
            deliver_peer();
            assert(peer_completions==2 && lines[0x34]==0xa029 && !ioapic_mask_gsi(18,true));
            return 0;
        }
        if (CASE("live-watch-timeout") || CASE("live-watch-trap")) {
            if (CASE("live-watch-trap")) __atomic_store_n(&fault,1,__ATOMIC_RELEASE);
            else assert(device_watch_poll(&watch.state,15)==WATCH_BLOCKED);
            assert(!pro112_rx_check(&ops) && supervisor.key.fenced && !supervisor.key.blocked);
            assert(bells==(unsigned)CASE("live-watch-timeout") && !irq_handler_remove(peer_token));
            assert(!pro112_rx_release_input(&rx) && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
            lines[0x34]|=REMOTE_IRR;
            deliver_peer();
            assert(peer_completions==2);
            return 0;
        }
        if (CASE("live-drift") || CASE("live-watch-drift")) {
            lines[0x35]^=1u<<24;
            assert(!pro112_rx_check(&ops));
            if (supervisor.watch) {
                assert(!bells && device_watch_state(&watch.state)==WATCH_STOPPING);
                assert(device_watch_poll(&watch.state,11)==WATCH_BLOCKED && bells==1);
            }
            lines[0x35]=0;
            assert(!ioapic_hold_check(&owner) && !irq_handler_remove(peer_token));
        } else lines[0x34]|=REMOTE_IRR;
    }
    if (CASE("drift")) {
        lines[0x34]^=1; assert(!ioapic_hold_check(&owner)); lines[0x34]^=1;
    }
    if (CASE("bad-count")) result.completed=3;
    if (CASE("stale-domain")) {
        ++rx.domain.generation;
        assert(!pro112_rx_check(&ops) && supervisor.key.attempted && supervisor.key.blocked);
        rx.domain.generation=supervisor.key.generation;
        assert(dma_domain_state(&rx.domain)==DMA_QUARANTINED && !pro112_rx_check(&ops));
    }
    if (CASE("poll-loss")) {
        lines[0x34]^=1;
        assert(!pro112_rx_check(&ops));
        lines[0x34]^=1;
    }
    uint8_t first,last,unused;
    bool ok=test_sta_close(&first,&last,&unused);
    assert(!(heap[0x10000] || heap[0x10fff]));
    if (CASE("masked") || CASE("live") || CASE("live-watch") || CASE("live-watch-wait")) {
        if (supervisor.watch) assert(rx.watch_closed && !bells && device_watch_state(&watch.state)==WATCH_DONE);
        assert(rx.changes.verified && rx.changes.sampled==2 && rx.changes.late==(unsigned)CASE("live-watch-wait"));
        assert(ok && first==31 && last==19 && !unused && result.fenced && result.filter_restored);
        assert(rx.retired && unmaps==2 && !pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
        if (live) {
            assert(!pro112_rx_release_input(&rx));
            deliver_peer();
            assert(peer_completions==(CASE("live-watch-wait")?4u:2u) && !irq_handler_remove(peer_token));
        }
        assert(pro112_rx_release_input(&rx) && !pro112_rx_release_input(&rx));
        if (live) {
            lines[0x34]|=REMOTE_IRR;
            deliver_peer();
            assert(peer_completions==(CASE("live-watch-wait")?5u:3u) && irq_handler_remove(peer_token));
        }
        assert(!ioapic_mask_gsi(18,true) && ioapic_hold_release(&owner));
        assert(pci_claim_release(&claim));
        assert(!dma_cutoff_trip(&supervisor.key) && !supervisor.key.attempted);
    } else {
        assert(!ok && !pro112_rx_release_input(&rx) && !pci_claim_release(&claim));
        assert(pci_claim_state(&claim)==PCI_QUARANTINED && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129);
        assert(!first && !last && !unused && unmaps==(unsigned)CASE("lost-unmap"));
        assert(read_card(4)==0x08100402 && supervisor.key.attempted && supervisor.key.fenced);
        if (CASE("live-watch-lost") || CASE("live-watch-deadline") || CASE("live-watch-late")) {
            assert(!bells && !unmaps && !irq_handler_remove(peer_token) && !rx.retired);
            if (CASE("live-watch-late")) {
                assert(!waits && device_watch_state(&watch.state)==WATCH_STOPPING);
                assert(device_watch_poll(&watch.state,13)==WATCH_BLOCKED && bells==1);
            } else {
                assert(waits==(CASE("live-watch-lost")?3u:1u));
                assert(device_watch_state(&watch.state)==WATCH_CLOSING);
                assert(device_watch_poll(&watch.state,13)==WATCH_DONE);
            }
            assert(dma_recovery_poll(&supervisor.key,true)==DMA_RECOVERY_RETAINED);
            deliver_peer();
            assert(peer_completions==(CASE("live-watch-deadline")?3u:2u));
            assert(!pro112_rx_release_input(&rx) && !irq_handler_remove(peer_token));
        }
        if (CASE("stop-drift") || CASE("stop-trip"))
            assert(supervisor.key.blocked && !result.stopped && !result.rx_error &&
                   result.stopped_reader==0x10008020 && bells==1 && !drains);
        if (CASE("drift") || CASE("live-drift") || CASE("poll-loss"))
            assert(supervisor.key.blocked && bells==1 && !drains && regs[0x220/4]==0x036c0851);
        assert(!ioapic_mask_gsi(18,true));
    }
}
