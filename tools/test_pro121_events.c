#include <assert.h>
#include <stdio.h>
#include "../userspace/deskd/trial_wait.h"

int main(void) {
    /* Zero is a valid drag/resize window index. A held button by itself
     * must retain normal tracking even if no client currently owns it. */
    for(unsigned mask=0;mask<256;mask++) {
        bool quiet=trial_quiet(mask&1,mask&2,mask&4,(mask&8)?0:-1,(mask&16)?0:-1,
                               mask&32,mask&64,!(mask&128));
        assert(quiet==(mask==0));
    }
    struct trial_wait_stats w={0};
    assert(trial_wait_complete(&w,1,100,100));
    assert(trial_wait_complete(&w,1,102,105));
    assert(trial_wait_complete(&w,0,105,115));
    assert(!trial_wait_complete(&w,-1,115,115));
    assert(!trial_wait_complete(&w,1,115,114));
    assert(w.ready==2 && w.timeouts==1 && w.errors==2 && w.elapsed_ticks==13 && w.max_ticks==10);
    puts("Pro12,1 wait PASS all idle gates, immediate and delayed events, timeout and fallback");
}
