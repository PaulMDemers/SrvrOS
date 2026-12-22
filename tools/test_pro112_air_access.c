/* Exercise the unmodified Air STA accessors on arrays. No private code,
 * PCI provider, device pointers, packet service or DMA callbacks. */
#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/bcm4360_sta.c"

static union { uint32_t dwords[32768/4]; uint16_t halves[32768/2]; } page;
static uint32_t memory[2097152/4];
static uint64_t now(void) { return 0; }

int main(void) {
    uint32_t *aperture=page.dwords;
    const struct sta_bus fixture={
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
    /* Same PMU and object widths as the private Pro comparison. */
    const unsigned offsets[]={0x5c,0x600,0x66c,0x620,0x628,0x660,0x664};
    for(unsigned i=0;i<sizeof offsets/sizeof *offsets;i++) {
        osl_writel(0x12340200,aperture+offsets[i]/4);
        assert(aperture[offsets[i]/4]==0x12340200);
    }
    window=0x18001000;
    osl_writel(0x10000,aperture+0x160/4);
    volatile uint16_t *words=page.halves+0x164/2;
    osl_writew(0x55aa,words);
    osl_writew(0xaa55,words+1);
    assert(osl_readw(words)==0x55aa && osl_readw(words+1)==0xaa55);
    assert(!result->refused && result->writes==14);
    osl_writel(0,(void *)((uint8_t *)aperture+0x29));
    assert(result->refused==BAD_REG && result->writes==14);
    result->refused=0;
    uint32_t outside=1;
    osl_writel(0,&outside);
    assert(outside==1);
    assert(result->refused==BAD_REG && result->writes==14);
    puts("PASS Air attach accessors in RAM: +28 and +58 accept equal and changed values, PMU and D11 widths pass, reject misalignment and bounds");
}
