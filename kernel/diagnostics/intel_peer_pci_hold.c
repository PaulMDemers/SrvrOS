#include <srvros/intel_peer_pci_hold.h>

#define BUS_MASTER 4u
#define FIRST_PEER 2u
#define LPC_INDEX 13u

struct pci_identity {
    uint32_t id;
    uint16_t requester;
    uint8_t header;
};

/* Segment zero, sorted as the exact pre-driver Air inventory. The first
 * two entries are checked throughout but left at their original commands. */
static const struct pci_identity air[] = {
    {0x16048086, 0x0000, 0}, {0x16268086, 0x0010, 0},
    {0x160c8086, 0x0018, 0}, {0x9cb18086, 0x00a0, 0},
    {0x9ce08086, 0x00a8, 0}, {0x9ce68086, 0x00ac, 0},
    {0x9cba8086, 0x00b0, 0}, {0x9ca08086, 0x00d8, 0},
    {0x9c908086, 0x00e0, 1}, {0x9c928086, 0x00e1, 1},
    {0x9c948086, 0x00e2, 1}, {0x9c988086, 0x00e4, 1},
    {0x9c9a8086, 0x00e5, 1}, {0x9cc38086, 0x00f8, 0},
    {0x9ca28086, 0x00fb, 0}, {0x9ca48086, 0x00fe, 0},
    {0x157014e4, 0x0200, 0}, {0x43a014e4, 0x0300, 0},
    {0xa801144d, 0x0400, 0}, {0x156b8086, 0x0500, 1},
    {0x156b8086, 0x0600, 1}, {0x156b8086, 0x0618, 1},
    {0x156b8086, 0x0620, 1}, {0x156b8086, 0x0628, 1},
    {0x156b8086, 0x0630, 1}, {0x156a8086, 0x0700, 0},
};

_Static_assert(sizeof air / sizeof air[0] == INTEL_AIR7_2_PCI_FUNCTIONS, "complete Air inventory");

bool intel_peer_pci_air71_matches(unsigned index, const struct intel_peer_pci_function *f)
{
    if (!f || index >= INTEL_AIR7_2_PCI_FUNCTIONS) return false;
    /* The Air7,1 has Apple storage at 04:00.0. The write-capable hold
     * continues to require the original Air7,2 table without exceptions. */
    uint32_t id = index == 18 ? 0x2001106b : air[index].id;
    return f->identity == id && f->requester == air[index].requester &&
        (f->header & 0x7f) == air[index].header && f->command != UINT16_MAX;
}

static bool guard(struct intel_peer_pci_hold *hold)
{
    if (!hold->io.guard(hold->io.context, hold)) return false;
    if (hold->lpc_checked && (!hold->io.lpc_excluded || !hold->io.lpc_excluded(hold->io.context, hold))) {
        hold->lpc_exclusion_missing = true;
        return false;
    }
    const uint64_t now = hold->io.now(hold->io.context);
    if (!now || now < hold->last || now > hold->deadline) return false;
    if (!hold->begin) hold->begin = now;
    hold->last = now;
    return true;
}

static bool sample_profile(struct intel_peer_pci_hold *hold, unsigned index, struct intel_peer_pci_function *current, bool air71)
{
    hold->index = index;
    *current = (struct intel_peer_pci_function){.command = UINT16_MAX};
    if (!guard(hold) || !hold->io.read(hold->io.context, index, current)) return false;
    if (air71) return intel_peer_pci_air71_matches(index, current);
    return current->identity == air[index].id && current->requester == air[index].requester &&
        (current->header & 0x7fu) == air[index].header && current->command != UINT16_MAX;
}

static bool sample(struct intel_peer_pci_hold *hold, unsigned index, struct intel_peer_pci_function *current)
{
    return sample_profile(hold, index, current, false);
}

static bool command_is(struct intel_peer_pci_hold *hold, unsigned index, uint16_t command)
{
    struct intel_peer_pci_function current;
    return sample(hold, index, &current) && current.command == command &&
        current.header == hold->original[index].header;
}

