/* Air7,2 storage-only suspend. Return false only before SLP_EN. After
 * firmware wake, either complete the handoff or reset with IRQs masked.
 * A successful wake never enters the awake rollback or reset paths. */
enum { AIR_PM1 = 0x1804, AIR_S3_TYPE = 1 | (5 << 10), AIR_S3_REQUEST = AIR_S3_TYPE | (1 << 13) };

static bool air_entry_resources(const uint8_t *fadt, unsigned size) {
    /* The pinned FADT supplies the PM timer and byte-wide reset GAS. */
    return fadt && size == 244 && load_le(fadt+64,4) == 0x1804 &&
        load_le(fadt+76,4) == 0x1808 && (load_le(fadt+112,4) & (1u << 10)) &&
        load_le(fadt+116,4) == 0x01000801 && load_le(fadt+120,8) == 0xcf9 && fadt[128] == 6;
}

static unsigned air_wake_code(bool context, bool withdrawn, uint16_t status, uint8_t lid) {
    if (!context) return 0;
    if (!withdrawn || status == UINT16_MAX || lid == UINT8_MAX || !(status & 0x8000)) return 1;
    return (status & 0x100) && !(lid & 1) ? 3 : 2;
}

static _Noreturn void air_full_reset(void) {
    /* On this PCH a warm reset (FADT value 6) did not return to Ubuntu
     * after S3. Select SYS_RST then assert FULL_RST and RST_CPU together.
     * A warm reset first could strand us before this edge. */
    outb(0xcf9, 2);
    (void)timer_delay_us(50);
    outb(0xcf9, 0x0e);
    (void)timer_delay_us(100000);
    air_cpu_reset();
}

/* The assembly waits for a delayed SLP_EN before returning in place.
 * Never remove the vector, retry entry or touch a device in that case. */
static bool air_sleep_entry(struct air72_interval *interval, struct wake_page *w, struct s3_vector *v) {
    if (!interval->entry || !interval->execute || !interval->live || !air_trace.planned ||
        air_trace.failed || air_trace.stage != 5 || !v->published || v->low != w->low ||
        w->low != interval->low || w->low < S3_WAKE_FLOOR || !vmm_kernel_root_current(w->kernel) ||
        !air72_routes_intact(interval) || !air72_interval_ready(interval) ||
        !image_matches(pmm_phys_to_virt(w->low)) || !s3_vector_matches(v)) return false;

    if (!air_cache_save()) return false;
    struct suspended_cpu cpu={0};
    suspend_cpu(&cpu);
    const uint64_t pat = s3_read_pat();
    s3_resume_wake_cr3 = 0;
    s3_resume_pm1_status = UINT16_MAX;
    s3_resume_lid_status = UINT8_MAX;
    if (inw(AIR_PM1) != 1 || !air72_sources_ready(interval->sources)) return false;
    interval->entry = false;
    outw(AIR_PM1, AIR_S3_TYPE);
    /* Some chipsets mask SLP_TYP on read. Do not acknowledge any
     * newly arrived event or submit SLP_EN under a changed vector. */
    uint16_t control = inw(AIR_PM1);
    if ((control != AIR_S3_TYPE && control != 1) || !s3_vector_matches(v) ||
        inw(0x1802) != 0x100 || inb(0x189e) != 1 || s3_read_status(S3_STATUS_AIR72) != 1) {
        if (inw(AIR_PM1) == AIR_S3_TYPE) outw(AIR_PM1, 1);
        return false;
    }
    /* The shared entry saves the live CPU context and executes WBINVD
     * before the single combined SLP_TYP and SLP_EN write. No RTC tag. */
    if (!s3_fixture_enter(AIR_PM1, AIR_S3_REQUEST, true, 0, S3_STATUS_AIR72))
        air_entry_halt();
    bool context = s3_resume_wake_cr3 == w->root && vmm_kernel_root_current(w->kernel) &&
        s3_read_pat() == pat;
    bool withdrawn = s3_vector_withdraw(v);
    bool clock = context && withdrawn && timer_reference_reanchor();
    unsigned provenance = air_wake_code(context, withdrawn, s3_resume_pm1_status, s3_resume_lid_status);
    /* Only the PCI handoff may
     * recover xHCI register access, with DMA and interrupts off. */
    if (context && !v->published && timer_delay_us(1000)) {
        unsigned signal=AIR_WAKE_INCOMPLETE;
        if (provenance==3 && s3_vector_matches(v) && air_retire_context(w)) {
            enum air72_cleanup cleanup=air72_wake_restore(interval->sources);
            if (cleanup==AIR72_CLEAN) {
                signal=air_wake_pci(&interval->routes);
                if (signal>=AIR_ROOT_SAME && signal<=AIR_BOTH_RESTORED) {
                    enum s3_probe_result result=S3_PROBE_GUARD;
                    if (clock && interval->timer.parked && interval->timer.stopped && interval->timer.changed)
                        result=s3_interrupts_probe(&interval->timer.saved);
                    signal=22;
                    if (result==S3_PROBE_OK && air_cache_restore()) {
                        /* The isolated probe is sufficient for a parked
                         * receipt, never for releasing the scheduler. */
                        bool ready=air_prepare_dispatch(interval,&cpu);
                        signal=air_command_probe(&interval->routes);
                        if (!signal) {
                            if (ready && air_resume_dispatch(interval)) return true;
                            signal=ready ? 44 : 22;
                        }
                    }
                } else if (signal>=21) signal=21;
            }
        }
        (void)smc_air72_signal_finish(signal);
    }
    air_full_reset();
}
