/* Pre-attach observation on the qualified Pro11,2 ECAM path only. */
#include <limine.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/vmm.h>
#include "../src/drivers/intel_alias_ram.inc"

static const struct pci_device *unique(unsigned bus, unsigned slot, unsigned fn) {
    const struct pci_device *found = NULL;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *d = pci_device_at(i);
        if (!d) return NULL;
        if (d->bus == bus && d->device == slot && d->function == fn) {
            if (found) return NULL;
            found = d;
        }
    }
    return found;
}

/* Read only the explicitly listed configuration dwords. Validate each
 * capability header before relying on its layout. Never follow a pointer. */
struct field { uint16_t offset; uint32_t mask, expected; };
static const struct field port[] = {
    {0,~0u,0x8c148086}, {8,~0u,0x060400d5}, {12,0x7f0000,0x010000},
    {0x18,0xffffff,0x020200}, {0x20,~0u,0xa060a040}, {4,0x100000,0x100000},
    {0x34,255,0x40}, {0x40,65535,0x8010}, {0x48,0,0}, {0x50,0,0},
    {0x80,65535,0x9005}, {0x90,65535,0xa00d}, {0xa0,65535,1}, {0xa4,0,0},
};
static const struct field card[] = {
    {0,~0u,0x43a014e4}, {8,~0u,0x02800003}, {12,0x7f0000,0},
    {0x2c,~0u,0x0134106b}, {0x10,~0u,0xa0600004}, {0x14,~0u,0},
    {0x18,~0u,0xa0400004}, {0x1c,~0u,0}, {0x3c,0,0},
    {4,0x100000,0x100000}, {0x34,255,0x48}, {0x48,65535,0x5801},
    {0x4c,0,0}, {0x58,65535,0x6805},
#ifdef SRVROS_PRO112_PCI_PAIR
    /* Require the observed vendor length and PCIe v2 endpoint layout. */
    {0x68,~0u,0x0044ac09}, {0xac,~0u,0x00020010},
#else
    {0x68,65535,0xac09}, {0xac,65535,0x10},
#endif
    {0xb4,0,0}, {0xbc,0,0},
    {0x100,65535,1}, {0x104,0,0}, {0x110,0,0},
};
#ifdef SRVROS_PRO112_PCI_PAIR
/* Match the Ubuntu read order. Neither measured value is a prerequisite. */
static const struct field pair[] = {
    {0x88,0,0}, {0xd4,0,0}, {0xd4,0,0}, {0x88,0,0}, {0,~0u,0x43a014e4}
};
#endif
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))

static bool sample(const struct pci_device *d, const struct field *fields,
                   unsigned n, uint32_t *first, unsigned pass, bool *stable) {
    for (unsigned i = 0; i < n; i++) {
        unsigned off = fields[i].offset;
        uint32_t value;
        if (off < 256) value = pci_read_config32(d, off);
        else if (!pci_read_extended_config32(d, off, &value)) return false;
        console_printf("pro112-wlan: pass=%u bus=%u offset=%x value=%x\n",
                       (uint64_t)pass, (uint64_t)d->bus, (uint64_t)off, (uint64_t)value);
        if (value == UINT32_MAX || (value & fields[i].mask) != fields[i].expected) return false;
        if (pass == 1) first[i] = value;
        else if (first[i] != value) *stable = false;
    }
    return true;
}

/* Linux resource lengths, never a write-all-ones sizing probe. */
static struct intel_alias_ram_catalog ram;
static bool inspect(unsigned bar, uint64_t base, unsigned pages) {
    struct vmm_physical_span span = {base, pages};
    struct vmm_alias_inventory inv = {0};
    struct vmm_unmapped_detail why = {0};
    bool outside_ram = true;
    for (unsigned i = 0; i < ram.count; i++) {
        const struct vmm_alias_ram *r = &ram.ranges[i];
        if (base < r->base + r->length && r->base < base + pages * 4096ull)
            outside_ram = false;
    }
    bool absent = vmm_diagnostic_kernel_physical_unmapped(vmm_kernel_address_space(),
        &span, 1, 39, ram.ranges, ram.count, &inv, &why);
    console_printf("pro112-wlan: bar=%u base=%x pages=%u outside_ram=%u absent=%u tables=%u leaves=%u reason=%u level=%u\n",
        (uint64_t)bar, base, (uint64_t)pages, (uint64_t)outside_ram, (uint64_t)absent, (uint64_t)inv.tables,
        (uint64_t)inv.leaves, (uint64_t)why.walk.reason, (uint64_t)why.walk.level);
    if (why.walk.reason == VMM_ALIAS_PRESENT)
        console_printf("pro112-wlan: first alias va=%x pa=%x size=%x entry=%x\n",
                       why.virtual_base, why.physical, why.bytes, why.entry);
    return outside_ram && absent;
}

/* Expose only a complete, stable two-pass RP03 observation. */
static uint32_t rp03_device;
uint32_t pro112_wlan_rp03_device(void) { return rp03_device; }

bool pro112_wlan_baseline(const struct limine_memmap_response *map) {
    rp03_device = 0;
    const struct pci_device *rp = unique(0, 28, 2), *ep = unique(2, 0, 0);
    if (!rp || !ep || !intel_alias_ram_prepare(&ram, map)) return false;
    uint32_t a[COUNT(port)], b[COUNT(card)];
#ifdef SRVROS_PRO112_PCI_PAIR
    uint32_t observed[COUNT(pair)];
#endif
    bool stable = true, absent = true;
    for (unsigned pass = 1; pass <= 2; pass++) {
        if (!sample(rp, port, COUNT(port), a, pass, &stable) ||
            !sample(ep, card, COUNT(card), b, pass, &stable)) return false;
#ifdef SRVROS_PRO112_PCI_PAIR
        if (!sample(ep, pair, COUNT(pair), observed, pass, &stable)) return false;
        /* Pass two compares every position against pass one in sample(). */
        if (observed[0] != observed[3] || observed[1] != observed[2]) stable = false;
#endif
        absent &= inspect(0, 0xa0600000, 8);
        absent &= inspect(2, 0xa0400000, 512);
    }
    console_printf("pro112-wlan: config_stable=%u bars_absent=%u\n",
                   (uint64_t)stable, (uint64_t)absent);
    if (stable && absent)
        for (unsigned i=0; i<COUNT(port); i++)
            if (port[i].offset==0x48) rp03_device=a[i];
    return stable && absent;
}
