#include <assert.h>
#include <srvros/developer_slots.h>
#include <stdio.h>

/* Transition admission and torn decision/receipt detection. */
int main(void) {
    assert(sizeof(struct dev_record)==512);
    struct dev_record r={.magic=DEV_MAGIC,.generation=1,.serial=1234};
    r.crc=dev_crc(&r);
    assert(dev_valid(&r,1234) && !dev_valid(&r,1235));
    struct dev_record receipt=r;
    r.generation++;r.trial=1;r.crc=dev_crc(&r);
    assert(dev_valid(&r,1234) && !dev_consumed(&r,&receipt));
    receipt=r;
    assert(dev_consumed(&r,&receipt));
    for (unsigned i=0;i<512;i++) {
        ((unsigned char *)&receipt)[i]^=1;
        assert(!dev_valid(&receipt,1234) && !dev_consumed(&r,&receipt));
        ((unsigned char *)&receipt)[i]^=1;
    }
    r.confirmed=1;r.crc=dev_crc(&r);
    assert(!dev_valid(&r,1234));
    r.trial=2;r.crc=dev_crc(&r);
    assert(dev_valid(&r,1234) && !dev_consumed(&r,&receipt));
    r.trial=3;r.crc=dev_crc(&r);
    assert(!dev_valid(&r,1234));
    puts("developer slot records passed");
}
