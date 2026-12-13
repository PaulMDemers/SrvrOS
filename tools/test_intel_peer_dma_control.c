#include <srvros/intel_peer_dma_control.h>
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const uint64_t original_root = 0x8afa8000;
static const uint64_t new_root = 0x231004000ull;
enum { BASE_STATUS = 0x41000000 };
static const uint32_t te = 0x80000000;
static const uint32_t firmware_status = 0xc3000000;
static const uint32_t relocate_command = 0xc2000000;
static const uint64_t firmware_irta = 0x8afa7007;

struct write {
    uint32_t offset, value;
};

struct hardware {
    struct intel_peer_dma_control *owner;
    uint32_t words[0x110 / 4];
    struct write trace[16];
    unsigned writes, reads, guards;
    unsigned fail_read, fail_write, fail_guard, stuck_write, wrong_granularity;
    uint32_t change_after_read, changed_register;
    uint64_t time;
    bool allow, stopped, freeze;
};

static bool check(void *context, const struct intel_peer_dma_control *owner, bool quiescent)
{
    struct hardware *hw = context;
    assert(owner == hw->owner && owner->state == INTEL_PEER_DMA_TRANSITION);
    return ++hw->guards != hw->fail_guard && hw->allow && (!quiescent || hw->stopped);
}

static bool read(void *context, uint32_t offset, uint32_t *out)
{
    struct hardware *hw = context;
    assert(offset % 4 == 0 && offset < sizeof hw->words);
    *out = hw->words[offset / 4];
    if (hw->changed_register && offset == hw->change_after_read) {
        hw->words[hw->changed_register / 4] ^= 0x1000;
        hw->changed_register = 0;
    }
    return ++hw->reads != hw->fail_read;
}

static bool write(void *context, uint32_t offset, uint32_t value)
{
    struct hardware *hw = context;
    assert(hw->allow && (hw->stopped || hw->owner->identity || hw->owner->equivalent) &&
           hw->writes < sizeof hw->trace / sizeof hw->trace[0]);
    hw->trace[hw->writes++] = (struct write){offset, value};
    const bool stuck = hw->writes == hw->stuck_write;
    switch (offset) {
    case 0x20:
    case 0x24:
        hw->words[offset / 4] = value;
        break;
    case 0x18:
        if (hw->owner->equivalent) {
            assert(value == relocate_command);
            hw->words[0x1c / 4] = stuck ? firmware_status & ~0x40000000u : firmware_status;
        } else if (!stuck) hw->words[0x1c / 4] = BASE_STATUS | (value & te);
        else if (value == 0x40000000) hw->words[0x1c / 4] &= ~0x40000000u;
        break;
    case 0x2c:
        assert(value == 0xa0000000);
        hw->words[offset / 4] = stuck ? value : 0x28000000;
        break;
    case 0x10c:
        assert(value == 0x90030000);
        hw->words[offset / 4] = stuck ? value : 0x12030000;
        break;
    default:
        assert(false);
    }
    if (hw->writes == hw->wrong_granularity) hw->words[offset / 4] &= ~0x1e000000u;
    /* An ambiguous write can reach the hardware even when transport reports failure. */
    return hw->writes != hw->fail_write;
}

static uint64_t now(void *context)
{
    struct hardware *hw = context;
    if (!hw->freeze) ++hw->time;
    return hw->time;
}

static void reset(struct hardware *hw, struct intel_peer_dma_control *owner)
{
    *owner = (struct intel_peer_dma_control){0};
    *hw = (struct hardware){.owner = owner, .allow = true, .stopped = true, .time = 100};
    hw->words[0x00 / 4] = 0x10;
    hw->words[0x08 / 4] = 0x20660462;
    hw->words[0x0c / 4] = 0x00d2008c;
    hw->words[0x10 / 4] = 0x00f010da;
    hw->words[0x1c / 4] = BASE_STATUS;
    hw->words[0x20 / 4] = original_root;
}

static bool enable(struct hardware *hw, uint64_t deadline)
{
    const struct intel_peer_dma_control_io io = {hw, check, read, write, now};
    return intel_peer_dma_enable(hw->owner, io, original_root, new_root, deadline);
}

