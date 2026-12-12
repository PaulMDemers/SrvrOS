/* No CPU read of the OpRegion. Treat the complete unaligned 8 KiB
 * interface, including the shared boundary pages, as reserved. */
static struct {
    unsigned checks;
    bool nvs, stable;
} peer_mailbox;

static bool peer_mailbox_nvs(void)
{
    const struct limine_memmap_response *map = memmap_request.response;
    const uint64_t first = AIR_OPREGION_START, end = first + AIR_OPREGION_PAGES * 4096;
    if (!map || !map->entries || !map->entry_count || map->entry_count > 4096) return false;
    bool found = false;
    for (uint64_t i = 0; i < map->entry_count; ++i) {
        const struct limine_memmap_entry *e = map->entries[i];
        if (!e || !e->length || e->base > UINT64_MAX - e->length) return false;
        if (e->base >= end || first >= e->base + e->length) continue;
        if (found || e->type != LIMINE_MEMMAP_ACPI_NVS || e->base > first || e->base + e->length < end)
            return false;
        found = true;
    }
    return found;
}

static bool peer_mailbox_route(void)
{
    if (!peer_graphics.live.guard_mailbox) return true;
    const struct pci_device *gpu = edp_session.backing.common.gpu;
    const struct pci_device *pch = edp_session.backing.common.pch;
    const struct peer_pch_sample *first = &peer_trial.pch[0];
    if (!peer_mailbox.nvs || !first->end || !peer_pch_decode(pch) ||
        pci_read_config16(pch, 0xa0) != first->pmcon ||
        inl(PEER_PCH_PMBASE + 0x30u) != first->smi_enable ||
        pci_read_config32(gpu, 0xfc) != AIR_OPREGION_ASLS ||
        pci_read_config32(gpu, 0xe8) != 0x8000 || !edp_held(&edp_session)) return false;
    ++peer_mailbox.checks;
    return true;
}

static bool peer_mailbox_close(void)
{
    const struct peer_pch_sample *a = &peer_trial.pch[0], *b = &peer_trial.pch[1];
    if (!b->end || !peer_mailbox_route() || !peer_mailbox_nvs() || b->pmcon != a->pmcon ||
        b->smi_enable != a->smi_enable || b->smi_status != a->smi_status ||
        b->trap_status != a->trap_status) return false;
    for (unsigned i = 0; i < 4; ++i)
        if (a->trap[i] != b->trap[i]) return false;
    return true;
}

static void peer_mailbox_report(void)
{
    const struct edp_requester_sample *s = &peer_graphics.requester;
    console_printf("intel-peer-mailbox: v=1 nvs=%u pages=%u checks=%u asls=%x swsci=%x stable=%u authority=none\n",
        (uint64_t)peer_mailbox.nvs, peer_graphics.guard_epoch ? (uint64_t)AIR_OPREGION_PAGES : 0ull,
        (uint64_t)peer_mailbox.checks, (uint64_t)s->asls, (uint64_t)s->swsci, (uint64_t)peer_mailbox.stable);
}
