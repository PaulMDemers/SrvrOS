/* Actual PCI adoption route; reaching config ports or fallback maps aborts. */
#define ECAM_PROFILE_FIXTURE_LIBRARY
#define haswell_ecam_boot_fail_closed ecam_formatter_terminal
#include "test_ecam_profile.c"
#undef haswell_ecam_boot_fail_closed
#include <setjmp.h>
#define SRVROS_PCI_HOST_TEST
#define SRVROS_PRO112_CENSUS
#define SRVROS_X86_64_IO_H
static void outb(uint16_t p,uint8_t v){(void)p;(void)v;abort();}
static void outw(uint16_t p,uint16_t v){(void)p;(void)v;abort();}
static void outl(uint16_t p,uint32_t v){(void)p;(void)v;abort();}
static uint32_t inl(uint16_t p){(void)p;abort();}
static jmp_buf terminal;
_Noreturn void haswell_ecam_boot_fail_closed(const char *reason){assert(reason);longjmp(terminal,1);}
#include "../kernel/src/arch/x86_64/pci.c"
static void census_access(void) {
    /* A RAM aperture stands in for the adopted mapping. All port I/O aborts. */
    static uint32_t words[64];
    struct pci_device dev = { .bus = 2 };
    uint32_t value;
    words[63] = 0x12345678;
    ecam_virtual_base[0] = (uintptr_t)words - (2u << 20);
    assert(!pro112_census_read(&dev, 0xfc, &value));
    ecam_available = true;
    assert(pro112_census_read(&dev, 0xfc, &value) && value == words[63]);
    assert(!pro112_census_read(&dev, 0x100, &value));
    assert(!pro112_census_read(&dev, 3, &value));
    assert(!pro112_census_read(NULL, 0, &value));
    assert(!pro112_census_read(&dev, 0, NULL));
    words[63] = UINT32_MAX;
    assert(!pro112_census_read(&dev, 0xfc, &value));
    allocation.pci_segment = 1;
    assert(!pro112_census_read(&dev, 0, &value));
    allocation.pci_segment = 0;
    allocation.base_address += 4096;
    assert(!pro112_census_read(&dev, 0, &value));
    allocation.base_address -= 4096;
    eb.r.adoptions++;
    assert(!pro112_census_read(&dev, 0, &value));
    eb.r.adoptions--;
    dev.bus = 8;
    assert(!pro112_census_read(&dev, 0, &value));
    dev.bus = 2;
    ecam_virtual_base[0] = 0;
    assert(!pro112_census_read(&dev, 0, &value));
    ecam_available = false;
    ecam_virtual_base[0] = ECAM_BOOT_VA;
    puts("PASS census uses adopted conventional ECAM only");
}

int main(void) {
 setup();assert(haswell_ecam_boot_prepare() && haswell_ecam_boot_handoff());
 unsigned n=stores,alloc_before=allocs;
 assert(map_ecam_windows() && ecam_virtual_base[0]==ECAM_BOOT_VA);
 census_access();
 assert(stores==n && allocs==alloc_before && eb.r.adoptions==1 && !frees);
 if(!setjmp(terminal)){(void)map_ecam_windows();assert(false);}
 for(volatile unsigned mode=0;mode<10;mode++) {
  setup();memset(ecam_virtual_base,0,sizeof(ecam_virtual_base));
  assert(haswell_ecam_boot_prepare() && haswell_ecam_boot_handoff());
  if(mode==0)allocation.present=false;
  if(mode==1)allocation.pci_segment=1;
  if(mode==2)allocation.start_bus=1;
  if(mode==3)allocation.end_bus=154;
  if(mode==4)allocation.base_address+=4096;
  if(mode==5)eb.r.state=ECAM_READY;
  if(mode==6)eb.r.state=ECAM_POISONED;
  if(mode==7)pages[5][1]^=64;
  if(mode==8)kernel_mappings[0].flags^=1;
  if(mode==9)cr4_value|=1ull<<12;
  if(!setjmp(terminal)){(void)map_ecam_windows();assert(false);}
  assert(!ecam_virtual_base[0] && !eb.r.adoptions && !frees && allocs==1 && stores==513);
 }
 puts("actual PCI adoption PASS: no remap/config access; duplicate, geometry, state, table, registry and fresh-control failures terminate");
}
