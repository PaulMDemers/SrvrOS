/* Only the PCI transport and enumerated inventory are synthetic. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pci_claim.h>
#define SRVROS_PCI_HOST_TEST
#define SRVROS_X86_64_IO_H
static unsigned legacy_stores;
static void (*on_store)(void);
static void outl(uint16_t p, uint32_t v) {
    (void)v;
    if (p == 0xcf8) return;
    assert(p == 0xcfc);
    ++legacy_stores;
    if (on_store) on_store();
}
static void outw(uint16_t p, uint16_t v) {
    assert(p == 0xcfc || p == 0xcfe);
    outl(0xcfc,v);
}
static void outb(uint16_t p, uint8_t v) {
    assert(p >= 0xcfc && p <= 0xcff);
    outl(0xcfc,v);
}
static uint32_t inl(uint16_t p) { assert(p == 0xcfc); return 0; }
#include "../kernel/src/arch/x86_64/pci.c"
static struct srv_acpi_mcfg_allocation aperture = {.present=true, .end_bus=4};
static uint32_t ecam_words[5*256*1024];
uint64_t acpi_mcfg_allocation_count(void) { return 1; }
const struct srv_acpi_mcfg_allocation *acpi_mcfg_allocation_at(uint64_t i) { return i ? NULL : &aperture; }
static void inventory(void) {
    devices[0]=(struct pci_device){.bus=2,.vendor_id=0x14e4,.device_id=0x43a0};
    devices[1]=(struct pci_device){.device=28,.function=2,.vendor_id=0x8086,.device_id=0x8c14};
    devices[2]=(struct pci_device){.device=20,.vendor_id=0x8086,.device_id=0x8c31};
    devices[3]=(struct pci_device){.bus=4,.vendor_id=0x144d,.device_id=0x1600};
    device_count=4;
    ecam_virtual_base[0]=(uintptr_t)ecam_words;
    ecam_available=true;
}
