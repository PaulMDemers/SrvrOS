#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_PRO112_HOLD
#define SRVROS_IOAPIC_HOST_TEST
#define SRVROS_PCI_HOST_TEST
#define SRVROS_X86_64_IO_H
#include <stdint.h>
static void outb(uint16_t port,uint8_t v) { (void)port;(void)v;assert(0); }
static void outw(uint16_t port,uint16_t v) { (void)port;(void)v;assert(0); }
static void outl(uint16_t port,uint32_t v) { (void)port;(void)v;assert(0); }
static uint32_t inl(uint16_t port) { (void)port;assert(0);return 0; }
#include "../kernel/src/arch/x86_64/pci.c"
#include "../kernel/src/arch/x86_64/ioapic.c"
#include "../kernel/diagnostics/pro112_route_hold.c"

static struct srv_acpi_mcfg_allocation mcfg={.present=true,.end_bus=2};
static struct acpi_ioapic_info apic={.present=true,.address=0xfec00000,.id=2};
static struct acpi_interrupt_source_override iso={.present=true,.source=9,.gsi=18};
static uint32_t registers[256],config[3*256*1024];
static unsigned stores,attempts,reported;
static struct pci_device port={.device=28,.function=2}, card={.bus=2};
uint64_t acpi_mcfg_allocation_count(void) { return 1; }
const struct srv_acpi_mcfg_allocation *acpi_mcfg_allocation_at(uint64_t i) { return i?NULL:&mcfg; }
const struct acpi_ioapic_info *acpi_ioapic(void) { return &apic; }
const struct acpi_interrupt_source_override *acpi_irq_override(uint8_t i) { return i==9?&iso:NULL; }
bool vmm_map_page(uint64_t a,uint64_t p,uint64_t f) { (void)a;(void)p;(void)f;return true; }
static unsigned route_reads,inject_at;
static uint32_t transient;
uint32_t ioapic_test_read(uint8_t reg) {
    if((reg==0x34 || reg==0x35) && ++route_reads==inject_at)
        return registers[reg]^transient;
    return registers[reg];
}
void ioapic_test_write(uint8_t reg,uint32_t value) { registers[reg]=value;stores++; }
void console_write(const char *text) { (void)text; }
void console_printf(const char *text,...) { if(!strncmp(text,"pro112-route:",13))reported++; }

