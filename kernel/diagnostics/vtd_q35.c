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
static const struct pci_device *edu[2],*controller[2];
static bool cutoff,read_cutoff,pci_only,tco,smc_model,lost_barriers;
static bool storage,extra_port,paired,exclusive,recovery;
static enum { NO_LEVEL, LEVEL_PENDING, LEVEL_SERVICE, LEVEL_HELD, LEVEL_LOST,
              LEVEL_CLEAN, LEVEL_SILENT, LEVEL_NO_EOI, LEVEL_RECOVER, LEVEL_TIMEOUT,
              LEVEL_RETAIN } level_test;
static const struct pci_device *level_pci[2];
static void finish(bool ok) {
    console_printf("vtd-guest: result=%s\n",ok?"pass":"fail");
    outl(0xf4,ok?0x10:0x11);
    for (;;) __asm__ volatile("cli; hlt");
}
#define CHECK(x) do { if (!(x)) { console_printf("vtd-guest: refused line=%u file=%s\n",(uint64_t)__LINE__,__FILE__); finish(false); } } while (0)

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
    static const uint16_t ids[]={0,8,0x28,0x30,0x38,0xa0,0xf8,0xfa,0xfb};
    static const uint32_t devices[]={0x29c08086,0x11111234,0x10011af4,0x11e81234,
                                     0x11e81234,0x000d1b36,0x29188086,0x29228086,0x29308086};
    CHECK(pci_device_count()==(level_test?10:storage?9:8));
    for (unsigned i=0;i<pci_device_count();i++) {
        const struct pci_device *p=pci_device_at(i);
        CHECK(p && !p->bus);
        unsigned id=p->device*8+p->function;
        uint32_t v=pci_read_config32(p,0);
        console_printf("vtd-guest: source=%x id=%x command=%x BAR0=%x\n",
            (uint64_t)id,(uint64_t)v,(uint64_t)pci_read_config16(p,4),(uint64_t)p->bar[0]);
        if (level_test && (i==5 || i==6)) {
            CHECK(id==(i==5?0x50:0x70) && v==0x11e81234 && pci_read_config16(p,4)==7);
            level_pci[i-5]=p;
            continue;
        }
        /* The level fixture replaces the storage xHCI slot with two EDU functions. */
        unsigned j=i;
        if (!storage && i>=5) j=level_test ? i-1 : i+1;
        CHECK(id==ids[j] && v==devices[j] && pci_read_config16(p,4)==7);
        if (id==0xfa) controller[0]=p;
        if (id==0xa0) controller[1]=p;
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
        CHECK(info.physical_bits==48 && info.scope_count==pci_device_count()+1 &&
              vtd_dmar_unit(&info,VTD_IOAPIC,0xff00,0)==0xfed90000);
        if (level_test) CHECK(vtd_dmar_unit(&info,VTD_PCI,0x50,0)==0xfed90000 &&
                              vtd_dmar_unit(&info,VTD_PCI,0x70,0)==0xfed90000);
        for (unsigned j=0;j<9;j++)
            CHECK(vtd_dmar_unit(&info,VTD_PCI,ids[j],0)==(!storage && j==5 ? 0 : 0xfed90000));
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
        CHECK(cold());
        for (unsigned i=0;i<2;i++) CHECK(pci_read_config32(edu[i],0x40)==0x800005);
    }
    console_write("vtd-guest: cold remapper verified twice, no inherited root, interrupt table or queue\n");

}

