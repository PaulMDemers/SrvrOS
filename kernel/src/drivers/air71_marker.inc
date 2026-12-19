/* BSP only, outside the display lease. Keep the same text surface until
 * the ordinary console initialization. No console_sync while testing. */
static unsigned marker_next;
static bool marker_ready(void) {
    return early_returned && intel_observation_clean() && display_access_allowed() &&
           display_present_handoff_idle() && !intel_gt_wake_retained() &&
           !intel_display_hda_owner_retained();
}

bool air71_marker(unsigned step) {
    static const char *const lines[]={
        "###############   KEEP WATCHING THIS BAR   ###############\n"
        "###############   SrvrOS display check     ###############\n\n"
        "Watch for the bar disappearing during A or B.\n"
        "C will clear the screen on purpose. Note when it goes black.\n"
        "Leave AC and USB attached. Ubuntu should return on its own.\n"
        "If stuck for a minute, take a photo and restart into Ubuntu.\n\n",
        "A   CONTROL    Before   No request change\n",
        "A   CONTROL    After    Firmware still in control\n\n",
        "B   TRANSFER   Before   Firmware to SrvrOS and back\n",
#ifdef SRVROS_AIR71_WPULSE
        ("B   TRANSFER   After    Firmware restored and verified\n"
         "    Watch bar through well pulse. Photograph H line if stuck.\n"),
#elif defined(SRVROS_AIR71_HRESET)
        ("B   TRANSFER   After    Firmware restored and verified\n"
         "    HDMI reset. If stuck photograph full H line incl. time\n"),
#elif defined(SRVROS_AIR71_HWAKE)
        ("B   TRANSFER   After    Firmware restored and verified\n"
         "    Checking HDMI tag restoration and pending wake status\n"),
#elif defined(SRVROS_AIR71_WIDGET)
        ("B   TRANSFER   After    Firmware restored and verified\n"
         "    Reading HDMI power, pins and events with power held\n"),
#elif defined(SRVROS_AIR71_VENDOR)
        ("B   TRANSFER   After    Firmware restored and verified\n"
        "    Reading HDMI configuration with display power held\n"),
#else
        "B   TRANSFER   After    Firmware restored and verified\n\n",
#endif
        "C   CONSOLE    Bar will clear in 3 seconds\n",
        "C   CONSOLE    Screen cleared as planned. Saving results.\n"
    };
    static const unsigned seconds[]={6,2,2,2,2,3,2};
    if(step!=marker_next || step>=sizeof seconds/sizeof seconds[0] || !marker_ready())return false;
    if(!step)console_init_scaled(framebuffer_request.response->framebuffers[0],2);
    uint64_t cols=0,rows=0;
    console_get_size(&cols,&rows);
    if(cols<64 || rows<18)return false;
    struct console_stats before,after;
    console_get_stats(&before);
    console_set_framebuffer_muted(false);
    console_write(lines[step]);
    console_flush();
    console_set_framebuffer_muted(true);
    console_get_stats(&after);
    if(after.cells_painted<=before.cells_painted || after.scrolls!=before.scrolls || !marker_ready())return false;
    uint64_t start=timer_monotonic_us();
    for(unsigned i=0;i<seconds[step]*10;i++)if(!timer_delay_us(100000))return false;
    uint64_t end=timer_monotonic_us();
    if(end-start<seconds[step]*1000000u || end-start>seconds[step]*1000000u+500000u ||
       !marker_ready())return false;
    console_printf("air71-marker: step=%u start=%u end=%u painted=%u\n",
        (uint64_t)step,start,end,after.cells_painted-before.cells_painted);
    marker_next++;
    return true;
}
