/* Separate CPU exclusions from display observations. The latter only
 * describe the instant sampled and never grant GPU or firmware control. */
static bool peer_surface_pins(struct edp_adapter *a)
{
    const struct edp_live_census *live = &peer_graphics.live;
    uint64_t pages[4];
    for (unsigned i = 0; i < 4; ++i)
        pages[i] = result.mmio_base + 0x808000u + 4096u * i;
    return peer_graphics.guard_epoch && peer_graphics.guard_epoch == live->cpu_guard.epoch &&
        live->guard_stage == 1 && peer_graphics.pinned_ptes == 4 &&
        vmm_reserved_guard_readonly_registers_held(&live->cpu_guard,a->backing.common.cr3,pages,4);
}

static bool peer_surface_guard(struct edp_adapter *a, uint16_t held)
{
    return peer_surface_pins(a) && peer_fenced_held(held) && edp_live_reader_wells(a);
}

/* PCI is live again. Never reuse the command-2 ticket here. */
static bool peer_surface_reopened(struct edp_adapter *a)
{
    struct bdw_edp_readers readers;
    uint32_t strap;
    return peer_graphics.live.guard_alternate && peer_graphics.routes == 6 &&
        !peer_graphics.blockers && peer_reopened_owner(a) && peer_surface_pins(a) &&
        edp_live_reader_wells(a) && edp_read(a,0x42014,&strap) && strap == peer_graphics.strap &&
        intel_bdw_air_wireless_video_disabled(strap) && edp_reader_registers(a,&readers) &&
        !intel_bdw_edp_reader_blockers(&readers,result.sample[1].pipe[0][2],
            result.sample[1].trans[3][3],result.sample[1].trans[3][4]) &&
        edp_live_reader_wells(a) && peer_surface_pins(a) && peer_reopened_owner(a);
}

static bool peer_surface_readers(struct edp_adapter *a, uint16_t held)
{
    if (!peer_graphics.live.guard_alternate) return true;
    struct bdw_edp_readers r;
    uint32_t strap;
    if (peer_graphics.routes >= 6 || !peer_surface_guard(a, held) ||
        !edp_read(a,0x42014,&strap) || !edp_reader_registers(a,&r) ||
        !peer_surface_guard(a, held)) return false;
    if (!peer_graphics.routes) peer_graphics.strap = strap;
    peer_graphics.blockers |= intel_bdw_edp_reader_blockers(&r,result.sample[1].pipe[0][2],
        result.sample[1].trans[3][3],result.sample[1].trans[3][4]);
    if (strap != peer_graphics.strap || !intel_bdw_air_wireless_video_disabled(strap))
        peer_graphics.blockers |= 32;
    ++peer_graphics.routes;
    return !peer_graphics.blockers;
}
