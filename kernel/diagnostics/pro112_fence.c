/* Standalone RAM trial. No W1C acknowledgements or DMA grant.
 * Reset, never a second Command write, returns ownership to the next OS. */
#include <srvros/air61_read_window.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#ifdef SRVROS_PRO112_HOLD
#include "pro112_route_hold.h"
#endif

extern bool pro112_aer_fence_ready(uint32_t);
#if defined(SRVROS_PRO112_D11CLOCK) || defined(SRVROS_PRO112_HANDOFF)
extern uint32_t pro112_wlan_rp03_device(void);
static uint32_t port_device;
#else
static const uint32_t port_device=0x0011000e;
#endif
enum { INITIAL = 0x0006, FENCED = 0x0402, PENDING = 0x20 };
static bool attempted, passed;
static unsigned writes, polls;
static const struct pci_device *card, *port;

static bool recipe(const char *s) {
    /* Only the unmodified RAM Retina command line, no other clients. */
    const char *pattern = "srvros.storage=ram srvros.workspace-volume=######## srvros.trackpad=gestures "
                          "srvros.desktop=retina-trial srvros.desktop-release=################";
    if (!s) return false;
    for (; *pattern; pattern++,s++) {
        if (*pattern != '#') {
            if (*s != *pattern) return false;
        } else if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f'))) return false;
    }
    return !*s;
}

#ifdef SRVROS_PRO112_HANDOFF
#include "pro112_handoff.inc"
#endif

static bool remapper(void) {
    const struct air61_read_series_result *r = vmm_air61_read_window_result();
    if (!r || r->state != AIR61_READ_COMPLETE || r->retired != 2 || r->busy ||
        !vmm_diagnostic_sole_kernel_root(r->root)) return false;
    /* Exact dmar1 VER, CAP, ECAP and GSTS from the preceding native run.
     * RTADDR may move. The reader checks both brackets and pass equality. */
    for (unsigned i=0; i<2; i++) {
        const struct air61_read_pass_result *p = vmm_air61_read_window_pass(i);
        if (!p || p->window.claimed || p->window.state != AIR61_WINDOW_RETIRED ||
            p->window.frees != 2 || p->reads != 12 || p->attempts != 12 ||
            p->evidence.pt[80] != AIR61_READ_LEAF) return false;
        const uint32_t *v = p->values;
        if (v[0] != 0x41000000 || v[1] != 0x10 || v[2] != 0xd20080 ||
            v[3] != 0x20660462 || v[4] != v[2] || v[5] || v[6] != 0xf010da ||
            v[7] || v[11] != v[0]) return false;
    }
    return true;
}

static bool route(void) {
    uint64_t n = pci_device_count();
    if (!n || n >= PCI_MAX_DEVICES) return false;
    for (uint64_t i=0; i<n; i++) {
        const struct pci_device *d = pci_device_at(i);
        if (!d) return false;
        if (!d->bus && d->device == 28 && d->function == 2) {
            if (port) return false;
            port = d;
        }
        if (d->bus == 2) {
            if (card || d->device || d->function) return false;
            card = d;
        }
    }
    return port && card;
}

#ifdef SRVROS_PRO112_SELECTOR
/* Mirror the five fields saved by air_bcm4360.c. 0xac is the Pro's
 * PCIe capability header, not a legacy secondary window selector. */
static uint32_t initial_windows[5];
static bool windows(unsigned phase) {
    static const uint8_t offsets[]={0x80,0x70,0x74,0x78,0x84};
    uint32_t v[5];
    bool stable=true;
    for (unsigned i=0; i<5; i++) {
        v[i]=pci_read_config32(card,offsets[i]);
        if (!phase) initial_windows[i]=v[i];
        if (v[i]==UINT32_MAX || initial_windows[i]!=v[i]) stable=false;
    }
#ifdef SRVROS_PRO112_BOARDID
    stable=stable && v[0]==0x18001000 && v[1]==0x18101000 && !v[2] && !v[3] && !v[4];
#endif
    stable=stable && !(v[0]&4095) && pci_read_config32(card,0x80)==v[0];
    if (phase<4)
        console_printf("pro112-selector: phase=%u w80=%x w70=%x w74=%x w78=%x w84=%x stable=%u writes=0\n",
            (uint64_t)phase,(uint64_t)v[0],(uint64_t)v[1],(uint64_t)v[2],
            (uint64_t)v[3],(uint64_t)v[4],(uint64_t)stable);
    return stable;
}
#endif

#ifdef SRVROS_PRO112_WINSWITCH
static bool window_set(uint32_t primary);
enum { PRIMARY=0x80, D11_PAGE=0x18001000, ROM_PAGE=0x1810a000 };
#ifdef SRVROS_PRO112_PCIEPI
/* PCIe Gen2 core 83c rev 1 from the validated Pro EROM. */
enum { TARGET_PAGE=0x18003000 };
#else
#define TARGET_PAGE ROM_PAGE
#endif
#endif

