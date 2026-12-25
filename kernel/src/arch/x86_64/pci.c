#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/vmm.h>
#include <srvros/timer.h>
#ifdef SRVROS_ECAM_BOOT
#include <srvros/ecam_boot.h>
#endif

#include "io.h"
#ifdef SRVROS_PRO112_HOLD
#include "../../../diagnostics/pro112_route_hold.h"
#endif

#include <stdint.h>

#define PCI_CONFIG_ADDRESS 0xcf8
#define PCI_CONFIG_DATA 0xcfc
#define PCI_VENDOR_INVALID 0xffff
#define PCI_ECAM_VIRTUAL_BASE 0xffffc00300000000ull
#define PCI_ECAM_ALLOCATION_STRIDE 0x10000000ull

static struct pci_device devices[PCI_MAX_DEVICES];
static uint64_t device_count;
static bool ecam_available;
static uint64_t ecam_virtual_base[8];

static uint64_t config_lock(void) {
#ifdef SRVROS_PCI_HOST_TEST
    return 0;
#else
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");return flags;
#endif
}
static void config_unlock(uint64_t flags) {
#ifdef SRVROS_PCI_HOST_TEST
    (void)flags;
#else
    if(flags&(1ull<<9)) __asm__ volatile("sti":::"memory");
#endif
}
#include "pci_claim.inc"
#include "msi_pci.h"

static uint32_t legacy_address(uint8_t bus,uint8_t device,uint8_t function,uint8_t offset) {
    return (1u<<31)|((uint32_t)bus<<16)|((uint32_t)device<<11)|((uint32_t)function<<8)|(offset&0xfc);
}
static uint32_t pci_legacy_read32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    uint64_t flags=config_lock();
    outl(PCI_CONFIG_ADDRESS,legacy_address(bus,device,function,offset));
    uint32_t value=inl(PCI_CONFIG_DATA);config_unlock(flags);return value;
}

static void pci_legacy_write32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset, uint32_t value) {
    uint64_t flags=config_lock();
    outl(PCI_CONFIG_ADDRESS,legacy_address(bus,device,function,offset));
    outl(PCI_CONFIG_DATA,value);config_unlock(flags);
}

static volatile uint32_t *pci_ecam_config32(uint8_t bus, uint8_t device, uint8_t function, uint16_t offset) {
    for (uint64_t i = 0; i < acpi_mcfg_allocation_count() && i < 8; i++) {
        const struct srv_acpi_mcfg_allocation *mcfg = acpi_mcfg_allocation_at(i);
        if (mcfg == 0 || !mcfg->present || ecam_virtual_base[i] == 0 ||
            bus < mcfg->start_bus || bus > mcfg->end_bus) {
            continue;
        }

        uint64_t offset_in_window =
            (((uint64_t)bus - mcfg->start_bus) << 20) +
            ((uint64_t)device << 15) +
            ((uint64_t)function << 12) +
            (offset & 0xffc);
        return (volatile uint32_t *)(ecam_virtual_base[i] + offset_in_window);
    }
    return 0;
}

static uint32_t pci_read32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    volatile uint32_t *ecam = ecam_available ? pci_ecam_config32(bus, device, function, offset) : 0;
    if (ecam != 0) {
        return *ecam;
    }
    return pci_legacy_read32(bus, device, function, offset);
}

static uint16_t pci_read16(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    uint32_t value = pci_read32(bus, device, function, offset);
    return (value >> ((offset & 2) * 8)) & 0xffff;
}

static void pci_write32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset, uint32_t value) {
    volatile uint32_t *ecam = ecam_available ? pci_ecam_config32(bus, device, function, offset) : 0;
    if (ecam != 0) {
        *ecam = value;
        return;
    }
    pci_legacy_write32(bus, device, function, offset, value);
}

#ifdef SRVROS_PRO112_HOLD
/* Private one-shot halfword write, no legacy fallback. Public PCI writes
 * to this route are already blocked before this command is issued. */
