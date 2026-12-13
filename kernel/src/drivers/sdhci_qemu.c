#include <srvros/sdhci.h>
#include <srvros/sdhci_qemu.h>
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/sha256.h>
#include <srvros/vmm.h>

/* QEMU's dedicated 256-byte PCI SDHCI BAR. Native reader identities and
 * resource policies are qualified separately. CPU0; callers use IRQ exclusion. */
#define SDHCI_MMIO 0xffffc001f9000000ull
#define SDHCI_POLL_LIMIT 100000u

struct owner {
    const struct pci_device *host;
    void *window;
    uint64_t base;
    uint16_t original;
    bool mapped, configured, pinned;
};
static struct owner owner;
static struct sdhci_card volume;
static struct block_device *disk;
static bool volume_attempted, attached;

static uint64_t lock(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return flags;
}
static void unlock(uint64_t flags) {
    if (flags & (1ull<<9)) __asm__ volatile("sti" ::: "memory");
}
static uint8_t read8(void *context, uint16_t offset) {
    return *(volatile uint8_t *)((uintptr_t)context + offset);
}
static uint16_t read16(void *context, uint16_t offset) {
    return *(volatile uint16_t *)((uintptr_t)context + offset);
}
static uint32_t read32(void *context, uint16_t offset) {
    return *(volatile uint32_t *)((uintptr_t)context + offset);
}
static void write8(void *context, uint16_t offset, uint8_t value) {
    *(volatile uint8_t *)((uintptr_t)context + offset) = value;
}
static void write16(void *context, uint16_t offset, uint16_t value) {
    *(volatile uint16_t *)((uintptr_t)context + offset) = value;
}
static void write32(void *context, uint16_t offset, uint32_t value) {
    *(volatile uint32_t *)((uintptr_t)context + offset) = value;
}
static const struct sdhci_pio_ops ops = {
    .read8=read8, .read16=read16, .read32=read32,
    .write8=write8, .write16=write16, .write32=write32,
};
static bool quiesce(void *context) {
    write32(context, 0x38, 0);
    write8(context, 0x2f, 1);
    for (unsigned i=0; i<SDHCI_POLL_LIMIT; ++i) {
        if (read8(context, 0x2f)==0) {
            write8(context, 0x29, 0);
            return read8(context, 0x29)==0 &&
                !(read32(context, 0x24)&3u) && read32(context, 0x38)==0;
        }
    }
    return false;
}
/* Once a step cannot be proved, retain the mapping and never reuse it. */
static bool release_owner(void) {
    uint64_t mapped;
    if (!owner.mapped || owner.pinned) return false;
    if (owner.configured && !quiesce(owner.window)) goto pin;
    if (owner.configured) {
        pci_write_config16(owner.host,4,owner.original);
        if (pci_read_config16(owner.host,4)!=owner.original) goto pin;
        owner.configured=false;
    }
    if (!vmm_virt_to_phys(SDHCI_MMIO,&mapped) || mapped!=owner.base) goto pin;
    if (!vmm_unmap_page(SDHCI_MMIO,&mapped) || mapped!=owner.base) goto pin;
    owner=(struct owner){0};
    return true;
pin:
    owner.pinned=true;
    console_write("sdhci: retirement incomplete (resource pinned)\n");
    return false;
}
static bool acquire_owner(void) {
    if (owner.mapped || owner.pinned) return false;
    const struct pci_device *host=NULL;
    for (uint64_t i=0; i<pci_device_count(); ++i) {
        const struct pci_device *p=pci_device_at(i);
        if (p && p->vendor_id==0x1b36 && p->device_id==0x0007 &&
            p->class_code==8 && p->subclass==5 &&
            (p->header_type&0x7f)==0) {
            if (host) return false;
            host=p;
        }
    }
    uint64_t mapped;
    if (!host || !host->bar[0] || (host->bar[0]&0xffu) ||
        vmm_virt_to_phys(SDHCI_MMIO,&mapped)) return false;
    owner.host=host;
    owner.base=host->bar[0]&~0xfffull;
    owner.window=(void *)(uintptr_t)(SDHCI_MMIO+(host->bar[0]&0xfffu));
    if (!vmm_map_page(SDHCI_MMIO,owner.base,VMM_PAGE_WRITABLE |
        VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE)) {
        owner=(struct owner){0}; return false;
    }
    owner.mapped=true;
    owner.original=pci_read_config16(host,4);
    uint16_t command=(owner.original|2u)&~4u;
    /* Restore and verify even if the enabling write only partly succeeds. */
    owner.configured=true;
    pci_write_config16(host,4,command);
    if (pci_read_config16(host,4)!=command) {
        /* No MMIO access is safe if memory decode was not established. */
        pci_write_config16(host,4,owner.original);
        if (pci_read_config16(host,4)!=owner.original) {
            owner.pinned=true; return false;
        }
        owner.configured=false;
        (void)release_owner();
        return false;
    }
    return true;
}
/* The caller's output may be mapped only in its CR3. Return there before copy. */
static bool read_sector(uint64_t lba, uint8_t *out) {
    uint8_t data[512];
    uint64_t original=vmm_current_address_space(), kernel=vmm_kernel_address_space();
    if (!kernel) return false;
    if (original!=kernel) vmm_switch_address_space(kernel);
    bool ok=sdhci_pio_read_block(&volume.pio,lba,data);
    if (!ok) {
        block_invalidate(disk);
        attached=false;
        sdhci_pio_retire(&volume.pio);
        bool retired=release_owner();
        console_printf("sdhci: read fault lba=%u offline=1 retired=%u\n",
            lba,(uint64_t)retired);
    }
    if (original!=kernel) vmm_switch_address_space(original);
    if (ok) for (unsigned i=0;i<512;i++) out[i]=data[i];
    return ok;
}
static bool disk_read(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    if (device!=disk || !buffer || length!=512 || (offset&511u)) return false;
    uint64_t flags=lock();
    bool ok=attached && read_sector(offset/512,buffer);
    unlock(flags);
    return ok;
}