static bool check(unsigned phase, unsigned command) {
    const struct { uint8_t off; uint32_t value; } upstream[] = {
        {0,0x8c148086},{8,0x060400d5},{0x18,0x20200},{0x20,0xa060a040},
        {4,0x100007},{0x40,0x01428010},{0x48,port_device},{0x50,0x70110043}
    }, endpoint[] = {
        {0,0x43a014e4},{8,0x02800003},{0x2c,0x0134106b},
        {0x10,0xa0600004},{0x14,0},{0x18,0xa0400004},{0x1c,0},
        {0x34,0x48},{0x48,0xfe035801},{0x4c,0x4108},{0x58,0x806805},
        {0x68,0x44ac09},{0xac,0x20010},{0xbc,0x10110143}
    };
    for (unsigned i=0; i<sizeof upstream/sizeof upstream[0]; i++)
        if (pci_read_config32(port,upstream[i].off) != upstream[i].value) return false;
    for (unsigned i=0; i<sizeof endpoint/sizeof endpoint[0]; i++)
        if (pci_read_config32(card,endpoint[i].off) != endpoint[i].value) return false;
    uint32_t aer[7];
    for (unsigned i=0; i<7; i++) {
        if (!pci_read_extended_config32(card,0x100+4*i,&aer[i])) return false;
        if (!i && aer[0] != 0x13c10001) return false;
    }
    uint32_t status = pci_read_config32(card,0xb4), cmd = pci_read_config32(card,4);
#ifdef SRVROS_PRO112_HOLD
    if (phase && !pro112_hold_check(port,card,phase)) return false;
#endif
    if (phase<4) console_printf("pro112-fence-state: phase=%u command=%x device=%x ue=%x ce=%x us=%u\n",
        (uint64_t)phase,(uint64_t)cmd,(uint64_t)status,(uint64_t)aer[1],(uint64_t)aer[4],timer_monotonic_us());
#ifdef SRVROS_PRO112_SELECTOR
    if (!windows(phase)) return false;
#endif
#ifdef SRVROS_PRO112_WINSWITCH
    if (phase<4 && !window_set(D11_PAGE)) return false;
#endif
    return cmd == (0x08100000u | command) && status == 0x00123c10 &&
        aer[1] == 0x8000 && !aer[2] && aer[3] == 0x62030 &&
        aer[4] == 0x2000 && aer[5] == 0x2000 && aer[6] == 0xaf;
}

#ifdef SRVROS_PRO112_WINSWITCH
#include "pro112_winswitch.inc"
#endif

static bool run(bool ready, const char *cmdline) {
#if defined(SRVROS_PRO112_D11CLOCK) || defined(SRVROS_PRO112_HANDOFF)
    /* RP03 Correctable Error Detected differed between boots. Never
     * accept a transition within one boot or acknowledge the flag. */
    port_device=pro112_wlan_rp03_device();
#endif
    if (!ready || !recipe(cmdline) || !timer_reference_ready() || !pro112_aer_fence_ready(port_device) ||
        !remapper() || !route() || !check(0, INITIAL) ||
        pci_read_config16(card,0xb6) != 0x12 || pci_read_config16(card,4) != INITIAL) return false;
    /* Air fence: preserve MEM, clear MASTER, mask legacy INTx. Never touch
     * the adjacent status halfword. Permit no retry or automatic re-enable. */
#ifdef SRVROS_PRO112_HOLD
    if (!pro112_hold_begin(port,card)) return false;
    if (!pro112_hold_command(card,&writes)) return false;
#else
    writes++;
    pci_write_config16(card,4,FENCED);
#endif
    if (pci_read_config16(card,4) != FENCED) return false;
    for (unsigned i=0; i<1000; i++) {
        uint16_t status = pci_read_config16(card,0xb6);
        polls++;
        if ((status & ~PENDING) != 0x12) return false;
        if (!(status & PENDING))
            return check(1,FENCED) && timer_delay_us(20000) && check(2,FENCED);
        if (!timer_delay_us(10)) return false;
    }
    return false;
}

#ifdef SRVROS_PRO112_AERLOG
#include "pro112_aerlog.inc"
#endif

void pro112_fence_once(bool ready, const char *cmdline) {
    if (attempted) return;
    attempted = true;
    passed = run(ready,cmdline);
    console_printf("pro112-fence: writes=%u polls=%u held=%u attach=0\n",
        (uint64_t)writes,(uint64_t)polls,(uint64_t)passed);
#ifdef SRVROS_PRO112_AERLOG
    capture_header();
#ifdef SRVROS_PRO112_ROOTS
    extern void pro112_roots_once(bool);
    pro112_roots_once(passed);
#endif
#endif
#if defined(SRVROS_PRO112_WINSWITCH) && !defined(SRVROS_PRO112_EROM) && !defined(SRVROS_PRO112_PCIEPI)
    rehearse();
#endif
}

#ifdef SRVROS_PRO112_USBSTOP
#include "pro112_usb_stop.h"
static bool exit_fenced;
bool pro112_stop_fence(void) { return exit_fenced && writes==1; }
#endif
void pro112_fence_exit(void) {
    bool held = passed && check(3,FENCED);
#ifdef SRVROS_PRO112_USBSTOP
    exit_fenced=held;
#endif
#ifdef SRVROS_PRO112_WINSWITCH
    uint32_t final=held ? pci_read_config32(card,PRIMARY) : 0;
    bool restored=held && sw.ok && final==sw.saved && window_set(sw.saved);
    console_printf("pro112-switch-end: primary=%x writes=%u ok=%u\n",
        (uint64_t)final,(uint64_t)sw.stores,(uint64_t)restored);
#endif
    console_printf("pro112-fence-end: writes=%u held=%u restore=reset attach=0\n",
                   (uint64_t)writes,(uint64_t)held);
}

#ifdef SRVROS_PRO112_BARMAP
bool pro112_fence_held(void) {
    if (!passed || writes!=1 || !check(4,FENCED)) return false;
#if defined(SRVROS_PRO112_EROM) || defined(SRVROS_PRO112_PCIEPI)
    return window_set(D11_PAGE);
#else
    return true;
#endif
}
#endif
