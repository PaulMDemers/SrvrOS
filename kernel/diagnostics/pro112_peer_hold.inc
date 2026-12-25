/* Private single-boot-CPU Pro trial only. No release, device enable,
 * interrupt store or DMA transition. Retain even partial acquisitions. */
#include <srvros/intel_boot_claim.h>
#ifdef SRVROS_PRO112_IRQQUIET
#include "pro112_irq_quiet.h"
enum { SERIAL_VECTOR=0, MASKED_INPUTS=24 };
#else
enum { SERIAL_VECTOR=36, MASKED_INPUTS=23 };
#endif

enum { PEERS = 22, INPUTS = 24, OTHERS = PEERS - 2,
       GROUPS = (OTHERS + PCI_CLAIM_MEMBERS - 1) / PCI_CLAIM_MEMBERS };
static struct pci_claim groups[GROUPS];
static struct ioapic_hold inputs[INPUTS];
static const struct pci_device *host_usb, *held_card, *held_port;
static bool started, acquired, usb_skipped;
static unsigned snapshots;
static bool usb_checked;
static const char *first_error;
static unsigned first_source;

/* Latch the first reason without logging from a PCI or interrupt path. */
static void remember_error(const char *reason, unsigned source) {
    if (!first_error) {
        first_error = reason;
        first_source = source;
    }
}

void pro112_peer_report_failure(void) {
    console_printf("pro112-peer-failure: reason=%s source=%u pairs=%u route_checks=%u usb_skipped=%u usb_checked=%u policy=%u client=%u\n",
                   first_error ? first_error : "sequence", (uint64_t)first_source,
                   (uint64_t)snapshots, (uint64_t)next, (uint64_t)usb_skipped, (uint64_t)usb_checked,
                   (uint64_t)intel_boot_policy(), (uint64_t)intel_boot_claimed_client());
}

bool pro112_peer_fail(void) {
    remember_error("sequence", 0);
    lost = true;
    pci_claim_quarantine(&route_claim);
    for (unsigned i=0; i<GROUPS; i++) pci_claim_quarantine(&groups[i]);
    return false;
}

static bool intact(void) {
#ifdef SRVROS_PRO112_IRQQUIET
    if (!pro112_irq_intact()) {
        remember_error("interrupt", pro112_irq_first());
        return false;
    }
#endif
    if (!acquired || lost || pci_device_count() != PEERS + 1 ||
        pci_claim_state(&route_claim) != PCI_CLAIMED) return false;
    for (unsigned i=0; i<GROUPS; i++)
        if (pci_claim_state(&groups[i]) != PCI_CLAIMED) return false;
    for (unsigned i=0; i<INPUTS; i++)
        if (!ioapic_hold_check(&inputs[i])) {
            remember_error("input", i);
            return false;
        }
    return !lost;
}

bool pro112_peer_start(const struct pci_device *const *devices, unsigned count) {
    if (started || active || lost || !devices || count != PEERS) return pro112_peer_fail();
    started = true;
    const struct pci_device *rest[OTHERS];
    unsigned n = 0;
    for (unsigned i=0; i<PEERS; i++) {
        const struct pci_device *d = devices[i];
        if (!d || d != pci_device_at(i+(i>=2))) return pro112_peer_fail();
        unsigned rid = (d->bus << 8) | (d->device << 3) | d->function;
        if (rid == 0x200) held_card = d;
        else if (rid == 0xe2) held_port = d;
        else {
            if (rid == 0xa0) host_usb = d;
            if (n >= OTHERS) return pro112_peer_fail();
            rest[n++] = d;
        }
    }
    const struct pci_device *pair[] = {held_card, held_port};
    if (n != OTHERS || !host_usb || !held_card || !held_port ||
        !pci_claim_open(&route_claim, pair, 2)) return pro112_peer_fail();
    for (unsigned i=0; i<GROUPS; i++) {
        unsigned at = i * PCI_CLAIM_MEMBERS, size = OTHERS - at;
        if (size > PCI_CLAIM_MEMBERS) size = PCI_CLAIM_MEMBERS;
        if (!pci_claim_open(&groups[i], rest + at, size)) return pro112_peer_fail();
    }
    /* Only the original recipe keeps the serial route. GSI 18 also
     * gets its independent route-hold key at entry. */
    const struct acpi_ioapic_info *info = acpi_ioapic();
    if (!info || !info->present || info->id != 2 || info->address != 0xfec00000 ||
        info->gsi_base) return pro112_peer_fail();
    for (unsigned i=0; i<INPUTS; i++)
        if (!ioapic_hold_gsi(&inputs[i], i, i == 4 && SERIAL_VECTOR != 0 ? SERIAL_VECTOR : MASKED, 0)) return pro112_peer_fail();
    acquired = true;
    if (!intact()) return pro112_peer_fail();
    return true;
}

bool pro112_peer_snapshot(unsigned phase) {
    static const unsigned route_checks[] = {0, 0, 3, 4};
    if (phase >= 4 || snapshots != phase || next != route_checks[phase] ||
        (phase >= 2) != consumed || (phase == 3) != usb_skipped ||
        (phase == 3) != usb_checked || !intact()) return pro112_peer_fail();
#ifdef SRVROS_PRO112_IRQQUIET
    if (!pro112_irq_check(phase==3 ? 4 : phase)) return pro112_peer_fail();
#endif
    snapshots++;
    console_printf("pro112-peerhold: phase=%u claims=22 inputs=24 masked=%u serial=%u usb_skipped=%u\n",
                   (uint64_t)phase, (uint64_t)MASKED_INPUTS, (uint64_t)SERIAL_VECTOR, (uint64_t)usb_skipped);
    return true;
}

/* Normal xHCI initialization requests the already observed Command word.
 * Suppress just that redundant store. No aliased or copied descriptors. */
bool pro112_peer_skip(const struct pci_device *d, uint8_t off, uint16_t value) {
    if (!started || !d || d != host_usb || off != 4 || value != 6) return false;
    uint32_t command, id;
    if (usb_skipped || snapshots != 3 || !intact() ||
        !pro112_census_read(d, 0, &id) || id != 0x8c318086 ||
        !pro112_census_read(d, 4, &command) || (uint16_t)command != value) return reject();
    usb_skipped = true;
    return true;
}

/* Called once, immediately after xHCI and before legacy graphics startup. */
void pro112_peer_after_usb(void) {
    if (intel_boot_policy() != INTEL_BOOT_BLOCKED || intel_boot_claimed_client())
        remember_error("display", intel_boot_policy());
    if (first_error || snapshots != 3 || next != 3 || !usb_skipped || usb_checked || !intact()) {
        remember_error("usb", 0xa0);
        pro112_peer_fail();
        pro112_peer_report_failure();
        return;
    }
    usb_checked = true;
    console_write("pro112-peer-usb: claims=22 inputs=24 usb_skipped=1 policy=3 client=0\n");
}

#ifdef SRVROS_PRO112_IRQQUIET
void pro112_peer_before_log(void) {
    if (snapshots!=3 || next!=3 || !usb_checked || !intact() || !pro112_irq_check(3)) {
        remember_error("prelog", 0);
        pro112_peer_fail();
        pro112_peer_report_failure();
    }
}
#endif
