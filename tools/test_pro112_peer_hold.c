/* Use the actual PCI, I/O APIC, census and route guards on RAM apertures. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#define SRVROS_PRO112_HOLD
#define SRVROS_PRO112_CENSUS
#define SRVROS_PRO112_PEERHOLD
#define SRVROS_IOAPIC_HOST_TEST
#define SRVROS_PCI_HOST_TEST
#define SRVROS_X86_64_IO_H
#include <srvros/ecam_boot.h>
static void outb(uint16_t p, uint8_t v) { (void)p; (void)v; assert(0); }
static void outw(uint16_t p, uint16_t v) { (void)p; (void)v; assert(0); }
static void outl(uint16_t p, uint32_t v) { (void)p; (void)v; assert(0); }
static uint32_t inl(uint16_t p) { (void)p; assert(0); return 0; }
#include "../kernel/src/arch/x86_64/pci.c"
#include "../kernel/src/arch/x86_64/ioapic.c"
#include "../kernel/diagnostics/pro112_route_hold.c"
#include "../kernel/diagnostics/pro112_census.c"
#include "../kernel/src/intel_boot_claim.c"
#include "../kernel/src/drivers/intel_gfx.c"

static struct ecam_boot_result boot = {
    .state=ECAM_ACTIVE, .adoptions=1, .invalidations=ECAM_BOOT_GRANULES
};
static struct srv_acpi_mcfg_allocation allocation = {
    .present=true, .end_bus=155, .base_address=ECAM_BOOT_PA
};
static struct acpi_ioapic_info apic = {.present=true, .address=0xfec00000, .id=2};
static uint32_t regs[256], config[8 * 256 * 1024];
static unsigned writes, maps;
static uint64_t now;
static bool emit;
#ifdef SRVROS_PRO112_IRQQUIET
#include "test_pro112_irq_quiet.inc"
#endif
const struct ecam_boot_result *vmm_ecam_boot_result(void) { return &boot; }
uint64_t acpi_mcfg_allocation_count(void) { return 1; }
const struct srv_acpi_mcfg_allocation *acpi_mcfg_allocation_at(uint64_t i) { return i ? NULL : &allocation; }
const struct acpi_ioapic_info *acpi_ioapic(void) { return &apic; }
const struct acpi_interrupt_source_override *acpi_irq_override(uint8_t i) { (void)i; return NULL; }
bool vmm_map_page(uint64_t a,uint64_t p,uint64_t f) {
    assert(a == INTEL_GFX_MMIO_VIRTUAL + 4096*maps && p == 0xa0000000u + 4096*maps);
    assert(f == (VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE));
    maps++;
    return true;
}
uint32_t ioapic_test_read(uint8_t reg) { return regs[reg]; }
void ioapic_test_write(uint8_t reg,uint32_t value) { (void)reg; (void)value; assert(0); }
bool timer_reference_ready(void) { return true; }
uint64_t timer_monotonic_us(void) { return ++now; }
void console_write(const char *s) {
    if (emit && !strncmp(s, "pro112-peer-usb:", 16)) fputs(s, stdout);
}
void console_printf(const char *fmt, ...) {
    if (!emit || !strncmp(fmt,"pro112-route:",13)) return;
    va_list ap;
    va_start(ap,fmt);
    for (; *fmt; ++fmt) {
        if (*fmt=='%') {
            assert(*++fmt=='u');
            printf("%llu",(unsigned long long)va_arg(ap,uint64_t));
        } else putchar(*fmt);
    }
    va_end(ap);
}

static uint32_t *space(unsigned rid) { return config + rid * 1024; }

static void reset(void) {
    memset(&intel_boot_state,0,sizeof intel_boot_state);
    memset(&gpu,0,sizeof gpu);
    init_ready=init_attempted=false;
#ifdef SRVROS_PRO112_IRQQUIET
    reset_irq();
#endif
#ifdef SRVROS_PRO112_USBDMA
    memset(&usb_command,0,sizeof usb_command);
#endif
    maps=0;
    first_error=NULL;
    first_source=0;
    usb_checked=false;
    memset(held_routes,0,sizeof held_routes);
    memset(pci_reservations,0,sizeof pci_reservations);
    memset(groups,0,sizeof groups);
    memset(inputs,0,sizeof inputs);
    route_claim=(struct pci_claim){0};
    route_pin=(struct ioapic_hold){0};
    pci_claims=pci_writers=held_count=next_phase=next=snapshots=writes=0;
    started=acquired=usb_skipped=active=lost=consumed=false;
    host_usb=held_card=held_port=permit=NULL;
    ioapic=regs;
    max_redirection_entry=23;
    for (unsigned i=0; i<24; i++) {
        regs[16+2*i]=i==4 && SERIAL_VECTOR != 0 ? SERIAL_VECTOR : MASKED;
        regs[17+2*i]=0;
    }
    now=95000;
    device_count=23;
    ecam_available=true;
    ecam_virtual_base[0]=(uintptr_t)config;
    devices[2]=(struct pci_device){.device=2,.vendor_id=0x8086,.device_id=0xd26,
                                   .class_code=3,.revision=8,.bar={0xa0000004}};
    space(0x10)[1]=7;
    for (unsigned i=0; i<COUNT; i++) {
        const struct peer *p=&peers[i];
        const struct observation *e=&expected[i];
        devices[i+(i>=2)]=(struct pci_device){.bus=p->rid>>8, .device=(p->rid>>3)&31, .function=p->rid&7,
            .vendor_id=p->id, .device_id=p->id>>16, .header_type=p->bridge, .interrupt_pin=p->pin};
        uint32_t *c=space(p->rid);
        memset(c,0,256);
        c[0]=p->id;
        c[1]=e->command | (p->first ? 1u<<20 : 0);
        c[3]=p->bridge<<16;
        c[6]=e->buses;
        c[13]=p->first;
        c[15]=p->pin<<8 | e->line;
        if (!p->first) continue;
        unsigned link=e->pending ? 0xb0 : 0;
        if (e->pending) c[0xb0/4]=(e->msix ? 0xc000 : 0) | 0x10;
        if (e->msix) c[0xc0/4]=0x11;
        c[p->first/4]=e->msi ? (link<<8 | 5) : 1;
    }
    space(0xe2)[0x40/4]=0x8010;
    space(0xe2)[0x80/4]=0x9005;
    space(0xe2)[0x90/4]=1;
    space(0x200)[1]=0x08100006;
    space(0x200)[0x48/4]=0x5801;
    space(0x200)[0x58/4]=0x806805;
    space(0x200)[0x68/4]=0xb009;
}

#ifdef SRVROS_PRO112_USBDMA
static bool approved;
bool pro112_dma_take(const struct pci_device *d) { return d==host_usb && approved; }
static void test_dma_store(void) {
    uint32_t *usb=space(0xa0),original=usb[1];
    struct pci_device copy=*host_usb;
    unsigned count=0;
    for (unsigned i=0;i<8;i++) {
        memset(&usb_command,0,sizeof usb_command);
        approved=i!=0;
        if (i==1) usb[0]^=1;
        if (i==2) usb[1]^=4;
        if (i==3) usb[1]|=1u<<19;
        if (i==4) ecam_available=false;
        if (i==5) boot.invalidations=0;
        if (i==6) usb[1]|=1u<<30;
        uint32_t before=usb[1];
        assert(!pro112_dma_disable(i==7 ? &copy : host_usb,&count));
        assert(!count && !pro112_dma_fenced() && usb[1]==before);
        usb[0]=0x8c318086;
        usb[1]=original;
        ecam_available=true;
        boot.invalidations=ECAM_BOOT_GRANULES;
        assert(!pro112_dma_disable(host_usb,&count) && !count);
    }
    memset(&usb_command,0,sizeof usb_command);
    usb[1]|=1u<<25;
    assert(pro112_dma_disable(host_usb,&count) && count==1 && pro112_dma_fenced());
    assert(usb[1]==((original|1u<<25)&~4u) && pro112_stop_peers());
    assert(pro112_dma_intact(host_usb) && !pro112_dma_intact(&copy));
    for (unsigned bit=0;bit<32;bit++) {
        usb[1]^=1u<<bit;
        assert(!pro112_dma_intact(host_usb));
        usb[1]^=1u<<bit;
    }
    count=0;
    assert(!pro112_dma_disable(host_usb,&count) && !count && writes==1);
    assert(space(0x200)[1]==0x08100402 && (uint16_t)space(0x400)[1]==6);
    puts("PASS one USB Command halfword, PCI status and SATA unchanged, no retry or alias");
}

#endif
static void ready(void) {
    reset();
    assert(pro112_census(0) && acquired && held_count==24 && pci_claims==4);
    now=301500;
    assert(pro112_census(1));
    assert(pro112_hold_begin(held_port,held_card));
}

static void fenced(void) {
    ready();
    assert(pro112_hold_command(held_card,&writes) && writes==1);
    assert(space(0x200)[1]==0x08100402);
    assert(pro112_hold_check(held_port,held_card,1));
    assert(pro112_hold_check(held_port,held_card,2));
    now=330000;
    assert(pro112_census(2));
#ifdef SRVROS_PRO112_DRAINCHECK
    assert(pro112_drain_hold());
#endif
}

int main(int argc,char **argv) {
#ifdef SRVROS_PRO112_DRAINCHECK
    ready();
    assert(!pro112_drain_hold() && lost);
    fenced();
    space(0x200)[1]^=4;
    assert(!pro112_drain_hold() && lost);
    fenced();
    pci_write_config16(host_usb,4,6);
    assert(!pro112_drain_hold() && lost);
    puts("PASS drain inventory only after WLAN fence and before xHCI startup");
#endif
    /* Reproduce the original trial's unexpected legacy display path.
     * Even setting existing bits is a write request and must poison the hold. */
    fenced();
    assert(intel_boot_select(INTEL_BOOT_LEGACY));
    pci_write_config16(host_usb,4,6);
    assert(usb_skipped && intact() && !lost);
    assert(intel_gfx_init() && intel_boot_claimed_client()==INTEL_BOOT_LEGACY && maps==4);
    assert(lost && space(0x10)[1]==7 && !pro112_hold_check(held_port,held_card,3));
    assert(!strcmp(first_error,"pci") && first_source==0x10);
    assert(!pro112_census(3) && writes==1 && space(0x200)[1]==0x08100402);
    if (argc==1) puts("PASS reproduced legacy graphics Command rejection after xHCI, held=0");
    fenced();
    assert(intel_boot_select(INTEL_BOOT_LEGACY));
    pci_write_config16(host_usb,4,6);
    pro112_peer_after_usb();
    assert(lost && !usb_checked && !strcmp(first_error,"display"));
    fenced();
    assert(intel_boot_select(INTEL_BOOT_BLOCKED));
    pro112_peer_after_usb();
    assert(lost && !usb_checked && !strcmp(first_error,"usb"));
    emit=argc==2 && !strcmp(argv[1],"--fixture");
    fenced();
    assert(intel_boot_select(INTEL_BOOT_BLOCKED));
    pci_write_config16(host_usb,4,6);
    assert(usb_skipped && !lost && intact());
    pro112_peer_after_usb();
    assert(usb_checked && !first_error && !lost && !intel_boot_claimed_client());
    assert(!intel_boot_select(INTEL_BOOT_LEGACY) && !intel_gfx_init() && !maps && intact());