static void check_trace(struct hardware *hw)
{
    const struct write expected[] = {
        {0x20, (uint32_t)new_root}, {0x24, new_root >> 32}, {0x18, 0x40000000},
        {0x2c, 0xa0000000}, {0x10c, 0x90030000}, {0x18, 0x80000000},
        {0x10c, 0x90030000}, {0x18, 0},
        {0x20, original_root}, {0x24, 0}, {0x18, 0x40000000},
        {0x2c, 0xa0000000}, {0x10c, 0x90030000},
    };
    assert(hw->writes == sizeof expected / sizeof expected[0]);
    for (unsigned i = 0; i < hw->writes; ++i) {
        assert(hw->trace[i].offset == expected[i].offset);
        assert(hw->trace[i].value == expected[i].value);
    }
}

static void test_boot_handoff(void)
{
    const uint64_t irta = 0x8afa9007;
    struct intel_peer_dma_control early, kernel;
    struct hardware hw;
    const struct intel_peer_dma_control_io io = {&hw, check, read, write, now};
    const unsigned changes[] = {0, 8, 12, 16, 20, 0x1c, 0x20, 0x24, 0x2c, 0x34, 0x64, 0xb8, 0xbc, 0x10c};
    for (unsigned i = 0; i <= sizeof changes / sizeof changes[0]; ++i) {
        reset(&hw, &early);
        hw.stopped = false;
        hw.words[0xb8 / 4] = irta;
        assert(intel_peer_dma_enable_identity(&early, io, original_root, new_root, 16000));
        hw.owner = &kernel;
        kernel = (struct intel_peer_dma_control){0};
        if (i) hw.words[changes[i - 1] / 4] ^= te;
        assert(intel_peer_dma_adopt_identity(&kernel, io, original_root, irta, new_root, 16000) == !i);
        assert(hw.writes == 6 && !kernel.writes);
        if (i) {
            assert(kernel.state == INTEL_PEER_DMA_RETAINED && !intel_peer_dma_restore(&kernel, 16000));
            continue;
        }
        assert(kernel.state == INTEL_PEER_DMA_ACTIVE && intel_peer_dma_active(&kernel, 16000));
        assert(intel_peer_dma_restore(&kernel, 16000) && kernel.state == INTEL_PEER_DMA_RESTORED && kernel.writes == 7);
        assert(hw.words[0xb8 / 4] == irta);
        check_trace(&hw);
    }

    reset(&hw, &early);
    hw.words[0xb8 / 4] = irta;
    assert(intel_peer_dma_enable_identity(&early, io, original_root, new_root, 16000));
    hw.owner = &kernel;
    kernel = (struct intel_peer_dma_control){0};
    assert(intel_peer_dma_adopt_identity(&kernel, io, original_root, irta, new_root, 16000));
    hw.words[0xb8 / 4] ^= 1;
    assert(!intel_peer_dma_restore(&kernel, 16000) && kernel.state == INTEL_PEER_DMA_RETAINED && hw.writes == 6);
}

static void test_live_pointer_changes(void)
{
    const uint64_t irta = 0x8afa9007;
    struct intel_peer_dma_control early, kernel;
    struct hardware hw;
    const struct intel_peer_dma_control_io io = {&hw, check, read, write, now};
    const uint32_t pointers[] = {0x20, 0xb8};
    for (unsigned i = 0; i < sizeof pointers / sizeof pointers[0]; ++i) {
        for (unsigned restore = 0; restore < 2; ++restore) {
            reset(&hw, &early);
            hw.words[0xb8 / 4] = irta;
            assert(intel_peer_dma_enable_identity(&early, io, original_root, new_root, 16000));
            hw.owner = &kernel;
            kernel = (struct intel_peer_dma_control){0};
            assert(intel_peer_dma_adopt_identity(&kernel, io, original_root, irta, new_root, 16000));

            /* Both pointers were sampled before the invalidation status. Keep
             * GSTS unchanged while replacing one during that status read. */
            hw.change_after_read = 0x10c;
            hw.changed_register = pointers[i];
            bool complete = restore ? intel_peer_dma_restore(&kernel, 16000) :
                                      intel_peer_dma_active(&kernel, 16000);
            assert(!complete && kernel.state == INTEL_PEER_DMA_RETAINED);
            assert(hw.words[0x1c / 4] == (BASE_STATUS | te));
            assert(!hw.changed_register && hw.writes == 6 && kernel.writes == 0);
        }
    }
}

