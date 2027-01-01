/* Read-only view of the reference Air include-all unit. Never use a
 * firmware translation root as a physical-address DMA contract. The
 * alias and both controller generations live until platform reset. */
static const uint64_t air_unit_va=0xffffc001f3300000ull;
static uint64_t air_unit_root;

static bool air_unit_read(void *ctx,uint32_t offset,uint32_t *value) {
    (void)ctx;
    if ((offset&3) || offset>0x7c) return false;
    *value=*(const volatile uint32_t *)(air_unit_va+offset);
    return true;
}

static bool air_dma_ready(void) {
    const struct intel_dma_io io={.read=air_unit_read};
    if (!air_unit_root || !vmm_kernel_root_current(air_unit_root) ||
        !vmm_kernel_mmio_page_matches(air_unit_root,air_unit_va,INTEL_DMA_AIR_PEER_UNIT,39,false))
        return false;
    return air_dma_untranslated(&io);
}

/* Only the fully resumed owner may consume the new parking generation. */
static uint64_t air_saved_ticket;
static uint64_t air_abort_ticket;
static bool air_online;

uint64_t s3_air72_resume_ticket(void) {
    return air_online ? air_saved_ticket : 0;
}

/* Keep diagnostics away from the suspended display and serial device. */
static bool air_inspect_workspace(struct block_device *parent) {
    if (!scheduler_s3_parked() || !lapic_periodic_timer_paused() || !air_dma_ready()) return false;
    if (air_display_pid) {
        if (!s3_air72_hold_display(air_display_pid)) return false;
    } else {
        /* The standalone storage diagnostic has no presenter. */
        if (scheduler_home_held() || !display_present_handoff_idle()) return false;
        console_set_framebuffer_muted(true);
    }
    console_set_serial_output(false);
    return console_framebuffer_muted() && workspace_log_s3_check(parent) &&
        scheduler_s3_parked() && lapic_periodic_timer_paused() && air_dma_ready();
}

static bool air_record_workspace(struct block_device *parent) {
    if (!scheduler_s3_parked() || !lapic_periodic_timer_paused() || !console_framebuffer_muted() ||
        !air_dma_ready() || (air_display_pid && !s3_air72_hold_display(air_display_pid))) return false;
    /* An awake rollback inspected the same disk and immutable source.
     * Keep its original ticket. Only a firmware return can write wake.log. */
    if (air_abort_ticket)
        return air_online && !air_saved_ticket && workspace_sleep_parked(air_abort_ticket) &&
            block_parent(workspace_parked_device())==parent;
    /* Only a working first-wake transport can publish the pre-fence
     * snapshot. No PCI reads or output in the refusal path. */
    const struct pci_device *mei=pci_device_at(AIR_MEI),*smbus=pci_device_at(AIR_SMBUS);
    if (!mei || !smbus) return false;
    console_printf("air72-withdraw: verified=%x repeated=%x mei=%x smbus=%x\n",
        (uint64_t)air_verified_withdrawals,(uint64_t)air_repeated_withdrawals,
        (uint64_t)mei->bar[0],(uint64_t)smbus->bar[0]);
    if (!air_online && air_first_root.ready) {
        for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
            if (!air_root_target_index(i)) continue;
            const struct air_root_image *image=&air_first_root.image[i];
            console_printf("air72-root-image: index=%u parked=%x live=%x words=",
                (uint64_t)i,(uint64_t)air_first_root.parked[i],(uint64_t)image->command);
            for (unsigned k=0;k<(air_root_bridge(i)?9u:6u);k++)
                console_printf(k?",%x":"%x",(uint64_t)image->word[k]);
            console_write("\n");
        }
    }
    console_printf("air72-pre-reset: power=%x reader=%x stable=%u\n",
        (uint64_t)air_reset_report.power,(uint64_t)air_reset_report.reader,(uint64_t)air_reset_report.stable);
    console_printf("air72-reset: waits_10ms=%u\n",(uint64_t)air_reset_report.waits);
    console_printf("air72-wake: revision=47 pm1=%x lid=%x context=1 vector_retired=1 timer=1 usb=1 workspace=1\n",
        (uint64_t)s3_resume_pm1_status,(uint64_t)s3_resume_lid_status);
    if (air_saved_ticket) return false;
    air_saved_ticket=workspace_log_s3_save(parent);
    return workspace_sleep_parked(air_saved_ticket) && scheduler_s3_parked() &&
        lapic_periodic_timer_paused() && air_dma_ready();
}

static bool air_command_reserve(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    uint64_t root=vmm_kernel_address_space(),pa;
    bool mapped=!air_unit_root && intel_dma_air_peer_resource() && vmm_diagnostic_sole_kernel_root(root) &&
        !vmm_virt_to_phys_in_space(root,air_unit_va,&pa) &&
        vmm_map_page_in_space(root,air_unit_va,INTEL_DMA_AIR_PEER_UNIT,
                               VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE);
    if (mapped) air_unit_root=root;
    bool direct=mapped && air_dma_ready();
    bool fresh=direct && xhci_air72_reserve((struct xhci_sleep_ops){air_inspect_workspace,air_record_workspace});
    if (flags&(1u<<9)) __asm__ volatile ("sti" : : : "memory");
    console_printf("air72-command: direct=%u fresh=%u workspace=1 receipt=1 sleep=0\n",(uint64_t)direct,(uint64_t)fresh);
    return fresh;
}
