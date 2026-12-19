#pragma once
#include "pro112_broker_tiles.h"

/* Immutable once sealed. The index is per frame, including unchanged tiles.
 * Hashes only select a bucket. Reuse requires an exact 4 KiB comparison. */
enum { Q112_LIMIT=98304, Q112_BUCKETS=131072, Q112_COUNT=180, Q112_OUT=300 };
struct q112 {
    unsigned count,used;
    uint32_t head[Q112_BUCKETS],next[Q112_LIMIT],id[Q112_COUNT][B112_PAGES];
    uint64_t tile[Q112_LIMIT][512];
};
extern struct q112 *queue112;
static inline unsigned q112_source(unsigned n) {
    return n<Q112_COUNT ? n : 2*(Q112_COUNT-1)-n;
}
static inline bool q112_equal(const uint64_t *a,const uint64_t *b) {
    for (unsigned i=0;i<512;i++) if (a[i]!=b[i]) return false;
    return true;
}
static inline unsigned q112_intern(struct q112 *q,const uint64_t *src) {
    uint64_t h=0;
    for (unsigned i=0;i<512;i++) h=(h^src[i])*1099511628211ull;
    unsigned bucket=(h^(h>>32))%Q112_BUCKETS;
    for (unsigned ref=q->head[bucket];ref;ref=q->next[ref-1])
        if (q112_equal(q->tile[ref-1],src)) return ref;
    if (q->used>=Q112_LIMIT) return 0;
    unsigned j=q->used++;
    for (unsigned i=0;i<512;i++) q->tile[j][i]=src[i];
    q->next[j]=q->head[bucket];
    return q->head[bucket]=j+1;
}
static inline bool q112_append(struct q112 *q,unsigned n,const uint64_t *data,const uint32_t *dirty) {
    if (!q || n>=Q112_COUNT || n!=q->count) return false;
    for (unsigned t=0;t<B112_PAGES;t++) {
        unsigned ref=0;
        if (dirty[t/B112_COLS]&(1u<<(t%B112_COLS))) ref=q112_intern(q,data+512*t);
        else if (n>=2) ref=q->id[n-2][t];
        if (!ref || ref>q->used) return false;
        q->id[n][t]=ref;
    }
    q->count++;
    return true;
}
/* Restore damage relative to the previous contents of this physical slot.
 * The first two frames are also installed by pattern_start before binding. */
static inline bool q112_draw(const struct q112 *q,unsigned n,uint64_t *out,bool flush) {
    if (!q || n>=Q112_OUT || q->count!=Q112_COUNT || q->used>Q112_LIMIT) return false;
    for (unsigned t=0;t<B112_PAGES;t++) {
        unsigned ref=q->id[q112_source(n)][t];
        if (!ref || ref>q->used) return false;
        if (n>=2 && ref==q->id[q112_source(n-2)][t]) continue;
        uint64_t *dst=out+t*512;
        for (unsigned i=0;i<512;i++) dst[i]=q->tile[ref-1][i];
        if (flush) for (unsigned i=0;i<512;i+=8)
            __asm__ volatile("clflush (%0)"::"r"(dst+i):"memory");
    }
    return true;
}
