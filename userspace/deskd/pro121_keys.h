#pragma once
#include <stdbool.h>

static inline bool pro121_audio_keys(bool home, bool ready, unsigned vendor, unsigned subsystem) {
    return home && ready && vendor==0x10134208 && subsystem==0x106b7b00;
}

/* Use the same validated percentage interface as Settings. Zero queries
 * the current duty. Never send an out-of-range value or write at a limit. */
static inline int pro121_panel_step(int (*brightness)(unsigned), bool dim) {
    int old=brightness(0);
    if(old<5 || old>100)return -1;
    int next=dim?(old>10?old-5:5):(old<95?old+5:100);
    return next==old?old:brightness((unsigned)next);
}
