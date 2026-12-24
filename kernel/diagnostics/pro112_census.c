/* Private, ordered ECAM observations on the recorded MacBookPro11,2.
 * Presence and command bits confer no ownership or retirement authority. */
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/timer.h>

extern bool pro112_census_read(const struct pci_device *, unsigned, uint32_t *);

static const struct peer {
    uint16_t rid;
    uint32_t id;
    uint8_t bridge, pin, first;
} peers[] = {
    {0x0000, 0x0d048086, 0, 0, 0xe0},
    {0x0008, 0x0d018086, 1, 1, 0x88},
    {0x0018, 0x0d0c8086, 0, 1, 0x50},
    {0x00a0, 0x8c318086, 0, 1, 0x70},
    {0x00b0, 0x8c3a8086, 0, 1, 0x50},
    {0x00d8, 0x8c208086, 0, 1, 0x50},
    {0x00e0, 0x8c108086, 1, 1, 0x40},
    {0x00e2, 0x8c148086, 1, 3, 0x40},
    {0x00e3, 0x8c168086, 1, 4, 0x40},
    {0x00e4, 0x8c188086, 1, 1, 0x40},
    {0x00f8, 0x8c4b8086, 0, 0, 0xe0},
    {0x00fb, 0x8c228086, 0, 3, 0x00},
    {0x0200, 0x43a014e4, 0, 1, 0x48},
    {0x0300, 0x157014e4, 0, 1, 0x48},
    {0x0400, 0x1600144d, 0, 1, 0x40},
    {0x0500, 0x156d8086, 1, 1, 0x80},
    {0x0600, 0x156d8086, 1, 1, 0x80},
    {0x0618, 0x156d8086, 1, 1, 0x80},
    {0x0620, 0x156d8086, 1, 1, 0x80},
    {0x0628, 0x156d8086, 1, 1, 0x80},
    {0x0630, 0x156d8086, 1, 1, 0x80},
    {0x0700, 0x156c8086, 0, 1, 0x80},
};
#define COUNT (sizeof peers / sizeof peers[0])
_Static_assert(COUNT == 22, "include-all device set");

struct observation {
    uint32_t buses;
    uint16_t command;
    uint8_t line, msi, msix, pending;
};

static const struct pci_device *member(unsigned i) {
    /* PCI enumeration is in requester order. Skip the separate graphics unit. */
    const struct pci_device *d = pci_device_at(i + (i >= 2));
    const struct peer *p = &peers[i];
    if (!d || d->device > 31 || d->function > 7 ||
        (d->bus << 8 | d->device << 3 | d->function) != p->rid ||
        ((uint32_t)d->device_id << 16 | d->vendor_id) != p->id ||
        (d->header_type & 127) != p->bridge || d->interrupt_pin != p->pin) return 0;
    return d;
}

static bool inventory(void) {
    if (pci_device_count() != COUNT + 1) return false;
    const struct pci_device *g = pci_device_at(2);
    if (!g || g->bus || g->device != 2 || g->function ||
        g->vendor_id != 0x8086 || g->device_id != 0x0d26) return false;
    for (unsigned i = 0; i < COUNT; ++i) if (!member(i)) return false;
    return true;
}

/* Capability headers only, plus PCIe Device Control/Status. Values encode
 * absent, present-clear, present-set. Never read a message address or BAR. */
static bool capabilities(const struct pci_device *d, unsigned at, struct observation *o) {
    uint64_t seen = 0;
    unsigned express = 0;
    while (at) {
        if (at < 0x40 || at > 0xfc || (at & 3)) return false;
        uint64_t bit = 1ull << (at >> 2);
        if (seen & bit) return false;
        seen |= bit;
        uint32_t h;
        if (!pro112_census_read(d, at, &h)) return false;
        switch (h & 255) {
        case 0xff: return false;
        case 5:
            if (o->msi) return false;
            o->msi = 1 + ((h >> 16) & 1);
            break;
        case 0x11:
            if (o->msix) return false;
            o->msix = 1 + (h >> 31);
            break;
        case 0x10:
            if (express || at > 0xf4) return false;
            express = at;
            break;
        }
        at = (h >> 8) & 255;
    }
    if (express) {
        uint32_t status;
        if ((seen & (6ull << (express >> 2))) ||
            !pro112_census_read(d, express + 8, &status)) return false;
        o->pending = 1 + ((status >> 21) & 1);
    }
    return true;
}

