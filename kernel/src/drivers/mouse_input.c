#include <srvros/mouse.h>
#include "air61_delivery.h"
#include <limits.h>
#include <srvros/scheduler.h>
#include <srvros/process.h>
#include <srvros/timer.h>
#ifdef SRVROS_PRO112_POINTER
#include "../../diagnostics/pro112_pointer.h"
#endif

/* One CPU currently owns input. IRQ exclusion also covers producers reached
 * from storage service hooks. Keep button edges even if userspace is delayed. */
#define MOUSE_QUEUE_SIZE 64
static struct mouse_event queue[MOUSE_QUEUE_SIZE];
static unsigned head,count;
static uint64_t queued_first[MOUSE_QUEUE_SIZE],queued_last[MOUSE_QUEUE_SIZE];
static struct input_timing queue_oldest,queue_latest;
static struct scheduler_wait_queue input_waiters;
struct scheduler_wait_queue *mouse_wait_queue(void) { return &input_waiters; }
static uint64_t overflows;
#define MOUSE_SOURCES (2 + MOUSE_VIRTIO_SOURCES + MOUSE_USB_SOURCES)
static uint8_t source_buttons[MOUSE_SOURCES],blocked[MOUSE_SOURCES];
static uint8_t combined_buttons(void) {
    uint8_t buttons=0;
    for(unsigned i=0;i<MOUSE_SOURCES;i++) buttons|=source_buttons[i]&~blocked[i];
    return buttons;
}
static uint64_t lock(void) {
#ifndef SRVROS_MOUSE_TEST_HOST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return flags;
#else
    return 0;
#endif
}
static void unlock(uint64_t flags) {
#ifndef SRVROS_MOUSE_TEST_HOST
    if (flags&(1ull<<9)) __asm__ volatile("sti" ::: "memory");
#else
    (void)flags;
#endif
}
#ifdef SRVROS_AIR62_PRESENT
#include "air62_pointer.h"
static struct air62_pointer latest_motion;

struct air62_pointer air62_pointer_take(void) {
    uint64_t flags=lock();
    struct air62_pointer sample=latest_motion;
    latest_motion=(struct air62_pointer){0};
    unlock(flags);
    return sample;
}
#endif

static bool observing;
static struct air61_delivery pending_delivery;
static struct air61_deliveries deliveries;
static uint64_t prior_report;

void air61_delivery_begin(void) {
    uint64_t flags=lock();
    pending_delivery=(struct air61_delivery){0};
    deliveries.total=prior_report=0;
    observing=true;
    unlock(flags);
}
const struct air61_deliveries *air61_delivery_end(void) {
    uint64_t flags=lock();
    observing=false;
    unlock(flags);
    return &deliveries;
}
void air61_delivery_report(uint64_t dispatch,bool changed) {
    if(!observing)return;
    uint64_t flags=lock();
    struct air61_delivery *p=&pending_delivery;
    if(p->previous) {
        if(!p->reports++)p->first_report=dispatch;
        p->last_report=dispatch;
        p->changed+=changed;
        if(prior_report && dispatch>=prior_report && dispatch-prior_report>p->max_gap)
            p->max_gap=dispatch-prior_report;
    }
    prior_report=dispatch;
    unlock(flags);
}
/* A normal scan drains to one empty read. Retain additional empty
 * scans or a long delivery interval, including a delayed desktop. */
static void delivery_scan(uint64_t now) {
    struct air61_delivery *p=&pending_delivery;
    if(p->previous && now>=p->previous && (p->empty>1 || now-p->previous>=24000)) {
        p->scan=now;
        p->oldest=queued_first[head];
        p->newest=queued_last[head];
        uint64_t i=deliveries.total++;
        if(i<AIR61_DELIVERIES)deliveries.rows[i]=*p;
    }
    *p=(struct air61_delivery){.previous=(queue[head].buttons&1)?now:0};
}

