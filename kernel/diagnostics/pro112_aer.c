/* Only the isolated WLAN PCI object calls these hooks. No capability traversal,
 * status acknowledgement, BAR access, AER injection or header-log reads. */
#include <srvros/console.h>
#include <srvros/pci.h>

struct aer_snapshot {
    uint32_t command, device, link, header;
    uint32_t ue, mask, severity, ce, correctable_mask, control;
    uint32_t root_command, root_status, source;
    bool extended;
};
static struct aer_snapshot samples[2][2];
static bool complete[2];

static bool capture_one(const struct pci_device *d, struct aer_snapshot *s) {
    const bool port = d->bus == 0;
    const unsigned cap = port ? 0x40 : 0xac;
    if (pci_read_config32(d,0) != (port ? 0x8c148086u : 0x43a014e4u) ||
        pci_read_config32(d,8) != (port ? 0x060400d5u : 0x02800003u)) return false;
    if (port) {
        if ((pci_read_config32(d,0x18) & 0xffffff) != 0x020200) return false;
    } else if (pci_read_config32(d,0x2c) != 0x0134106b) return false;
    s->command = pci_read_config32(d,4);
    if (s->command == UINT32_MAX || !(s->command & 0x100000) ||
        (pci_read_config32(d,cap) & 65535) != (port ? 0x8010 : 0x10)) return false;
    s->device = pci_read_config32(d,cap+8);
    s->link = pci_read_config32(d,cap+16);
    if (s->device == UINT32_MAX || s->link == UINT32_MAX ||
        !pci_read_extended_config32(d,0x100,&s->header) || s->header == UINT32_MAX) return false;
    /* The root may not expose AER at 100h. Never guess another offset. */
    if ((s->header & 65535) != 1) return port;
    if (!((s->header >> 16) & 15)) return false;
    uint32_t *fields[] = {&s->ue, &s->mask, &s->severity, &s->ce, &s->correctable_mask,
                          &s->control, &s->root_command, &s->root_status, &s->source};
    static const uint16_t offsets[] = {0x104,0x108,0x10c,0x110,0x114,0x118,0x12c,0x130,0x134};
    for (unsigned i=0; i < (port ? 9u : 6u); i++)
        if (!pci_read_extended_config32(d,offsets[i],fields[i]) || *fields[i] == UINT32_MAX)
            return false;
    s->extended = true;
    return true;
}

static void report(unsigned phase, unsigned index) {
    const struct aer_snapshot *s = &samples[phase][index];
    console_printf("pro112-aer: after=%u bus=%u command=%x device=%x link=%x header=%x extended=%u\n",
        (uint64_t)phase,(uint64_t)(index*2),(uint64_t)s->command,(uint64_t)s->device,
        (uint64_t)s->link,(uint64_t)s->header,(uint64_t)s->extended);
    if (!s->extended) return;
    console_printf("pro112-aer-errors: ue=%x mask=%x severity=%x ce=%x ce_mask=%x control=%x\n",
        (uint64_t)s->ue,(uint64_t)s->mask,(uint64_t)s->severity,(uint64_t)s->ce,
        (uint64_t)s->correctable_mask,(uint64_t)s->control);
    if (!index)
        console_printf("pro112-aer-root: command=%x status=%x source=%x\n",
            (uint64_t)s->root_command,(uint64_t)s->root_status,(uint64_t)s->source);
}

void pro112_aer_capture(bool after) {
    const struct pci_device rp = {.device=28,.function=2}, ep = {.bus=2};
    complete[after] = capture_one(&rp,&samples[after][0]) && capture_one(&ep,&samples[after][1]);
    if (!after) return;
    for (unsigned i=0;i<2;i++) {
        if (!complete[i]) continue;
        report(i,0);
        report(i,1);
    }
    console_printf("pro112-aer-end: before=%u after=%u writes=0\n",
        (uint64_t)complete[0],(uint64_t)complete[1]);
}

/* Pin both enumeration samples to the caller's exact port profile.
 * Require the known sticky flags without acknowledging any of them. */
bool pro112_aer_fence_ready(uint32_t device) {
    if (device!=0x0011000e && device!=0x0010000e) return false;
    for (unsigned i=0; i<2; i++) {
        const struct aer_snapshot *p = &samples[i][0], *e = &samples[i][1];
        if (!complete[i] || p->header || p->command != 0x00100007 ||
            p->device != device || p->link != 0x70110043 ||
            !e->extended || e->header != 0x13c10001 || e->command != 0x08100006 ||
            e->device != 0x00123c10 || e->link != 0x10110143 ||
            e->ue != 0x8000 || e->mask || e->severity != 0x62030 ||
            e->ce != 0x2000 || e->correctable_mask != 0x2000 || e->control != 0xaf)
            return false;
    }
    return true;
}