static bool observe(unsigned i, struct observation *o) {
    const struct pci_device *d = member(i);
    const struct peer *p = &peers[i];
    uint32_t id, cmd, hdr, pin, first;
    *o = (struct observation){0};
    if (!d || !pro112_census_read(d, 0, &id) || id != p->id ||
        !pro112_census_read(d, 4, &cmd) || (cmd & 0xf800) ||
        !pro112_census_read(d, 12, &hdr) || ((hdr >> 16) & 127) != p->bridge ||
        !pro112_census_read(d, 0x3c, &pin) || ((pin >> 8) & 255) != p->pin ||
        !!(cmd & (1u << 20)) != !!p->first) return false;
    o->command = cmd;
    o->line = pin;
    if (p->bridge) {
        if (!pro112_census_read(d, 0x18, &o->buses)) return false;
        o->buses &= 0xffffff;
        unsigned secondary = (o->buses >> 8) & 255;
        if ((o->buses & 255) != d->bus || secondary <= d->bus ||
            secondary > (o->buses >> 16)) return false;
    }
    if (p->first && (!pro112_census_read(d, 0x34, &first) || (first & 255) != p->first ||
                     !capabilities(d, p->first, o))) return false;
    return pro112_census_read(d, 0, &id) && id == p->id;
}

#ifdef SRVROS_PRO112_PEERHOLD
#include "pro112_route_hold.h"
#ifdef SRVROS_PRO112_USBDMA
#include "pro112_usb_dma.h"
#endif
/* Bound to the observed native profile. No substitutions from Linux. */
static const struct observation expected[] = {
    {0x000000, 0x006,   0, 0, 0, 0}, /* 00:00.0 */
    {0x9b0500, 0x007, 255, 1, 0, 1}, /* 00:01.0 */
    {0x000000, 0x006,   0, 1, 0, 1}, /* 00:03.0 */
    {0x000000, 0x006,   0, 1, 0, 0}, /* 00:14.0 */
    {0x000000, 0x006,   0, 1, 0, 0}, /* 00:16.0 */
    {0x000000, 0x006,   0, 1, 0, 1}, /* 00:1b.0 */
    {0x010100, 0x000, 255, 1, 0, 1}, /* 00:1c.0 */
    {0x020200, 0x007, 255, 1, 0, 1}, /* 00:1c.2 */
    {0x030300, 0x007, 255, 1, 0, 1}, /* 00:1c.3 */
    {0x040400, 0x007, 255, 1, 0, 1}, /* 00:1c.4 */
    {0x000000, 0x007,   0, 0, 0, 0}, /* 00:1f.0 */
    {0x000000, 0x003,   0, 0, 0, 0}, /* 00:1f.3 */
    {0x000000, 0x006,   0, 1, 0, 1}, /* 02:00.0 */
    {0x000000, 0x006,   0, 1, 0, 1}, /* 03:00.0 */
    {0x000000, 0x006,   0, 1, 0, 1}, /* 04:00.0 */
    {0x6b0605, 0x007, 255, 1, 0, 1}, /* 05:00.0 */
    {0x070706, 0x007, 255, 1, 0, 1}, /* 06:00.0 */
    {0x380806, 0x000, 255, 1, 0, 1}, /* 06:03.0 */
    {0x393906, 0x000, 255, 1, 0, 1}, /* 06:04.0 */
    {0x6a3a06, 0x000, 255, 1, 0, 1}, /* 06:05.0 */
    {0x6b6b06, 0x000, 255, 1, 0, 1}, /* 06:06.0 */
    {0x000000, 0x006,   0, 1, 1, 1}, /* 07:00.0 */
};
_Static_assert(sizeof expected / sizeof expected[0] == COUNT, "peer baseline");
static bool matches(unsigned i, unsigned phase, const struct observation *o) {
    const struct observation *e = &expected[i];
    unsigned command = phase >= 2 && peers[i].rid == 0x200 ? 0x402 : e->command;
#ifdef SRVROS_PRO112_USBDMA
    if (phase==3 && peers[i].rid==0xa0 && pro112_dma_fenced()) command=2;
#endif
    return o->buses == e->buses && o->line == e->line && o->command == command &&
           o->msi == e->msi && o->msix == e->msix && o->pending == e->pending;
}
enum { PHASES = 4 };
#else
enum { PHASES = 3 };
#endif
static unsigned next_phase;
static bool capture(unsigned phase) {
    if (!inventory() || !timer_reference_ready()) return false;
#ifdef SRVROS_PRO112_PEERHOLD
    if (!phase) {
        const struct pci_device *list[COUNT];
        for (unsigned i=0; i<COUNT; ++i) list[i] = member(i);
        if (!pro112_peer_start(list, COUNT)) return false;
    }
#endif
    struct observation rows[2][COUNT];
    uint64_t begin = timer_monotonic_us();
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (unsigned j = 0; j < COUNT; ++j) {
            unsigned i = pass ? COUNT - 1 - j : j;
            if (!observe(i, &rows[pass][i])) {
                console_printf("pro112-census: incomplete pass=%u rid=%u\n",
                               (uint64_t)pass, (uint64_t)peers[i].rid);
                return false;
            }
            const struct observation *a = &rows[0][i], *b = &rows[pass][i];
#ifdef SRVROS_PRO112_PEERHOLD
            if (!matches(i, phase, b)) {
                console_printf("pro112-census: drift pass=%u rid=%u\n",
                               (uint64_t)pass, (uint64_t)peers[i].rid);
                return false;
            }
#endif
            if (a->buses != b->buses || a->line != b->line || a->command != b->command ||
                a->msi != b->msi || a->msix != b->msix) return false;
            if (timer_monotonic_us() - begin > 100000) return false;
        }
    }
    uint64_t end = timer_monotonic_us();
    if (end <= begin || end - begin > 100000 || !inventory()) return false;
