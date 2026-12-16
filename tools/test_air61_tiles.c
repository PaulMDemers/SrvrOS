#include <assert.h>
#include "../kernel/src/drivers/air61_tiles.h"

static uint32_t source[AIR_PIXELS], buffers[2][AIR_PADDED+128*1024];
static struct air61_tiles state;

static void check(unsigned back,int count) {
    uint32_t *dst=buffers[back];
    assert(air61_pack(&state,back,dst,AIR_PADDED,source,AIR_PIXELS)==count);
    for (unsigned y=0;y<768;y++) {
        for (unsigned x=0;x<1408;x++) {
            unsigned offset=(y&~7u)*1408+(x&~127u)*8+(y&7)*128+(x&127);
            assert(dst[offset]==(x<1366 ? source[1366*y+x] : 0));
        }
    }
    for (unsigned i=0;i<128*1024;i++) assert(dst[AIR_PADDED+i]==0xfeedcafe);
}

int main(void) {
    for (unsigned i=0;i<AIR_PIXELS;i++) source[i]=i+1;
    for (unsigned b=0;b<2;b++)
        for (unsigned i=0;i<AIR_PADDED+128*1024;i++) buffers[b][i]=0xfeedcafe;
    assert(air61_damage(&state,0,0,1366,768));
    assert(air61_pack(&state,0,buffers[0],AIR_PADDED-1,source,AIR_PIXELS)==-1);
    assert(air61_pack(&state,0,buffers[0],AIR_PADDED,source,AIR_PIXELS-1)==-1);
    assert(air61_pack(&state,2,buffers[0],AIR_PADDED,source,AIR_PIXELS)==-1);
    check(0,1056);
    check(1,1056);
    assert(!air61_damage(&state,1365,767,2,1));
    assert(!air61_damage(&state,1,1,UINT32_MAX,1));
    assert(!air61_damage(&state,0,0,1,0));
    check(0,0);
    source[7*1366+127]=9;
    source[8*1366+128]=10;
    assert(air61_damage(&state,127,7,2,2));
    check(1,4);
    source[AIR_PIXELS-1]=11;
    assert(air61_damage(&state,1365,767,1,1));
    check(0,5);
    check(1,1);
    check(0,0);
}
