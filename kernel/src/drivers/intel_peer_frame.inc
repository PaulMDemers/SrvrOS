/* CPU-only frame. Never map it through a GPU PTE. Even a successful
 * test leaves the full allocation reserved until the guest resets. */
_Static_assert(BDW_PRIVATE_PAGES == BDW_EDP_BACKING_PAGES, "Air scanout extent");
static uint32_t peer_frame_stage[BDW_PRIVATE_PIXELS];

/* Keep closing observations separate from the first sweep's timestamp. */
static bool peer_shadow_held(void *context)
{
    const struct edp_live_census *live = &peer_graphics.live;
    uint64_t at = now(NULL);
    return at >= peer_route.walk.end && at >= peer_trial.verify_begin &&
        at < peer_trial.scanout_limit && peer_trial.switch_step == 3 &&
        live->guard_stage == 1 && live->cpu_guard.epoch == peer_graphics.guard_epoch &&
        peer_graphics.guard_epoch && peer_graphics_root_held() &&
        edp_live_census_owner(context, peer_trial.scanout.command) &&
        peer_frames_tagged(peer_trial.identity_private, BDW_PRIVATE_PAGES, PMM_FRAME_DMA);
}

static bool peer_frame_held(void *context)
{
    return peer_trial.private_frame && peer_trial.scanout.complete &&
        peer_trial.switch_step == 3 && peer_trial.identity_active_root == peer_trial.identity_arena &&
        peer_trial.fresh_matches == BDW_PRIVATE_PAGES && peer_scanout_held(context) &&
        (!peer_trial.shadow || peer_shadow_held(context)) &&
        peer_frames_tagged(peer_trial.identity_private, BDW_PRIVATE_PAGES, PMM_FRAME_DMA);
}

static bool peer_flush_lines(void *address, uint32_t bytes)
{
    __asm__ volatile("mfence" ::: "memory");
    for (unsigned i = 0; i < bytes; i += 64)
        __asm__ volatile("clflush (%0)" :: "r"((uint8_t *)address + i) : "memory");
    __asm__ volatile("mfence" ::: "memory");
    return true;
}

static bool peer_frame_flush_range(void *address, uint32_t bytes)
{
    uintptr_t base = (uintptr_t)pmm_phys_to_virt(peer_trial.identity_private);
    if (!bytes || bytes > 65536 || bytes % 4096 ||
        (uintptr_t)address != base + peer_trial.frame.flushed * 4096ull ||
        bytes / 4096 + peer_trial.frame.flushed > BDW_PRIVATE_PAGES) return false;
    return peer_flush_lines(address,bytes);
}

static bool peer_frame_flush(void *context, void *address, uint32_t bytes)
{
    return peer_frame_flush_range(address,bytes) && peer_frame_held(context);
}

static bool peer_frame_boundary(struct edp_adapter *a, const struct vmm_alias_span *span)
{
    struct x86_cache_snapshot cache;
    struct vmm_alias_inventory inventory;
    return peer_frame_held(a) && peer_identity_memory() && peer_scanout_front(a) &&
        edp_fences_preserved(a) && intel_cache_probe_context(&cache) &&
        peer_identity_alias(&cache, span) &&
        vmm_diagnostic_unique_kernel_aliases(a->backing.common.cr3, span, 1, 39,
            peer_trial.ram.ranges, peer_trial.ram.count, &inventory, NULL) &&
        peer_frame_held(a);
}

static bool peer_frame_run(struct edp_adapter *a)
{
    void *image = pmm_phys_to_virt(peer_trial.identity_private);
    const struct vmm_alias_span span = {(uint64_t)image, peer_trial.identity_private, BDW_PRIVATE_PAGES};
    if (!peer_frame_boundary(a, &span)) return false;
    peer_trial.frame_begin = peer_trial.scanout.end;
    if (!intel_bdw_private_frame(&peer_trial.frame, peer_frame_stage, image,
            BDW_PRIVATE_PAGES * 4096ull, a, peer_frame_held, peer_frame_flush) ||
        !peer_frame_boundary(a, &span)) return false;
    peer_trial.frame_end = peer_trial.scanout.end;
    peer_trial.frame_verified = peer_trial.frame_end > peer_trial.frame_begin;
    return peer_trial.frame_verified;
}

static bool peer_shadow_tree(struct edp_adapter *a, unsigned phase)
{
    _Static_assert(PEER_IDENTITY_ARENA_PAGES == 16, "Air mailbox arena");
    const uint64_t arena = peer_trial.identity_arena;
    if (peer_trial.tree_checks != phase || !peer_shadow_held(a) || !peer_identity_memory() ||
        !intel_peer_dma_check_air_mailbox(pmm_phys_to_virt(arena), arena,
            peer_trial.identity_used, peer_trial.identity_private) || !peer_shadow_held(a))
        return false;
    ++peer_trial.tree_checks;
    return true;
}

static bool peer_shadow_verify(struct edp_adapter *a)
{
    const uint64_t image = peer_trial.identity_private;
    const struct vmm_alias_span span = {(uint64_t)pmm_phys_to_virt(image), image, BDW_PRIVATE_PAGES};
    struct x86_cache_snapshot cache;
    struct vmm_alias_inventory inventory;
    if (!peer_trial.frame_verified || !peer_route.walk.complete || !peer_shadow_tree(a, 2) ||
        !intel_cache_probe_context(&cache) || !peer_identity_alias(&cache, &span) ||
        !vmm_diagnostic_unique_kernel_aliases(a->backing.common.cr3, &span, 1, 39,
            peer_trial.ram.ranges, peer_trial.ram.count, &inventory, NULL) ||
        !peer_shadow_held(a)) return false;
    peer_trial.verify_begin = now(NULL);
    if (!intel_bdw_private_verify(&peer_trial.recheck, pmm_phys_to_virt(image),
            BDW_PRIVATE_PAGES * 4096ull, a, peer_shadow_held) ||
        peer_trial.recheck.digest != peer_trial.frame.digest || !peer_shadow_tree(a, 3)) return false;
    peer_trial.verify_end = now(NULL);
    return peer_trial.verify_begin >= peer_route.walk.end && peer_trial.verify_end > peer_trial.verify_begin &&
        peer_trial.verify_end < peer_trial.scanout_limit;
}
