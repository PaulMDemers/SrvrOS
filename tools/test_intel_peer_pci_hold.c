#include <srvros/intel_peer_pci_hold.h>
#include <assert.h>
#include <stdio.h>

enum { COUNT = INTEL_AIR7_2_PCI_FUNCTIONS, LPC = 13, PEERS = COUNT - 3 };
#include "intel_air_pci_fixture.inc"

struct hardware {
    struct intel_peer_pci_function live[COUNT];
    struct intel_peer_pci_hold *hold;
    unsigned reads, guards, writes;
    unsigned fail_read, fail_guard, fail_write, drift_read;
    unsigned releases, fail_release;
    uint16_t trace[PEERS * 2];
    uint64_t time;
    bool allow_restore, frozen, fail_before_write, lpc_excluded;
};

static bool guard(void *ctx, const struct intel_peer_pci_hold *hold)
{
    struct hardware *hw = ctx;
    assert(hold->self == hold && hold == hw->hold);
    return ++hw->guards != hw->fail_guard;
}

static bool read(void *ctx, unsigned index, struct intel_peer_pci_function *p)
{
    struct hardware *hw = ctx;
    assert(index < COUNT);
    if (hw->reads + 1 == hw->drift_read) hw->live[3].command ^= 4;
    *p = hw->live[index];
    return ++hw->reads != hw->fail_read;
}

static bool command(void *ctx, uint16_t requester, uint16_t before, uint16_t after)
{
    struct hardware *hw = ctx;
    assert(hw->writes < PEERS * 2 && requester != captured[LPC].requester && (before ^ after) == 4);
    assert(hw->reads >= COUNT);
    for (unsigned index = 2; index < COUNT; ++index) {
        struct intel_peer_pci_function *p = &hw->live[index];
        if (p->requester != requester) continue;
        assert(p->command == before && (!(after & 4) || hw->allow_restore));
        hw->trace[hw->writes++] = requester;
        if (hw->fail_before_write && hw->writes == hw->fail_write) return false;
        p->command = after;
        return hw->writes != hw->fail_write;
    }
    assert(false);
    return false;
}

static bool restored(void *ctx, const struct intel_peer_pci_hold *hold)
{
    struct hardware *hw = ctx;
    assert(hold == hw->hold);
    return ++hw->releases != hw->fail_release && hw->allow_restore;
}

static uint64_t now(void *ctx)
{
    struct hardware *hw = ctx;
    if (!hw->frozen) ++hw->time;
    return hw->time;
}

static bool lpc_excluded(void *ctx, const struct intel_peer_pci_hold *hold)
{
    struct hardware *hw = ctx;
    assert(hw->hold == hold);
    return hw->lpc_excluded;
}

static void setup(struct hardware *hw, struct intel_peer_pci_hold *hold)
{
    *hold = (struct intel_peer_pci_hold){0};
    *hw = (struct hardware){.hold = hold, .time = 10, .lpc_excluded = true};
    for (unsigned index = 0; index < COUNT; ++index) hw->live[index] = captured[index];
}

static bool acquire(struct hardware *hw, unsigned count, uint64_t end)
{
    const struct intel_peer_pci_io io = {hw, guard, read, command, restored, now, lpc_excluded};
    return intel_peer_pci_acquire(hw->hold, io, count, end);
}

#include <srvros/pci.h>
#include <srvros/timer.h>
#include "../kernel/src/drivers/intel_air71_peers.inc"

