#ifndef PRO121_SIMULATED_READERS_H
#define PRO121_SIMULATED_READERS_H
/* Host-only input to the paired validator. This clock sequences reader
 * samples independently of simulated plane deadlines. No MMIO or grants. */
#include "../kernel/diagnostics/pro121_readers.h"

enum reader_change {
    READER_NORMAL, VGA_ACTIVE, FBC_ACTIVE, FBC_SEGMENT, AIR_ROUTE,
    PSR_ENABLED, PSR_BUSY, PANEL_CHANGED, PAIR_STALE, PAIR_MISSING
};
struct simulated_readers {
    uint64_t last;
    unsigned checks,blockers,entries;
    enum reader_change next;
};

static bool reader_pair(struct simulated_readers *r) {
    if(r->blockers)return false;
    const uint32_t profile[]={0x80002900,0,0,0x82010006,0x00100001,0x04000000,0xc0000000};
    uint64_t t=r->last ? r->last : 1;
    struct pro121_aux a={
        .begin={t+1,t+3},.end={t+2,t+4},.samples=2,.guards=3,
        .wells={0xc0000000,0xc0000000,0xc0000000,0xc0000000}
    };
    for(unsigned n=0;n<2;n++)
        for(unsigned i=0;i<7;i++)a.raw[n][i]=profile[i];
    /* BDW SRD_STATUS[19:16] survives a completed sleep and exit. */
    for(unsigned n=0;n<2;n++)a.raw[n][5]|=(r->entries&15u)<<16;
    switch(r->next) {
    case READER_NORMAL:break;
    case VGA_ACTIVE:a.raw[0][0]=a.raw[1][0]=0;break;
    case FBC_ACTIVE:a.raw[0][1]=a.raw[1][1]=1u<<31;break;
    case FBC_SEGMENT:a.raw[1][2]=1;break;
    case AIR_ROUTE:a.raw[0][3]=a.raw[1][3]=0x82200000;break;
    case PSR_ENABLED:a.raw[0][4]|=1u<<31;break;
    case PSR_BUSY:a.raw[1][5]|=1u<<29;break;
    case PANEL_CHANGED:a.raw[1][6]=0;break;
    case PAIR_STALE:a.begin[0]=t;break;
    case PAIR_MISSING:a.samples=1;break;
    }
    r->next=READER_NORMAL;
    ++r->checks;
    r->blockers=pro121_reader_blockers(&a,t,0,0,true,true);
    if(r->blockers)return false;
    r->last=a.end[1];
    return true;
}
#endif