bool pro112_hold_command(const struct pci_device *d, unsigned *writes) {
    if (!pro112_hold_take(d) || !ecam_available || !writes || *writes ||
        d->bus != 2 || d->device || d->function) return false;
    volatile uint32_t *p = pci_ecam_config32(2, 0, 0, 4);
    if (!p || *p != 0x08100006) return false;
    ++*writes;
    *(volatile uint16_t *)p = 0x0402;
    return *p == 0x08100402;
}
#endif

static void pci_write16_raw(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset, uint16_t value) {
    /* A dword read/modify/write would acknowledge adjacent W1C status bits
     * when changing Command or PMCSR. Issue a real halfword transaction. */
    volatile uint32_t *ecam=ecam_available?pci_ecam_config32(bus,device,function,offset):0;
    if(ecam) { *(volatile uint16_t *)((volatile uint8_t *)ecam+(offset&2))=value;return; }
    uint64_t flags=config_lock();
    outl(PCI_CONFIG_ADDRESS,legacy_address(bus,device,function,offset));
    outw(PCI_CONFIG_DATA+(offset&2),value);config_unlock(flags);
}

/* DMA provider transition only. Compare the enumerated requester and
 * the live identity before touching Command. Never select a bridge or
 * another member via a copied device descriptor. No status write. */
bool pci_claim_master(struct pci_claim *key,const struct dma_domain *binding,
                      const struct pci_device *device,bool enable) {
    uint16_t id;
    if (!valid_bdf(device) || !pci_claim_bound(key,binding) ||
        !pci_claim_requester(key,&id) || requester_id(device)!=id) return false;
    bool exact=false;
    for (unsigned i=0;i<device_count;i++) if (device==devices+i) exact=true;
    if (!exact || (device->header_type&0x7f)) return false;
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_pci_blocked(device)) return false;
#endif
    uint32_t identity=(uint32_t)device->device_id<<16 | device->vendor_id;
    uint16_t from=enable ? 0x402 : 0x406, to=from^4;
    uint64_t flags=config_lock();
    bool ok=pci_read_config32(device,0)==identity && pci_read_config16(device,4)==from &&
        pci_claim_bound(key,binding);
    if (ok) {
        pci_write16_raw(device->bus,device->device,device->function,4,to);
        ok=pci_claim_bound(key,binding) && pci_read_config16(device,4)==to &&
           pci_read_config32(device,0)==identity && pci_claim_bound(key,binding);
    }
    config_unlock(flags);
    return ok;
}

/* Terminal, disable-only path for a separately authorized supervisor.
 * Check the original binding even after quarantine. Never call through
 * the failed driver's guard or update the adjacent W1C status word. */
bool pci_claim_cutoff(struct pci_claim *key,const struct dma_domain *domain,const struct pci_device *d,
                      uint64_t epoch,uint16_t source,uint32_t identity) {
#ifdef SRVROS_PRO112_HOLD
    /* The passive diagnostic retains its strict no-second-store policy. */
    (void)key; (void)domain; (void)d; (void)epoch; (void)source; (void)identity;
    return false;
#else
    uint64_t flags=config_lock();
    bool ok=false;
    for (unsigned pass=0;pass<2;pass++) {
        uint64_t saved=registry_lock();
        struct pci_reservation *r=reservation(key);
        bool held=r && r->state==PCI_QUARANTINED && r->generation==epoch &&
                  domain && r->binding==domain && r->ids[0]==source;
        registry_unlock(saved);
        bool exact=false;
        for (unsigned i=0;i<device_count;i++) if (devices+i==d) exact=true;
        if (!held || !exact || !valid_bdf(d) || (d->header_type&0x7f) || requester_id(d)!=source ||
            (((uint32_t)d->device_id<<16)|d->vendor_id)!=identity || pci_read_config32(d,0)!=identity ||
            (pci_read_config8(d,0x0e)&0x7f)) break;
        unsigned cmd=pci_read_config16(d,4);
        if (cmd==0x402) { ok=true; break; }
        if (pass || cmd!=0x406) break;
        pci_write16_raw(d->bus,d->device,d->function,4,0x402);
    }
    config_unlock(flags);
    return ok;
#endif
}

