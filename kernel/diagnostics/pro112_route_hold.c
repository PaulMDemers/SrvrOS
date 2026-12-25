#include "pro112_route_hold.h"
#include <srvros/acpi.h>
#include <srvros/pci_claim.h>
#include <srvros/console.h>
#include "../src/arch/x86_64/ioapic.h"

/* DSDT PICM -> RP03.AR06 pin A and AR00 device 31 pin C both name
 * GSI 18. Observe an already masked input. Never program a shared line. */
enum { SHARED=18, MASKED=1u<<16 };
static volatile bool active,lost;
static struct pci_claim route_claim;
static struct ioapic_hold route_pin;
static const struct pci_device *permit;
static bool consumed;
static unsigned next;

static bool reject(void) {
#ifdef SRVROS_PRO112_PEERHOLD
    pro112_peer_fail();
#else
    lost=true;
    pci_claim_quarantine(&route_claim);
#endif
    return true;
}

#ifdef SRVROS_PRO112_PEERHOLD
#include "pro112_peer_hold.inc"
#endif

bool pro112_hold_pci_blocked(const struct pci_device *d) {
#ifdef SRVROS_PRO112_PEERHOLD
    if (started) {
        remember_error("pci", d ? (unsigned)(d->bus << 8 | d->device << 3 | d->function) : UINT32_MAX);
        return reject();
    }
#endif
    if(!active)return false;
    /* Cover the whole secondary bus, RP03, LPC/PIRQ and SMBus functions.
     * Reject malformed BDFs before they can alias these through ECAM. */
    if(d->device>31 || d->function>7 || d->bus==2 ||
       (!d->bus && ((d->device==28 && d->function==2) || d->device==31)))
        return reject();
    return false;
}

bool pro112_hold_irq_blocked(uint32_t gsi) {
#ifdef SRVROS_PRO112_PEERHOLD
    if (started) {
        remember_error("irq", gsi);
        return reject();
    }
#endif
    return active && (gsi==SHARED || gsi==UINT32_MAX) && reject();
}

static bool sample(const struct pci_device *port,const struct pci_device *card,unsigned phase) {
    const struct acpi_ioapic_info *info=acpi_ioapic();
    if(!info || !info->present || info->address!=0xfec00000 || info->gsi_base || info->id!=2 ||
       !port || port->bus || port->device!=28 || port->function!=2 ||
       !card || card->bus!=2 || card->device || card->function)return false;
    for(unsigned pass=0;pass<2;pass++) {
        bool held=(!phase && !pass) ? ioapic_hold_gsi(&route_pin,SHARED,MASKED,0)
                                    : ioapic_hold_check(&route_pin);
        if(!held ||
           pci_read_config32(port,0x80)!=0x9005 || pci_read_config32(card,0x58)!=0x806805 ||
           pci_read_config32(card,0x3c)!=0x100 ||
           pci_read_config16(card,4)!=(phase?0x402:6))return false;
    }
    return true;
}

bool pro112_hold_check(const struct pci_device *port,const struct pci_device *card,unsigned phase) {
#ifdef SRVROS_PRO112_PEERHOLD
    if (port != held_port || card != held_card || !intact()) return pro112_peer_fail();
#endif
    if(!active || lost || pci_claim_state(&route_claim)!=PCI_CLAIMED || (phase && !consumed) || phase!=next || phase>3 || !sample(port,card,phase) || lost) {
        reject();
        return false;
    }
    next++;
    console_printf("pro112-route: phase=%u gsi=18 masked=1 msi=0 rp_msi=0 denied=0\n",(uint64_t)phase);
    return !lost;
}

bool pro112_hold_begin(const struct pci_device *port,const struct pci_device *card) {
    if(active) {
        reject();
        return false;
    }
#ifdef SRVROS_PRO112_PEERHOLD
    if (snapshots != 2 || !intact()) return pro112_peer_fail();
#else
    const struct pci_device *members[]={card,port};
    if(!pci_claim_open(&route_claim,members,2)) {
        active=lost=true;
        return false;
    }
#endif
    active=true;
    if(!pro112_hold_check(port,card,0))return false;
    permit=card;
    return true;
}

bool pro112_hold_take(const struct pci_device *card) {
#ifdef SRVROS_PRO112_PEERHOLD
    if (snapshots != 2 || !intact() || !card || card != permit || !active || consumed || next != 1)
        return pro112_peer_fail();
#endif
    if(!card || !active || lost || pci_claim_state(&route_claim)!=PCI_CLAIMED || consumed || card!=permit || next!=1) {
        reject();
        return false;
    }
    consumed=true;
    permit=0;
    return true;
}

#ifdef SRVROS_PRO112_USBSTOP
#include "pro112_usb_stop.h"
#ifdef SRVROS_PRO112_DRAINCHECK
/* Only the interval after the third census and before the logger. */
bool pro112_drain_hold(void) {
    if (!active || !consumed || next!=3 || snapshots!=3 || usb_checked || usb_skipped ||
        first_error || !intact() || !sample(held_port,held_card,2) || !intact())
        return pro112_peer_fail();
    return true;
}
#endif
bool pro112_stop_guard(void) {
    if (!active || !consumed || next!=4 || snapshots!=4 || !usb_checked || !usb_skipped ||
        first_error || !intact() || !pro112_stop_irq() ||
        !sample(held_port,held_card,3) || !intact()) return pro112_peer_fail();
    return true;
}
#endif
