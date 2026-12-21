/* Host RAM only. No I/O port fallback is allowed even on rejected reads. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SRVROS_X86_64_IO_H
#define SRVROS_PCI_HOST_TEST
static void outl(uint16_t p, uint32_t v) { (void)p; (void)v; abort(); }
static void outw(uint16_t p, uint16_t v) { (void)p; (void)v; abort(); }
static void outb(uint16_t p, uint8_t v) { (void)p; (void)v; abort(); }
static uint32_t inl(uint16_t p) { (void)p; abort(); }
#include "../kernel/src/arch/x86_64/pci.c"

static struct srv_acpi_mcfg_allocation mcfg = {
    .present=true, .pci_segment=0, .start_bus=0, .end_bus=0x9b, .base_address=0xe0000000
};
static unsigned count=1;
uint64_t acpi_mcfg_allocation_count(void) { return count; }
const struct srv_acpi_mcfg_allocation *acpi_mcfg_allocation_at(uint64_t i) {
    return i<count ? &mcfg : NULL;
}

static uint32_t ram[0x300000/4];
static uint32_t saved[sizeof ram / sizeof ram[0]];
static struct pci_device card={.bus=2, .device=0, .function=0};

static void refuse(void) {
    uint32_t value=0xdeadbeef;
    assert(!pci_read_extended_config32(&card,0x104,&value) && value==0xdeadbeef);
}

int main(void) {
    uint32_t *ep=&ram[0x200000/4];
    ecam_available=true;
    ecam_virtual_base[0]=(uintptr_t)ram;
    ep[4/4]=0x08100402;
    ep[0x10/4]=0xa0600004;
    ep[0x104/4]=0x8000;
    ep[0x110/4]=0x2000;
    for (unsigned i=0x100;i<=0xffc;i+=4)
        if (!ep[i/4]) ep[i/4]=0x55000000+i;
    memcpy(saved,ram,sizeof ram);
    /* Check all uint16_t offsets, including the entire invalid range. */
    for (unsigned i=0;i<65536;i++) {
        uint32_t value=0xdeadbeef;
        bool ok=i>=0x100 && i<=0xffc && !(i&3);
        assert(pci_read_extended_config32(&card,i,&value)==ok);
        assert(value==(ok ? ep[i/4] : 0xdeadbeef));
    }
    ecam_available=false; refuse(); ecam_available=true;
    ecam_virtual_base[0]=0; refuse(); ecam_virtual_base[0]=(uintptr_t)ram;
    mcfg.present=false; refuse(); mcfg.present=true;
    mcfg.pci_segment=1; refuse(); mcfg.pci_segment=0;
    mcfg.end_bus=1; refuse(); mcfg.end_bus=0x9b;
    count=2; ecam_virtual_base[1]=(uintptr_t)ram; refuse(); count=1;
    card.device=32; refuse(); card.device=0;
    card.function=8; refuse(); card.function=0;
    assert(!memcmp(saved,ram,sizeof ram));
    /* Negative demonstration only: 8-bit conventional offsets alias the
       command/status and BAR0 slots. Test read routing without any store. */
    assert(pci_read_config32(&card,(uint8_t)0x104)==0x08100402);
    assert(pci_read_config32(&card,(uint8_t)0x110)==0xa0600004);
    _Static_assert(_Generic(&pci_write_config32,
        void (*)(const struct pci_device *,uint8_t,uint32_t):1, default:0),
        "Reassess conventional write interface");
    assert(!memcmp(saved,ram,sizeof ram));
    puts("Pro11,2 PCI: 65536 offsets, ECAM guards, conventional aliases, RAM unchanged");
}