bool pci_claim_msi_switch(struct pci_claim *key,const struct msi_route *route,
                          const struct pci_device *d,uint8_t index,bool enable) {
    if (!valid_bdf(d) || !route || (d->header_type&0x7f)) return false;
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=r && r->state==PCI_ATTACHED && r->route==route && r->ids[0]==requester_id(d);
    registry_unlock(flags);
    if (!ok) return false;
    bool exact=false;
    for (unsigned i=0;i<device_count;i++) if (d==devices+i) exact=true;
    if (!exact) return false;
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_pci_blocked(d)) return false;
#endif
    uint32_t identity=(uint32_t)d->device_id<<16 | d->vendor_id;
    uint8_t at=pci_read_config8(d,0x34);
    uint32_t expected=(enable ? 0x800005 : 0x810005);
    if (at<0x40 || at>0xf0 || (at&3)) return false;
    for (unsigned pass=0;pass<2;pass++) {
        if (pci_read_config32(d,0)!=identity || pci_read_config16(d,4)!=0x402 ||
            !(pci_read_config16(d,6)&0x10) || pci_read_config8(d,0x34)!=at ||
            pci_read_config32(d,at)!=expected || pci_read_config32(d,at+4)!=0xfee00010+32u*index ||
            pci_read_config32(d,at+8) || pci_read_config16(d,at+12) ||
            pci_claim_state(key)!=PCI_ATTACHED) return false;
        if (!pass) {
            expected^=0x10000;
            pci_write16_raw(d->bus,d->device,d->function,at+2,expected>>16);
        }
    }
    return true;
}

static uint8_t pci_read8(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    uint32_t value = pci_read32(bus, device, function, offset);
    return (value >> ((offset & 3) * 8)) & 0xff;
}

const char *pci_class_name(uint8_t class_code, uint8_t subclass) {
    switch (class_code) {
    case 0x01:
        return "storage";
    case 0x02:
        if (subclass == 0x00) {
            return "ethernet";
        }
        return "network";
    case 0x03:
        return "display";
    case 0x06:
        if (subclass == 0x00) {
            return "host bridge";
        }
        if (subclass == 0x01) {
            return "isa bridge";
        }
        if (subclass == 0x04) {
            return "pci bridge";
        }
        return "bridge";
    case 0x0c:
        if (subclass == 0x03) {
            return "usb";
        }
        return "serial bus";
    case 0x07:
        if (subclass == 0x00) {
            return "serial";
        }
        if (subclass == 0x80) {
            return "communication";
        }
        return "comm";
    case 0x08:
        if (subclass == 0x01) {
            return "dma";
        }
        return "system";
    default:
        return "device";
    }
}

static void record_device(uint8_t bus, uint8_t device, uint8_t function) {
    uint16_t vendor = pci_read16(bus, device, function, 0x00);
    if (vendor == PCI_VENDOR_INVALID || device_count >= PCI_MAX_DEVICES) {
        return;
    }

    uint16_t device_id = pci_read16(bus, device, function, 0x02);
    uint32_t class_reg = pci_read32(bus, device, function, 0x08);
    struct pci_device *out = &devices[device_count++];

    out->bus = bus;
    out->device = device;
    out->function = function;
    out->vendor_id = vendor;
    out->device_id = device_id;
    out->revision = class_reg & 0xff;
    out->prog_if = (class_reg >> 8) & 0xff;
    out->subclass = (class_reg >> 16) & 0xff;
    out->class_code = (class_reg >> 24) & 0xff;
    out->header_type = pci_read8(bus, device, function, 0x0e);
    out->interrupt_line = pci_read8(bus, device, function, 0x3c);
    out->interrupt_pin = pci_read8(bus, device, function, 0x3d);

    uint8_t header_layout = out->header_type & 0x7f;
    if (header_layout == 0x00) {
        for (uint8_t i = 0; i < 6; i++) {
            out->bar[i] = pci_read32(bus, device, function, 0x10 + i * 4);
        }
    } else if (header_layout == 0x01) {
        for (uint8_t i = 0; i < 2; i++) {
            out->bar[i] = pci_read32(bus, device, function, 0x10 + i * 4);
        }
    }
}

