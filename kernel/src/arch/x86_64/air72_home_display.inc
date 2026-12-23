/* The attended Air image admits a single Home session. Capture its
 * existing staging allocation once while user dispatch is frozen.
 * Checking this lease must never invoke a console handback. */
static uint64_t air_display_pid;
static const void *air_display_pixels;

bool s3_air72_hold_display(uint64_t pid) {
    if (!pid || !scheduler_home_held() || !gui_server_is_owner(pid) ||
        !console_framebuffer_muted_by(pid) || !display_present_active()) return false;
    const struct limine_framebuffer *stage=display_present_owned_staging(pid);
    if (!stage || !stage->address) return false;
    if (!air_display_pid) {
        air_display_pid=pid;
        air_display_pixels=stage->address;
    }
    return pid==air_display_pid && stage->address==air_display_pixels;
}
