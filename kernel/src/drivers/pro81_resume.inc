/* Ordinary Sandy Bridge desktop only. The scheduler stays parked with IRQs
 * masked and the kernel CR3 current throughout the register-window handoff.
 * Keep both DMA allocations, the display pin and the owner's staging image. */
static bool power_fault(const char *stage) {
    console_printf("pro81-power: fault=%s bound=%u maps=%u arms=%u latched=%u reg=%x expected=%x observed=%x\n",
        stage, (uint64_t)trial.written, (uint64_t)trial.mapped, (uint64_t)trial.arms,
        (uint64_t)trial.latched, (uint64_t)trial.bad_reg, (uint64_t)trial.expected, (uint64_t)trial.observed);
    return motion_fail();
}

static struct limine_framebuffer *lease_image(uint64_t pid) {
    struct limine_framebuffer *image = display_present_owned_staging(pid);
    if (!image || !image->address || image->width != 1280 || image->height != 800 ||
        image->pitch != 5120 || trial.checkpoint || trial.checkpoint_arg || !held()) return NULL;
    return image;
}

bool pro81_display_suspend(uint64_t pid) {
    if (!motion_available() || motion.sleeping_pid || !motion.active || !motion.front ||
        !lease_image(pid)) return false;
    DESKTOP_PHASE("sleep");
    if (!motion_front_intact() || !retire_surfaces()) return power_fault("retire");
    /* The LVDS driver needs different permissions on some of the same
     * registers. Never leave both views mapped across the transition. */
    if (!unmap_registers()) return power_fault("unmap");
    motion.sleeping_pid = pid;
    console_printf("pro81-power: parked pid=%u frames=%u latched=%u bound=0 wake=0 maps=0\n",
        pid, (uint64_t)motion.frames, (uint64_t)trial.latched);
    return true;
}

/* After a real wake the LVDS driver may retrain FDI, leave the unused
 * second fence disabled and restart the hardware counters. Require two
 * matching samples of the qualified pipe, visible pages and all fences.
 * Never replace the boot GGTT journal with wake-time data. */
static bool restored_panel(void) {
    uint32_t flips = RD(FLIPS), arb = RD(0x45000);
    if (arb == UINT32_MAX) return false;
    samples[0] = (struct sample){0};
    if (capture(&samples[0], NULL)) return false;
    for (unsigned i = 0; i < COUNT(controls); ++i) {
        uint32_t diff = samples[0].mode[i] ^ samples[1].mode[i];
        if (i == M_TX) diff &= ~FDI_TX_SWING;
        if (i != M_VGA && diff) {
            console_printf("pro81-power: changed control=%x old=%x new=%x\n", (uint64_t)controls[i],
                (uint64_t)samples[1].mode[i], (uint64_t)samples[0].mode[i]);
            return false;
        }
    }
    if (!timer_delay_us(20000) || !held()) return false;
    samples[1] = (struct sample){0};
    const char *error = capture(&samples[1], &samples[0]);
    if (error) {
        console_printf("pro81-power: panel=%s\n", error);
        return false;
    }
    trial.flips = flips;
    /* Both private images will be regenerated using the live swizzle. */
    trial.arb = arb;
    return route(0, flips);
}

bool pro81_display_resume(uint64_t pid, bool woke) {
    if (!pid || pid != motion.sleeping_pid || !motion_available() || motion.active ||
        trial.written || trial.awake || trial.mapped) return false;
    DESKTOP_PHASE("resume");
    struct limine_framebuffer *image = lease_image(pid);
    if (!image || !framebuffer(trial.fb, trial.root) || !memory_ok(true) || !map_registers())
        return power_fault("mapping");
    if (woke && !restored_panel()) return power_fault("panel");
    if (!route(0, trial.flips) || !census(false)) return power_fault("journal");
    if (!session_wake()) return power_fault("forcewake");
    struct ring_sample rings[COUNT(ring_bases)];
    if (!sample_rings(rings)) return power_fault("rings");
    if (woke) trial.reset_rings = rings_reset(rings);
    console_printf("pro81-power: bcs_ctl=%x start=%x head=%x tail=%x mode=%x arb=%x flip=%u\n",
        (uint64_t)rings[2].ctl, (uint64_t)rings[2].start, (uint64_t)rings[2].head,
        (uint64_t)rings[2].tail, (uint64_t)RD(BCS_MODE), (uint64_t)trial.arb, (uint64_t)trial.flips);
    if (!engines_idle() || !census(false) || !engines_idle()) return power_fault("engines");
    if (!bind()) return power_fault("bind");

    /* Repaint before releasing the scheduler, even when no client has
     * submitted damage. Leave the second image fully dirty for its turn. */
    motion.active = true;
    motion_damage(0, 0, 1280, 800);
    if (!motion_frame(image->address, image->pitch) || !motion_front_intact() ||
        trial.arms != trial.latched) return power_fault("repaint");
    motion.sleeping_pid = 0;
    if (woke) motion.resumes++;
    console_printf("pro81-power: resumed pid=%u woke=%u cycle=%u frames=%u latched=%u bound=%u live=%x\n",
        pid, (uint64_t)woke, (uint64_t)motion.resumes, (uint64_t)motion.frames,
        (uint64_t)trial.latched, (uint64_t)trial.written, (uint64_t)motion.front);
    return true;
}
