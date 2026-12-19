/* Emit every nonidentity mapping from the production UTF-8 iterator. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "../kernel/src/fs/fat_fold.inc"

int main(void) {
    assert(same_name("Straße","STRASSE"));
    assert(!same_name("\xc0\x80","\xc0\x80"));
    for(unsigned c=1;c<=0x10ffff;c++) {
        if(c>=0xd800 && c<=0xdfff) continue;
        unsigned n=c<128?1:c<2048?2:c<65536?3:4;
        uint8_t bytes[5]={0};
        unsigned x=c;
        for(unsigned j=n-1;j;j--) { bytes[j]=128|(x&63);x>>=6; }
        bytes[0]=(n==1?0:n==2?192:n==3?224:240)|x;
        struct fold_input f={.s=bytes};
        unsigned first=next_fold(&f);
        assert(first!=UINT32_MAX && f.s==bytes+n);
        if(first==c && !f.second) continue;
        printf("%x %x",c,first);
        while(f.second) printf(" %x",next_fold(&f));
        putchar('\n');
    }
}