static int32_t sum(int32_t a,int32_t b) {
    int64_t n=(int64_t)a+b;
    return n>INT32_MAX?INT32_MAX:n<INT32_MIN?INT32_MIN:(int32_t)n;
}
static void inject_mode(unsigned source,int32_t dx,int32_t dy,int32_t wx,int32_t wy,uint8_t buttons,bool absolute) {
    uint64_t flags=lock();
    uint8_t previous=combined_buttons();
    source_buttons[source]=buttons&7;
    blocked[source]&=buttons;
    buttons=combined_buttons();
    /* An absolute (0,0) is a real position, including the first sample. */
    if (!absolute && !dx && !dy && !wx && !wy && buttons==previous) { unlock(flags); return; }
    /* Never coalesce movement into a button edge: its click position matters. */
    if (count && previous==buttons) {
        struct mouse_event *last=&queue[(head+count-1)%MOUSE_QUEUE_SIZE];
        bool wheel=wx || wy,prior_wheel=last->wheel_x || last->wheel_y;
        bool same_direction=(!wx || !last->wheel_x || (wx>0)==(last->wheel_x>0)) &&
            (!wy || !last->wheel_y || (wy>0)==(last->wheel_y>0));
        if (last->buttons==buttons && !last->reserved && !(last->flags&MOUSE_CANCEL) &&
            ((last->flags&MOUSE_ABSOLUTE)!=0)==absolute &&
            wheel==prior_wheel && (!wheel || same_direction)) {
            /* Absolute samples replace positions; relative deltas accumulate.
             * Never merge across modes: their ordering affects the cursor. */
            last->dx=absolute?dx:sum(last->dx,dx); last->dy=absolute?dy:sum(last->dy,dy);
            last->wheel_x=sum(last->wheel_x,wx); last->wheel_y=sum(last->wheel_y,wy);
            /* Preserve the oldest constituent when coalescing. Mixed-source
             * batches are excluded from trackpad-only residence statistics. */
            unsigned index=(head+count-1)%MOUSE_QUEUE_SIZE;
            if(source==1 && queued_first[index]) queued_last[index]=timer_monotonic_us();
            else queued_first[index]=queued_last[index]=0;
            unlock(flags); return;
        }
    }
    if (count==MOUSE_QUEUE_SIZE) {
        /* Drop the ambiguous gesture, release all buttons and require a real
         * release before accepting another press from either source. */
        overflows++;
        head=0; count=1;
        for(unsigned i=0;i<MOUSE_SOURCES;i++) blocked[i]=source_buttons[i];
        queue[0]=(struct mouse_event){.flags=MOUSE_CANCEL};
        queued_first[0]=queued_last[0]=0;
        scheduler_wake_all(&input_waiters);
        process_file_poll_wake();
        unlock(flags); return;
    }
    queue[(head+count)%MOUSE_QUEUE_SIZE]=(struct mouse_event){
        .dx=dx,.dy=dy,.wheel_x=wx,.wheel_y=wy,.buttons=buttons,
        .flags=buttons|(absolute?MOUSE_ABSOLUTE:0),
        .reserved=previous!=buttons}; /* Internal edge marker, stripped on read. */
    queued_first[(head+count)%MOUSE_QUEUE_SIZE]=queued_last[(head+count)%MOUSE_QUEUE_SIZE]=
        source==1?timer_monotonic_us():0;
    count++;
    scheduler_wake_all(&input_waiters);
    process_file_poll_wake();
    unlock(flags);
}
static void inject(unsigned source,int32_t dx,int32_t dy,int32_t wx,int32_t wy,uint8_t buttons) {
    inject_mode(source,dx,dy,wx,wy,buttons,false);
}
void mouse_inject_event(int32_t dx,int32_t dy,uint8_t buttons) { inject(0,dx,dy,0,0,buttons); }
void mouse_inject_trackpad(int32_t dx,int32_t dy,uint8_t buttons) { inject(1,dx,dy,0,0,buttons); }
bool mouse_primary_held(void) {
    uint64_t flags=lock();
    bool held=(combined_buttons()&1)!=0;
    unlock(flags);
    return held;
}
bool mouse_pending(void) {
    uint64_t flags=lock();bool pending=count!=0;unlock(flags);return pending;
}
void mouse_discard_pending(void) {
    uint64_t flags=lock();
    head=count=0;
    pending_delivery=(struct air61_delivery){0};
    for(unsigned i=0;i<MOUSE_SOURCES;i++) blocked[i]=source_buttons[i];
    unlock(flags);
}
bool mouse_scan(struct mouse_event *out) {
    if (!out) return false;
    uint64_t flags=lock();
    if (!count) {
        if(observing && pending_delivery.previous)pending_delivery.empty++;
        unlock(flags); return false;
    }
    *out=queue[head]; out->reserved=0;
    if(queued_first[head]) {
        uint64_t now=timer_monotonic_us();
#ifdef SRVROS_PRO112_POINTER
        ptr112_record(2,now,queued_first[head],queued_last[head],ptr112_xy(out->dx,out->dy),out->buttons);
#endif
#ifdef SRVROS_AIR62_PRESENT
        if((out->dx || out->dy) && !out->wheel_x && !out->wheel_y && !(out->flags&MOUSE_CANCEL))
            latest_motion=(struct air62_pointer){queued_first[head],queued_last[head],now,out->buttons&1};
#endif
        if(observing)delivery_scan(now);
        input_timing_add(&queue_oldest,queued_first[head],now);
        input_timing_add(&queue_latest,queued_last[head],now);
    }
    if(observing && !queued_first[head])pending_delivery=(struct air61_delivery){0};
    head=(head+1)%MOUSE_QUEUE_SIZE; count--;
    unlock(flags); return true;
}

