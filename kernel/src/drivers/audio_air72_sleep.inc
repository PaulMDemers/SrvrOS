/* The Air PCI owner restores BARs and memory decode with DMA disabled.
 * Keep the worker, BDL, sample allocation and volume across the transition.
 * Only the foreground of the frozen desktop can move between these states. */
static bool air72_fenced;

static bool air72_audio_matches(uint16_t command) {
    const struct pci_device *d=air72_device;
    return d && !d->bus && d->device==0x1b && !d->function &&
        pci_read_config32(d,0)==0x9ca08086 && pci_read_config32(d,8)==0x04030003 &&
        pci_read_config32(d,0x2c)==0x72708086 && d->bar[0]==0xc1614004 && !d->bar[1] &&
        pci_read_config32(d,0x10)==d->bar[0] && !pci_read_config32(d,0x14) &&
        pci_read_config16(d,4)==command;
}

static bool air72_audio_idle(void) {
    return air72_home && worker_started && !home_closing && !home_stopped &&
        !stream_owner && !pending_op && !active_op && !air72_servicing && !controller.playing &&
        pcm && pcm_phys && bdl_phys && audio_buffer_matches() && controller.ready && controller.error==HDA_OK;
}

static bool air72_audio_codec(bool resumed) {
    return codec.controller==&controller && codec.available && codec.apple && codec.muted &&
        !codec.address && codec.vendor==0x10134208 && (codec.subsystem==0x106b7e00 ||
        (resumed && codec.subsystem==HDA_AIR72_RESET_SSID));
}

bool audio_air72_park(void) {
    uint64_t flags=lock();
    bool ok=scheduler_home_held() && !air72_parked && jack_known && air72_audio_idle() &&
        air72_audio_codec(air72_resume) && air72_audio_matches(0x406);
    if (ok) air72_parked=true;
    unlock(flags);
    if (!ok) return false;
    /* Codec verbs can yield. The service and both request paths are
     * excluded before issuing the first verb, including jack polls. */
    bool stopped=stop() && codec.muted && !controller.playing;
    codec.available=false;
    if (!air72_audio_matches(0x406)) return false;
    pci_write_config16(air72_device,4,0x402);
    air72_fenced=air72_audio_matches(0x402) && stopped && scheduler_home_held();
    return air72_fenced;
}

bool audio_air72_restore(void) {
    if (!scheduler_home_held() || !air72_parked || !air72_fenced || !air72_audio_idle()) return false;
    air72_fenced=false;
    bool wide=controller.dma64;
    uint16_t stream=controller.stream;
    uint8_t inputs=controller.inputs, outputs=controller.outputs;
    bool ok=air72_audio_matches(0x402) && pci_power_d0(air72_device) &&
        air72_audio_matches(0x402) && coherent_dma(air72_device) &&
        hda_core_reset(&controller,controller.io) && controller.dma64==wide &&
        controller.inputs==inputs && controller.outputs==outputs && controller.stream==stream &&
        hda_codec_discover(&codec,&controller,HDA_AIR7_2_RESUME) && air72_audio_codec(true) &&
        air72_audio_idle() && scheduler_home_held() && air72_audio_matches(0x402);
    if (ok) {
        pci_write_config16(air72_device,4,0x406);
        ok=air72_audio_matches(0x406);
        if (!ok && pci_read_config32(air72_device,0)==0x9ca08086)
            pci_write_config16(air72_device,4,0x400);
    }
    uint64_t flags=lock();
    if (ok) {
        air72_resume=true;
        jack_known=jack_present=jack_confirming=jack_candidate=false;
        next_jack_tick=timer_ticks();
        air72_parked=false;
        scheduler_wake_all(&wake);
    } else {
        codec.available=false;
        if (controller.error==HDA_OK) controller.error=HDA_POWER;
    }
    publish();
    unlock(flags);
    return ok;
}