static void scan_function(uint8_t bus, uint8_t device, uint8_t function) {
    if (pci_read16(bus, device, function, 0x00) == PCI_VENDOR_INVALID) {
        return;
    }

    record_device(bus, device, function);
}

static void scan_device(uint8_t bus, uint8_t device) {
    if (pci_read16(bus, device, 0, 0x00) == PCI_VENDOR_INVALID) {
        return;
    }

    scan_function(bus, device, 0);
    uint8_t header_type = pci_read8(bus, device, 0, 0x0e);
    if ((header_type & 0x80) != 0) {
        for (uint8_t function = 1; function < 8; function++) {
            scan_function(bus, device, function);
        }
    }
}

static bool map_ecam_windows(void) {
    uint64_t count = acpi_mcfg_allocation_count();
#ifdef SRVROS_ECAM_BOOT
    const struct ecam_boot_result *boot=vmm_ecam_boot_result();
    if(boot->state==ECAM_POISONED || boot->state==ECAM_READY)haswell_ecam_boot_fail_closed("PCI unconsumed/poisoned window");
    if(boot->state==ECAM_ACTIVE) {
        const struct srv_acpi_mcfg_allocation *m=count==1?acpi_mcfg_allocation_at(0):NULL;
        if(!m || !m->present || m->pci_segment || m->start_bus || m->end_bus!=155 ||
           !haswell_ecam_boot_adopt(PCI_ECAM_VIRTUAL_BASE,m->base_address,((uint64_t)m->end_bus+1)<<20))
            haswell_ecam_boot_fail_closed("PCI window adoption failed");
        ecam_virtual_base[0]=PCI_ECAM_VIRTUAL_BASE;
        console_write("ecam-boot-progress: checked PCI window adopted; no 4KiB remap\n");
        return true;
    }
#endif
    bool any_mapped = false;
    for (uint64_t i = 0; i < count && i < sizeof(ecam_virtual_base) / sizeof(ecam_virtual_base[0]); i++) {
        const struct srv_acpi_mcfg_allocation *mcfg = acpi_mcfg_allocation_at(i);
        if (mcfg == 0 || !mcfg->present) {
            continue;
        }

        uint64_t buses = (uint64_t)mcfg->end_bus - mcfg->start_bus + 1;
        uint64_t bytes = buses << 20;
        uint64_t pages = (bytes + 4095) / 4096;
        uint64_t virtual_base = PCI_ECAM_VIRTUAL_BASE + i * PCI_ECAM_ALLOCATION_STRIDE;
        bool ok = true;
        for (uint64_t page = 0; page < pages; page++) {
            if (!vmm_map_page(virtual_base + page * 4096,
                    mcfg->base_address + page * 4096,
                    VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE)) {
                ok = false;
                break;
            }
        }
        if (ok) {
            ecam_virtual_base[i] = virtual_base;
            any_mapped = true;
        } else {
            console_printf("pci: ecam map failed base=%x buses=%u-%u\n",
                mcfg->base_address,
                (uint64_t)mcfg->start_bus,
                (uint64_t)mcfg->end_bus);
        }
    }
    return any_mapped;
}

void pci_init(void) {
    uint64_t flags = registry_lock();
    if (pci_claims || pci_scanning || pci_writers) {
        registry_unlock(flags);
        return;
    }
    pci_scanning = true;
    registry_unlock(flags);
    device_count = 0;
    for (uint64_t i = 0; i < sizeof(ecam_virtual_base) / sizeof(ecam_virtual_base[0]); i++) {
        ecam_virtual_base[i] = 0;
    }
    ecam_available = acpi_mcfg_allocation_count() > 0 && map_ecam_windows();
#ifdef SRVROS_PRO112_WLAN
    extern void pro112_aer_capture(bool after);
    const struct ecam_boot_result *r = vmm_ecam_boot_result();
    bool observe = ecam_available && r->state == ECAM_ACTIVE && r->adoptions == 1;
    if (observe) pro112_aer_capture(false);
#endif

    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t device = 0; device < 32; device++) {
            scan_device((uint8_t)bus, device);
        }
    }

