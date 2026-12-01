#include <srvros/intel_peer_pci_hold.h>
#include <assert.h>
#include <stdio.h>

enum { COUNT = INTEL_AIR7_2_PCI_FUNCTIONS, LPC = 13, PEERS = COUNT - 3 };
static const struct intel_peer_pci_function captured[COUNT] = {
    {0x16048086, 0x0000, 0x0006, 0}, {0x16268086, 0x0010, 0x0007, 0},
    {0x160c8086, 0x0018, 0x0406, 0}, {0x9cb18086, 0x00a0, 0x0406, 0},
    {0x9ce08086, 0x00a8, 0x0406, 0x80}, {0x9ce68086, 0x00ac, 0x0407, 0},
    {0x9cba8086, 0x00b0, 0x0406, 0}, {0x9ca08086, 0x00d8, 0x0407, 0},
    {0x9c908086, 0x00e0, 0x0007, 0x81}, {0x9c928086, 0x00e1, 0x0007, 1},
    {0x9c948086, 0x00e2, 0x0007, 1}, {0x9c988086, 0x00e4, 0x0007, 1},
    {0x9c9a8086, 0x00e5, 0x0007, 1}, {0x9cc38086, 0x00f8, 0x0007, 0x80},
    {0x9ca28086, 0x00fb, 0x0407, 0}, {0x9ca48086, 0x00fe, 0x0006, 0},
    {0x157014e4, 0x0200, 0x0406, 0}, {0x43a014e4, 0x0300, 0x0407, 0},
    {0xa801144d, 0x0400, 0x0407, 0}, {0x156b8086, 0x0500, 0x0007, 1},
    {0x156b8086, 0x0600, 0x0007, 0x81}, {0x156b8086, 0x0618, 0x0007, 1},
    {0x156b8086, 0x0620, 0x0007, 1}, {0x156b8086, 0x0628, 0x0007, 1},
    {0x156b8086, 0x0630, 0x0007, 1}, {0x156a8086, 0x0700, 0x0406, 0},
};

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

int main(void)
{
    struct intel_peer_pci_hold hold;
    struct hardware hw;
    setup(&hw, &hold);
    const struct intel_peer_pci_io read_only = {.context = &hw, .guard = guard, .read = read, .now = now};
    uint32_t bus_masters = 0;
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