void __wrap_pci_init(void) {
    __real_pci_init();
    __asm__ volatile("cli":::"memory");
    extra_port=scenario("srvros.vtd-test=storage-extra");
    recovery=scenario("srvros.vtd-test=storage-recover-0") || scenario("srvros.vtd-test=storage-recover-1") ||
        scenario("srvros.vtd-test=storage-recover-2");
    smc_model=scenario("srvros.vtd-test=storage-smc-held") || scenario("srvros.vtd-test=storage-smc-ack") ||
        scenario("srvros.vtd-test=storage-smc-stale") ||
        scenario("srvros.vtd-test=storage-smc-stage") || scenario("srvros.vtd-test=storage-smc-foreign") ||
        scenario("srvros.vtd-test=storage-smc-stuck") || scenario("srvros.vtd-test=storage-smc-silent") ||
        scenario("srvros.vtd-test=storage-smc-lost");
    lost_barriers=scenario("srvros.vtd-test=storage-tco-lost") || scenario("srvros.vtd-test=storage-smc-lost");
    tco=scenario("srvros.vtd-test=storage-tco-lost") || scenario("srvros.vtd-test=storage-tco-silent") ||
        scenario("srvros.vtd-test=storage-tco-inhibited");
    exclusive=smc_model || tco || scenario("srvros.vtd-test=storage-exclusive") || scenario("srvros.vtd-test=storage-stale") ||
        scenario("srvros.vtd-test=storage-unreleased") || scenario("srvros.vtd-test=storage-claim-loss") ||
        scenario("srvros.vtd-test=storage-drain-lost") || scenario("srvros.vtd-test=storage-tail-lost") ||
        scenario("srvros.vtd-test=storage-halt-drain") || scenario("srvros.vtd-test=storage-halt-tail") ||
        scenario("srvros.vtd-test=storage-halt-work") || scenario("srvros.vtd-test=storage-halt-silent");
    paired=exclusive || scenario("srvros.vtd-test=storage-master") || scenario("srvros.vtd-test=storage-intx") ||
           scenario("srvros.vtd-test=storage-msi") || scenario("srvros.vtd-test=storage-refused") || scenario("srvros.vtd-test=storage-released") ||
           scenario("srvros.vtd-test=storage-interrupted") || scenario("srvros.vtd-test=storage-drift");
    storage=recovery || paired || extra_port || scenario("srvros.vtd-test=storage") || scenario("srvros.vtd-test=storage-lost");
    dropped=scenario("srvros.vtd-test=storage-tail-lost") || scenario("srvros.vtd-test=lost-ack") || scenario("srvros.vtd-test=storage-lost");
    hidden=scenario("srvros.vtd-test=hidden");
    bool retire=storage || dropped || hidden || scenario("srvros.vtd-test=retire");
    pci_only=scenario("srvros.vtd-test=cutoff-pci");
    read_cutoff=scenario("srvros.vtd-test=cutoff-read");
    cutoff=pci_only || read_cutoff || scenario("srvros.vtd-test=cutoff-vtd");
#ifdef SRVROS_VTD_WATCH
    CHECK(!storage && !retire && !pci_only);
    if (scenario("srvros.vtd-test=watch-level")) level_test=LEVEL_PENDING;
    if (scenario("srvros.vtd-test=watch-level-service")) level_test=LEVEL_SERVICE;
    if (scenario("srvros.vtd-test=watch-level-held")) level_test=LEVEL_HELD;
    if (scenario("srvros.vtd-test=watch-level-lost")) level_test=LEVEL_LOST;
    if (scenario("srvros.vtd-test=watch-level-clean")) level_test=LEVEL_CLEAN;
    if (scenario("srvros.vtd-test=watch-level-silent")) level_test=LEVEL_SILENT;
    if (scenario("srvros.vtd-test=watch-level-no-eoi")) level_test=LEVEL_NO_EOI;
    if (scenario("srvros.vtd-test=watch-level-recover")) level_test=LEVEL_RECOVER;
    if (scenario("srvros.vtd-test=watch-level-timeout")) level_test=LEVEL_TIMEOUT;
    if (scenario("srvros.vtd-test=watch-level-retain")) level_test=LEVEL_RETAIN;
    cutoff=true;
#endif
    if (cutoff) {
#ifdef SRVROS_VTD_WATCH
        if (!scenario("srvros.vtd-test=watch-msi") && !scenario("srvros.vtd-test=watch-msi-stop") &&
            !scenario("srvros.vtd-test=watch-msi-lost") &&
            !scenario("srvros.vtd-test=watch-msi-silent"))
#endif
            targets[0].vector=0;
    }
    bool run=retire || cutoff || scenario("srvros.vtd-test=domains") || scenario("srvros.vtd-test=missing-receipt") ||
        scenario("srvros.vtd-test=loaded") || scenario("srvros.vtd-test=inactive-queue");
    inventory(run);
    if (run) run_domains();
    if (retire) retire_first();
    if (storage) check_storage(2);
    if (exclusive) check_exclusion();
    if (paired) {
        CHECK(owner.state==PUBLISHED && !take_tables() && !replace_tables() && old_pages());
        console_write("vtd-guest: inherited pages unchanged and pinned after storage and MSI retirement\n");
    }
    finish(true);
}