#ifdef SRVROS_PRO112_WLAN
    if (observe) pro112_aer_capture(true);
#endif
    flags = registry_lock();
    pci_scanning = false;
    registry_unlock(flags);
    console_printf("pci: devices=%u config=%s\n", device_count, pci_config_backend_name());
    for (uint64_t i = 0; i < device_count; i++) {
        const struct pci_device *dev = &devices[i];
        if (dev->class_code == 0x02) {
            console_printf("pci: network bus=%u dev=%u fn=%u vendor=%x device=%x type=%s irq=%u bar0=%x\n",
                (uint64_t)dev->bus,
                (uint64_t)dev->device,
                dev->function,
                (uint64_t)dev->vendor_id,
                (uint64_t)dev->device_id,
                pci_class_name(dev->class_code, dev->subclass),
                (uint64_t)dev->interrupt_line,
                (uint64_t)dev->bar[0]);
        }
    }
}

const char *pci_config_backend_name(void) {
    return ecam_available ? "ecam" : "legacy-cf8";
}

void pci_print_usb_controllers(void) {
    uint64_t found = 0;
    for (uint64_t i = 0; i < device_count; i++) {
        const struct pci_device *dev = &devices[i];
        if (dev->class_code != 0x0c || dev->subclass != 0x03) {
            continue;
        }
        found++;
        console_printf("pci-usb: bus=%u dev=%u fn=%u vendor=%x device=%x if=%x irq=%u bar0=%x\n",
            (uint64_t)dev->bus,
            (uint64_t)dev->device,
            (uint64_t)dev->function,
            (uint64_t)dev->vendor_id,
            (uint64_t)dev->device_id,
            (uint64_t)dev->prog_if,
            (uint64_t)dev->interrupt_line,
            (uint64_t)dev->bar[0]);
    }
    if (found == 0) {
        console_write("pci-usb: none\n");
    }
}

static bool is_known_apple_input_candidate(const struct pci_device *dev) {
    if (dev->vendor_id != 0x8086) {
        return false;
    }

    switch (dev->device_id) {
    case 0x9ce6: /* Broadwell-LP GSPI; 0x9cba is the MEI controller. */
    case 0x9ce0: /* Broadwell-LP LPSS DMA, paired with AppleIntelLpssGspi. */
        return true;
    default:
        return false;
    }
}

static bool is_input_bus_candidate(const struct pci_device *dev) {
    if (dev->class_code == 0x0c) {
        return true;
    }
    if (dev->class_code == 0x07 && dev->subclass == 0x80) {
        return true;
    }
    if (dev->class_code == 0x08 && dev->subclass == 0x01) {
        return true;
    }
    return is_known_apple_input_candidate(dev);
}

void pci_print_input_bus_candidates(void) {
    uint64_t found = 0;
    for (uint64_t i = 0; i < device_count; i++) {
        const struct pci_device *dev = &devices[i];
        if (!is_input_bus_candidate(dev)) {
            continue;
        }

        found++;
        console_printf("pci-input: bus=%u dev=%u fn=%u vendor=%x device=%x class=%x subclass=%x if=%x %s irq=%u pin=%u bar0=%x bar1=%x\n",
            (uint64_t)dev->bus,
            (uint64_t)dev->device,
            (uint64_t)dev->function,
            (uint64_t)dev->vendor_id,
            (uint64_t)dev->device_id,
            (uint64_t)dev->class_code,
            (uint64_t)dev->subclass,
            (uint64_t)dev->prog_if,
            pci_class_name(dev->class_code, dev->subclass),
            (uint64_t)dev->interrupt_line,
            (uint64_t)dev->interrupt_pin,
            (uint64_t)dev->bar[0],
            (uint64_t)dev->bar[1]);
    }
    if (found == 0) {
        console_write("pci-input: none\n");
    }
}

