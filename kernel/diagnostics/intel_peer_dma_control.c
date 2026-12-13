#include <srvros/intel_peer_dma_control.h>
#include <srvros/intel_dma_observe.h>

#define VER 0x00u
#define CAP 0x08u
#define ECAP 0x10u
#define GCMD 0x18u
#define GSTS 0x1cu
#define RTADDR 0x20u
#define CCMD_HIGH 0x2cu
#define FSTS 0x34u
#define PMEN 0x64u
#define IRTA 0xb8u
#define IOTLB_HIGH 0x10cu

#define AIR_CAP 0x00d2008c20660462ull
#define AIR_ECAP 0x00f010daull
#define TE (1u << 31)
#define SRTP (1u << 30)
#define IRE (1u << 25)
#define AIR_DISABLED_STATUS 0x41000000u
#define AIR_FIRMWARE_STATUS 0xc3000000u
#define PENDING (1u << 31)
#define CCMD_INVALIDATE 0xa0000000u
#define CCMD_GLOBAL 0x08000000u
#define CCMD_GRANULARITY 0x18000000u
#define IOTLB_DRAIN 0x90030000u
#define IOTLB_GLOBAL 0x02000000u
#define IOTLB_GRANULARITY 0x06000000u
#define POLLS 256u

static bool guard(struct intel_peer_dma_control *owner)
{
    if (!owner->io.guard(owner->io.ctx, owner, owner->quiescent)) return false;
    const uint64_t now = owner->io.now(owner->io.ctx);
    if (!now || now < owner->last || now > owner->deadline) return false;
    if (!owner->first) owner->first = now;
    owner->last = now;
    return true;
}

static bool read_word(struct intel_peer_dma_control *owner, uint32_t offset, uint32_t *value)
{
    *value = UINT32_MAX;
    return guard(owner) && owner->io.read(owner->io.ctx, offset, value) && *value != UINT32_MAX;
}

static bool word_is(struct intel_peer_dma_control *owner, uint32_t offset, uint32_t expected)
{
    uint32_t value;
    return read_word(owner, offset, &value) && value == expected;
}

static bool pair_is(struct intel_peer_dma_control *owner, uint32_t offset, uint64_t expected)
{
    const uint32_t high = expected >> 32;
    return word_is(owner, offset + 4, high) && word_is(owner, offset, (uint32_t)expected) &&
        word_is(owner, offset + 4, high);
}

static bool write_word(struct intel_peer_dma_control *owner, uint32_t offset, uint32_t value)
{
    if (!guard(owner) || owner->last <= owner->first) return false;
    ++owner->writes;
    return owner->io.write(owner->io.ctx, offset, value);
}

static bool wait_status(struct intel_peer_dma_control *owner, uint32_t expected, uint32_t moving_bit)
{
    for (unsigned poll = 0; poll < POLLS; ++poll) {
        uint32_t status;
        if (!read_word(owner, GSTS, &status) || ((status ^ expected) & ~moving_bit)) return false;
        if (status == expected) return true;
    }
    return false;
}

static bool invalidate(struct intel_peer_dma_control *owner, uint32_t offset, uint32_t request,
                       uint32_t granularity, uint32_t global, uint32_t status)
{
    uint32_t value;
    if (!word_is(owner, GSTS, status) || !read_word(owner, offset, &value) || (value & PENDING) ||
        !write_word(owner, offset, request)) return false;

    for (unsigned poll = 0; poll < POLLS; ++poll) {
        if (!word_is(owner, GSTS, status) || !read_word(owner, offset, &value) ||
            ((value ^ request) & ~(PENDING | granularity))) return false;
        if (!(value & PENDING)) return (value & granularity) == global;
    }
    return false;
}

static bool drain(struct intel_peer_dma_control *owner, uint32_t status)
{
    return invalidate(owner, IOTLB_HIGH, IOTLB_DRAIN, IOTLB_GRANULARITY, IOTLB_GLOBAL, status);
}

static bool idle(struct intel_peer_dma_control *owner)
{
    uint32_t context, tlb;
    return read_word(owner, CCMD_HIGH, &context) && !(context & PENDING) &&
        read_word(owner, IOTLB_HIGH, &tlb) && !(tlb & PENDING);
}

static bool pointers_are(struct intel_peer_dma_control *owner, uint64_t root)
{
    return pair_is(owner, RTADDR, root) &&
        (!(owner->boot_handoff || owner->equivalent) || pair_is(owner, IRTA, owner->original_irta));
}