static struct pci_device inventory71[COUNT];
static uint64_t elapsed71;
static bool drift71, frozen71;
static unsigned fault71;
uint64_t timer_monotonic_us(void) { return elapsed71; }
bool timer_delay_us(uint64_t delay) {
    if (frozen71) return false;
    elapsed71+=delay;
    return true;
}
uint64_t pci_device_count(void) { return COUNT; }
const struct pci_device *pci_device_at(uint64_t i) { assert(i<COUNT); return &inventory71[i]; }
uint32_t pci_read_config32(const struct pci_device *d,uint8_t offset) {
    if (!offset) return ((uint32_t)d->device_id<<16)|d->vendor_id;
    assert(d-inventory71>=16);
    unsigned fault=(d-inventory71==18 && elapsed71)?fault71:0;
    switch (offset) {
    case 4: return (1u<<20)|pci_read_config16(d,4);
    case 0x34: return fault==1?0x41:0x40;
    case 0x40: return fault==2?0x4001:0x6001;
    case 0x60: return fault==3?0x30010:0x20010;
    case 0x68: return fault==4?0x200810:fault==5?0x800:0x810;
    case 0x88: return fault==6?0x100:0;
    default: assert(false); return UINT32_MAX;
    }
}
uint16_t pci_read_config16(const struct pci_device *d,uint8_t offset) {
    assert(offset==4);
    unsigned i=d-inventory71;
    if (i==2) return 6;
    return captured[i].command ^ ((drift71 && elapsed71 && i==18)?4:0);
}
uint8_t pci_read_config8(const struct pci_device *d,uint8_t offset) {
    assert(offset==14);
    return captured[d-inventory71].header;
}
static void panel_inventory(void) {
    for (unsigned i=0;i<COUNT;i++) {
        const struct intel_peer_pci_function f=captured[i];
        inventory71[i]=(struct pci_device){.bus=f.requester>>8,.device=(f.requester>>3)&31,
            .function=f.requester&7,.vendor_id=f.identity&65535,.device_id=f.identity>>16};
    }
    air71_peer_check();
    assert(!air71_peers.passes && air71_peers.index==18 && elapsed71==3000000);
    inventory71[18].vendor_id=0x106b;
    inventory71[18].device_id=0x2001;
    for (unsigned mode=0;mode<3;mode++) {
        air71_peers=(__typeof__(air71_peers)){0};
        elapsed71=0; frozen71=mode==1; drift71=mode==2;
        air71_peer_check();
        assert(air71_peers.elapsed==(frozen71?0:3000000));
        assert(air71_peers.passes==(mode?1:2));
        assert(air71_peers.reads==(mode==1?26:mode==2?45:52));
        if (!mode) assert(air71_peers.masters==0x03fffffcu && air71_peers.links==2);
    }
    drift71=false;
    for (fault71=1;fault71<=6;fault71++) {
        air71_peers=(__typeof__(air71_peers)){0};elapsed71=0;
        air71_peer_check();
        assert(air71_peers.passes==2 && air71_peers.links==1 && air71_peers.link_index==18);
    }
}