#ifdef SRVROS_PRO112_PEERHOLD
    if (!pro112_peer_snapshot(phase)) return false;
#endif
    console_printf("pro112-census: phase=%u begin=%u end=%u passes=2 peers=22 writes=0\n",
                   (uint64_t)phase, begin, end);
    for (unsigned i = 0; i < COUNT; ++i) {
        const struct observation *o = &rows[0][i];
        const struct peer *p = &peers[i];
        console_printf("pro112-census: rid=%u id=%u buses=%u pin=%u line=%u command=%u msi=%u msix=%u pending=%u,%u\n",
                       (uint64_t)p->rid, (uint64_t)p->id, (uint64_t)o->buses, (uint64_t)p->pin,
                       (uint64_t)o->line, (uint64_t)o->command, (uint64_t)o->msi, (uint64_t)o->msix,
                       (uint64_t)o->pending, (uint64_t)rows[1][i].pending);
    }
    return true;
}

bool pro112_census(unsigned phase) {
    bool allowed = phase < PHASES && phase == next_phase;
    next_phase = PHASES;
    if (!allowed || !capture(phase)) {
#ifdef SRVROS_PRO112_PEERHOLD
        pro112_peer_fail();
        pro112_peer_report_failure();
#endif
        console_printf("pro112-census: refused phase=%u\n", (uint64_t)phase);
        return false;
    }
    next_phase = phase + 1;
    return true;
}

#ifdef SRVROS_PRO112_USBSTOP
#include "pro112_usb_stop.h"
/* Recheck the same admitted profile on each side of terminal shutdown.
 * Failure keeps the whole set quarantined. Do not touch message tables. */
bool pro112_stop_peers(void) {
    if (next_phase!=PHASES || !inventory() || !timer_reference_ready() ||
        !pro112_stop_guard()) return pro112_peer_fail();
    uint64_t begin=timer_monotonic_us();
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned j=0;j<COUNT;j++) {
            unsigned i=pass ? COUNT-1-j : j;
            struct observation row;
            if (!observe(i,&row) || !matches(i,3,&row) ||
                timer_monotonic_us()-begin>10000) return pro112_peer_fail();
        }
    }
    if (!inventory() || !pro112_stop_guard()) return pro112_peer_fail();
    return true;
}
#endif
