/* Exercise the unmodified Air STA accessors on arrays. No private code,
 * PCI provider, device pointers, packet service or DMA callbacks. */
#ifdef NDEBUG
#error This test requires assertions
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/bcm4360_sta.c"

static union { uint32_t dwords[32768/4]; uint16_t halves[32768/2]; } page;
static uint32_t memory[2097152/4];
static uint64_t now(void) { return 0; }

/* Compare the original refusals or the paired clean Pro transactions.
 * Only addresses, widths, directions and requested stores are compared.
 * The Air array does not supply read replies to the private driver. */
enum trace_kind { DENIALS, CLEAN, UBUNTU, PHY };
static void compare_accesses(unsigned reads,unsigned writes,enum trace_kind kind) {
    static unsigned reference[820][6];
    *result=(struct sta_result){.step=2};
    memset(&page,0,sizeof page);
    char line[96],dir,tail;
    unsigned bank,wrap,n,off,value;
    for(unsigned i=0;i<reads+writes;i++) {
        assert(fgets(line,sizeof line,stdin));
        assert(sscanf(line,"%x %x %c%u %x %x%c",&bank,&wrap,&dir,&n,&off,&value,&tail)==7 && tail=='\n');
        bool paired=bank>=0x18000000 && bank<=0x18003000 && !(bank&4095) && wrap==bank+0x100000;
        if(kind==DENIALS)assert(paired && bank<=0x18001000);
        else assert(paired || ((bank==0x1810a000 || bank==0x18000000) && wrap==0x18101000 && dir=='R'));
        if(kind!=DENIALS) {
            assert(i<sizeof reference/sizeof *reference);
            unsigned row[]={bank,wrap,dir,n,off,value};
            if(kind==CLEAN)memcpy(reference[i],row,sizeof row);
            else {
                if(kind==UBUNTU && i==376) {
                    /* Only the data on request 377 may differ. */
                    assert(bank==0x18001000 && wrap==0x18101000 && dir=='W' && n==4 && off==0x1160);
                    assert(value==0x02838280);
                    row[5]=0x02848180;
                }
                assert(!memcmp(reference[i],row,sizeof row));
            }
        }
        assert((n==2 || n==4) && !(off%n) && off<=sizeof page-n);
        assert((dir=='R' && !value) || (dir=='W' && (n==4 || value<=UINT16_MAX)));
        window=bank;
        if(n==4) {
            uint32_t *p=page.dwords+off/4;
            if(dir=='W') { osl_writel(value,p);assert(*p==value); }
            else (void)osl_readl(p);
        } else {
            uint16_t *p=page.halves+off/2;
            if(dir=='W') { osl_writew(value,p);assert(*p==value); }
            else (void)osl_readw(p);
        }
        assert(!result->refused && result->reads+result->writes==i+1);
    }
    assert(result->reads==reads && result->writes==writes);
}
static void compare_traces(enum trace_kind kind) {
    char line[32];
    if(kind==DENIALS)compare_accesses(10074,184,DENIALS);
    compare_accesses(590,230,CLEAN);
    if(kind!=DENIALS)compare_accesses(590,230,kind);
    assert(fgets(line,sizeof line,stdin) && !strcmp(line,"complete\n"));
    assert(getchar()==EOF && !ferror(stdin));
    if(kind==PHY)puts("PASS identical 820 requests for legacy 0b01 and Pro cb01 PHY replies");
    else if(kind==UBUNTU)puts("PASS Air RAM accessors accepted both 820-request traces, only +1160 store changed");
    else puts("PASS Air RAM accessors accepted 10258 original refusals and 820 clean Pro accesses");
}

int main(int argc,char **argv) {
    uint32_t *aperture=page.dwords;
    const struct sta_bus fixture={
        .regs=(void *)aperture,.ram=(void *)memory,.now=now
    };
    struct sta_result receipt={.step=2};
    bus=&fixture;
    result=&receipt;
    window=0x18000000;
    assert(osl_pci_bus(NULL)==3 && !bus->master && !servicing && !result->active);
    if(argc==2 && !strcmp(argv[1],"--compare")) { compare_traces(DENIALS);return 0; }
    if(argc==2 && !strcmp(argv[1],"--ubuntu-pair")) { compare_traces(UBUNTU);return 0; }
    if(argc==2 && !strcmp(argv[1],"--phy-source")) { compare_traces(PHY);return 0; }
    assert(argc==1);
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
