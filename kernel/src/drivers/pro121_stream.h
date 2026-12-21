/* Identical gates for the native observer and the RAM adapter. */
#ifndef PRO121_STREAM_H
#define PRO121_STREAM_H
#include "../../diagnostics/pro121_efi_snapshot.h"
#ifndef PRO121_LINEAR
#include "pro121_classes.h"
#endif

static bool pro121_stream_layout(const struct pro121_layout *l) {
    return l->passes==2 && l->entries==P121_MAX_TABLE && l->maps==4136 && !l->retained &&
        l->reason==6 && l->aux==4 && !l->readers && l->psr_control==0x100001 &&
        l->psr_status==0x4000000 && l->enabled==1 && !l->primary && !l->first &&
        !l->windows[0].first && l->windows[0].end==8704 && !l->windows[0].y &&
        l->windows[0].stride==10240 && l->usable==16128 && l->longest==7423 &&
        l->run_gpu==8704 && l->span_gpu==8704 && l->run_data==8705 && l->span_data==8705;
}

static bool pro121_stream_pair(const struct pro121_layout *l,const struct pro121_watch *w,
                               const struct intel_backing_result *b,unsigned pair) {
    for(unsigned i=0;i<P121_PRIVATE_BANDS;i++)
        if(w->base[i] || w->end[i])return false;
    return pair<3 && pro121_stream_layout(l) && !w->drift && !w->hits &&
        w->passes==(pair==2?4u:2u) && w->entries==P121_MAX_TABLE &&
        pro121_table_equal(w->baseline,w->entries) && p121_ring_held() &&
        p121_ring_backing(w->baseline,w->entries,b->stolen_base,b->stolen_end);
}

#ifdef PRO121_LINEAR
#include "pro121_linear.h"
struct pro121_linear_result {
    uint64_t begin,end,checked;
    bool accepted,unchanged;
};
static struct pro121_linear_result pro121_measure_linear(const uint64_t *table,
                                                         const struct intel_backing_result *b) {
    struct pro121_linear_result r={0};
    r.begin=pro121_ticks();
    r.accepted=linear_classes(table,b);
    r.end=pro121_ticks();
    r.unchanged=pro121_table_equal(table,P121_MAX_TABLE);
    r.checked=pro121_ticks();
    return r;
}
static bool pro121_linear_ok(struct pro121_linear_result r) {
    return r.accepted && r.unchanged && r.begin && r.begin<r.end && r.end<r.checked;
}
#else
/* Last operation on the saved words. Grouping destroys GGTT order. */
static bool pro121_stream_classes(uint64_t *table,const struct intel_backing_result *b) {
    struct private_shared s=private_locate(table,b->stolen_base,b->stolen_end);
    if(!s.valid || !s.guard || !s.guard_present || s.runs!=2 || s.total!=49154 ||
       s.ranges[0].first || s.ranges[0].end!=1 || s.ranges[1].first!=16383 ||
       s.ranges[1].end!=P121_APERTURE)return false;
    struct private_classes c=private_classify(table,P121_MAX_TABLE,b->stolen_base,b->stolen_end);
    const unsigned interior=P121_MAX_TABLE-P121_APERTURE-1;
    return !c.unknown && c.groups==1 && c.flags==1 && c.uniform==interior &&
        c.largest==interior && c.cross==interior && c.stolen==interior && c.longest==interior;
}
#endif
#ifdef PRO121_COMPARE
#include "pro121_linear.h"
struct pro121_comparison {
    uint64_t begin,linear_end,grouped_start,end;
    bool linear,unchanged,grouped;
};

/* Linear is read-only. Recheck every ordered word against the bound
 * import between timings, before grouping destroys the saved order. */
static struct pro121_comparison pro121_compare(uint64_t *table,const struct intel_backing_result *b) {
    struct pro121_comparison c={0};
    c.begin=pro121_ticks();
    c.linear=linear_classes(table,b);
    c.linear_end=pro121_ticks();
    c.unchanged=pro121_table_equal(table,P121_MAX_TABLE);
    if(c.unchanged) {
        c.grouped_start=pro121_ticks();
        c.grouped=pro121_stream_classes(table,b);
        c.end=pro121_ticks();
    }
    return c;
}
static bool pro121_compare_ok(struct pro121_comparison c) {
    return c.linear && c.unchanged && c.grouped && c.begin && c.begin<c.linear_end &&
        c.linear_end<c.grouped_start && c.grouped_start<c.end;
}
#endif

static void pro121_stream_clear(volatile uint64_t *table) {
    for(unsigned i=0;i<P121_MAX_TABLE;i++)table[i]=0;
}
#endif
