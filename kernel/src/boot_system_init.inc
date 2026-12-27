/* Included by main and its host fixtures. Only dedicated terminal images may
 * defer user init for their exact capture recipes. Ordinary kernel services
 * and all admission checks still apply. */
#ifdef SRVROS_INTEL_EDP_BASELINE
static bool edp_boot_literal(const char **cursor, const char *literal) {
    while (*literal) {
        if (**cursor != *literal++) return false;
        ++*cursor;
    }
    return true;
}

static bool edp_boot_hex(const char **cursor, unsigned digits) {
    for (unsigned i = 0; i < digits; ++i) {
        char ch = **cursor;
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
        ++*cursor;
    }
    return true;
}

static bool edp_boot_prefix(const char **cmdline) {
    return *cmdline && edp_boot_literal(cmdline, "srvros.storage=ram srvros.workspace-volume=") &&
        edp_boot_hex(cmdline, 8) && edp_boot_literal(cmdline, " srvros.desktop-release=") &&
        edp_boot_hex(cmdline, 16) &&
        edp_boot_literal(cmdline, " srvros.capture=intel-display srvros.intel-backing=read-only"
            " srvros.intel-cache=read-only srvros.intel-edp-baseline=on");
}

static bool edp_pci_hold_recipe(const char *cmdline) {
    return edp_boot_prefix(&cmdline) && edp_boot_literal(&cmdline, " srvros.intel-edp-cycle=on"
        " srvros.intel-edp-flr=pci-hold srvros.capture-failure=reboot") && !*cmdline;
}

static bool edp_live_ggtt_recipe(const char *cmdline) {
    return edp_boot_prefix(&cmdline) && edp_boot_literal(&cmdline, " srvros.capture-failure=reboot") && !*cmdline;
}

static bool edp_span_handoff_recipe(const char *cmdline, bool drain) {
#ifndef SRVROS_INTEL_EDP_SPAN_DRAIN
    if (drain) return false;
#endif
    return edp_boot_prefix(&cmdline) && edp_boot_literal(&cmdline,
        drain ? " srvros.intel-edp-handoff=drain srvros.capture-failure=reboot" :
                " srvros.intel-edp-handoff=one srvros.capture-failure=reboot") && !*cmdline;
}
#ifdef SRVROS_INTEL_EDP_ALIAS_FLIP
static bool edp_alias_flip_recipe(const char *cmdline) {
    return edp_boot_prefix(&cmdline) && edp_boot_literal(&cmdline,
        " srvros.intel-edp-handoff=flip srvros.capture-failure=reboot") && !*cmdline;
}
#endif
#ifdef SRVROS_INTEL_PEER_DMA
static bool edp_peer_dma_recipe(const char *cmdline, enum intel_peer_dma_boot_mode mode) {
    const char *suffix = mode == INTEL_PEER_BOOT_PREFLIGHT ?
        " srvros.intel-edp-handoff=peer-preflight srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_IDENTITY ?
        " srvros.intel-edp-handoff=peer-identity srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_SCANOUT ?
        " srvros.intel-edp-handoff=peer-scanout srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_GRAPHICS_DRAIN ?
        " srvros.intel-edp-handoff=peer-gfx-drain srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_RC6 ?
        " srvros.intel-edp-handoff=peer-rc6 srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_DISPLAY_BARS ?
        " srvros.intel-edp-handoff=peer-display-bars srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_BARS_DRAIN ?
        " srvros.intel-edp-handoff=peer-bars-drain srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_IO_DECODE ?
        " srvros.intel-edp-handoff=peer-io-decode srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_RCS ?
        " srvros.intel-edp-handoff=peer-rcs srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_COLOR ?
        " srvros.intel-edp-handoff=peer-color srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_ORDER ?
        " srvros.intel-edp-handoff=peer-order srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_MASK ?
        " srvros.intel-edp-handoff=peer-mask srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_SIGNALS ?
        " srvros.intel-edp-handoff=peer-signals srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_TRACE ?
        " srvros.intel-edp-handoff=peer-trace srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_WATCH ?
        " srvros.intel-edp-handoff=peer-watch srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_OWNER ?
        " srvros.intel-edp-handoff=peer-owner srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_BAR ?
        " srvros.intel-edp-handoff=peer-bar srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_PLAN ?
        " srvros.intel-edp-handoff=peer-plan srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_SHADOW ?
        " srvros.intel-edp-handoff=peer-shadow srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_ROUTE ?
        " srvros.intel-edp-handoff=peer-route srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_RETIRE ?
        " srvros.intel-edp-handoff=peer-retire srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_ISOLATE ?
        " srvros.intel-edp-handoff=peer-isolate srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_SPLIT ?
        " srvros.intel-edp-handoff=peer-split srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_MAILBOX ?
        " srvros.intel-edp-handoff=peer-mailbox srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_PROXY ?
        " srvros.intel-edp-handoff=peer-proxy srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_SURFACE ?
        " srvros.intel-edp-handoff=peer-surface srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_FENCED_DRAIN ?
        " srvros.intel-edp-handoff=peer-fenced-drain srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_FRAME ?
        " srvros.intel-edp-handoff=peer-frame srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_FRESH_RANGE ?
        " srvros.intel-edp-handoff=peer-fresh-range srvros.capture-failure=reboot" :
        mode == INTEL_PEER_BOOT_UPPER_DRAIN ?
        " srvros.intel-edp-handoff=peer-upper-drain srvros.capture-failure=reboot" :
        " srvros.intel-edp-handoff=peer-dma srvros.capture-failure=reboot";
    return edp_boot_prefix(&cmdline) && edp_boot_literal(&cmdline, suffix) && !*cmdline;
}
#endif
#endif