static void setup_relocation(struct hardware *hw, struct intel_peer_dma_control *owner)
{
    reset(hw, owner);
    hw->stopped = false;
    hw->words[0x1c / 4] = firmware_status;
    hw->words[0xb8 / 4] = firmware_irta;
}

static void test_relocation(void)
{
    struct intel_peer_dma_control owner;
    struct hardware hw;
    const struct intel_peer_dma_control_io io = {&hw, check, read, write, now};
    const struct write expected[] = {
        {0x20, (uint32_t)new_root}, {0x24, new_root >> 32}, {0x18, relocate_command},
        {0x2c, 0xa0000000}, {0x10c, 0x90030000},
        {0x20, original_root}, {0x24, 0}, {0x18, relocate_command},
        {0x2c, 0xa0000000}, {0x10c, 0x90030000},
    };
    setup_relocation(&hw, &owner);
    assert(!intel_peer_dma_relocate(&owner, io, original_root, original_root | 7, new_root, 16000));
    assert(!intel_peer_dma_relocate(&owner, io, original_root, firmware_irta & ~UINT64_C(7), new_root, 16000));
    assert(intel_peer_dma_relocate(&owner, io, original_root, firmware_irta, new_root, 16000));
    assert(owner.equivalent && !owner.identity && !owner.quiescent && owner.writes == 5);
    assert(intel_peer_dma_active(&owner, 16000));
    assert(intel_peer_dma_restore(&owner, 16000) && owner.state == INTEL_PEER_DMA_RESTORED);
    assert(hw.writes == sizeof expected / sizeof expected[0]);
    for (unsigned i = 0; i < hw.writes; ++i) {
        assert(hw.trace[i].offset == expected[i].offset && hw.trace[i].value == expected[i].value);
    }
    assert(hw.words[0x1c / 4] == firmware_status && hw.words[0xb8 / 4] == firmware_irta);

    for (unsigned i = 1; i <= 10; ++i) {
        setup_relocation(&hw, &owner);
        hw.fail_write = i;
        bool active = intel_peer_dma_relocate(&owner, io, original_root, firmware_irta, new_root, 16000);
        assert(active == (i > 5));
        if (active) assert(!intel_peer_dma_restore(&owner, 16000));
        assert(owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == i);
        assert(!intel_peer_dma_restore(&owner, 16000) && hw.writes == i);
    }
    for (unsigned i = 3; i <= 5; ++i) {
        setup_relocation(&hw, &owner);
        hw.stuck_write = i;
        assert(!intel_peer_dma_relocate(&owner, io, original_root, firmware_irta, new_root, 16000));
        assert(owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == i);
    }

    setup_relocation(&hw, &owner);
    hw.words[0x1c / 4] &= ~0x02000000u;
    assert(!intel_peer_dma_relocate(&owner, io, original_root, firmware_irta, new_root, 16000));
    assert(owner.state == INTEL_PEER_DMA_REFUSED && !hw.writes);
    setup_relocation(&hw, &owner);
    assert(intel_peer_dma_relocate(&owner, io, original_root, firmware_irta, new_root, 16000));
    hw.change_after_read = 0x10c;
    hw.changed_register = 0xb8;
    assert(!intel_peer_dma_restore(&owner, 16000));
    assert(owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == 5);
}

static bool qemu_guard(void *context, const struct intel_peer_dma_control *owner, bool quiescent)
{
    (void)context;
    return owner->self == owner && (!owner->identity || !quiescent);
}

static bool qemu_read(void *context, uint32_t offset, uint32_t *value)
{
    (void)context;
    printf("read %x\n", offset);
    return scanf("%" SCNx32, value) == 1;
}

static bool qemu_write(void *context, uint32_t offset, uint32_t value)
{
    (void)context;
    printf("write %x %" PRIx32 "\n", offset, value);
    unsigned result;
    return scanf("%u", &result) == 1 && result == 1;
}

static uint64_t qemu_now(void *context)
{
    uint64_t *ticks = context;
    return ++*ticks;
}

