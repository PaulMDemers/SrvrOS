/* Only the terminal Air7,1 observer, on the BSP after AP and timer retirement.
 * No console_sync (may yield), display lease acquisition or background work.
 * Keep bulk inventories RAM-only so they cannot scroll away the checkpoints. */
static bool audio_panel_ready;

static bool audio_panel_allowed(void) {
    return early_returned && intel_observation_clean() && display_access_allowed() &&
           display_present_handoff_idle() && !intel_gt_wake_retained() &&
           !intel_display_hda_owner_retained();
}

bool air71_audio_step(const char *line) {
    if(!audio_panel_ready || !audio_panel_allowed())return false;
    struct console_stats before,after;
    console_get_stats(&before);
    console_set_framebuffer_muted(false);
    console_write(line);
    console_flush();
    console_set_framebuffer_muted(true);
    console_get_stats(&after);
    return after.cells_painted>before.cells_painted && audio_panel_allowed();
}

bool air71_audio_begin(void) {
    if(audio_panel_ready || !audio_panel_allowed())return false;
    console_init_scaled(framebuffer_request.response->framebuffers[0],2);
    uint64_t cols=0,rows=0;
    console_get_size(&cols,&rows);
    console_set_framebuffer_muted(true);
    if(cols<64 || rows<16)return false;
    audio_panel_ready=true;
#ifdef SRVROS_AIR71_D3IDLE
    return air71_audio_step("Audio 80  Graphics released, three peers on standby\n");
#else
    return air71_audio_step("Audio 80  Graphics, timers and other processors released\n");
#endif
}

void air71_audio_halt(void) {
    if(audio_panel_ready && audio_panel_allowed())console_set_framebuffer_muted(false);
}
