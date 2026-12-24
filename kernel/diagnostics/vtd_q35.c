/* Linked only into the disposable Q35 test kernel. Stop before any
 * ordinary device drivers start. No native firmware takeover. */
#include <limine.h>
#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>
#include <srvros/vtd_dmar.h>
#include "../src/arch/x86_64/io.h"

extern void __real_pci_init(void);
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static const struct pci_device *edu[2];
static void finish(bool ok) {
    console_printf("vtd-guest: result=%s\n",ok?"pass":"fail");
    outl(0xf4,ok?0x10:0x11);
    for (;;) __asm__ volatile("cli; hlt");
}
#define CHECK(x) do { if (!(x)) { console_printf("vtd-guest: refused line=%u\n",(uint64_t)__LINE__); finish(false); } } while (0)

static bool scenario(const char *s) {
    if (!executable_cmdline_request.response) return false;
    const char *p=executable_cmdline_request.response->cmdline;
    if (!p) return false;
    while (*s && *p==*s) { ++p; ++s; }
    return !*p && !*s;
}

#include "vtd_q35_dma.inc"

static void inventory(bool run) {
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1u),"c"(0u));
    CHECK(c&(1u<<31));
    CHECK(run || scenario("srvros.vtd-test=inventory"));
    static const uint16_t ids[]={0,8,0x28,0x30,0x38,0xf8,0xfa,0xfb};
    static const uint32_t devices[]={0x29c08086,0x11111234,0x10011af4,0x11e81234,
                                     0x11e81234,0x29188086,0x29228086,0x29308086};
    CHECK(pci_device_count()==8);
    for (unsigned i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        CHECK(p && !p->bus);
        unsigned id=p->device*8+p->function;
        uint32_t v=pci_read_config32(p,0);
        console_printf("vtd-guest: source=%x id=%x command=%x BAR0=%x\n",
            (uint64_t)id,(uint64_t)v,(uint64_t)pci_read_config16(p,4),(uint64_t)p->bar[0]);
        CHECK(id==ids[i] && v==devices[i] && pci_read_config16(p,4)==7);
        if (v==0x11e81234) {
            CHECK(id==0x30 || id==0x38);
            edu[id==0x38]=p;
        }
    }
    CHECK(edu[0] && edu[1]);
    unsigned found=0;
    for (unsigned i=0;i<acpi_table_count();++i) {
        const struct acpi_table_info *t=acpi_table_at(i);
        if (!t || t->signature[0]!='D' || t->signature[1]!='M' ||
            t->signature[2]!='A' || t->signature[3]!='R') continue;
        CHECK(!found++ && t->length>=64 && t->length<=4096);
        const uint8_t *bytes=pmm_phys_to_virt(t->physical_address);
        CHECK(bytes);
        struct vtd_dmar info;
        console_printf("vtd-guest: DMAR length=%u HAW=%u flags=%x\n",(uint64_t)t->length,
                       (uint64_t)bytes[36]+1,(uint64_t)bytes[37]);
        CHECK(vtd_dmar_parse(&info,bytes,t->length));
        CHECK(info.units==1 && !info.include_all && info.interrupt_remapping && !info.reserved_count);
        CHECK(info.physical_bits==48 && info.scope_count==9 &&
              vtd_dmar_unit(&info,VTD_IOAPIC,0xff00,0)==0xfed90000);
        for (unsigned j=0;j<8;j++) CHECK(vtd_dmar_unit(&info,VTD_PCI,ids[j],0)==0xfed90000);
    }
    CHECK(found==1);
    const uint64_t addr=0xffffc00522000000ull;
    uint64_t frame;
    CHECK(!vmm_virt_to_phys(addr,&frame) &&
          vmm_map_page(addr,0xfed90000,VMM_PAGE_PRESENT|(run ? VMM_PAGE_WRITABLE : 0)|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_NO_EXECUTE));
    unit=(volatile uint32_t *)addr;
    const volatile uint32_t *reg=unit;
    for (unsigned pass=0;pass<2;pass++) {
        CHECK(reg[0]==0x10 && reg[2]==0x222f0606 && reg[3]==0x80d2008c &&
              reg[4]==0xf00f4a && !reg[5]);
        const unsigned offsets[]={0x1c,0x20,0x24,0x34,0x80,0x84,0x88,0x8c,0x90,0x94,0xb8,0xbc};
        for (unsigned i=0;i<sizeof offsets/sizeof *offsets;i++) CHECK(!reg[offsets[i]/4]);
        for (unsigned i=0;i<2;i++) CHECK(pci_read_config32(edu[i],0x40)==0x800005);
    }
    console_write("vtd-guest: cold remapper verified twice, no inherited root, interrupt table or queue\n");

}

void __wrap_pci_init(void) {
    __real_pci_init();
    __asm__ volatile("cli":::"memory");
    dropped=scenario("srvros.vtd-test=lost-ack");
    hidden=scenario("srvros.vtd-test=hidden");
    bool retire=dropped || hidden || scenario("srvros.vtd-test=retire");
    bool run=retire || scenario("srvros.vtd-test=domains");
    inventory(run);
    if (run) run_domains();
    if (retire) retire_first();
    finish(true);
}
