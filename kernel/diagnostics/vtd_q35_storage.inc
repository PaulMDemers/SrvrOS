/* Separate disposable SATA and USB disks. Each polled controller owns a
 * bounded ring pool at the same IOVA as the EDUs, backed by distinct RAM.
 * Both remain attached through VM exit. Never open host block devices. */
#include <srvros/ahci.h>
#include <srvros/block.h>
#include <srvros/xhci.h>
#include "../src/drivers/storage_binding.h"

static struct controller {
    struct pci_claim claim;
    struct dma_domain domain;
    struct dma_pool pool;
    struct storage_binding binding;
    struct block_device *disk;
    unsigned n;
    bool master,switching;
} disks[2];

static bool storage_guard(void *ctx,uint16_t id) {
    struct controller *p=ctx;
    const struct pci_device *d=p->binding.device;
    uint16_t cmd=pci_read_config16(d,4);
    return id==targets[2+p->n].source && d==controller[p->n] &&
        pci_read_config32(d,0)==(p->n ? 0x000d1b36 : 0x29228086) &&
        (cmd==0x402 || cmd==0x406) && (p->switching || !!(cmd&4)==p->master) &&
        timer_monotonic_us()<deadline && (active ? stable() : preparation_valid());
}
static bool storage_attach(void *ctx,uint16_t id) {
    return !active && storage_guard(ctx,id);
}
static bool storage_map(void *ctx,const struct dma_mapping *mapping) {
    struct controller *p=ctx;
    struct vtd_range *r=&ranges[4+p->n];
    if (active || r->mapping.bytes || mapping->iova!=INPUT || mapping->physical==INPUT ||
        mapping->direction!=DMA_BIDIRECTIONAL || mapping->bytes!=(p->n?64:4)*PAGE ||
        !pmm_frames_have_tag(mapping->physical,mapping->bytes/PAGE,PMM_FRAME_DMA_PINNED)) return false;
    *r=(struct vtd_range){targets[2+p->n].source,*mapping};
    return true;
}
static bool share_pool(void *ctx,const struct dma_mapping *mapping) {
    struct controller *p=ctx;
    __asm__ volatile("mfence":::"memory");
    return !active && mapping->physical==ranges[4+p->n].mapping.physical;
}
static bool storage_start(void *ctx) {
    struct controller *p=ctx;
    if (!active || !stable() || !equal(before) || p->master) return false;
    p->switching=true;
    bool ok=dma_provider_master(&p->domain,p->binding.device,true);
    p->switching=false;
    p->master=ok;
    return ok;
}
static bool retain_storage(void *ctx) { (void)ctx; return false; }
static bool retain_pool(void *ctx,const struct dma_mapping *mapping) {
    (void)ctx; (void)mapping; return false;
}
static bool no_streaming(void *ctx,const struct dma_mapping *mapping,bool device) {
    (void)device; return retain_pool(ctx,mapping);
}

static void bind_storage(void) {
    for (unsigned i=0;i<2;i++) {
        struct controller *p=&disks[i];
        p->n=i;
        p->binding=(struct storage_binding){controller[i],&p->domain,&p->pool};
        if (!exclusive) CHECK(pci_claim_open(&p->claim,&p->binding.device,1));
        const struct dma_provider io={p,storage_guard,storage_attach,storage_map,no_streaming,
            storage_start,retain_storage,retain_pool,retain_storage,share_pool};
        CHECK(dma_domain_open(&p->domain,&p->claim,&io,32));
        CHECK(dma_pool_open(&p->domain,&p->pool,INPUT,(i?64:4)*PAGE,DMA_BIDIRECTIONAL));
        CHECK(i ? xhci_bind_dma(p->binding) : ahci_bind_dma(p->binding));
    }
}

