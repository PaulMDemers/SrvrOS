#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_peer_pci_hold.h>

static struct pci_device { uint32_t data[64]; } dev;
static struct {
    struct intel_peer_pci_function inventory[26];
    uint64_t scanout_limit;
    struct { uint64_t deadline; } remap;
} peer_trial;
#define EDP_SPAN_PCI_LIMIT_US 100000u
static struct { uint64_t begin, frame_deadline; } edp_span_drain;
static uint64_t ticks;
static uint64_t now(void *ctx) { (void)ctx; return ++ticks; }
static unsigned pci_device_count(void) { return 26; }
static const struct pci_device *pci_device_at(unsigned i) { assert(i < 26); return &dev; }
static uint32_t pci_read_config32(const struct pci_device *d, unsigned pos)
{
    assert(pos <= 252 && !(pos & 3));
    return d->data[pos / 4];
}
#define pci_read_config8(d,p) ((uint8_t)pci_read_config32(d,p))
#define pci_read_config16(d,p) ((uint16_t)pci_read_config32(d,p))
static bool peer_pci_sample(void *ctx, unsigned i, struct intel_peer_pci_function *out)
{
    (void)ctx;
    *out = peer_trial.inventory[i];
    if (i == 1) out->command = 2;
    return true;
}
#define console_printf(...) ((void)0)
#include "../kernel/src/drivers/intel_peer_order.inc"

static void reset(void)
{
    memset(&peer_order, 0, sizeof peer_order);
    peer_order.selected = true;
    ticks = 0;
    peer_trial.scanout_limit = peer_trial.remap.deadline = edp_span_drain.frame_deadline = 1000;
    dev.data[0x34/4] = 0x40;
    dev.data[0x40/4] = 0x6001;
    dev.data[0x60/4] = 0x20010;
    dev.data[0x68/4] = 0x810;
    dev.data[0x88/4] = 0x100;
}

int main(void)
{
    peer_order_report();
    assert(peer_order_sample(0, 2) && !ticks);
    reset();
    assert(peer_order_sample(0, 2) && !peer_order.bits.pending);
    dev.data[0x68/4] |= 1u << 21;
    assert(peer_order_sample(1, 2) && peer_order.rounds == 2);
    assert(peer_order.bits.relaxed == AIR_EXPRESS && peer_order.bits.snoop_off == AIR_EXPRESS);
    assert(peer_order.bits.ido == AIR_EXPRESS && peer_order.bits.pending == AIR_EXPRESS);
    assert(peer_order.after > peer_order.before && !peer_order_sample(1, 2));
    reset();
    assert(peer_order_sample(0, 2));
    dev.data[0x88/4] = 0;
    assert(!peer_order_sample(1, 2) && peer_order.fault == 40);
    reset();
    dev.data[0x60/4] = 0x10010;
    dev.data[0x88/4] = UINT32_MAX;
    assert(peer_order_sample(0, 2) && !peer_order.bits.ido);
    for (unsigned pos = 0; pos < 256; ++pos) {
        reset();
        dev.data[0x34/4] = pos;
        assert(peer_order_sample(0, 2) == (pos == 0x40 || pos == 0x60));
    }
    reset();
    dev.data[0x60/4] = 0x4001;
    assert(!peer_order_sample(0, 2) && ticks < 20);
    reset();
    dev.data[0x68/4] = UINT32_MAX;
    assert(!peer_order_sample(0, 2));
    reset();
    assert(!peer_order_sample(0, 3) && peer_order.fault == 3);
    reset();
    edp_span_drain.frame_deadline = 20;
    assert(!peer_order_sample(0, 2) && !peer_order.rounds);
    puts("PASS Air PCIe ordering samples");
}
