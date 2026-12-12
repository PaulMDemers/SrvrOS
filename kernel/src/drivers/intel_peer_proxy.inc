/* Bookends only. Neither a quiet codec nor an unchanged PCI endpoint is a
 * requester hold. Retire both read aliases before starting CPU exclusion. */
static struct {
    unsigned samples, checks;
    uint32_t command, strap, video, codec, audio, well;
    uint64_t smi;
} peer_proxy;

static bool peer_proxy_endpoint(void)
{
    if (!peer_graphics.live.guard_proxy) return true;
    const struct pci_device *d = pci_device_at(2);
    if (!d || d->bus || d->device != 3 || d->function ||
        pci_read_config32(d, 0) != 0x160c8086 || pci_read_config32(d, 8) != 0x04030009 ||
        pci_read_config32(d, 0x2c) != 0x011b106b ||
        pci_read_config32(d, 0x10) != (INTEL_HDA_BASE | 4) || pci_read_config32(d, 0x14))
        return false;
    uint16_t command = pci_read_config16(d, 4);
    if ((command & 7) != 6 || (peer_proxy.checks && command != peer_proxy.command)) return false;
    peer_proxy.command = command;
    ++peer_proxy.checks;
    return true;
}

static bool peer_proxy_observe(struct edp_adapter *a, unsigned phase)
{
    if (!peer_graphics.live.guard_proxy) return true;
    const unsigned saved = a->mapped;
    const uint32_t pages[] = {0x6e000, 0x65000};
    struct x86_cache_snapshot cache;
    uint32_t strap, video, well, codec, audio, repeat;
    if (phase != peer_proxy.samples || phase > 1 || !peer_display_held() ||
        !edp_live_census_owner(a, peer_trial.scanout.command) ||
        !backing_range_reserved(INTEL_HDA_BASE, 0x4000) || !peer_proxy_endpoint() ||
        !intel_cache_probe_context(&cache)) return false;
    bool ok = false;
    for (unsigned i = 0; i < 2; ++i) {
        const uint64_t pa = result.mmio_base + pages[i];
        const struct vmm_alias_span span = {EDP_VA + 4096ull * a->mapped, pa, 1};
        unsigned mtrr, pat, effective;
        if (!x86_cache_page(&cache, pa, 2, &mtrr, &pat, &effective) || mtrr || effective ||
            !edp_install_mmio(a, pages[i], false) ||
            !vmm_diagnostic_readonly_register_aliases(a->backing.common.cr3, &span, 1, 39,
                peer_trial.ram.ranges, peer_trial.ram.count)) goto retire;
    }
    ok = edp_read(a, 0x42014, &strap) && intel_bdw_air_wireless_video_disabled(strap) &&
         edp_read(a, 0x6e400, &video) && !(video & (1u << 31)) &&
         edp_read(a, 0x45404, &well) && well != UINT32_MAX && (well & (1u << 30)) &&
         edp_read(a, 0x65020, &codec) && codec == 0x80862808 &&
         edp_read(a, 0x65800, &audio) && !(audio & (1u << 30)) &&
         edp_read(a, 0x65020, &repeat) && repeat == codec &&
         edp_read(a, 0x45404, &repeat) && repeat == well;
retire:
    if (!edp_unmap_to(a, saved)) a->map_fault = true;
    if (!ok || a->map_fault || !peer_proxy_endpoint() || !peer_display_held() ||
        !edp_live_census_owner(a, peer_trial.scanout.command)) return false;
    if (phase && (strap != peer_proxy.strap || strap != peer_graphics.strap ||
        video != peer_proxy.video || well != peer_proxy.well || audio != peer_proxy.audio ||
        a->smi != peer_proxy.smi)) return false;
    peer_proxy.strap = strap;
    peer_proxy.video = video;
    peer_proxy.well = well;
    peer_proxy.codec = codec;
    peer_proxy.audio = audio;
    peer_proxy.smi = a->smi;
    ++peer_proxy.samples;
    return true;
}

static void peer_proxy_report(void)
{
    console_printf("intel-peer-proxy: v=1 samples=%u checks=%u command=%x strap=%x video=%x codec=%x audio=%x well=%x smi=%u authority=none\n",
        (uint64_t)peer_proxy.samples, (uint64_t)peer_proxy.checks, (uint64_t)peer_proxy.command,
        (uint64_t)peer_proxy.strap, (uint64_t)peer_proxy.video, (uint64_t)peer_proxy.codec,
        (uint64_t)peer_proxy.audio, (uint64_t)peer_proxy.well, peer_proxy.smi);
}