int main(void)
{
    panel_inventory();
    struct intel_peer_pci_hold hold;
    struct hardware hw;
    setup(&hw, &hold);
    const struct intel_peer_pci_io read_only = {.context = &hw, .guard = guard, .read = read, .now = now};
    uint32_t bus_masters = 0;
    assert(!intel_peer_pci_air71_matches(COUNT, captured));
    assert(!intel_peer_pci_air71_matches(0, NULL));
    for (unsigned i = 0; i < COUNT; ++i) {
        struct intel_peer_pci_function f = captured[i];
        assert(intel_peer_pci_air71_matches(i, &f) == (i != 18));
        if (i == 18) f.identity = 0x2001106b;
        assert(intel_peer_pci_air71_matches(i, &f));
        f.requester ^= 1;
        assert(!intel_peer_pci_air71_matches(i, &f));
        f.requester ^= 1;
        f.header ^= 1;
        assert(!intel_peer_pci_air71_matches(i, &f));
        f.header ^= 1;
        f.command = UINT16_MAX;
        assert(!intel_peer_pci_air71_matches(i, &f));
    }
    hw.live[18].identity = 0x2001106b;
    assert(!intel_peer_pci_observe(&hold, read_only, COUNT, 10000, &bus_masters, NULL));
    assert(!hw.writes);
    setup(&hw, &hold);
    assert(!intel_peer_pci_observe_air71(&hold, read_only, COUNT, 10000, &bus_masters, NULL));
    for (unsigned failure = 0; failure <= COUNT * 2; ++failure) {
        setup(&hw, &hold);
        hw.live[18].identity = 0x2001106b;
        hw.live[14].command &= ~4u;
        hw.fail_read = failure;
        assert(intel_peer_pci_observe_air71(&hold, read_only, COUNT, 10000, &bus_masters, NULL) == !failure);
        if (!failure) assert(bus_masters == 0x03ffbffc && hw.reads == 52);
        assert(!hw.writes && !hold.self);
    }
    setup(&hw, &hold);
    hw.live[18].identity = 0x2001106b;
    hw.drift_read = COUNT + 4;
    assert(!intel_peer_pci_observe_air71(&hold, read_only, COUNT, 10000, &bus_masters, NULL));
    assert(!hw.writes && !hold.self);
    setup(&hw, &hold);
    hw.live[18].identity = 0x2001106b;
    assert(!acquire(&hw, COUNT, 10000) && !hw.writes);
    setup(&hw, &hold);
    hw.live[3].command &= ~4u;
    struct intel_peer_pci_function inventory[COUNT] = {0};
    assert(intel_peer_pci_observe(&hold, read_only, COUNT, 10000, &bus_masters, inventory));
    assert(bus_masters == (0x03fffffcu & ~(1u << 3)) && hw.reads == COUNT * 2 && !hw.writes && !hold.self);
    for (unsigned index = 0; index < COUNT; ++index)
        assert(inventory[index].command == hw.live[index].command && inventory[index].requester == hw.live[index].requester);
    for (unsigned read_failure = 1; read_failure <= COUNT * 2; ++read_failure) {
        setup(&hw, &hold);
        hw.fail_read = read_failure;
        assert(!intel_peer_pci_observe(&hold, read_only, COUNT, 10000, &bus_masters, NULL));
        assert(!hw.writes && !hold.self);
    }
    setup(&hw, &hold);
    hw.drift_read = COUNT + 1;
    assert(!intel_peer_pci_observe(&hold, read_only, COUNT, 10000, &bus_masters, NULL));
    assert(!hw.writes && !hold.self);
    setup(&hw, &hold);
    struct intel_peer_pci_io writing = read_only;
    writing.command = command;
    assert(!intel_peer_pci_observe(&hold, writing, COUNT, 10000, &bus_masters, NULL));
    assert(!hw.reads && !hw.writes);
    setup(&hw, &hold);
    const struct intel_peer_pci_io no_lpc_owner = {&hw, guard, read, command, restored, now, NULL};
    assert(!intel_peer_pci_acquire(&hold, no_lpc_owner, COUNT, 10000));
    assert(hold.state == INTEL_PEER_PCI_REFUSED && hold.lpc_exclusion_missing && !hw.writes);
    setup(&hw, &hold);
    hw.live[LPC].command &= ~4u;
    hw.lpc_excluded = false;
    assert(!acquire(&hw, COUNT, 10000) && hold.lpc_exclusion_missing && !hw.writes);
    setup(&hw, &hold);
    assert(acquire(&hw, COUNT, 10000) && intel_peer_pci_check_owner(&hold));
    hw.lpc_excluded = false;
    assert(!intel_peer_pci_check_owner(&hold) && hold.state == INTEL_PEER_PCI_RETAINED);
    assert(!intel_peer_pci_release(&hold) && hw.writes == PEERS);
    setup(&hw, &hold);
    assert(acquire(&hw, COUNT, 10000) && hold.state == INTEL_PEER_PCI_HELD && hw.writes == PEERS);
    assert(hold.stopped == (0x03fffffcu & ~(1u << LPC)));
    const unsigned acquire_reads = hw.reads, acquire_guards = hw.guards;
    for (unsigned index = 0; index < COUNT; ++index)
        assert(hw.live[index].command == (captured[index].command & ~(index >= 2 && index != LPC ? 4u : 0u)));
    struct intel_peer_pci_hold copy = hold;
    assert(!intel_peer_pci_check(&copy) && !intel_peer_pci_release(&copy));
    assert(intel_peer_pci_check(&hold));
    hw.allow_restore = true;
    assert(intel_peer_pci_release(&hold) && hold.state == INTEL_PEER_PCI_RESTORED);
    const unsigned releases = hw.releases;
    unsigned i = 0;
    for (unsigned index = 2; index < COUNT; ++index) {
        if (index == LPC) continue;
        assert(hw.trace[PEERS + i] == captured[index].requester);
        assert(hw.trace[PEERS - i - 1] == captured[index].requester);
        ++i;
    }
    for (unsigned index = 0; index < COUNT; ++index)
        assert(hw.live[index].command == captured[index].command);

    for (unsigned i = 1; i <= PEERS * 2; ++i) {
        setup(&hw, &hold);
        hw.fail_write = i;
        const bool acquired = acquire(&hw, COUNT, 10000);
        assert(acquired == (i > PEERS));
        hw.allow_restore = true;
        if (acquired) assert(!intel_peer_pci_release(&hold));
        assert(hold.state == INTEL_PEER_PCI_RETAINED && hw.writes == i);
        assert(!intel_peer_pci_release(&hold));
    }
    for (unsigned i = 1; i <= PEERS; ++i) {
        for (unsigned before_store = 0; before_store <= 1; ++before_store) {
            setup(&hw, &hold);
            hw.fail_write = i;
            hw.fail_before_write = before_store;
            assert(!acquire(&hw, COUNT, 10000));
            hw.allow_restore = true;
            assert(intel_peer_pci_recover_acquire(&hold) && hold.state == INTEL_PEER_PCI_RESTORED);
            assert(hw.writes == 2 * i - before_store);
            assert(!intel_peer_pci_recover_acquire(&hold));
            for (unsigned index = 0; index < COUNT; ++index)
                assert(hw.live[index].command == captured[index].command);
        }
    }
    for (unsigned condition = 0; condition < 3; ++condition) {
        setup(&hw, &hold);
        hw.fail_write = 2;
        assert(!acquire(&hw, COUNT, 10000));
        hw.allow_restore = condition != 0;
        if (condition == 1) hw.live[2].command ^= 4;
        if (condition == 2) hw.live[COUNT - 1].command ^= 2;
        assert(!intel_peer_pci_recover_acquire(&hold));
        assert(hold.state == INTEL_PEER_PCI_RETAINED && hw.writes == 2);
    }
    for (unsigned i = 1; i <= acquire_reads; ++i) {
        setup(&hw, &hold);
        hw.fail_read = i;
        assert(!acquire(&hw, COUNT, 10000));
        assert(hold.state == (hw.writes ? INTEL_PEER_PCI_RETAINED : INTEL_PEER_PCI_REFUSED));
    }
    for (unsigned i = 1; i <= acquire_guards; ++i) {
        setup(&hw, &hold);
        hw.fail_guard = i;
        assert(!acquire(&hw, COUNT, 10000));
        assert(hold.state == (hw.writes ? INTEL_PEER_PCI_RETAINED : INTEL_PEER_PCI_REFUSED));
    }
    for (unsigned i = 0; i < COUNT; ++i) {
        setup(&hw, &hold);
        hw.live[i].identity ^= 1;
        assert(!acquire(&hw, COUNT, 10000) && hold.index == i && !hw.writes);
    }
    for (unsigned i = 1; i <= releases; ++i) {
        setup(&hw, &hold);
        assert(acquire(&hw, COUNT, 10000));
        hw.allow_restore = true;
        hw.fail_release = i;
        assert(!intel_peer_pci_release(&hold) && hold.state == INTEL_PEER_PCI_RETAINED);
    }

    setup(&hw, &hold);
    assert(!acquire(&hw, COUNT - 1, 10000) && !hw.reads && !hw.writes);
    hw.frozen = true;
    assert(!acquire(&hw, COUNT, 10000) && hold.state == INTEL_PEER_PCI_REFUSED && !hw.writes);
    setup(&hw, &hold);
    assert(!acquire(&hw, COUNT, 30) && hold.state == INTEL_PEER_PCI_REFUSED && !hw.writes);
    setup(&hw, &hold);
    assert(acquire(&hw, COUNT, 10000));
    hw.live[3].command |= 4;
    assert(!intel_peer_pci_check(&hold) && hold.state == INTEL_PEER_PCI_RETAINED);
    setup(&hw, &hold);
    for (unsigned i = 2; i < COUNT; ++i) hw.live[i].command &= ~4u;
    assert(acquire(&hw, COUNT, 10000) && !hold.stopped && !hw.writes);
    hw.allow_restore = true;
    assert(intel_peer_pci_release(&hold) && !hw.writes);
    puts("intel-peer-pci-hold: PASS full inventory, ordered 16-bit BME hold and verified restoration");
}