static bool boot_system_init_mode(const char *cmdline, bool timer_running, bool network_probe) {
#if defined(SRVROS_INTEL_EDP_BASELINE)
#ifdef SRVROS_INTEL_PEER_DMA
    if (edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_PREFLIGHT) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_IDENTITY) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SCANOUT) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_GRAPHICS_DRAIN) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_RC6) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_DISPLAY_BARS) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_BARS_DRAIN) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_IO_DECODE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_RCS) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_COLOR) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_ORDER) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_MASK) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SIGNALS) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_TRACE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_WATCH) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_OWNER) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_BAR) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_PLAN) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SHADOW) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_ROUTE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_RETIRE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_ISOLATE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SPLIT) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_MAILBOX) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_PROXY) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SURFACE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_FENCED_DRAIN) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_FRAME) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_FRESH_RANGE) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_UPPER_DRAIN) ||
        edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_HOLD)) {
        console_write("init: deferred=edp-peer-dma-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#endif
#ifdef SRVROS_INTEL_EDP_ALIAS_FLIP
    if (edp_alias_flip_recipe(cmdline)) {
        console_write("init: deferred=edp-alias-flip-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#endif
    if (edp_span_handoff_recipe(cmdline,false) || edp_span_handoff_recipe(cmdline,true)) {
        console_write("init: deferred=edp-span-handoff-preinit; terminal automatic capture, no user services\n");
        return false;
    }
    if (edp_live_ggtt_recipe(cmdline)) {
        console_write("init: deferred=edp-live-ggtt-preinit; terminal automatic capture, no user services\n");
        return false;
    }
    if (edp_pci_hold_recipe(cmdline)) {
        console_write("init: deferred=edp-pci-hold-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_STOLEN_CAPTURE)
    if(intel_stolen_probe_recipe(cmdline)) {
        console_write("init: deferred=stolen-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_GT_BOOTSTRAP_NATIVE)
#ifndef SRVROS_AIR_DESKTOP
    if(intel_gt_boot_gt_bootstrap_recipe(cmdline)) {
        console_write("init: deferred=gt-bootstrap-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#else
    (void)cmdline;
#endif
#elif defined(SRVROS_INTEL_VTD_DRAIN)
    if(intel_gt_boot_vtd_drain_recipe(cmdline)) {
        console_write("init: deferred=vtd-drain-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_SOURCE_AUDIT)
    if(intel_gt_boot_source_audit_recipe(cmdline)) {
        console_write("init: deferred=source-audit-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_SOURCE_ENGINES)
    if(intel_gt_boot_source_engines_recipe(cmdline)) {
        console_write("init: deferred=source-engines-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_SOURCE_REQUESTER)
    if(intel_gt_boot_source_requester_recipe(cmdline)) {
        console_write("init: deferred=source-requester-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_SOURCE_TRANSFER)
    if(intel_gt_boot_startup_transfer_recipe(cmdline)) {
        console_write("init: deferred=startup-transfer-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_STARTUP_BUFFERS)
    if(intel_gt_boot_startup_buffers_recipe(cmdline)) {
        console_write("init: deferred=startup-buffers-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_STARTUP_SOURCE)
    if(intel_gt_boot_startup_source_recipe(cmdline)) {
        console_write("init: deferred=startup-source-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_NONZERO_SOURCE)
    if(intel_gt_boot_nonzero_source_recipe(cmdline)) {
        console_write("init: deferred=nonzero-source-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_NONZERO_RESET)
    if(intel_gt_boot_nonzero_reset_recipe(cmdline)) {
        console_write("init: deferred=nonzero-reset-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_ENTRY_REQUESTER)
    if(intel_gt_boot_entry_requester_recipe(cmdline)) {
        console_write("init: deferred=entry-requester-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_RING_RESET)
    if(intel_gt_boot_ring_reset_recipe(cmdline)) {
        console_write("init: deferred=ring-reset-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_RING_ENTRY)
    if (intel_gt_boot_ring_entry_recipe(cmdline)) {
        console_write("init: deferred=ring-entry-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_RING_TRANSITION)
    if (intel_gt_boot_ring_transition_recipe(cmdline)) {
        console_write("init: deferred=ring-transition-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_HDA_SHUTDOWN)
    if (intel_gt_boot_hda_shutdown_recipe(cmdline)) {
        console_write("init: deferred=hda-bcs-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_GPU_HOLD)
    if (intel_gt_boot_gpu_hold_recipe(cmdline)) {
        console_write("init: deferred=gpu-hold-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_JOINT_ADMIT)
    if (intel_gt_boot_joint_admit_recipe(cmdline)) {
        console_write("init: deferred=joint-admit-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_JOINT)
    if (intel_gt_boot_joint_recipe(cmdline)) {
        console_write("init: deferred=joint-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_REHOLD)
    if (intel_gt_boot_rehold_recipe(cmdline)) {
        console_write("init: deferred=rehold-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_HELD_INTERVAL)
    if (intel_gt_boot_held_interval_recipe(cmdline)) {
        console_write("init: deferred=held-interval-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#elif defined(SRVROS_INTEL_PREPARE_RESET)
    if (intel_gt_boot_held_reset_recipe(cmdline)) {
        console_write("init: deferred=held-reset-preinit; terminal automatic capture, no user services\n");
        return false;
    }
#else
    (void)cmdline;
#endif
    bool init_ready = false;
    /* A pending install may require archive verification and file restores
     * before init can start services. Preserve the normal boot deadline. */
    bool recovering = !network_probe && vfs_lookup("/fat/var/srvpkg/pending") != NULL;
    int64_t init_pid = process_spawn_background_elf_args_quiet("/init", network_probe ? "--network-probe" : "--system");
    if (init_pid >= 0) {
        (void)process_set_reaper((uint64_t)init_pid);
        console_printf("init: started pid=%u\n", (uint64_t)init_pid);
        uint64_t init_start = timer_monotonic_us();
        bool ready = timer_running && process_wait_startup((uint64_t)init_pid, recovering ? 12000 : 300);
        init_ready = ready;
        console_printf("init: readiness=%s elapsed_us=%u\n", ready ? "ready" : (timer_running ? "timeout-or-exit" : "clock-unavailable"),
            timer_monotonic_us() - init_start);
    } else {
        console_write("init: start failed\n");
    }
    return init_ready;
}

static inline bool boot_system_init(const char *cmdline, bool timer_running) {
    return boot_system_init_mode(cmdline,timer_running,false);
}
