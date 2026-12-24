#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_broker_tiles.h"
#define SRVROS_PRO112_BROKER
#include "../kernel/diagnostics/pro112_wake_recipe.h"
static uint32_t images[2][B112_WORDS],source[B112_H][B112_W];
int main(void) {
    char cmd[]="srvros.storage=ram srvros.workspace-volume=0e535900 srvros.trackpad=gestures "
        "srvros.desktop=retina-trial srvros.desktop-release=1234567890abcdef srvros.pro112-broker=ram";
    assert(pro112_wake_recipe(cmd));
    cmd[sizeof(cmd)-2]='x';
    assert(!pro112_wake_recipe(cmd));
    struct b112_tiles t={0};
    assert(!b112_damage(&t,0,0,0,1) && !b112_damage(&t,1,0,~0u,1));
    assert(!b112_damage(&t,0,1799,1,2) && !b112_damage(&t,2880,0,1,1));
    assert(b112_damage(&t,0,0,B112_W,B112_H));
    memset(images,0xff,sizeof(images));
    uint32_t *src=&source[0][0];
    assert(b112_pack(&t,2,images[0],src,false)<0);
    for (unsigned n=0;n<10;n++) {
        unsigned x=n%2 ? 2879 : 127,y=n%2 ? 1799 : 7,w=n%2 ? 1 : 2;
        source[y][x]=n+1;
        if (w==2) source[y+1][x+1]=n+100;
        assert(b112_damage(&t,x,y,w,w));
        unsigned back=n%2;
        int copied=b112_pack(&t,back,images[back],src,true);
        assert(copied==(n<2 ? B112_PAGES : 5));
        for (unsigned row=0;row<1800;row++) for (unsigned col=0;col<2944;col++) {
            unsigned off=(row&~7u)*2944+(col&~127u)*8+(row&7)*128+(col&127);
            assert(images[back][off]==(col<2880 ? source[row][col] : 0));
        }
    }
    assert(b112_pack(&t,1,images[1],src,true)==0);
    images[1][B112_WORDS-1]=1;
    assert(b112_pack(&t,1,images[1],src,true)<0);
    images[1][B112_WORDS-1]=0;
    source[1][42]=42;
    assert(b112_pack(&t,1,images[1],src,true)<0);
    puts("Pro11,2 RAM broker: alternating damage, X tiling, padding and missed damage passed");
}
