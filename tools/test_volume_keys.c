#include <assert.h>
#include <stdio.h>
#include "../userspace/deskd/volume_keys.h"

int main(void) {
    unsigned last=0;
    assert(air71_volume_key(10,0,&last)==10);
    for(unsigned level=0;level<=100;level++) {
        unsigned up=air71_volume_key(12,level,&last);
        assert(up==(level>=25?level:level>=20?25:level+5));
        assert(desk_volume_key(12,level,25,&last)==(level>=20?25:level+5));
        assert(air71_volume_key(11,level,&last)==(level>5?level-5:0));
        assert(desk_volume_key(12,level,100,&last)==(level>95?100:level+5));
        assert(desk_volume_key(8,level,25,&last)==level);
        if(level) {
            assert(air71_volume_key(10,level,&last)==0);
            assert(air71_volume_key(10,0,&last)==level);
        }
    }
    puts("Volume keys PASS mute, restore, both ranges and external volume settings");
}