bool sdhci_qemu_attach(void) {
    uint64_t flags=lock();
    if (volume_attempted || attached || block_find("sd0")) { unlock(flags); return false; }
    volume_attempted=true;
    if (!acquire_owner()) { unlock(flags); return false; }
    if (!sdhci_card_init(&volume,ops,owner.window,SDHCI_POLL_LIMIT)) {
        bool retired=release_owner();
        console_printf("sdhci: card unavailable stage=%u retired=%u\n",
            (uint64_t)volume.stage,(uint64_t)retired);
        unlock(flags); return false;
    }
    disk=block_register("sd0",512,volume.blocks,disk_read,NULL,NULL);
    if (!disk) {
        sdhci_pio_retire(&volume.pio); (void)release_owner(); unlock(flags); return false;
    }
    attached=true;
    console_printf("sdhci: sd0 read-only blocks=%u\n",volume.blocks);
    unlock(flags); return true;
}

bool sdhci_qemu_detach(void) {
    uint64_t flags=lock();
    if (!attached || !disk) { unlock(flags); return false; }
    uint64_t claim=block_claim_raw(disk,NULL);
    if (!claim) { unlock(flags); return false; }
    attached=false;
    block_invalidate(disk);
    sdhci_pio_retire(&volume.pio);
    bool ok=release_owner();
    if (!block_claim_release(claim)) ok=false;
    unlock(flags);
    return ok;
}

void sdhci_qemu_read(uint32_t lba) {
    uint64_t flags=lock();
    if (volume_attempted || !acquire_owner()) {
        console_write("sdhci: unavailable (requires unclaimed QEMU controller)\n");
        unlock(flags); return;
    }
    struct sdhci_card card={0}; uint8_t sector[512];
    bool initialised=sdhci_card_init(&card,ops,owner.window,SDHCI_POLL_LIMIT);
    bool read=initialised && sdhci_pio_read_block(&card.pio,lba,sector);
    sdhci_pio_retire(&card.pio);
    if (!release_owner()) { unlock(flags); return; }
    if (!read) {
        console_printf("sdhci: read unavailable initialized=%u stage=%u retired=1\n",
            (uint64_t)initialised,(uint64_t)card.stage);
        unlock(flags); return;
    }
    uint8_t checksum[32]; char hex[65];
    static const char digits[]="0123456789abcdef";
    sha256_digest(sector,sizeof(sector),checksum);
    for (unsigned i=0;i<sizeof(checksum);++i) {
        hex[i*2]=digits[checksum[i]>>4]; hex[i*2+1]=digits[checksum[i]&15];
    }
    hex[64]='\0';
    console_printf("sdhci: blocks=%u lba=%u sha256=%s retired=1\n",
        card.pio.blocks,(uint64_t)lba,hex);
    unlock(flags);
}
