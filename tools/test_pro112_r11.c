/* Only fabricated word arrays enter this test. */
#ifdef NDEBUG
#error Assertions are required
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_r11.h"

struct fixture {
    uint16_t words[2][R11_WORDS];
    unsigned calls,guards,fail_read,fail_guard;
    uint32_t control;
    bool lost;
};
static struct r11_scratch scratch;

static bool guard(void *ctx,uint32_t *value) {
    struct fixture *f=ctx;
    assert(f->guards<4 && f->calls==((f->guards+1)/2)*R11_WORDS);
    if (++f->guards==f->fail_guard) {
        *value=f->control;
        return !f->lost;
    }
    *value=0x23;
    return true;
}
static bool read16(void *ctx,unsigned off,uint16_t *word) {
    struct fixture *f=ctx;
    unsigned pass=f->calls/R11_WORDS,i=f->calls%R11_WORDS;
    assert(pass<2 && f->guards==2*pass+1);
    assert(off==0x3800+2*i && off<=0x39d2);
    *word=f->words[pass][i];
    return ++f->calls!=f->fail_read;
}
/* Independent MSB-first register, input bits in wire order. */
static void seal_prefix(uint16_t *words,unsigned count) {
    unsigned c=0xff;
    for (unsigned i=0;i<count*16-8;i++) {
        unsigned feedback=((c>>7)^(words[i/16]>>(i%16)))&1;
        c=((c<<1)&0xff)^(feedback?0xd5:0);
    }
    words[count-1]&=0xff;
    for (unsigned i=0;i<8;i++)
        words[count-1]|=(((c>>i)&1)^1)<<(15-i);
}
static void seal(uint16_t *words) {
    seal_prefix(words,R11_WORDS);
}
static void init(struct fixture *f) {
    memset(f,0,sizeof *f);
    uint16_t *w=f->words[0];
    w[0]=1; w[2]=0x0112; w[3]=0x106b;
    w[64]=0x0634; w[65]=0x2420; w[233]=11;
    seal(w);
    assert(w[233]==0xd50b); /* Same plain R11 vector as the STA replay. */
    memcpy(f->words[1],w,sizeof f->words[1]);
}
static void wiped(void) {
    for (unsigned i=0;i<sizeof scratch;i++)
        assert(!((unsigned char *)&scratch)[i]);
}
static void check(struct fixture *f,enum r11_verdict expected,unsigned loads,
                  unsigned guards,unsigned passes) {
    struct r11_source src={f,guard,read16};
    memset(&scratch,0xa5,sizeof scratch);
    f->calls=f->guards=0;
    struct r11_result r=r11_validate(&src,&scratch);
    assert(r.verdict==expected && r.loads==loads && r.guards==guards && r.passes==passes);
    assert(f->calls==loads+(expected==R11_INCOMPLETE) && f->guards==guards);
    wiped();
}
int main(void) {
    struct fixture f;
    init(&f);
    check(&f,R11_VALID,468,4,2);
    assert(r11_image(NULL,234)==R11_INVALID);
    for (unsigned n=0;n<234;n++)assert(r11_image(f.words[0],n)==R11_INVALID);
    assert(r11_image(f.words[0],235)==R11_INVALID);
    struct r11_source src={&f,guard,read16};
    assert(r11_validate(&src,NULL).verdict==R11_INVALID);
    for (unsigned i=0;i<3;i++) {
        memset(&scratch,0xa5,sizeof scratch);
        if (i==1)src.control=NULL;
        if (i==2) { src.control=guard; src.read16=NULL; }
        assert(r11_validate(i?&src:NULL,&scratch).verdict==R11_INVALID);
        wiped();
    }
    for (unsigned i=1;i<=468;i++) {
        f.fail_read=i;
        check(&f,R11_INCOMPLETE,i-1,i<=234?1:3,i<=234?0:1);
    }
    init(&f);
    const uint32_t bad[]={0,0x80000023,0x33,0x22,UINT32_MAX,0x23};
    for (unsigned i=1;i<=4;i++)for (unsigned j=0;j<sizeof bad/sizeof *bad;j++) {
        f.fail_guard=i;
        f.control=bad[j];
        f.lost=f.control==0x23;
        check(&f,R11_GUARD,(i/2)*234,i,(i-1)/2);
    }
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned i=0;i<234*16;i++) {
            init(&f);
            f.words[pass][i/16]^=1u<<(i%16);
            unsigned word=i/16;
            enum r11_verdict v=R11_CHECKSUM;
            if (i==0) v=R11_EMPTY;
            if (word==64 || (word==233 && i%16<8)) v=R11_FORMAT;
            if (word==2 || word==3 || word==65) v=R11_IDENTITY;
            check(&f,v,(pass+1)*234,2*(pass+1),pass);
        }
    }
    /* Legacy prefixes cannot rescue a broken R11 footer. */
    init(&f);
    for (unsigned pass=0;pass<2;pass++) {
        uint16_t *w=f.words[pass];
        for (unsigned i=4;i<233;i++)
            if (i!=64 && i!=65) w[i]=(uint16_t)(i*40503u+17);
        w[63]=3;
        seal_prefix(w,64);
        w[219]=9;
        seal_prefix(w,220);
        seal(w);
    }
    check(&f,R11_VALID,468,4,2);
    f.words[0][233]^=0x100;
    check(&f,R11_CHECKSUM,234,2,0);
    for (unsigned i=0;i<234;i++) {
        uint16_t w=f.words[1][i];
        f.words[0][i]=(uint16_t)((w>>8)|(w<<8));
    }
    check(&f,R11_FORMAT,234,2,0);
    const struct { unsigned word,value; enum r11_verdict verdict; } changes[]={
        {0,0,R11_EMPTY},{0,0xffff,R11_EMPTY},{2,0x0134,R11_IDENTITY},
        {2,0x0117,R11_IDENTITY},{3,0x14e4,R11_IDENTITY},{65,0x2205,R11_IDENTITY},
        {64,0x5372,R11_FORMAT},{233,9,R11_FORMAT}
    };
    for (unsigned i=0;i<sizeof changes/sizeof *changes;i++) {
        init(&f);
        f.words[0][changes[i].word]=changes[i].value;
        seal(f.words[0]);
        check(&f,changes[i].verdict,234,2,0);
    }
    for (unsigned fill=0;fill<2;fill++) {
        init(&f);
        memset(f.words,fill?0xff:0,sizeof f.words);
        check(&f,R11_EMPTY,234,2,0);
    }
    /* Vary each unconstrained word while preserving a valid footer. */
    for (unsigned i=0;i<233;i++) {
        if (i==2 || i==3 || i==64 || i==65) continue;
        init(&f);
        f.words[1][i]^=2;
        seal(f.words[1]);
        check(&f,R11_CHANGED,468,4,2);
    }
    init(&f);
    /* Find two distinct valid images with the same footer. */
    for (unsigned i=1;i<=65535;i++) {
        f.words[1][232]=i;
        seal(f.words[1]);
        if (f.words[1][233]==f.words[0][233])break;
    }
    assert(f.words[1][233]==f.words[0][233] && f.words[1][232]!=0);
    check(&f,R11_CHANGED,468,4,2);
    memcpy(f.words[0],f.words[1],sizeof f.words[0]);
    check(&f,R11_VALID,468,4,2);
    puts("PASS R11 two passes, 7488 bit faults, 468 interrupted reads, guards, identity, drift and scrub");
}
