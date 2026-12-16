#ifndef DESKD_TRIAL_WAIT_H
#define DESKD_TRIAL_WAIT_H

#include <stdbool.h>
#include <stdint.h>

/* Use the server's normal ten-tick housekeeping limit only when the
 * hardware trial would otherwise sleep for one tick without useful work. */
static inline bool trial_quiet(bool quit,bool painted,unsigned buttons,int drag,int resize,
                               bool pending_key,bool wallpaper,bool quiescent) {
    return !quit && !painted && !buttons && drag<0 && resize<0 &&
           !pending_key && !wallpaper && quiescent;
}

struct trial_wait_stats {
    uint64_t ready,timeouts,errors,elapsed_ticks,max_ticks;
};

static inline bool trial_wait_complete(struct trial_wait_stats *stats,long result,
                                       uint64_t start,uint64_t end) {
    if(result<0 || end<start) {
        stats->errors++;
        return false;
    }
    if(result) stats->ready++;
    else stats->timeouts++;
    stats->elapsed_ticks+=end-start;
    if(end-start>stats->max_ticks) stats->max_ticks=end-start;
    return true;
}

#endif