#ifdef SRVROS_PRO112_USBSTOP
    pro112_init_begin();
    page_miss(GDT_USER_CODE,4);
    dispatch(32);
    page_miss(GDT_USER_CODE,6);
    pro112_init_end(true);
    assert(watch.init.reads==1 && watch.init.writes==1 && watch.init.returned==2 && intact());
#endif
#ifdef SRVROS_PRO112_IRQQUIET
    dispatch(32);
    pro112_peer_before_log();
    assert(!lost);
    dispatch(128);
    dispatch(32);
#endif
    assert(pro112_hold_check(held_port,held_card,3));
    now=2816000;
    assert(pro112_census(3));
    if (emit) return 0;
#ifdef SRVROS_PRO112_USBSTOP
    assert(pro112_stop_peers() && pro112_stop_guard());
#ifdef SRVROS_PRO112_USBDMA
    test_dma_store();
#endif
    banks[2].irr=1;
    assert(!pro112_stop_guard() && lost && !pro112_stop_peers());
    banks[2].irr=0;
    assert(!pro112_stop_guard() && writes==1);
    puts("PASS post-log PCI and IRQ guard, unexpected queued interrupt quarantined");
    test_misses();
    reset_irq(); /* Begin the independent dispatch tests with a fresh host fixture. */
