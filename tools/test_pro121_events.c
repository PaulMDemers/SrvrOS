#include <assert.h>
#include <stdio.h>
#include "../userspace/deskd/trial_wait.h"

#include "../userspace/deskd/pro121_keys.h"

static int level;
static unsigned writes;
static int panel(unsigned value) {
    if(!value)return level;
    assert(value>=5 && value<=100);
    writes++;
    return (int)value;
}

int main(void) {
    assert(pro121_audio_keys(true,true,0x10134208,0x106b7b00));
    assert(!pro121_audio_keys(false,true,0x10134208,0x106b7b00));
    assert(!pro121_audio_keys(true,false,0x10134208,0x106b7b00));
    assert(!pro121_audio_keys(true,true,0x10134208,0x106b7200));
    for(level=-1;level<=101;level++) {
        writes=0;
        int down=pro121_panel_step(panel,true),up=pro121_panel_step(panel,false);
        if(level<5 || level>100)assert(down==-1 && up==-1 && !writes);
        else {
            assert(down==(level-5<5?5:level-5) && up==(level+5>100?100:level+5));
            assert(writes==(level==5 || level==100?1u:2u));
        }
    }
    puts("Pro12,1 Home PASS panel range and speaker identity");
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