static void reset(void) {
    /* Each trial simulates a new boot. Production has no force-release path. */
    memset(pci_reservations,0,sizeof pci_reservations);
    memset(held_routes,0,sizeof held_routes);
    held_count=0;
    route_pin=(struct ioapic_hold){0};
    pci_claims=0;
    route_claim=(struct pci_claim){0};
    devices[0]=card;
    devices[1]=port;
    device_count=2;
    active=lost=consumed=false;
    route_reads=inject_at=0;
    permit=NULL;
    reported=next=attempts=stores=0;
    ecam_available=true;
    ecam_virtual_base[0]=(uintptr_t)config;
    *pci_ecam_config32(2,0,0,4)=0x08100006;
    *pci_ecam_config32(2,0,0,0x58)=0x806805;
    *pci_ecam_config32(2,0,0,0x3c)=0x100;
    *pci_ecam_config32(0,28,2,0x80)=0x9005;
    registers[0x34]=0x10000;
    registers[0x35]=0;
}
static void start(void) {
    reset();
    assert(pro112_hold_begin(&port,&card));
    assert(pro112_hold_command(&card,&attempts) && attempts==1);
    assert(pci_read_config32(&card,4)==0x08100402);
    assert(pro112_hold_check(&port,&card,1));
}
static void refused(void) {
    assert(lost && !pro112_hold_check(&port,&card,2) && !pro112_hold_begin(&port,&card));
    assert(!pro112_hold_command(&card,&attempts) && attempts==1);
    assert(!stores && pci_read_config32(&card,4)==0x08100402 && reported==2);
}
static void shared_storage(void) {
    /* One changed read at each half of both samples, in all four
     * phases. Keep an unrelated storage level interrupt in service.
     * Neither the mismatched route nor its neighbour may be rewritten. */
    const struct pci_device usb={.device=20};
    for(unsigned word=0;word<16;word++)for(unsigned bit=0;bit<32;bit++) {
        reset();
        registers[0x30]=IOAPIC_REDIR_TRIGGER_LEVEL|(1u<<14)|41;
        registers[0x31]=0;
        inject_at=word+1;
        transient=1u<<bit;
        unsigned phase=word/4;
        pci_write_config16(&usb,4,0x406);
        bool ok=pro112_hold_begin(&port,&card);
        if(phase) {
            assert(ok && pro112_hold_command(&card,&attempts));
            for(unsigned i=1;i<=phase;i++) {
                ok=pro112_hold_check(&port,&card,i);
                if(i<phase)assert(ok);
            }
        }
        assert(!ok && lost && active && reported==phase && route_reads>=inject_at);
        assert(!pro112_hold_command(&card,&attempts) && attempts==(phase!=0));
        assert(!pro112_hold_check(&port,&card,phase) && !ioapic_mask_gsi(18,true));
        assert(!stores && registers[0x34]==MASKED && registers[0x35]==0);
        assert(registers[0x30]==(IOAPIC_REDIR_TRIGGER_LEVEL|(1u<<14)|41) && !registers[0x31]);
        assert(pci_read_config16(&usb,4)==0x406);
        assert(pci_read_config32(&card,4)==(phase?0x08100402:0x08100006));
    }
    puts("PASS 512 transient GSI 18 sample changes, GSI 16 in service and USB Command preserved");
}
int main(void) {
    registers[1]=23<<16;
    assert(ioapic_init());
    reset();
    struct pci_claim other={0};
    const struct pci_device *members[]={&port};
    assert(pci_claim_open(&other,members,1));
    assert(!pro112_hold_begin(&port,&card) && !pro112_hold_command(&card,&attempts));
    assert(!attempts && pci_claim_release(&other));
    shared_storage();
    start();
    struct pci_device usb={.device=20};
    pci_write_config16(&usb,4,0x406);
    assert(pci_read_config16(&usb,4)==0x406 && !lost);
    assert(ioapic_prepare_gsi(9,41,false,false));
    assert(pro112_hold_check(&port,&card,2) && pro112_hold_check(&port,&card,3));
    assert(reported==4 && !pro112_hold_command(&card,&attempts) && attempts==1);
    start();assert(!ioapic_init());refused();
    start();assert(!ioapic_mask_gsi(18,false));refused();
    start();assert(!ioapic_prepare_gsi(18,41,false,false));refused();
    start();assert(!ioapic_restore_masked_gsi(18,0x10000,0));refused();
    start();assert(!ioapic_route_isa_irq(9,41));refused();
    const struct pci_device targets[]={port,card,{.bus=2,.device=31,.function=7},
        {.device=31},{.device=31,.function=3},{.device=32},{.function=8}};
    for(unsigned i=0;i<sizeof targets/sizeof *targets;i++)for(unsigned off=0;off<256;off++) {
        start();pci_write_config8(&targets[i],off,1);refused();
        start();pci_write_config16(&targets[i],off,6);refused();
        start();pci_write_config32(&targets[i],off,6);refused();
    }
    volatile uint32_t *fields[]={registers+0x34,registers+0x35,pci_ecam_config32(0,28,2,0x80),
        pci_ecam_config32(2,0,0,0x58),pci_ecam_config32(2,0,0,0x3c)};
    for(unsigned i=0;i<5;i++)for(unsigned bit=0;bit<32;bit++) {
        reset();
        *fields[i]^=1u<<bit;
        assert(!pro112_hold_begin(&port,&card) && !pro112_hold_command(&card,&attempts) && !attempts);
        start();
        *fields[i]^=1u<<bit;
        assert(!pro112_hold_check(&port,&card,2));
        *fields[i]^=1u<<bit;
        refused();
    }
    reset();assert(!pro112_hold_command(&card,&attempts) && !attempts);
    reset();assert(pro112_hold_begin(&port,&card));
    ecam_available=false;
    assert(!pro112_hold_command(&card,&attempts) && !attempts);
    reset();apic.id=1;
    assert(!pro112_hold_begin(&port,&card) && !attempts);
    puts("PASS Pro route hold: 5376 PCI writes, 5 IOAPIC paths, 320 before/after bit changes, no retry");
}
