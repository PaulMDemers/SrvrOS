/* Read only the two always-on pages. The display owner must still hold
 * both intervals, and the live BAR and every sampled alias must match. */
enum { DESK_ACK=DESK_GTT+6, DESK_RC6=DESK_ACK+1 };
_Static_assert(DESK_RC6+1==DESK_MAPS,"RC6 page layout");
static struct { uint64_t before,after; uint32_t counter; } rc6_edges[8];
static unsigned rc6_count;

static bool desk_rc6_ready(void)
{
    if (!air72_idle_installed || !air_display.registered || !desk.bound || !desk.active ||
        !desk_guard() || desk_writable(DESK_ACK) || desk_writable(DESK_RC6) ||
        desk_pages[DESK_ACK]!=(INTEL_GT_ACK&~4095u) || desk_pages[DESK_RC6]!=0x138000 ||
        !desk_alias(DESK_ACK) || !desk_alias(DESK_RC6)) return false;
    const struct pci_device *gpu=air_display.adapter.common.gpu;
    return pci_read_config16(gpu,4)==7 && (pci_read_config32(gpu,0x10)&~15u)==result.mmio_base &&
        !pci_read_config32(gpu,0x14);
}

bool intel_air72_rc6_edge(unsigned phase,bool end)
{
    if (phase>=4 || rc6_count!=phase*2+end) return false;
    struct service_window service=service_window_begin();
    bool ok=desk_rc6_ready();
    if (ok) {
        unsigned i=rc6_count;
        rc6_edges[i].before=desk_clock();
        volatile const uint32_t *ack=desk_reg(DESK_ACK,INTEL_GT_ACK);
        if (*ack) ok=false;
        else {
            rc6_edges[i].counter=*desk_reg(DESK_RC6,0x138108);
            ok=!*ack && rc6_edges[i].counter!=UINT32_MAX;
        }
        rc6_edges[i].after=desk_clock();
        ok=ok && rc6_edges[i].before && rc6_edges[i].after-rc6_edges[i].before<=1000 &&
            (!i || rc6_edges[i].before>rc6_edges[i-1].after) && desk_rc6_ready();
        if (ok) rc6_count++;
    }
    service_window_end(service);
    return ok;
}

void intel_air72_rc6_report(void)
{
    for (unsigned i=0;i<rc6_count;i++)
        console_printf("air72-rc6: edge=%u before=%u after=%u ticks=%u ack=0\n",
            (uint64_t)i,rc6_edges[i].before,rc6_edges[i].after,(uint64_t)rc6_edges[i].counter);
    console_printf("air72-rc6: installed=%u verified=%u edges=%u\n",
        (uint64_t)air72_idle_installed,(uint64_t)air_idle.verified,(uint64_t)rc6_count);
}