static int qemu_control(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    uint64_t ticks = 0;
    struct intel_peer_dma_control owner = {0};
    const struct intel_peer_dma_control_io io = {&ticks, qemu_guard, qemu_read, qemu_write, qemu_now};
    char action[16];
    while (scanf("%15s", action) == 1) {
        bool success;
        if (strcmp(action, "enable") == 0)
            success = intel_peer_dma_enable(&owner, io, 0x1800000, 0x1000000, 16000);
        else if (strcmp(action, "identity") == 0)
            success = intel_peer_dma_enable_identity(&owner, io, 0x1800000, 0x1000000, 16000);
        else if (strcmp(action, "early-identity") == 0 || strcmp(action, "boot-adopt") == 0 ||
                 strcmp(action, "relocate") == 0) {
            uint64_t original, root, irta;
            if (scanf("%" SCNx64 " %" SCNx64 " %" SCNx64, &original, &root, &irta) != 3) return 1;
            if (strcmp(action, "early-identity") == 0)
                success = intel_peer_dma_enable_identity(&owner, io, original, root, 16000);
            else if (strcmp(action, "relocate") == 0)
                success = intel_peer_dma_relocate(&owner, io, original, irta, root, 16000);
            else {
                owner = (struct intel_peer_dma_control){0};
                success = intel_peer_dma_adopt_identity(&owner, io, original, irta, root, 16000);
            }
        }
        else if (strcmp(action, "render") == 0)
            success = intel_peer_dma_drain_render(&owner, 0);
        else if (strcmp(action, "commands") == 0)
            success = intel_peer_dma_drain_commands(&owner, 0);
        else if (strcmp(action, "memory") == 0)
            success = intel_peer_dma_drain_memory(&owner, 0);
        else if (strcmp(action, "verify") == 0)
            success = intel_peer_dma_active(&owner, 16000);
        else if (strcmp(action, "restore") == 0)
            success = intel_peer_dma_restore(&owner, 16000);
        else return 1;
        printf("done %u %u %u\n", (unsigned)success, (unsigned)owner.stage, owner.writes);
    }
    return 0;
}

static void test_memory_drain(unsigned phase)
{
    struct hardware hw;
    struct intel_peer_dma_control owner;
    const struct intel_peer_dma_control_io io = {&hw, check, read, write, now};
    unsigned reads = 0, guards = 0;
    for (unsigned i = 0; i <= 7 + reads + guards; ++i) {
        reset(&hw, &owner);
        hw.words[0xb8/4] = firmware_irta;
        assert(intel_peer_dma_enable_identity(&owner, io, original_root, new_root, 16000));
        unsigned prior = 6 + phase;
        assert(!intel_peer_dma_drain_render(&owner, firmware_irta));
        assert(!intel_peer_dma_drain_commands(&owner, firmware_irta));
        if (phase) {
            assert(intel_peer_dma_drain_memory(&owner, firmware_irta));
            assert(!intel_peer_dma_drain_commands(&owner, firmware_irta ^ 4096));
            owner.root ^= 4096;
            assert(!intel_peer_dma_drain_commands(&owner, firmware_irta));
            owner.root ^= 4096;
        }
        if (phase==2) {
            assert(!intel_peer_dma_drain_render(&owner, firmware_irta));
            assert(intel_peer_dma_drain_commands(&owner, firmware_irta));
            assert(!intel_peer_dma_drain_render(&owner, firmware_irta ^ 4096));
            owner.root ^= 4096;
            assert(!intel_peer_dma_drain_render(&owner, firmware_irta));
            owner.root ^= 4096;
        }
        unsigned r = hw.reads, g = hw.guards;
        if (i == 1) hw.fail_write = prior + 1;
        if (i == 2) hw.stuck_write = prior + 1;
        if (i == 3) hw.wrong_granularity = prior + 1;
        if (i == 4) hw.words[0x34/4] = 1;
        if (i == 5) hw.words[0xb8/4] ^= 0x1000;
        if (i == 6) hw.time = 16000;
        if (i == 7) hw.freeze = true;
        if (i > 7 && i <= 7 + reads) hw.fail_read = r + i - 7;
        if (i > 7 + reads) hw.fail_guard = g + i - 7 - reads;
        bool ok = (phase==2 ? intel_peer_dma_drain_render : phase ? intel_peer_dma_drain_commands : intel_peer_dma_drain_memory)(&owner, firmware_irta);
        if (i) {
            assert(!ok && owner.state == INTEL_PEER_DMA_RETAINED && owner.writes <= prior + 1);
            assert(!intel_peer_dma_restore(&owner, 16000));
            continue;
        }
        assert(ok && owner.state == INTEL_PEER_DMA_ACTIVE && owner.writes == prior + 1);
        assert(hw.trace[prior].offset == 0x10c && hw.trace[prior].value == 0x90030000);
        reads = hw.reads - r;
        guards = hw.guards - g;
        assert(guards == 37);
        assert(!intel_peer_dma_drain_memory(&owner, firmware_irta));
        if (phase==2) assert(!intel_peer_dma_drain_render(&owner, firmware_irta));
        if (phase) assert(!intel_peer_dma_drain_commands(&owner, firmware_irta));
        assert(intel_peer_dma_restore(&owner, 16000) && owner.writes == prior + 8);
    }
    printf("PASS live memory drain and %u refusal paths\n",7+reads+guards);
}