uint64_t pci_device_count(void) {
    return device_count;
}

const struct pci_device *pci_device_at(uint64_t index) {
    if (index >= device_count) {
        return 0;
    }
    return &devices[index];
}

const struct pci_device *pci_find_by_class(uint8_t class_code, uint8_t subclass) {
    for (uint64_t i = 0; i < device_count; i++) {
        if (devices[i].class_code == class_code && devices[i].subclass == subclass) {
            return &devices[i];
        }
    }
    return 0;
}

uint16_t pci_read_config16(const struct pci_device *device, uint8_t offset) {
    if (device == 0) {
        return 0xffff;
    }

    return pci_read16(device->bus, device->device, device->function, offset);
}

uint32_t pci_read_config32(const struct pci_device *device, uint8_t offset) {
    if (device == 0) {
        return 0xffffffffu;
    }

    return pci_read32(device->bus, device->device, device->function, offset);
}

void pci_write_config32(const struct pci_device *device, uint8_t offset, uint32_t value) {
#ifdef SRVROS_PRO112_HOLD
    if (device && pro112_hold_pci_blocked(device)) return;
#endif
    if (!pci_begin_write(device)) return;
    pci_write32(device->bus, device->device, device->function, offset, value);
    pci_end_write();
}

void pci_write_config16(const struct pci_device *device, uint8_t offset, uint16_t value) {
#ifdef SRVROS_PRO112_PEERHOLD
    if (pro112_peer_skip(device, offset, value)) return;
#endif
#ifdef SRVROS_PRO112_HOLD
    if (device && pro112_hold_pci_blocked(device)) return;
#endif
    if (!pci_begin_write(device)) return;
    pci_write16_raw(device->bus, device->device, device->function, offset, value);
    pci_end_write();
}


bool pci_power_d0(const struct pci_device *device) {
    if(!device) return false;
    if(!(pci_read_config16(device,6)&0x10)) return true;
    uint8_t at=pci_read_config32(device,0x34)&255;uint64_t visited=0;
    while(at) {
        if(at<0x40 || (at&3) || (visited&(1ull<<(at/4)))) return false;
        visited|=1ull<<(at/4);
        uint16_t header=pci_read_config16(device,at);
        if((header&255)==1) {
            if(at>0xf8) return false;
            unsigned version=pci_read_config16(device,at+2)&7;
            if(!version || version>3) return false;
            uint16_t pm=pci_read_config16(device,at+4);
            if(!(pm&3)) return true;
            /* PME_Status is W1C. Preserve it by writing zero, not its value. */
            pci_write_config16(device,at+4,pm&~0x8003u);
            if(!timer_delay_us(10000)) return false;
            return (pci_read_config16(device,at+4)&3)==0;
        }
        at=header>>8;
    }
    return true;
}

uint8_t pci_read_config8(const struct pci_device *device,uint8_t offset) {
    if(!device) return 255;
    return pci_read8(device->bus,device->device,device->function,offset);
}
void pci_write_config8(const struct pci_device *device,uint8_t offset,uint8_t value) {
#ifdef SRVROS_PRO112_HOLD
    if (device && pro112_hold_pci_blocked(device)) return;
#endif
    if(!pci_begin_write(device)) return;
    volatile uint32_t *ecam=ecam_available?pci_ecam_config32(device->bus,device->device,device->function,offset):0;
    if(ecam) { *((volatile uint8_t *)ecam+(offset&3))=value;pci_end_write();return; }
    uint64_t flags=config_lock();
    outl(PCI_CONFIG_ADDRESS,legacy_address(device->bus,device->device,device->function,offset));
    outb(PCI_CONFIG_DATA+(offset&3),value);config_unlock(flags);
    pci_end_write();
}

/* Diagnostic ECAM-only read: never truncate into conventional config or
 * fall back to CF8/CFC, and never enable a window/device. */
