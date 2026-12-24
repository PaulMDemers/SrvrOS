/* Exercise the real inactive-slot copier against ordinary aligned RAM. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_PRO112_APPS
#include "../kernel/diagnostics/pro112_delta.h"
enum { M112_WORDS=B112_WORDS/2, PATTERN_WORDS=B112_WORDS };
struct b112_delta delta112;
static _Alignas(4096) uint64_t scan[2*M112_WORDS];
static _Alignas(4096) uint32_t mirror[2*B112_WORDS];
static uint32_t linear[B112_H][B112_W],reference[B112_WORDS];
static bool retain112=true;
static bool pro112_pinned(uint64_t base,uint64_t ticket) { return base==4096 && ticket==1; }
static bool pattern_mapping(uint64_t base) { return base==4096; }
static void *pmm_phys_to_virt(uint64_t base) { assert(base==4096);return scan; }
static unsigned pattern_compare(volatile uint64_t *data,bool clear) {
    assert(clear);
    for(unsigned i=0;i<PATTERN_WORDS;i++)if(data[i])return i;
    return PATTERN_WORDS;
}
#include "../kernel/diagnostics/pro112_live_copy.inc"

/* Include the last half-row without readable input padding. Check both
 * halves of each wide read and every unused destination word. */
static void audit_rows(void) {
    uint32_t dst[129],src[129];
    for (unsigned w=64;w<=128;w+=64) {
        for (unsigned i=0;i<129;i++) src[i]=i*0x1020305u+1;
        for (unsigned i=0;i<128;i++) dst[i+1]=i<w?src[129-w+i]:0;
        assert(b112_audit_row(dst+1,src+129-w,w));
        for (unsigned i=1;i<=128;i++) {
            uint32_t bit=1u<<(i%32);
            dst[i]^=bit;
            assert(!b112_audit_row(dst+1,src+129-w,w));
            dst[i]^=bit;
        }
    }
}

int main(void) {
    audit_rows();
    struct b112_tiles t={0};
    uint32_t dirty[B112_ROWS];
    assert(b112_damage(&t,0,0,B112_W,B112_H));
    for(unsigned n=0;n<12;n++) {
        unsigned back=n&1;
        uint32_t *out=mirror+back*B112_WORDS;
        if(n==2 || n==3) {
            linear[7][127]^=0xff;
            linear[1799][2879]^=1;
            assert(b112_damage(&t,0,0,B112_W,B112_H));
        }
        if(n>=6) {
            for(unsigned i=0;i<200;i++) {
                unsigned x=(n*331+i*73)%B112_W,y=(n*19+i*31)%B112_H;
                linear[y][x]^=1u<<(i%32);
                assert(b112_damage(&t,x,y,1,1));
            }
        }
        if(n<2) {
            memcpy(dirty,t.dirty[back],sizeof(dirty));
            assert(b112_pack(&t,back,out,*linear,true)==B112_PAGES);
        } else {
            int tiles=b112_delta_pack(&t,back,out,*linear,true,dirty,&delta112);
            assert(tiles>=0);
            if(n==2) {
                assert(tiles==2 && delta112.writes==2 && delta112.candidates==5175);
                assert(delta112.lines[0]==(UINT64_C(1)<<63));
                assert(delta112.lines[5174]==(UINT64_C(1)<<59));
            }
            if(n==3)assert(!tiles && !delta112.writes && delta112.candidates==5175);
            if(n==4)assert(tiles==2 && delta112.writes==2);
            if(n==5)assert(!tiles && !delta112.writes && !delta112.candidates);
        }
        struct b112_tiles full={0};
        assert(b112_damage(&full,0,0,B112_W,B112_H));
        assert(b112_pack(&full,0,reference,*linear,true)==B112_PAGES);
        assert(!memcmp(reference,out,sizeof(reference)));
        assert(pro112_live_copy(4096,1,n,mirror,dirty));
        assert(pro112_live_finish(4096,1,mirror,n+1));
    }
    mirror[B112_WORDS-1]^=1;
    assert(b112_delta_pack(&t,0,mirror,*linear,true,dirty,&delta112)<0);
    assert(!pro112_live_finish(4096,1,mirror,12));
    assert(!pro112_live_copy(4096,2,12,mirror,dirty));
    assert(pro112_live_clear(4096,1));
    puts("Retina deltas: alternating slots, reverted damage, padding, copy and retirement passed");
}
