/* Single scheduler CPU. Never wait with a root or service scope held.
 * A positive result is possible only before strip zero. After a refusal
 * the ordinary framebuffer writer still owns validation and the copy. */
#include "pro121_home_scan.h"
#include "pro121_scan_budget.h"
#include "bcm43602_probe.h"
enum { HOME_ROWS=1120, HOME_REENTRY_US=20 };
static struct {
    uint64_t pid,spent,first,previous,started;
    unsigned x,y,w,h,left,retries,requested,reserve;
    bool copying,disabled;
    uint64_t updates,admitted,delays,limits,sizes,overruns,tall,peak;
} home_scan;
#ifdef SRVROS_PRO121_FLIP
#include "pro121_flip_native.inc"
#endif

bool pro121_home_hints(void) {
    return upload.active && !upload.failed && !home_scan.disabled;
}

bool pro121_home_open(void) {
    if(bcm43602_exit_fenced() && pro121_home_clock())pro121_upload_open();
#ifdef SRVROS_PRO121_FLIP
    if(upload.active) {
        if(flip_open()) {
            home_scan.disabled=true;
            console_write("pro121-flip: ready, two 2560x1600 surfaces\n");
            return true;
        }
        console_printf("pro121-flip: admission refused step=%u retained=%u\n",
            (uint64_t)flip.step,(uint64_t)flip.fault);
        if(flip.fault)return false;
    }
#endif
    console_printf("pro121-home-scan: v2 active=%u rows=1120 pixels=1850000 shared_us=10000\n",
                   (uint64_t)pro121_home_hints());
    /* Unavailable observation is an ordinary inherited desktop. */
    return true;
}

bool pro121_home_close(void) {
#ifdef SRVROS_PRO121_FLIP
    if(flip.registered) {
        if(!flip_close())return false;
    } else console_printf("pro121-flip: fallback step=%u\n",(uint64_t)flip.step);
#endif
    bool complete=!home_scan.left && !home_scan.copying && !home_scan.retries;
    bool clean=pro121_upload_close();
    console_printf("pro121-home-scan: updates=%u admitted=%u waits=%u limit=%u size=%u tall=%u peak_us=%u overrun=%u disabled=%u complete=%u clean=%u\n",
        home_scan.updates,home_scan.admitted,home_scan.delays,home_scan.limits,
        home_scan.sizes,home_scan.tall,home_scan.peak,home_scan.overruns,
        (uint64_t)home_scan.disabled,(uint64_t)complete,(uint64_t)clean);
    home_scan.disabled=true;
    return complete && clean;
}

int pro121_home_begin(uint64_t pid,unsigned count) {
    if(!pid || !pro121_home_hints() || !count || count>16 || home_scan.left ||
       home_scan.copying || (home_scan.pid && home_scan.pid!=pid))return -1;
    home_scan.pid=pid;
    home_scan.left=count;
    home_scan.spent=0;
    home_scan.updates++;
    return 0;
}

static int home_drop_hints(void) {
    home_scan.disabled=true;
    home_scan.left=home_scan.retries=0;
    home_scan.copying=false;
    return 0;
}

int pro121_home_try(uint64_t pid,uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
    if(!home_scan.left || pid!=home_scan.pid)return 0;
    if(home_scan.copying || !pro121_home_hints() || !w || !h || x>=2560 || y>=1600 ||
       w>2560-x || h>1600-y)return home_drop_hints();
    if(home_scan.retries && (x!=home_scan.x || y!=home_scan.y || w!=home_scan.w ||
       h!=home_scan.h))return home_drop_hints();
    unsigned budget=launch_budget(w,h);
    if(!budget && h<=HOME_ROWS && w*h<=FOURTH_PIXELS)budget=FOURTH_ORDER;
    if(!budget) {
        home_scan.sizes++;
        home_scan.left--;
        return 0;
    }
    struct upload_stamp s;
    if(!p121_ring_held() || vmm_current_address_space()!=upload.a.cr3 ||
       !upload_mode() || !upload_stamp(&s) || s.begin<home_scan.previous) {
        upload.failed=true;
        return home_drop_hints();
    }
    home_scan.previous=s.end;
    if(!home_scan.retries) {
        home_scan.first=s.begin;
        home_scan.requested=0;
        home_scan.x=x;home_scan.y=y;home_scan.w=w;home_scan.h=h;
    }
    /* Charge late wakes in full and never refund an early retry. */
    uint64_t elapsed=s.end-home_scan.first;
    if(elapsed<home_scan.requested)elapsed=home_scan.requested;
    unsigned delay=s.frame==s.after && s.end-s.begin<=5 ? launch_delay(y,h,s.line,budget) : 20;
    /* Leave room for yield quantization, re-entry and the new probe.
     * An interrupt can still delay the caller. Charge the actual delay. */
    if(delay && home_scan.retries<LAUNCH_TRIES && home_scan.spent<LAUNCH_US &&
       elapsed<=LAUNCH_US-home_scan.spent && delay+HOME_REENTRY_US<=LAUNCH_US-home_scan.spent-elapsed) {
        home_scan.requested+=delay;
        home_scan.delays++;
        home_scan.retries++;
        return (int)delay;
    }
    home_scan.spent+=elapsed;
    if(home_scan.spent>home_scan.peak)home_scan.peak=home_scan.spent;
    home_scan.retries=0;
    home_scan.left--;
    if(delay) {
        home_scan.limits++;
        return 0;
    }
    home_scan.admitted++;
    home_scan.tall+=h>FOURTH_ROWS;
    home_scan.copying=true;
    home_scan.started=s.begin;
    home_scan.reserve=budget;
    return 0;
}

/* Called once, immediately after the final ordered strip. Never repeat a
 * completed write. Stop scheduling on a clock fault or a missed reserve. */
void pro121_home_done(uint64_t pid) {
    if(!home_scan.copying || pid!=home_scan.pid)return;
    home_scan.copying=false;
    uint64_t end=timer_monotonic_us();
    if(end<home_scan.previous || end-home_scan.started>=home_scan.reserve) {
        home_scan.overruns++;
        home_drop_hints();
    }
    home_scan.previous=end;
}
