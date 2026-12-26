#include <srvros/device_watch.h>
#include <assert.h>
#include <pthread.h>
#include <stdio.h>

static const struct watch_target target={.generation=1,.requester=0x30};

struct fixture {
    struct device_watch watch;
    unsigned calls;
    bool confirm;
};

static bool trip(void *ctx) {
    struct fixture *f=ctx;
    assert(!f->calls++);
    assert(device_watch_poll(&f->watch,0)==WATCH_TRIPPING);
    assert(!device_watch_progress(&f->watch) && !device_watch_close(&f->watch));
    return f->confirm;
}

static void start(struct fixture *f) {
    assert(device_watch_start(&f->watch,target,10,5,12,trip,f));
    assert(!device_watch_start(&f->watch,target,10,5,12,trip,f));
    assert(device_watch_state(&f->watch)==WATCH_LIVE);
}

static void *race(void *ctx) {
    struct device_watch *w=ctx;
    while (device_watch_state(w)==WATCH_OFF) {}
    for (unsigned i=0;i<32 && device_watch_progress(w);i++) {}
    device_watch_close(w);
    return 0;
}

static void fault_latch(void) {
    for (unsigned i=0;i<4;i++) {
        unsigned failed=0;
        struct fixture f={.watch.failure=&failed};
        struct device_watch *w=&f.watch;
        if (i) start(&f);
        if (i>=2) assert(device_watch_close(w));
        if (i==3) assert(device_watch_poll(w,12)==WATCH_DONE);
        __atomic_store_n(&failed,1,__ATOMIC_RELEASE);
        assert(!device_watch_start(w,target,10,5,12,trip,&f));
        enum watch_state expected=!i ? WATCH_OFF : i==3 ? WATCH_DONE : WATCH_UNCERTAIN;
        assert(device_watch_state(w)==expected && !device_watch_progress(w) && !device_watch_close(w));
        assert(device_watch_poll(w,15)==expected && !f.calls);
    }
}

int main(void) {
    fault_latch();
    struct fixture stop={.confirm=true};
    start(&stop);
    assert(device_watch_progress(&stop.watch) && device_watch_stop(&stop.watch));
    assert(device_watch_state(&stop.watch)==WATCH_STOPPING && !stop.calls);
    assert(!device_watch_stop(&stop.watch) && !device_watch_progress(&stop.watch));
    assert(!device_watch_close(&stop.watch) && device_watch_poll(&stop.watch,11)==WATCH_BLOCKED);
    assert(stop.calls==1 && !device_watch_stop(&stop.watch));
    struct fixture f={0};
    struct device_watch *w=&f.watch;
    assert(!device_watch_start(w,target,0,1,2,trip,&f) && !device_watch_start(w,target,1,0,2,trip,&f));
    assert(!device_watch_start(w,target,1,2,1,trip,&f) && !device_watch_start(w,target,1,1,1,0,&f));
    assert(!device_watch_close(w) && !device_watch_progress(w) && device_watch_poll(w,12)==WATCH_OFF);
    assert(!device_watch_start(w,(struct watch_target){0},1,1,1,trip,&f));
    start(&f);
    assert(device_watch_progress(w) && device_watch_poll(w,14)==WATCH_LIVE);
    assert(device_watch_close(w) && !device_watch_progress(w) && !device_watch_close(w));
    assert(device_watch_poll(w,18)==WATCH_DONE && device_watch_poll(w,100)==WATCH_DONE && !f.calls);
    for (unsigned i=0;i<6;i++) {
        struct fixture g={.confirm=i%2};
        start(&g);
        w=&g.watch;
        if (i==1) assert(device_watch_progress(w));
        if (i==2) assert(device_watch_close(w));
        if (i==3) {
            for (unsigned t=11;t<22;t++)
                assert(device_watch_progress(w) && device_watch_poll(w,t)==WATCH_LIVE);
        }
        if (i==4) assert(device_watch_poll(w,13)==WATCH_LIVE);
        enum watch_state end=g.confirm ? WATCH_BLOCKED : WATCH_UNCERTAIN;
        assert(device_watch_poll(w,i==3?22:i==4?12:i==5?0:15)==end);
        assert(!device_watch_start(w,target,100,5,10,trip,&g) && !device_watch_progress(w) && !device_watch_close(w));
        assert(device_watch_poll(w,101)==end && g.calls==1);
    }
    for (unsigned i=0;i<500;i++) {
        struct fixture g={.confirm=true};
        pthread_t thread;
        assert(!pthread_create(&thread,NULL,race,&g.watch));
        assert(device_watch_start(&g.watch,target,10,5,12,trip,&g));
        assert(device_watch_poll(&g.watch,15)==WATCH_BLOCKED);
        assert(!pthread_join(thread,NULL) && g.calls==1 && device_watch_state(&g.watch)==WATCH_BLOCKED);
    }
    puts("PASS device watch closure, timeout, fallback, absolute limit and 500 concurrent expirations");
}