bool pci_read_extended_config32(const struct pci_device *dev,uint16_t offset,uint32_t *value) {
    if(!dev || !value || !ecam_available || offset<0x100 || offset>0xffc || (offset&3) || dev->device>31 || dev->function>7)return false;
    unsigned matches=0;
    for(uint64_t i=0;i<acpi_mcfg_allocation_count() && i<8;i++) {
        const struct srv_acpi_mcfg_allocation *m=acpi_mcfg_allocation_at(i);
        if(m && m->present && ecam_virtual_base[i] && dev->bus>=m->start_bus && dev->bus<=m->end_bus) {
            if(m->pci_segment)return false;
            matches++;
        }
    }
    if(matches!=1)return false;
    volatile uint32_t *p=pci_ecam_config32(dev->bus,dev->device,dev->function,offset);
    if(!p)return false;
    *value=*p;return true;
}

#ifdef SRVROS_PRO112_CENSUS
/* Conventional space only. No legacy fallback or new mappings. */
bool pro112_census_read(const struct pci_device *d, unsigned offset, uint32_t *out) {
    if (!ecam_available || !d || !out || offset > 0xfc || (offset & 3) ||
        d->bus > 7 || d->device > 31 || d->function > 7 ||
        acpi_mcfg_allocation_count() != 1) return false;
    const struct srv_acpi_mcfg_allocation *m = acpi_mcfg_allocation_at(0);
    const struct ecam_boot_result *r = vmm_ecam_boot_result();
    if (!m || !m->present || m->pci_segment || m->start_bus || m->end_bus != 155 ||
        m->base_address != ECAM_BOOT_PA || !r || r->state != ECAM_ACTIVE ||
        r->adoptions != 1 || r->invalidations != ECAM_BOOT_GRANULES) return false;
    volatile const uint32_t *p = pci_ecam_config32(d->bus, d->device, d->function, offset);
    if (!p) return false;
    *out = *p;
    return *out != UINT32_MAX;
}
#endif

#ifdef SRVROS_PRO112_USBDMA
#include "../../../diagnostics/pro112_usb_dma.h"
/* The ordinary PCI writers stay blocked. Only the halted logger can
 * spend this single halfword store on its original ECAM function. */
static struct {
    bool attempted, verified;
    uint32_t after;
} usb_command;

bool pro112_dma_fenced(void) { return usb_command.verified; }

bool pro112_dma_intact(const struct pci_device *d) {
    uint32_t id,status;
    return usb_command.verified && d && d==pci_device_at(4) && !d->bus &&
        d->device==20 && !d->function &&
        pro112_census_read(d,0,&id) && id==0x8c318086 &&
        pro112_census_read(d,4,&status) && status==usb_command.after;
}

bool pro112_dma_disable(const struct pci_device *d, unsigned *writes) {
    if (usb_command.attempted) return false;
    usb_command.attempted=true;
    /* Reject parity/abort/system errors, Interrupt Status and a missing
     * capabilities list. Preserve every status bit, including DEVSEL. */
    const uint32_t mask=0xf918ffffu;
    uint32_t id,cmd,before;
    if (!writes || *writes || !d || d!=pci_device_at(4) || d->bus || d->device!=20 ||
        d->function || d->vendor_id!=0x8086 || d->device_id!=0x8c31 ||
        !pro112_dma_take(d) || !pro112_census_read(d,0,&id) || id!=0x8c318086 ||
        !pro112_census_read(d,4,&before) || (before&mask)!=0x00100006u)
        return false;
    volatile uint32_t *p=pci_ecam_config32(0,20,0,4);
    if (!p || !pro112_census_read(d,0,&id) || id!=0x8c318086 || *p!=before) return false;
    ++*writes;
    *(volatile uint16_t *)p=2;
    usb_command.after=before&~4u;
    if (*p!=usb_command.after || !pro112_census_read(d,0,&id) || id!=0x8c318086 ||
        !pro112_census_read(d,4,&cmd) || cmd!=usb_command.after) return false;
    usb_command.verified=true;
    return true;
}
#endif