static bool storage_live(void) {
    for (unsigned i=0;i<2;i++) {
        struct controller *p=&disks[i];
        if (!p->master || !storage_guard(p,targets[i+2].source) ||
            dma_domain_state(&p->domain)!=DMA_RUNNING ||
            !pmm_frames_have_tag(ranges[i+4].mapping.physical,ranges[i+4].mapping.bytes/PAGE,
                                 PMM_FRAME_DMA_PINNED)) return false;
    }
    return true;
}

static void check_storage(unsigned phase) {
    uint8_t payload[512],sector[512];
    for (unsigned i=0;i<512;i++) payload[i]=(uint8_t)(i*73+phase+17);
    CHECK(storage_live());
    struct block_device *sata=disks[0].disk;
    CHECK(block_write(sata,4096+512*phase,payload,512));
    CHECK(sata->flush && sata->flush(sata));
    CHECK(block_read(disks[1].disk,4096+512*phase,sector,512));
    for (unsigned i=0;i<512;i++) CHECK(sector[i]==(uint8_t)(i*31+phase+113));
    CHECK(block_read(sata,4096+512*phase,sector,512));
    for (unsigned i=0;i<512;i++) CHECK(sector[i]==payload[i]);
    CHECK(storage_live());
    console_printf("vtd-guest: storage phase %u SATA write, flush and readback with USB read verified\n",
                   (uint64_t)phase);
}
static void start_storage(void) {
    if (extra_port) {
        CHECK(!ahci_init() && !block_find("ahci0") && !block_find("usb0"));
        for (unsigned i=0;i<2;i++) {
            struct controller *p=&disks[i];
            CHECK(!p->master && pci_read_config16(controller[i],4)==0x402);
            CHECK(dma_domain_quarantine(&p->domain) && !pci_claim_release(&p->claim));
            CHECK(pmm_frames_have_tag(ranges[i+4].mapping.physical,ranges[i+4].mapping.bytes/PAGE,
                                      PMM_FRAME_DMA_PINNED));
        }
        CHECK(stable() && equal(before));
        console_write("vtd-guest: additional SATA disk refused, both storage masters off and pools pinned\n");
        finish(true);
    }
    CHECK(ahci_init());
    disks[0].disk=block_find("ahci0");
    CHECK(disks[0].disk && disks[0].disk->write && disks[0].disk->flush);
    xhci_init();
    CHECK(!rd(0x34) && !xhci_reclaim());
    disks[1].disk=block_find("usb0");
    CHECK(disks[1].disk && !disks[1].disk->write && storage_live());
    CHECK(block_device_size(disks[0].disk)==16*1024*1024 && block_device_size(disks[1].disk)==8*1024*1024);
    /* Check both disposable disk markers before permitting a write. */
    uint8_t sector[512];
    for (unsigned n=0;n<2;n++) {
        CHECK(block_read(disks[n].disk,2048,sector,512));
        for (unsigned i=0;i<512;i++) CHECK(sector[i]==(uint8_t)(n*51+i*17+23));
    }
    if (recovery) {
        /* Independent boot. Read the *prior* disks before any test write. */
        unsigned flushed=scenario("srvros.vtd-test=storage-recover-2") ? 2 :
                         scenario("srvros.vtd-test=storage-recover-1") ? 1 : 0;
        for (unsigned n=0;n<2;n++) for (unsigned phase=0;phase<3;phase++) {
            CHECK(block_read(disks[n].disk,4096+512*phase,sector,512));
            for (unsigned i=0;i<512;i++) {
                unsigned expected=n ? i*31+phase+113 : phase<flushed ? i*73+phase+17 : 0;
                CHECK(sector[i]==(uint8_t)expected);
            }
        }
        CHECK(storage_live() && equal(before) && stable());
        console_printf("vtd-guest: recovery verified both disks, flushed=%u, no guest writes\n",
                       (uint64_t)flushed);
        finish(true);
    }
    check_storage(0);
}

static struct pci_claim *disk_claim(unsigned n) { return &disks[n].claim; }
