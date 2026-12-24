#ifndef PRO121_PUBLISH_H
#define PRO121_PUBLISH_H
#include <stdbool.h>
#include <stdint.h>
#include "pro121_tile.h"

/* CPU publication in unbound WB RAM only. The caller supplies the exact
 * band under a CPU lease. No aperture, MMIO, DMA or GPU reader here. */
struct publish_run {
    uint64_t begin,filled,flushed,end;
    unsigned lines,pixels,padding;
};

static bool publish_features(unsigned ebx,unsigned edx) {
    return ((ebx>>8)&255)==8 && (edx&(1u<<19)) && (edx&(1u<<26));
}
static bool publish_supported(void) {
    unsigned a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    return publish_features(b,d);
}

static bool publish_pattern(struct publish_run *r,volatile uint32_t *p,unsigned pages,
                            unsigned band,unsigned pass) {
    if(!r || r->begin || r->lines || r->pixels || r->padding || !p || (uintptr_t)p%4096 ||
       pass>1 || band>=6 || pages!=(band%3==2?1360u:1400u))return false;
    unsigned rows=band%3==2?480:560,words=rows*2560,total=pages*1024;
    unsigned origin=(band/3*1600+band%3*560)*2560;
    uint32_t mask=pass?0:UINT32_MAX;
    r->begin=now(NULL);
    for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<2560;x++)
        p[pro121_tile_word(x,y)]=private_pattern(origin+y*2560+x)^mask;
    for(unsigned i=words;i<total;i++)p[i]=0;
    __asm__ volatile("mfence":::"memory");
    r->filled=now(NULL);
    for(unsigned i=0;i<total;i+=16) {
        __asm__ volatile("clflush (%0)"::"r"(p+i):"memory");
#ifdef PRO121_PUBLISH_MODEL
        model_line(p,i);
#endif
        ++r->lines;
    }
    __asm__ volatile("mfence":::"memory");
    r->flushed=now(NULL);
#ifdef PRO121_PUBLISH_MODEL
    if(!model_barrier(p,pass,words,total))return false;
#endif
    /* Walk in memory order. Decode X tiles independently of the writer. */
    for(unsigned i=0;i<words;i++) {
        unsigned tile=i/1024,x=tile%20*128+i%128,y=tile/20*8+i%1024/128;
        if(p[i]!=(private_pattern(origin+y*2560+x)^mask))return false;
        ++r->pixels;
    }
    for(unsigned i=words;i<total;i++) {
        if(p[i])return false;
        ++r->padding;
    }
    r->end=now(NULL);
    return r->begin && r->begin<r->filled && r->filled<r->flushed &&
        r->flushed<r->end && r->end-r->begin<=250000 &&
        r->lines==pages*64 && r->pixels==words && r->padding==total-words;
}
#endif
