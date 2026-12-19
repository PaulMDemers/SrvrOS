/* Replay decoded single-contact coordinates through the production driver.
 * Input rows are sample_us, x, y, contact count and physical button.
 * Keep timing as recorded plus two constant-cadence controls. */
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <srvros/trackpad_pointer.h>

int main(void) {
    struct trackpad_pointer state[6]={0};
    uint64_t t,last=0,n=0;
    int x,y;
    unsigned count,pressed;
    for (;;) {
        int fields=scanf("%" SCNu64 " %d %d %u %u",&t,&x,&y,&count,&pressed);
        if (fields==EOF) break;
        if (fields!=5 || t<last || count>1 || pressed>1 ||
            x<INT16_MIN || x>INT16_MAX || y<INT16_MIN || y>INT16_MAX) return 1;
        last=t;
        n++;
        struct apple_trackpad_frame f={.count=count,.button=pressed,
            .contacts={{.x=x,.y=y,.touch_major=50}}};
        for (unsigned i=0;i<6;i++) {
            struct trackpad_motion motion;
            uint64_t now=i<2?t:n*(i<4?2000:16667);
            trackpad_pointer_configured(&state[i],&f,true,false,now,3,
                i%2?SRV_POINTER_ACCELERATION:0,&motion);
            printf("%d %d%c",motion.dx,motion.dy,i==5?'\n':' ');
        }
    }
    return !n || ferror(stdin) || ferror(stdout);
}
