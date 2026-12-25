/* Read the real Air table builders' unpublished host memory. No VT-d IO. */
#if !__STDC_HOSTED__ || defined(NDEBUG)
#error assertion-enabled host only
#endif
#include <srvros/intel_peer_dma_tables.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

enum { PAGE=4096, WORDS=512, ROOT=0x410000, FIRST=ROOT+AIR_SCANOUT_TABLE_PAGES*PAGE };
static _Alignas(PAGE) uint64_t arena[AIR_SCANOUT_TABLE_PAGES*WORDS];
static size_t used;

static const uint64_t *follow(uint64_t entry,unsigned flags) {
    assert((entry&4095)==flags);
    uint64_t n=((entry&~4095ull)-ROOT)/PAGE;
    assert(n && n<used);
    return arena+n*WORDS;
}

/* The only permitted answers in this fixture are no translation or an
 * exact read/write identity. The GPU is routed to a separate unit. */
static bool identity(unsigned rid,uint64_t page) {
    assert(rid<=65535 && !(page%PAGE) && page<(1ull<<39));
    const uint64_t *ctx=follow(arena[2*(rid>>8)],1)+2*(rid&255);
    if(!ctx[0]) {
        assert(!ctx[1] && rid==0x10);
        return false;
    }
    assert(ctx[1]==0x102 && rid!=0x10);
    const uint64_t *pt=follow(ctx[0],1);
    for(unsigned shift=39;;shift-=9) {
        uint64_t e=pt[(page>>shift)&511];
        if(!e)return false;
        if(shift==12 || (e&128)) {
            uint64_t base=(page>>shift)<<shift;
            assert(shift!=39 && e==(base|(shift==12?3:131)));
            return true;
        }
        pt=follow(e,3);
    }
}

static void compare(bool small) {
    const unsigned pages=small?1184:1484;
    const uint64_t ram=0x75000000, firmware=0x8afa8000, irq=0x8afa7000;
    struct intel_peer_dma_layout l={arena,ROOT,AIR_SCANOUT_TABLE_PAGES,
                                    0x8c001000,0x8c001000+pages*PAGE};
    const unsigned peers[]={0x18,0xa0,0xa8,0xac,0xb0,0xd8,0xe0,0xe1,0xe2,0xe4,0xe5,
                            0xf8,0xfb,0xfe,0x200,0x300,0x400,0x500,0x600,0x618,0x620,
                            0x628,0x630,0x700};
    const uint64_t after=FIRST+pages*PAGE;
    used=(small?intel_peer_dma_build_air71_scanout_identity:intel_peer_dma_build_air_scanout_identity)
        (&l,ram,firmware,irq);
    assert(used && used<=AIR_SCANOUT_TABLE_PAGES);
    assert((small?intel_peer_dma_check_air71_scanout:intel_peer_dma_check_air_scanout)
           (arena,ROOT,used,ram,firmware,irq));
    assert(!identity(0x10,after));
    for(unsigned j=0;j<sizeof peers/sizeof *peers;j++) {
        unsigned rid=peers[j];
        for(uint64_t p=ROOT;p<after;p+=PAGE)assert(!identity(rid,p));
        for(uint64_t p=0x8b800000;p<0x90000000;p+=PAGE)assert(!identity(rid,p));
        for(uint64_t p=0xb0000000;p<0xc1000000;p+=PAGE)assert(!identity(rid,p));
        assert(!identity(rid,ram) && !identity(rid,firmware) && !identity(rid,irq));
        /* These are comparison addresses only. No second allocation
         * exists yet, and a leaf says nothing about PCI master enable. */
        assert(identity(rid,after));
        for(unsigned run=0;run<6;run++)
            for(unsigned n=0;n<(run%3==2?1360u:1400u);n++)
                assert(identity(rid,(1ull<<32)+run*0x800000ull+n*PAGE));
    }
    l.scanout_end=l.scanout_begin+4160*PAGE;
    assert(!(small?intel_peer_dma_build_air71_scanout_identity:intel_peer_dma_build_air_scanout_identity)
           (&l,ram,firmware,irq));
    printf("PASS Air7,%u first=%u pages denied, next page identity, 24 peer IDs x 8320 high comparison pages identity, Pro size refused\n",
           small?1:2,pages);
}
int main(void) {
    compare(true);
    compare(false);
}