void mouse_queue_timing(struct input_timing *oldest,struct input_timing *latest) {
    uint64_t flags=lock();*oldest=queue_oldest;*latest=queue_latest;unlock(flags);
}

uint64_t mouse_overflow_count(void) {
    uint64_t flags=lock(),value=overflows;
    unlock(flags); return value;
}

void mouse_inject_trackpad_scroll(int32_t dx,int32_t dy,int32_t wx,int32_t wy,uint8_t buttons) {
    inject(1,dx,dy,wx,wy,buttons);
}

/* Only the owning display server changes these. Fixed mapping outside desktop. */
static unsigned trackpad_speed=3;
static unsigned trackpad_options;
void mouse_trackpad_settings(unsigned speed,unsigned options) {
    uint64_t flags=lock();trackpad_speed=speed;trackpad_options=options;unlock(flags);
}
void mouse_trackpad_get_settings(unsigned *speed,unsigned *options) {
    uint64_t flags=lock();*speed=trackpad_speed;*options=trackpad_options;unlock(flags);
}
/* Keep both edges at the same position, even when userspace is busy. Do not
 * combine a tap with a held external-mouse button or an overflow-blocked drag. */
void mouse_inject_trackpad_tap(uint8_t button) {
    uint64_t flags=lock();
    uint8_t held=0;
    for(unsigned i=0;i<MOUSE_SOURCES;i++) held|=source_buttons[i]|blocked[i];
    if((button==1 || button==2) && !held) {
        inject(1,0,0,0,0,button);inject(1,0,0,0,0,0);
    }
    unlock(flags);
}

static void cancel_source(unsigned source,bool force) {
    uint64_t flags=lock();
    if(source_buttons[source] || force) {
        source_buttons[source]=blocked[source]=0;
        head=0;count=1;
        uint8_t buttons=combined_buttons();
        queue[0]=(struct mouse_event){.buttons=buttons,.flags=MOUSE_CANCEL|buttons};
        queued_first[0]=queued_last[0]=0;
        scheduler_wake_all(&input_waiters);
        process_file_poll_wake();
    }
    unlock(flags);
}

void mouse_cancel_trackpad(void) { cancel_source(1,false); }
void mouse_inject_virtio(unsigned source,int32_t dx,int32_t dy,int32_t wx,int32_t wy,uint8_t buttons) {
    if(source<MOUSE_VIRTIO_SOURCES) inject(2+source,dx,dy,wx,wy,buttons);
}
void mouse_inject_virtio_absolute(unsigned source,int32_t x,int32_t y,int32_t wx,int32_t wy,uint8_t buttons) {
    if(source<MOUSE_VIRTIO_SOURCES && x>=0 && x<=MOUSE_ABSOLUTE_MAX && y>=0 && y<=MOUSE_ABSOLUTE_MAX)
        inject_mode(2+source,x,y,wx,wy,buttons,true);
}
void mouse_cancel_virtio(unsigned source) {
    if(source<MOUSE_VIRTIO_SOURCES) cancel_source(2+source,true);
}

void mouse_inject_usb(unsigned source,int32_t dx,int32_t dy,int32_t wx,int32_t wy,uint8_t buttons) {
    if(source<MOUSE_USB_SOURCES)inject(2+MOUSE_VIRTIO_SOURCES+source,dx,dy,wx,wy,buttons);
}
void mouse_cancel_usb(unsigned source) {
    if(source<MOUSE_USB_SOURCES)cancel_source(2+MOUSE_VIRTIO_SOURCES+source,true);
}
