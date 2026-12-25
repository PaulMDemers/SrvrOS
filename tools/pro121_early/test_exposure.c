#include <assert.h>
#include <stdio.h>
#include "bridge.h"
#include "exposure.h"

static uint64_t table[EXP_ENTRIES];
static struct early_pair pair;
static void layout_test(struct exposure_layout layout) {
    for(unsigned i=0;i<EXP_ENTRIES;i++)
        table[i]=0x8c001001ull+(i<16383?4096ull*i:0);
    assert(no_extra_alias(&layout,&pair,table,EXP_ENTRIES,false));
    assert(!no_extra_alias(&layout,&pair,table,EXP_ENTRIES,true));
    for(unsigned b=0;b<2;b++) {
        for(unsigned page=0;page<EXP_PAGES;page++) {
            unsigned index=layout.first[b]+page;
            uint64_t word=(pair.physical[b][page/1400]+4096ull*(page%1400))|1;
            table[index]=word;
        }
    }
    assert(no_extra_alias(&layout,&pair,table,EXP_ENTRIES,true));
    assert(!no_extra_alias(&layout,&pair,table,EXP_ENTRIES,false));
    assert(!no_extra_alias(&layout,&pair,table,EXP_ENTRIES-1,true));
    uint64_t saved=table[0];
    for(unsigned b=0;b<2;b++)for(unsigned i=0;i<EXP_PAGES;i++) {
        table[0]=table[layout.first[b]+i];
        assert(!no_extra_alias(&layout,&pair,table,EXP_ENTRIES,true));
    }
    table[0]=saved;
    const unsigned where[]={16111,65535,layout.first[0]+EXP_PAGES,EXP_ENTRIES-1};
    const unsigned edges[]={0,1399,1400,2799,2800,3999,4000,4127,4128,4159};
    for(unsigned i=0;i<sizeof where/sizeof *where;i++) {
        saved=table[where[i]];
        table[where[i]]=table[layout.first[i%2]+4159];
        assert(!no_extra_alias(&layout,&pair,table,EXP_ENTRIES,true));
        table[where[i]]=saved;
    }
    for(unsigned b=0;b<2;b++)for(unsigned i=0;i<sizeof edges/sizeof *edges;i++) {
        unsigned at=layout.first[b]+edges[i];
        table[at]^=1ull<<32;
        assert(!no_extra_alias(&layout,&pair,table,EXP_ENTRIES,true));
        table[at]^=1ull<<32;
    }
    assert(no_extra_alias(&layout,&pair,table,EXP_ENTRIES,true));
    for(unsigned i=0;i<256;i++) {
        layout.msac=i;
        assert(outside_aperture(&layout)==((i&31)<2));
    }
    layout.msac=1;
    layout.first[0]=65536-64;
    assert(!outside_aperture(&layout));
    layout.first[0]=layout.first[1]-4096;
    assert(!outside_aperture(&layout));
    layout.first[1]=EXP_ENTRIES-EXP_PAGES;
    assert(!outside_aperture(&layout));
}
int main(void) {
    for(unsigned i=0;i<6;i++) {
        pair.physical[i/3][i%3]=(1ull<<32)+i*0x800000ull;
        pair.bytes[i]=(i%3==2?1360:1400)*4096;
    }
    layout_test((struct exposure_layout){0xb000000c,1,{65536,69760}});
    layout_test((struct exposure_layout){0xb000000c,1,{131072,139264}});
    pair.physical[1][0]=pair.physical[0][2]+4096;
    assert(!valid_backing(&pair));
    pair.physical[1][0]=(1ull<<39)-4096;
    assert(!valid_backing(&pair));
    puts("PASS two RAM layouts, 256 MSAC encodings each, 16640 exposed aliases refused, grants=0");
}
