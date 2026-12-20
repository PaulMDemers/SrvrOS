/* Paired interactive image only. Classify by actual motion, not the prompt.
 * A retry belongs to the original batch even if a new event arrived. */
#ifdef SRVROS_PRO121_SWEEP
#include "pro121_sweep.h"
enum { MOTION_DWELL=48000000 };
#else
enum { MOTION_DWELL=47000000 };
#endif
struct motion_row {
    unsigned count,retries,recovered,missed,invalid,late,merged;
    uint64_t gap_sum,gap_max,complete_sum,complete_max;
};
struct motion_trial {
    unsigned phase,origin;
    uint64_t deferred_at;
    struct motion_row rows[6][3];
    bool bad;
};
#ifndef SRVROS_PRO121_SWEEP
static unsigned motion_phase(uint64_t elapsed) {
    return elapsed<4000000?0:elapsed>=44000000?5:1+(elapsed-4000000)/10000000;
}
static const char *motion_prompt(unsigned phase) {
    static const char *const prompts[]={
        "Watch for horizontal splits and lag. Four 10s rounds. Follow this banner.",
        "1/4  A   Sweep the pointer left and right across Help without clicking.",
        "2/4  B   Repeat those pointer sweeps at the same speed. Watch for splits or lag.",
        "3/4  A   Drag Help by the title bar left and right. Stay away from screen edges.",
        "4/4  B   Keep dragging Help at the same speed. Watch its edges for splits or lag.",
        "Release the button. Remember A vs B for pointer and drag. Returning to Ubuntu."
    };
    return prompts[phase];
}
#endif
static void motion_record(struct motion_trial *m,unsigned kind,struct scan_trial *t,
        unsigned fallback_before,unsigned invalid_before,unsigned late_before,long end) {
    if(m->deferred_at) {
        struct motion_row *r=&m->rows[m->phase][m->origin];
        if(t->pending.retried || end<=0 || t->begin<m->deferred_at || (uint64_t)end<t->begin) {
            m->bad=true;
            return;
        }
        uint64_t gap=t->begin-m->deferred_at,complete=(uint64_t)end-m->deferred_at;
        r->gap_sum+=gap;
        r->complete_sum+=complete;
        if(gap>r->gap_max)r->gap_max=gap;
        if(complete>r->complete_max)r->complete_max=complete;
        if(t->fallback!=fallback_before)r->missed++;else r->recovered++;
        if(kind)r->merged++;
        kind=m->origin;
        m->deferred_at=0;
    } else {
        m->rows[m->phase][kind].count++;
        if(t->pending.retried) {
            m->origin=kind;
            m->deferred_at=t->begin;
            m->rows[m->phase][kind].retries++;
        }
    }
    m->rows[m->phase][kind].invalid+=t->invalid-invalid_before;
    m->rows[m->phase][kind].late+=t->late-late_before;
}
static void motion_report(const struct motion_trial *m) {
    for(unsigned phase=1;phase<=4;phase++)for(unsigned k=0;k<3;k++) {
        const struct motion_row *r=&m->rows[phase][k];
        desk_log("pro121-motion: phase=%u kind=%u batches=%u retries=%u recovered=%u missed=%u merged=%u invalid=%u late=%u gap_sum=%llu gap_max=%llu complete_sum=%llu complete_max=%llu\n",
            phase,k,r->count,r->retries,r->recovered,r->missed,r->merged,r->invalid,r->late,
            (unsigned long long)r->gap_sum,(unsigned long long)r->gap_max,
            (unsigned long long)r->complete_sum,(unsigned long long)r->complete_max);
    }
    desk_log("pro121-motion-end: phase=%u pending=%u bad=%u\n",m->phase,(unsigned)!!m->deferred_at,(unsigned)m->bad);
}
