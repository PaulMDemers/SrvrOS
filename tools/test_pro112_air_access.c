/* Exercise the unmodified Air STA accessors on arrays. No private code,
 * PCI provider, device pointers, packet service or DMA callbacks. */
#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/bcm4360_sta.c"

static uint32_t aperture[32768/4],memory[2097152/4];
static uint64_t now(void) { return 0; }

int main(void) {
    static const struct sta_bus fixture={
        .regs=(void *)aperture,.ram=(void *)memory,.now=now
    };
    struct sta_result receipt={.step=2};
    bus=&fixture;
    result=&receipt;
    window=0x18000000;
    assert(osl_pci_bus(NULL)==3 && !bus->master && !servicing && !result->active);
    for(unsigned i=0;i<2;i++) {
        uint32_t *p=aperture+(i?0x58:0x28)/4;
        *p=0x12340000;
        osl_writel(osl_readl(p),p);
        assert(*p==0x12340000 && result->writes==2*i+1);
        osl_writel(0x12340001,p);
        assert(*p==0x12340001 && result->writes==2*i+2);
    }
    assert(!result->refused);
    osl_writel(0,(void *)((uint8_t *)aperture+0x29));
    assert(result->refused==BAD_REG && result->writes==4);
    result->refused=0;
    uint32_t outside=1;
    osl_writel(0,&outside);
    assert(outside==1);
    assert(result->refused==BAD_REG && result->writes==4);
    puts("PASS Air attach accessors in RAM: +28 and +58 accept equal and changed values, reject misalignment and bounds");
}
