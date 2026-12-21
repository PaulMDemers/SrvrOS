/* Deterministic host scheduler. Requests may arrive inside a critical
 * section, but only a verified empty window is a dispatch point. */
enum pause_point { BEFORE_MAP, MAP_CALLBACK, MAPPED, HALF_READ, UNMAP_CALLBACK,
                   AFTER_UNMAP, FIRST_PEER, SECOND_PEER, RETURNED, PUBLISH };
struct continuation {
    uint64_t root,epoch,serial;
    unsigned completed,invalidations;
};
static struct {
    bool enabled,pending,suspended,cancel,cancelled,failed;
    unsigned requests,deferred,resumes,points;
    struct continuation saved;
} schedule;
static bool resumable(struct continuation c);
#include "pro121_async.inc"
static bool peer_round(void);
static bool window_words(unsigned,unsigned,uint32_t *);
static void interrupt_at(enum pause_point point) {
    static const char *const names[]={"cancel-before","cancel-map","cancel-live","cancel-read",
        "cancel-unmap","cancel-clear","cancel-peer1","cancel-peer2","cancel-return","cancel-publish"};
    if(!schedule.enabled)return;
    bool first=window.completed==17;
    if(first && inbox.enabled) {
        async_event(point);
        return;
    }
    if(first && inject(names[point]))schedule.cancel=true;
    if(point==PUBLISH && window.completed==4095 && inject("cancel-last"))schedule.cancel=true;
    if(first && point==HALF_READ && inject("pause-unmap"))schedule.cancel=true;
    if(point>=FIRST_PEER)return;
    if(!first && (window.completed+1)%64)return;
    enum pause_point wanted=first?HALF_READ:(enum pause_point)(((window.completed+1)/64-1)%6);
    if(point!=wanted)return;
    assert(!schedule.pending && !schedule.suspended);
    schedule.pending=true;
    ++schedule.requests;
    schedule.points|=1u<<point;
    if(window.busy || window.changing)++schedule.deferred;
}
static bool resumable(struct continuation c) {
    return schedule.suspended && !schedule.failed && !schedule.cancel &&
        !window.busy && !peers.pending && !peers.active && vacant_window() &&
        c.root==read_cr3() && c.epoch==window.epoch && c.serial==window.serial &&
        c.completed==window.completed && c.invalidations==window.invalidations &&
        c.invalidations==2*c.serial;
}
static bool dispatch_inspection(void) {
    if(!schedule.enabled)return true;
    if(window.busy || window.changing || schedule.suspended || !vacant_window())return false;
    if(schedule.pending && !schedule.cancel) {
        schedule.pending=false;
        schedule.saved=(struct continuation){read_cr3(),window.epoch,window.serial,
                                             window.completed,window.invalidations};
        schedule.suspended=true;
        uint32_t probe[1024]={42};
        unsigned offset=TABLE_OFF+(window.completed%TABLE_PAGES)*4096;
        assert(!window_words(offset,1024,probe) && probe[0]==42);
        for(;;) {
            if(!peer_round())return false;
            interrupt_at(RETURNED);
            if(!schedule.pending || schedule.cancel)break;
            /* No recursion or new continuation while the first is live. */
            if(!resumable(schedule.saved))return false;
            if(inbox.extra==MAX_ROUNDS-1) {
                window.injected=inbox.storm;
                return false;
            }
            ++inbox.extra;
            schedule.pending=false;
        }
        if(inbox.enabled && window.completed==17) {
            if(schedule.cancel)window.injected=inbox.cancelling;
            else {
                if(inject("async-stale"))--schedule.saved.serial;
                if(!resumable(schedule.saved) || !drain_competitors())return false;
            }
        }
        if(inject("pause-epoch"))++schedule.saved.epoch;
        if(inject("pause-serial"))--schedule.saved.serial;
        if(inject("pause-offset"))++schedule.saved.completed;
        if(inject("pause-root"))schedule.saved.root=space_root(1);
        if(inject("pause-alias"))peer_tables[0][3][4]=ggtt|3;
        if(!schedule.cancel && !resumable(schedule.saved))return false;
        schedule.suspended=false;
        assert(!resumable(schedule.saved)); /* single use */
        if(!schedule.cancel)++schedule.resumes;
    }
    if(schedule.cancel) {
        if(!vacant_window() || peers.pending || peers.active || peers.visits!=2*peers.rounds ||
           window.invalidations!=2*window.serial)return false;
        schedule.pending=false;
        schedule.cancelled=true;
        return false;
    }
    return true;
}
