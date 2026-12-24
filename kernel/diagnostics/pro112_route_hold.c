#include "pro112_route_hold.h"
#include <srvros/acpi.h>
#include <srvros/console.h>
#include "../src/arch/x86_64/ioapic.h"

/* DSDT PICM -> RP03.AR06 pin A and AR00 device 31 pin C both name
 * GSI 18. Observe an already masked input. Never program a shared line. */
enum { SHARED=18, MASKED=1u<<16 };
static volatile bool active,lost;
static const struct pci_device *permit;
static bool consumed;
static unsigned next;

static bool reject(void) {
    lost=true;
    return true;
}

bool pro112_hold_pci_blocked(const struct pci_device *d) {
    if(!active)return false;
    /* Cover the whole secondary bus, RP03, LPC/PIRQ and SMBus functions.
     * Reject malformed BDFs before they can alias these through ECAM. */
    if(d->device>31 || d->function>7 || d->bus==2 ||
       (!d->bus && ((d->device==28 && d->function==2) || d->device==31)))
        return reject();
    return false;
}

bool pro112_hold_irq_blocked(uint32_t gsi) {
    return active && (gsi==SHARED || gsi==UINT32_MAX) && reject();
}

static bool sample(const struct pci_device *port,const struct pci_device *card,unsigned phase) {
    const struct acpi_ioapic_info *info=acpi_ioapic();
    uint32_t low,high;
    if(!info || !info->present || info->address!=0xfec00000 || info->gsi_base || info->id!=2 ||
       !port || port->bus || port->device!=28 || port->function!=2 ||
       !card || card->bus!=2 || card->device || card->function)return false;
    for(unsigned pass=0;pass<2;pass++) {
        if(!ioapic_read_gsi(SHARED,&low,&high) || low!=MASKED || high ||
           pci_read_config32(port,0x80)!=0x9005 || pci_read_config32(card,0x58)!=0x806805 ||
           pci_read_config32(card,0x3c)!=0x100 ||
           pci_read_config16(card,4)!=(phase?0x402:6))return false;
    }
    return true;
}

bool pro112_hold_check(const struct pci_device *port,const struct pci_device *card,unsigned phase) {
    if(!active || lost || (phase && !consumed) || phase!=next || phase>3 || !sample(port,card,phase) || lost) {
        lost=true;
        return false;
    }
    next++;
    console_printf("pro112-route: phase=%u gsi=18 masked=1 msi=0 rp_msi=0 denied=0\n",(uint64_t)phase);
    return !lost;
}

bool pro112_hold_begin(const struct pci_device *port,const struct pci_device *card) {
    if(active) {
        lost=true;
        return false;
    }
    active=true;
    if(!pro112_hold_check(port,card,0))return false;
    permit=card;
    return true;
}

bool pro112_hold_take(const struct pci_device *card) {
    if(!card || !active || lost || consumed || card!=permit || next!=1) {
        lost=true;
        return false;
    }
    consumed=true;
    permit=0;
    return true;
}