static bool root_policy(struct intel_peer_dma_control *owner, uint64_t root, uint32_t status)
{
    /* Unchanged translation status alone cannot confirm the same root or
     * interrupt table across the invalidation-state reads. */
    return word_is(owner, GSTS, status) && pointers_are(owner, root) &&
        word_is(owner, PMEN, 0) && idle(owner) && pointers_are(owner, root) &&
        word_is(owner, GSTS, status);
}

static bool install_root(struct intel_peer_dma_control *owner, uint64_t root, uint32_t status)
{
    /* Only persistent enable bits are copied from GSTS into GCMD. RTPS
     * and IRTPS are acknowledgements, not persistent command bits. */
    const uint32_t command = SRTP | (status & (TE | IRE));
    owner->stage = INTEL_PEER_DMA_ROOT;
    if (!word_is(owner, GSTS, status) || !write_word(owner, RTADDR, (uint32_t)root) ||
        !write_word(owner, RTADDR + 4, root >> 32) || !pair_is(owner, RTADDR, root) ||
        (owner->equivalent && !pair_is(owner, IRTA, owner->original_irta)) ||
        !write_word(owner, GCMD, command) || !wait_status(owner, status, SRTP) ||
        (owner->equivalent && !pointers_are(owner, root))) return false;

    /* The ordered GSTS read follows SRTP, which clears the old RTPS latch on
     * acceptance. CAP/ECAP on this unit require both global invalidations. */
    owner->stage = INTEL_PEER_DMA_CONTEXT;
    if (!invalidate(owner, CCMD_HIGH, CCMD_INVALIDATE, CCMD_GRANULARITY,
                    CCMD_GLOBAL, status) || (owner->equivalent && !pointers_are(owner, root))) return false;
    owner->stage = INTEL_PEER_DMA_IOTLB;
    return drain(owner, status);
}

static bool root_address(uint64_t root)
{
    return root && root < (1ull << 39) && !(root & 0xfff);
}

static bool finish(struct intel_peer_dma_control *owner, enum intel_peer_dma_state state)
{
    if (guard(owner) && owner->last > owner->first) {
        owner->state = state;
        return true;
    }
    return false;
}

static bool disabled_context(struct intel_peer_dma_control *o)
{
    return word_is(o, VER, 0x10) && pair_is(o, CAP, AIR_CAP) && pair_is(o, ECAP, AIR_ECAP) &&
        pair_is(o, IRTA, o->original_irta) && root_policy(o, o->original_root, AIR_DISABLED_STATUS) &&
        pair_is(o, IRTA, o->original_irta) && word_is(o, FSTS, 0);
}

bool intel_peer_dma_drain_disabled(struct intel_peer_dma_control *o, struct intel_peer_dma_control_io io,
                                   uint64_t deadline)
{
    if (!o || o->self || o->state != INTEL_PEER_DMA_EMPTY || !deadline ||
        !io.guard || !io.read || !io.write || !io.now) return false;
    *o = (struct intel_peer_dma_control){.self=o, .io=io, .deadline=deadline,
        .state=INTEL_PEER_DMA_TRANSITION, .stage=INTEL_PEER_DMA_ADMIT};
    uint32_t root, irta;
    if (!word_is(o, GSTS, AIR_DISABLED_STATUS) || !read_word(o, RTADDR, &root) ||
        !read_word(o, IRTA, &irta) || !intel_dma_ordinary_low_page(root) ||
        (irta & 4095) != 7 || !intel_dma_ordinary_low_page(irta & ~4095u) ||
        root == (irta & ~4095u)) goto fail;
    o->original_root = root;
    o->original_irta = irta;
    if (!disabled_context(o)) goto fail;
    o->stage = INTEL_PEER_DMA_DRAIN;
    if (drain(o, AIR_DISABLED_STATUS) && o->writes == 1 && disabled_context(o) &&
        word_is(o, IOTLB_HIGH, 0x12030000u) && word_is(o, GSTS, AIR_DISABLED_STATUS) &&
        finish(o, INTEL_PEER_DMA_MEMORY_DRAINED)) return true;
fail:
    o->state = o->writes ? INTEL_PEER_DMA_RETAINED : INTEL_PEER_DMA_REFUSED;
    return false;
}

