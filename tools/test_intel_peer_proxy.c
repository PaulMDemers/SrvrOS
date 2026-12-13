#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/intel_display_hda.h>
#include <srvros/vmm.h>

#define EDP_VA 0x100000ull
#define console_printf(...) ((void)0)
struct edp_adapter {
    struct { struct { uint64_t cr3; } common; } backing;
    unsigned mapped;
    uint64_t smi;
    bool map_fault;
};
static struct { struct { bool guard_proxy; } live; uint32_t strap; } peer_graphics;
static struct {
    struct { uint32_t command; } scanout;
    struct { struct vmm_alias_ram ranges[1]; unsigned count; } ram;
} peer_trial;
static struct { uint64_t mmio_base; } result;
struct x86_cache_snapshot { unsigned unused; };
static struct pci_device { unsigned bus, device, function; } hda = {0,3,0};
static unsigned fault, reads, base, capacity;
static const struct pci_device *pci_device_at(unsigned i) { assert(i == 2); return &hda; }
static uint32_t pci_read_config32(const struct pci_device *d, unsigned off)
{
    assert(d == &hda);
    switch (off) {
    case 0: return 0x160c8086;
    case 8: return 0x04030009;
    case 0x2c: return 0x011b106b;
    case 0x10: return 0xc1610004 + (fault == 8 ? 4096 : 0);
    case 0x14: return fault == 9;
    default: assert(0);
    }
}
static uint16_t pci_read_config16(const struct pci_device *d, unsigned off)
{ assert(d == &hda && off == 4); return fault == 10 ? 0x406 : 6; }
static bool peer_display_held(void) { return fault != 11; }
static bool edp_live_census_owner(struct edp_adapter *a, uint32_t cmd)
{ return a && cmd == peer_trial.scanout.command && fault != 12; }
static bool backing_range_reserved(uint64_t base, unsigned bytes)
{ return base == INTEL_HDA_BASE && bytes == 16384 && fault != 13; }
static bool intel_cache_probe_context(struct x86_cache_snapshot *s) { return s && fault != 14; }
static bool x86_cache_page(struct x86_cache_snapshot *s, uint64_t pa, unsigned index,
                           unsigned *mtrr, unsigned *pat, unsigned *effective)
{
    assert(s && pa && index == 2);
    *mtrr = *pat = 0;
    *effective = fault == 15;
    return true;
}
static bool edp_install_mmio(struct edp_adapter *a, unsigned page, bool writable)
{
    assert(!writable && page == (a->mapped == base ? 0x6e000 : 0x65000));
    if (fault == 16 && a->mapped == base + 1) return false;
    if (a->mapped >= capacity) return false;
    ++a->mapped;
    return true;
}
bool vmm_diagnostic_readonly_register_aliases(uint64_t root, const struct vmm_alias_span *s,
    unsigned count, unsigned bits, const struct vmm_alias_ram *ram, unsigned n)
{
    assert(root && s->pages == 1 && count == 1 && bits == 39 && ram && n == 1);
    return fault != 17;
}
static bool edp_read(struct edp_adapter *a, uint32_t offset, uint32_t *out)
{
    const unsigned regs[] = {0x42014,0x6e400,0x45404,0x65020,0x65800,0x65020,0x45404};
    const unsigned values[] = {0x20100042,0,0x40000000,0x80862808,0,0x80862808,0x40000000};
    assert(a->mapped == base + 2 && reads < 7 && offset == regs[reads]);
    *out = values[reads++];
    if (fault == 18 && offset == 0x6e400) *out = 1u << 31;
    if (fault == 19 && offset == 0x65800) *out = 1u << 30;
    if (fault == 20 && offset == 0x65800) *out = 1;
    if (fault == 21 && reads == 6) *out = 0;
    if (fault == 22 && reads == 7) *out = 0;
    return reads != fault;
}
static bool edp_unmap_to(struct edp_adapter *a, unsigned saved)
{ assert(saved == base); a->mapped = saved; return fault != 23; }
#include "../kernel/src/drivers/intel_peer_proxy.inc"

int main(void)
{
    base=17; capacity=31;
    struct edp_adapter a = {.mapped=base,.backing.common.cr3=4096};
    assert(peer_proxy_observe(&a, 0) && !reads && !peer_proxy.checks);
    peer_graphics.live.guard_proxy = true;
    peer_graphics.strap = 0x20100042;
    peer_trial.ram.count = 1;
    assert(!peer_proxy_observe(&a, 1));
    assert(peer_proxy_observe(&a, 0) && a.mapped == base && reads == 7);
    base=a.mapped=29;
    for (capacity=29; capacity<31; ++capacity) {
        reads=0;
        assert(!peer_proxy_observe(&a,1) && !reads && a.mapped==base && peer_proxy.samples==1);
    }
    for (fault = 1; fault <= 23; ++fault) {
        reads = 0;
        assert(!peer_proxy_observe(&a, 1) && a.mapped == base && peer_proxy.samples == 1);
        assert(a.map_fault == (fault == 23));
    }
    fault = reads = 0;
    a.map_fault = false;
    ++a.smi;
    assert(!peer_proxy_observe(&a, 1));
    --a.smi;
    reads = 0;
    assert(peer_proxy_observe(&a, 1) && a.mapped == base && peer_proxy.samples == 2);
    assert(!peer_proxy_observe(&a, 1));
    peer_proxy_report();
    puts("PASS 29/30-slot refusal, 31-slot closing observation, display audio endpoint, wireless bookends, alias retirement and SMI drift");
}