static void test_disabled_drain(void)
{
    struct hardware hw;
    struct intel_peer_dma_control owner;
    const struct intel_peer_dma_control_io io = {&hw, check, read, write, now};
    reset(&hw, &owner);
    hw.words[0xb8/4] = firmware_irta;
    assert(intel_peer_dma_drain_disabled(&owner, io, 16000));
    assert(owner.state == INTEL_PEER_DMA_MEMORY_DRAINED && hw.writes == 1 &&
           hw.trace[0].offset == 0x10c && owner.original_root == original_root &&
           owner.original_irta == firmware_irta && !owner.quiescent);
    const unsigned guards = hw.guards;
    assert(!intel_peer_dma_drain_disabled(&owner, io, 16000));
    assert(!intel_peer_dma_restore(&owner, 16000) && !intel_peer_dma_active(&owner, 16000));
    assert(hw.guards == guards && hw.writes == 1);
    for (unsigned i = 1; i <= guards; ++i) {
        reset(&hw, &owner);
        hw.words[0xb8/4] = firmware_irta;
        hw.fail_guard = i;
        assert(!intel_peer_dma_drain_disabled(&owner, io, 16000));
        assert(hw.guards == i && hw.writes <= 1);
        assert(owner.state == (hw.writes ? INTEL_PEER_DMA_RETAINED : INTEL_PEER_DMA_REFUSED));
    }
    const unsigned changed[] = {0, 8, 12, 16, 20, 28, 32, 36, 44, 52, 0x64, 0xb8, 0xbc, 0x10c};
    for (unsigned i = 0; i < sizeof changed / sizeof changed[0]; ++i) {
        reset(&hw, &owner);
        hw.words[0xb8/4] = firmware_irta;
        hw.words[changed[i]/4] ^= changed[i] == 32 || changed[i] == 0xb8 ? 1u : te;
        assert(!intel_peer_dma_drain_disabled(&owner, io, 16000));
        assert(!hw.writes && owner.state == INTEL_PEER_DMA_REFUSED);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--qemu-control") == 0) return qemu_control();
    test_disabled_drain();
    for (unsigned phase=0;phase<3;++phase) test_memory_drain(phase);

    struct intel_peer_dma_control owner;
    struct hardware hw;
    reset(&hw, &owner);
    assert(enable(&hw, 16000) && owner.state == INTEL_PEER_DMA_ACTIVE && owner.writes == 6);
    const unsigned activation_reads = hw.reads, activation_guards = hw.guards;
    struct intel_peer_dma_control copy = owner;
    assert(!intel_peer_dma_restore(&copy, 16000));
    hw.stopped = false;
    assert(intel_peer_dma_active(&owner, 16000) && owner.writes == 6);
    hw.stopped = true;
    const unsigned before_restore_reads = hw.reads, before_restore_guards = hw.guards;
    assert(intel_peer_dma_restore(&owner, 16000) && owner.state == INTEL_PEER_DMA_RESTORED);
    const unsigned restore_reads = hw.reads - before_restore_reads;
    const unsigned restore_guards = hw.guards - before_restore_guards;
    assert(hw.words[0x1c / 4] == BASE_STATUS && hw.words[0x20 / 4] == original_root);
    assert(!enable(&hw, 16000));
    check_trace(&hw);

    reset(&hw, &owner);
    hw.stopped = false;
    const struct intel_peer_dma_control_io identity_io = {&hw, check, read, write, now};
    assert(!enable(&hw, 16000) && !owner.writes);
    reset(&hw, &owner);
    hw.stopped = false;
    assert(intel_peer_dma_enable_identity(&owner, identity_io, original_root, new_root, 16000));
    assert(owner.identity && !owner.quiescent && intel_peer_dma_active(&owner, 16000));
    assert(intel_peer_dma_restore(&owner, 16000) && !owner.quiescent && owner.writes == 13);
    check_trace(&hw);

    for (unsigned i = 1; i <= 13; ++i) {
        reset(&hw, &owner);
        hw.fail_write = i;
        const bool enabled = enable(&hw, 16000);
        assert(enabled == (i > 6));
        if (enabled) assert(!intel_peer_dma_restore(&owner, 16000));
        assert(owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == i);
        assert(!intel_peer_dma_active(&owner, 16000) && !intel_peer_dma_restore(&owner, 16000));
    }

    for (unsigned i = 1; i <= activation_reads; ++i) {
        reset(&hw, &owner);
        hw.fail_read = i;
        assert(!enable(&hw, 16000));
        assert(owner.state == (hw.writes ? INTEL_PEER_DMA_RETAINED : INTEL_PEER_DMA_REFUSED));
    }
    for (unsigned i = 1; i <= activation_guards; ++i) {
        reset(&hw, &owner);
        hw.fail_guard = i;
        assert(!enable(&hw, 16000));
        assert(owner.state == (hw.writes ? INTEL_PEER_DMA_RETAINED : INTEL_PEER_DMA_REFUSED));
    }
    for (unsigned i = 1; i <= restore_reads; ++i) {
        reset(&hw, &owner);
        assert(enable(&hw, 16000));
        hw.fail_read = hw.reads + i;
        assert(!intel_peer_dma_restore(&owner, 16000) && owner.state == INTEL_PEER_DMA_RETAINED);
    }
    for (unsigned i = 1; i <= restore_guards; ++i) {
        reset(&hw, &owner);
        assert(enable(&hw, 16000));
        hw.fail_guard = hw.guards + i;
        assert(!intel_peer_dma_restore(&owner, 16000) && owner.state == INTEL_PEER_DMA_RETAINED);
    }
    for (unsigned i = 3; i <= 6; ++i) {
        reset(&hw, &owner);
        hw.stuck_write = i;
        assert(!enable(&hw, 16000) && owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == i);
        assert(hw.reads < 600);
    }

    for (unsigned i = 4; i <= 5; ++i) {
        reset(&hw, &owner);
        hw.wrong_granularity = i;
        assert(!enable(&hw, 16000) && owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == i);
    }
    const unsigned admission_offsets[] = {0, 8, 12, 16, 20, 0x1c, 0x20, 0x24, 0x2c, 0x34, 0x64, 0x10c};
    for (unsigned i = 0; i < sizeof admission_offsets / sizeof admission_offsets[0]; ++i) {
        reset(&hw, &owner);
        hw.words[admission_offsets[i] / 4] ^= te;
        assert(!enable(&hw, 16000) && owner.state == INTEL_PEER_DMA_REFUSED && !hw.writes);
    }

    reset(&hw, &owner);
    assert(!enable(&hw, 110) && owner.state == INTEL_PEER_DMA_REFUSED && !hw.writes);
    reset(&hw, &owner);
    hw.freeze = true;
    assert(!enable(&hw, 16000) && owner.state == INTEL_PEER_DMA_REFUSED && !hw.writes);
    reset(&hw, &owner);
    assert(enable(&hw, 16000));
    hw.stopped = false;
    assert(!intel_peer_dma_restore(&owner, 16000) && owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == 6);
    reset(&hw, &owner);
    assert(enable(&hw, 16000));
    hw.words[0x24 / 4] ^= 1;
    assert(!intel_peer_dma_active(&owner, 16000) && owner.state == INTEL_PEER_DMA_RETAINED && hw.writes == 6);
    test_boot_handoff();
    test_live_pointer_changes();
    test_relocation();
    puts("intel-peer-dma-control: PASS exact policy, ordered activation/restore, transport and stale-state refusals");
}