static bool enable(struct intel_peer_dma_control *owner, struct intel_peer_dma_control_io io,
                   uint64_t original_root, uint64_t new_root, uint64_t deadline, bool identity)
{
    if (!owner || owner->state != INTEL_PEER_DMA_EMPTY || owner->self || !io.guard || !io.read ||
        !io.write || !io.now || !root_address(original_root) || !root_address(new_root) ||
        original_root == new_root || !deadline) return false;

    *owner = (struct intel_peer_dma_control){.self = owner, .io = io, .original_root = original_root,
        .root = new_root, .deadline = deadline, .state = INTEL_PEER_DMA_TRANSITION,
        .stage = INTEL_PEER_DMA_ADMIT, .quiescent = !identity, .identity = identity};
    if (word_is(owner, VER, 0x10) && pair_is(owner, CAP, AIR_CAP) && pair_is(owner, ECAP, AIR_ECAP) &&
        root_policy(owner, original_root, AIR_DISABLED_STATUS) && word_is(owner, FSTS, 0) &&
        install_root(owner, new_root, AIR_DISABLED_STATUS)) {
        owner->stage = INTEL_PEER_DMA_ENABLE;
        /* The fresh disabled-to-enabled TES acknowledgement includes the
         * specified drain of earlier AT=00 requests already in this unit. */
        if (root_policy(owner, new_root, AIR_DISABLED_STATUS) && word_is(owner, FSTS, 0) &&
            write_word(owner, GCMD, TE) && wait_status(owner, AIR_DISABLED_STATUS | TE, TE)) {
            owner->stage = INTEL_PEER_DMA_VERIFY;
            if (root_policy(owner, new_root, AIR_DISABLED_STATUS | TE) && word_is(owner, FSTS, 0) &&
                finish(owner, INTEL_PEER_DMA_ACTIVE)) return true;
        }
    }
    owner->state = owner->writes ? INTEL_PEER_DMA_RETAINED : INTEL_PEER_DMA_REFUSED;
    return false;
}

bool intel_peer_dma_enable(struct intel_peer_dma_control *owner, struct intel_peer_dma_control_io io,
                           uint64_t original_root, uint64_t new_root, uint64_t deadline)
{
    return enable(owner, io, original_root, new_root, deadline, false);
}

bool intel_peer_dma_enable_identity(struct intel_peer_dma_control *owner, struct intel_peer_dma_control_io io,
                                    uint64_t original_root, uint64_t new_root, uint64_t deadline)
{
    return enable(owner, io, original_root, new_root, deadline, true);
}

bool intel_peer_dma_adopt_identity(struct intel_peer_dma_control *owner, struct intel_peer_dma_control_io io,
                                   uint64_t original_root, uint64_t original_irta, uint64_t live_root,
                                   uint64_t deadline)
{
    if (!owner || owner->state != INTEL_PEER_DMA_EMPTY || owner->self || !io.guard || !io.read ||
        !io.write || !io.now || !root_address(original_root) || !root_address(live_root) ||
        original_root == live_root || !deadline) return false;

    *owner = (struct intel_peer_dma_control){.self = owner, .io = io, .original_root = original_root,
        .root = live_root, .original_irta = original_irta, .deadline = deadline,
        .state = INTEL_PEER_DMA_TRANSITION, .stage = INTEL_PEER_DMA_ADMIT,
        .identity = true, .boot_handoff = true};
    if (word_is(owner, VER, 0x10) && pair_is(owner, CAP, AIR_CAP) && pair_is(owner, ECAP, AIR_ECAP) &&
        word_is(owner, FSTS, 0) && root_policy(owner, live_root, AIR_DISABLED_STATUS | TE) &&
        finish(owner, INTEL_PEER_DMA_ACTIVE)) return true;
    owner->state = INTEL_PEER_DMA_RETAINED;
    return false;
}

bool intel_peer_dma_relocate(struct intel_peer_dma_control *owner, struct intel_peer_dma_control_io io,
                             uint64_t original_root, uint64_t original_irta, uint64_t clone_root,
                             uint64_t deadline)
{
    const uint64_t irta_page = original_irta & ~UINT64_C(4095);
    if (!owner || owner->state != INTEL_PEER_DMA_EMPTY || owner->self || !io.guard || !io.read ||
        !io.write || !io.now || !root_address(original_root) || !root_address(clone_root) ||
        !root_address(irta_page) || (original_irta & 4095) != 7 || original_root == clone_root ||
        irta_page == original_root || irta_page == clone_root || !deadline) return false;

    *owner = (struct intel_peer_dma_control){.self = owner, .io = io, .original_root = original_root,
        .root = clone_root, .original_irta = original_irta, .deadline = deadline,
        .state = INTEL_PEER_DMA_TRANSITION, .stage = INTEL_PEER_DMA_ADMIT, .equivalent = true};
    if (word_is(owner, VER, 0x10) && pair_is(owner, CAP, AIR_CAP) && pair_is(owner, ECAP, AIR_ECAP) &&
        root_policy(owner, original_root, AIR_FIRMWARE_STATUS) && word_is(owner, FSTS, 0) &&
        install_root(owner, clone_root, AIR_FIRMWARE_STATUS)) {
        owner->stage = INTEL_PEER_DMA_VERIFY;
        if (root_policy(owner, clone_root, AIR_FIRMWARE_STATUS) && word_is(owner, FSTS, 0) &&
            finish(owner, INTEL_PEER_DMA_ACTIVE)) return true;
    }
    owner->state = owner->writes ? INTEL_PEER_DMA_RETAINED : INTEL_PEER_DMA_REFUSED;
    return false;
}

