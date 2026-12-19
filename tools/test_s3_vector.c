#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/src/arch/x86_64/s3_vector.h"

int main(void) {
    _Alignas(64) uint8_t facs[64] = {'F','A','C','S',64,[8]=0xaa,[20]=2,[32]=1};
    uint8_t saved[64];
    memcpy(saved,facs,64);
    struct s3_vector v = {facs,saved,0x1000,false};
    assert(!s3_vector_withdraw(&v));
    for (unsigned i=0; i<64; ++i) {
        facs[i]^=1;
        assert(!s3_vector_publish(&v) && facs[i]==(saved[i]^1));
        facs[i]^=1;
    }
    for (unsigned i=0; i<64; ++i) {
        if (i>=8 && i<12) continue;
        if ((i>=17 && i<24) || (i>=32 && i<36) || i>=40) continue;
        facs[i]=saved[i]^=1;
        assert(!s3_vector_publish(&v) && !memcmp(saved,facs,64));
        facs[i]=saved[i]^=1;
    }
    for (unsigned low=0; low<=0xa0000; low+=4096) {
        v.low=low+1;
        assert(!s3_vector_publish(&v));
        v.low=low;
        if (!low || low==0xa0000) { assert(!s3_vector_publish(&v)); continue; }
        assert(s3_vector_publish(&v) && s3_vector_matches(&v) && !s3_vector_publish(&v));
        assert(facs[13]==(uint8_t)(low>>8) && facs[14]==(low>>16));
        assert(s3_vector_withdraw(&v) && !memcmp(saved,facs,64));
    }
    v.low=0x1000;
    assert(s3_vector_publish(&v));
    facs[16]=2;
    assert(!s3_vector_matches(&v) && !s3_vector_withdraw(&v) && facs[16]==2 && !facs[13]);
    facs[16]=0;
    assert(s3_vector_publish(&v));
    facs[13]=0x20;
    assert(!s3_vector_matches(&v) && !s3_vector_withdraw(&v) && facs[13]==0x20 && v.published);
    puts("s3-vector: PASS low pages, both vectors, global lock, flags, neighboring changes and lost ownership");
}