#endif
#ifdef SRVROS_PRO112_IRQQUIET
    test_irq();
    ready();
    dispatch(96);
    assert(!pro112_hold_command(held_card,&writes) && !writes && lost);
    assert(!strcmp(first_error,"interrupt") && first_source==96);
    ready();
    __wrap_irq1_legacy_dispatch();
    assert(!pro112_hold_command(held_card,&writes) && !writes && first_source==9);
    fenced();
    assert(intel_boot_select(INTEL_BOOT_BLOCKED));
    pci_write_config16(host_usb,4,6);
    pro112_peer_after_usb();
    dispatch(32);
    pro112_peer_before_log();
    dispatch(255);
    assert(!pro112_hold_check(held_port,held_card,3) && lost && writes==1);
    fenced();
    assert(!pro112_census(3));
#endif
    assert(writes==1 && held_count==25 && !pro112_hold_command(held_card,&writes));
    for (unsigned i=0;i<COUNT;i++) {
        ready();
        const struct pci_device *d=member(i);
        struct pci_claim clone={0};
        assert(!pci_claim_open(&clone,&d,1));
        assert(!pci_begin_write(d));
        uint32_t old=pci_read_config32(d,4);
        pci_write_config32(d,4,0xffffffff);
        pci_write_config16(d,4,0);
        pci_write_config8(d,4,0xff);
        assert(lost && old==pci_read_config32(d,4) && !pro112_hold_command(held_card,&writes) && !writes);
        reset();
        space(peers[i].rid)[1]^=4;
        assert(!pro112_census(0) && !pro112_census(0) && !writes);
        assert(pci_claim_state(&route_claim)==PCI_QUARANTINED);
        for (unsigned g=0;g<GROUPS;g++) {
            assert(pci_claim_state(&groups[g])==PCI_QUARANTINED);
            assert(!pci_claim_release(&groups[g]));
        }
        fenced();
        space(peers[i].rid)[1]^=4;
        pci_write_config16(host_usb,4,6);
        assert(intel_boot_select(INTEL_BOOT_BLOCKED));
        pro112_peer_after_usb();
        if (!lost) (void)pro112_hold_check(held_port,held_card,3);
        assert(!pro112_census(3) && writes==1 && lost);
    }
    for (unsigned i=0;i<24;i++) {
        ready();
        assert(!ioapic_mask_gsi(i,true) && lost && !writes);
        for (unsigned bit=0;bit<64;bit++) {
            ready();
            regs[16+2*i+bit/32]^=1u<<(bit%32);
            if (i==4 && SERIAL_VECTOR != 0 && bit==12) { assert(intact()); continue; } /* transient serial delivery */
            assert(!pro112_hold_command(held_card,&writes) && !writes);
            assert(!strcmp(first_error,"input") && first_source==i);
            regs[16+2*i+bit/32]^=1u<<(bit%32);
            assert(!pro112_hold_command(held_card,&writes) && !writes);
        }
    }
    reset(); pci_writers=1;
    assert(!pro112_census(0) && !writes);
    reset(); regs[16+23*2]=0;
    assert(!pro112_census(0) && pci_claims==4 && held_count==23 && !writes);
    reset(); space(0x700)[0xc0/4]|=1u<<31;
    assert(!pro112_census(0));
    ready(); assert(!ioapic_init() && lost);
    ready(); assert(!pro112_hold_command(held_port,&writes) && !pro112_hold_command(held_card,&writes) && !writes);
    fenced(); space(0xa0)[0]^=1; pci_write_config16(host_usb,4,6); assert(lost && !usb_skipped);
    ready(); pci_write_config16(host_usb,4,6); assert(lost && !usb_skipped);
    fenced(); struct pci_device copy=*host_usb;
    pci_write_config16(&copy,4,6); assert(lost && !usb_skipped);
    fenced(); pci_write_config16(host_usb,4,0x406); assert(lost && !usb_skipped);
    fenced(); pci_write_config16(host_usb,4,6); pci_write_config16(host_usb,4,6);
    assert(lost && usb_skipped && writes==1);
    puts("PASS 22 PCI functions, 24 input holds, all 1536 route bits, single Command change and USB no-op");
}