static bool active_transition(struct intel_peer_dma_control *owner, uint64_t deadline, bool quiescent)
{
    if (!owner || owner->self != owner || owner->state != INTEL_PEER_DMA_ACTIVE || !deadline) return false;
    owner->state = INTEL_PEER_DMA_TRANSITION;
    owner->stage = INTEL_PEER_DMA_VERIFY;
    owner->quiescent = quiescent && !owner->identity && !owner->equivalent;
    owner->deadline = deadline;
    owner->first = 0;
    const uint32_t status = owner->equivalent ? AIR_FIRMWARE_STATUS : AIR_DISABLED_STATUS | TE;
    if (root_policy(owner, owner->root, status)) return true;
    owner->state = INTEL_PEER_DMA_RETAINED;
    return false;
}

bool intel_peer_dma_active(struct intel_peer_dma_control *owner, uint64_t deadline)
{
    if (!active_transition(owner, deadline, false)) return false;
    if (finish(owner, INTEL_PEER_DMA_ACTIVE)) return true;
    owner->state = INTEL_PEER_DMA_RETAINED;
    return false;
}

static bool drain_identity(struct intel_peer_dma_control *owner, uint64_t irta, unsigned prior)
{
    if (!owner || !owner->identity || owner->equivalent || owner->boot_handoff ||
        owner->writes != prior || !active_transition(owner, owner->deadline, false)) return false;
    const uint32_t status = AIR_DISABLED_STATUS | TE;
    owner->stage = INTEL_PEER_DMA_DRAIN;
    if (pair_is(owner, IRTA, irta) && word_is(owner, FSTS, 0) &&
        drain(owner, status) && owner->writes == prior + 1 &&
        root_policy(owner, owner->root, status) && pair_is(owner, IRTA, irta) &&
        word_is(owner, FSTS, 0) && word_is(owner, IOTLB_HIGH, 0x12030000u) &&
        finish(owner, INTEL_PEER_DMA_ACTIVE)) return true;
    owner->state = INTEL_PEER_DMA_RETAINED;
    return false;
}

bool intel_peer_dma_drain_memory(struct intel_peer_dma_control *owner, uint64_t irta)
{
    if (!drain_identity(owner, irta, 6)) return false;
    owner->drained_root = owner->root;
    owner->drained_irta = irta;
    return true;
}

bool intel_peer_dma_drain_commands(struct intel_peer_dma_control *owner, uint64_t irta)
{
    return owner && owner->root && owner->root == owner->drained_root &&
        irta == owner->drained_irta && drain_identity(owner, irta, 7);
}

bool intel_peer_dma_drain_render(struct intel_peer_dma_control *owner, uint64_t irta)
{
    return owner && owner->root && owner->root == owner->drained_root &&
        irta == owner->drained_irta && drain_identity(owner, irta, 8);
}

bool intel_peer_dma_restore(struct intel_peer_dma_control *owner, uint64_t deadline)
{
    if (!active_transition(owner, deadline, true)) return false;
    if (owner->equivalent) {
        if (install_root(owner, owner->original_root, AIR_FIRMWARE_STATUS)) {
            owner->stage = INTEL_PEER_DMA_VERIFY;
            if (root_policy(owner, owner->original_root, AIR_FIRMWARE_STATUS) &&
                finish(owner, INTEL_PEER_DMA_RESTORED)) return true;
        }
        owner->state = INTEL_PEER_DMA_RETAINED;
        return false;
    }
    owner->stage = INTEL_PEER_DMA_DRAIN;
    if (drain(owner, AIR_DISABLED_STATUS | TE)) {
        owner->stage = INTEL_PEER_DMA_DISABLE;
        if (root_policy(owner, owner->root, AIR_DISABLED_STATUS | TE) &&
            write_word(owner, GCMD, 0) && wait_status(owner, AIR_DISABLED_STATUS, TE) &&
            install_root(owner, owner->original_root, AIR_DISABLED_STATUS)) {
            owner->stage = INTEL_PEER_DMA_VERIFY;
            if (root_policy(owner, owner->original_root, AIR_DISABLED_STATUS) &&
                finish(owner, INTEL_PEER_DMA_RESTORED)) return true;
        }
    }
    owner->state = INTEL_PEER_DMA_RETAINED;
    return false;
}
