#ifndef PRO121_READERS_H
#define PRO121_READERS_H
#include <stdbool.h>
#include <stdint.h>

enum {
#ifdef PRO121_IRQ
    PRO121_IRQ_WORDS=9, PRO121_IRQ_SETS=4,
    PRO121_AUX_MAPS=3*(4+9)+2*7+PRO121_IRQ_SETS*PRO121_IRQ_WORDS,
#else
    PRO121_AUX_MAPS=3*(4+9)+2*7,
#endif
    /* Bits 0..6 identify deviations in capture order. */
    PRO121_READER_DRIFT = 1u<<7,
    PRO121_READER_INVALID = 1u<<8
};
struct pro121_aux {
    uint64_t begin[2],end[2];
    uint32_t wells[4],raw[2][7];
    unsigned samples,guards;
#ifdef PRO121_IRQ
    struct pro121_irq_sample {
        uint64_t begin,end;
        uint32_t raw[PRO121_IRQ_WORDS],command,pin,msi;
    } irq[PRO121_IRQ_SETS];
    unsigned irq_count;
#endif
};

/* Zero means only that both guarded observations match release
 * 707adea4bb41f7e1. It cannot authorize reuse, writes or a flip.
 * Check the entire PSR word, including the recorded link indication.
 * Neither a different idle encoding nor an unknown bit is qualified. */
static inline unsigned pro121_reader_blockers(const struct pro121_aux *a,
        uint64_t observed,unsigned maps,unsigned unmaps,bool complete,bool synthetic) {
    static const uint32_t expected[7]={
        0x80002900,0,0,0x82010006,0x00100001,0x04000000,0xc0000000
    };
    if (!a || !complete || a->samples!=2 || a->guards!=3 || !observed ||
        maps!=(synthetic ? 0u : PRO121_AUX_MAPS) || unmaps!=maps ||
        observed>=a->begin[0] || a->begin[0]>=a->end[0] ||
        a->end[0]>=a->begin[1] || a->begin[1]>=a->end[1])
        return PRO121_READER_INVALID;
    for (unsigned i=0;i<4;i++)
        if (a->wells[i]==UINT32_MAX || !(a->wells[i]&(1u<<30))) return PRO121_READER_INVALID;
    unsigned mask=0;
    for (unsigned i=0;i<7;i++) {
        uint32_t first=a->raw[0][i],second=a->raw[1][i];
        if (first==UINT32_MAX || second==UINT32_MAX) return PRO121_READER_INVALID;
        if (first!=second) mask|=PRO121_READER_DRIFT;
        if (first!=expected[i] || second!=expected[i]) mask|=1u<<i;
    }
    return mask;
}
#endif