static uint16_t blocked_command(const struct intel_peer_pci_hold *hold, unsigned index)
{
    uint16_t command = hold->original[index].command;
    return index < FIRST_PEER || index == LPC_INDEX ? command : command & ~BUS_MASTER;
}

static bool verify_all(struct intel_peer_pci_hold *hold, bool blocked)
{
    for (unsigned index = 0; index < INTEL_AIR7_2_PCI_FUNCTIONS; ++index) {
        const uint16_t expected = blocked ? blocked_command(hold, index) : hold->original[index].command;
        if (!command_is(hold, index, expected)) return false;
    }
    return guard(hold) && hold->last > hold->begin;
}

static bool snapshot(struct intel_peer_pci_hold *hold)
{
    for (unsigned index = 0; index < INTEL_AIR7_2_PCI_FUNCTIONS; ++index) {
        if (!sample(hold, index, &hold->original[index])) return false;
    }
    return true;
}

static bool observe(bool air71, struct intel_peer_pci_hold *hold, struct intel_peer_pci_io io,
                           unsigned count, uint64_t deadline, uint32_t *bus_masters,
                           struct intel_peer_pci_function *inventory)
{
    if (!hold || hold->self || hold->state != INTEL_PEER_PCI_EMPTY || !deadline || !bus_masters ||
        count != INTEL_AIR7_2_PCI_FUNCTIONS || !io.guard || !io.read || io.command || io.restored ||
        !io.now || io.lpc_excluded)
        return false;
    *hold = (struct intel_peer_pci_hold){.self = hold, .io = io, .deadline = deadline,
        .state = INTEL_PEER_PCI_TRANSITION};
    bool stable = true;
    for (unsigned pass = 0; pass < 2 && stable; ++pass) {
        for (unsigned i = 0; i < count; ++i) {
            struct intel_peer_pci_function current;
            struct intel_peer_pci_function *first = &hold->original[i];
            if (!sample_profile(hold, i, &current, air71) ||
                (pass && (current.command != first->command || current.header != first->header))) {
                stable = false;
                break;
            }
            if (!pass) *first = current;
        }
    }
    stable = stable && guard(hold) && hold->last > hold->begin;
    if (stable) {
        *bus_masters = 0;
        for (unsigned index = 0; index < count; ++index) {
            if (inventory) inventory[index] = hold->original[index];
            if (index >= FIRST_PEER && (hold->original[index].command & BUS_MASTER))
                *bus_masters |= UINT32_C(1) << index;
        }
    }
    *hold = (struct intel_peer_pci_hold){0};
    return stable;
}

bool intel_peer_pci_observe(struct intel_peer_pci_hold *hold, struct intel_peer_pci_io io,
                           unsigned count, uint64_t deadline, uint32_t *bus_masters,
                           struct intel_peer_pci_function *inventory)
{
    return observe(false, hold, io, count, deadline, bus_masters, inventory);
}

bool intel_peer_pci_observe_air71(struct intel_peer_pci_hold *hold, struct intel_peer_pci_io io,
                           unsigned count, uint64_t deadline, uint32_t *bus_masters,
                           struct intel_peer_pci_function *inventory)
{
    return observe(true, hold, io, count, deadline, bus_masters, inventory);
}

static bool write_command(struct intel_peer_pci_hold *hold, unsigned index, uint16_t before,
                          uint16_t after, bool release)
{
    if (!command_is(hold, index, before) || hold->last <= hold->begin) return false;
    if (before == after) return true;
    if ((release && !hold->io.restored(hold->io.context, hold)) || !guard(hold)) return false;

    if (!release) hold->attempted |= UINT32_C(1) << index;
    ++hold->writes;
    return hold->io.command(hold->io.context, air[index].requester, before, after) &&
        command_is(hold, index, after);
}

bool intel_peer_pci_acquire(struct intel_peer_pci_hold *hold, struct intel_peer_pci_io io,
                           unsigned count, uint64_t deadline)
{
    if (!hold || hold->self || hold->state != INTEL_PEER_PCI_EMPTY || !deadline ||
        count != INTEL_AIR7_2_PCI_FUNCTIONS || !io.guard || !io.read || !io.command ||
        !io.restored || !io.now) return false;
    *hold = (struct intel_peer_pci_hold){.self = hold, .io = io, .deadline = deadline,
        .state = INTEL_PEER_PCI_TRANSITION};
    if (!snapshot(hold)) goto fail;
    hold->lpc_checked = true;
    if (!guard(hold)) goto fail;

    /* Block endpoints before their upstream bridges. */
    for (unsigned index = count; index-- > FIRST_PEER;) {
        const uint16_t before = hold->original[index].command;
        const uint16_t after = blocked_command(hold, index);
        if (!write_command(hold, index, before, after, false)) goto fail;
        if (before != after) hold->stopped |= UINT32_C(1) << index;
    }
    if (!verify_all(hold, true)) goto fail;
    hold->state = INTEL_PEER_PCI_HELD;
    return true;

fail:
    hold->acquisition_failed = hold->writes != 0;
    hold->state = hold->writes ? INTEL_PEER_PCI_RETAINED : INTEL_PEER_PCI_REFUSED;
    return false;
}

bool intel_peer_pci_recover_acquire(struct intel_peer_pci_hold *hold)
{
    if (!hold || hold->self != hold || hold->state != INTEL_PEER_PCI_RETAINED || !hold->acquisition_failed)
        return false;
    hold->acquisition_failed = false;
    if (!hold->io.restored(hold->io.context, hold)) return false;

    uint32_t changed = 0;
    for (unsigned index = 0; index < INTEL_AIR7_2_PCI_FUNCTIONS; ++index) {
        struct intel_peer_pci_function current;
        if (!sample(hold, index, &current) || current.header != hold->original[index].header) return false;
        if (current.command == hold->original[index].command) continue;
        const uint32_t bit = UINT32_C(1) << index;
        if (!(hold->attempted & bit) || current.command != blocked_command(hold, index)) return false;
        changed |= bit;
    }
    hold->stopped |= changed;
    for (unsigned index = FIRST_PEER; index < INTEL_AIR7_2_PCI_FUNCTIONS; ++index) {
        if ((changed & (UINT32_C(1) << index)) &&
            !write_command(hold, index, blocked_command(hold, index), hold->original[index].command, true)) return false;
    }
    if (!verify_all(hold, false) || !hold->io.restored(hold->io.context, hold)) return false;
    hold->state = INTEL_PEER_PCI_RESTORED;
    return true;
}

bool intel_peer_pci_check(struct intel_peer_pci_hold *hold)
{
    if (!hold || hold->self != hold || hold->state != INTEL_PEER_PCI_HELD) return false;
    if (verify_all(hold, true)) return true;
    hold->state = INTEL_PEER_PCI_RETAINED;
    return false;
}

bool intel_peer_pci_check_owner(struct intel_peer_pci_hold *hold)
{
    if (!hold || hold->self != hold || hold->state != INTEL_PEER_PCI_HELD) return false;
    if (guard(hold)) return true;
    hold->state = INTEL_PEER_PCI_RETAINED;
    return false;
}

bool intel_peer_pci_release(struct intel_peer_pci_hold *hold)
{
    if (!hold || hold->self != hold || hold->state != INTEL_PEER_PCI_HELD) return false;
    hold->state = INTEL_PEER_PCI_TRANSITION;
    if (!verify_all(hold, true) || !hold->io.restored(hold->io.context, hold)) goto fail;

    /* Restore forwarding before reopening the originally active endpoints. */
    for (unsigned index = FIRST_PEER; index < INTEL_AIR7_2_PCI_FUNCTIONS; ++index) {
        const uint16_t before = blocked_command(hold, index);
        const uint16_t after = hold->original[index].command;
        if (!write_command(hold, index, before, after, true)) goto fail;
    }
    if (!verify_all(hold, false) || !hold->io.restored(hold->io.context, hold)) goto fail;
    hold->state = INTEL_PEER_PCI_RESTORED;
    return true;

fail:
    hold->state = INTEL_PEER_PCI_RETAINED;
    return false;
}
