#include <assert.h>
#include <stdio.h>
#include <srvros/intel_bdw_frame_owner.h>

struct fixture {
    struct bdw_frame_owner owner;
    unsigned samples, at, fault, steps, stop;
    uint64_t time;
};
static uint64_t tick(void *ctx)
{
    return ++((struct fixture *)ctx)->time;
}
static bool sample(void *ctx, struct bdw_frame_binding *b)
{
    struct fixture *f = ctx;
    *b = (struct bdw_frame_binding){1,2,4096,8192,3,4,12288,10,20,30,200};
    if (++f->samples != f->at) return true;
    switch (f->fault) {
    case 0: return false;
    case 1: b->display = 0; break;
    case 2: b->guard = 0; break;
    case 3: b->cpu_root++; break;
    case 4: b->dma_root++; break;
    case 5: b->upper = b->lower; break;
    case 6: b->lower = 0; break;
    case 7: b->image++; break;
    case 8: b->pci_begin = 0; break;
    case 9: b->peer_end = 10; break;
    case 10: b->graphics_end = 20; break;
    case 11: b->deadline = 31; break;
    case 12: f->time = 199; break;
    case 13: f->time = 0; break;
    case 14: assert(!bdw_frame_held(&f->owner,f->owner.phase)); break;
    }
    return true;
}
static bool step(struct bdw_frame_owner *o)
{
    struct fixture *f = o->parent;
    struct bdw_frame_owner copy = *o;
    assert(++f->steps == o->phase);
    assert(!bdw_frame_held(&copy,o->phase));
    assert(!bdw_frame_held(o,o->phase+1));
    /* Even if a child ignores a failed check the owner must revoke. */
    (void)bdw_frame_held(o,o->phase);
    return f->stop != o->phase;
}
static unsigned run(unsigned at, unsigned fault, unsigned stop)
{
    struct fixture f = {.time=30,.at=at,.fault=fault,.stop=stop};
    struct bdw_frame_owner *o = &f.owner;
    bool ok = !at && !stop;
    assert(!bdw_frame_held(o,BDW_FRAME_DRAW));
    assert(bdw_frame_takeover(o,&f,tick,sample,step,step,step) == ok);
    if (ok) {
        assert(f.steps == 4 && o->checks == 12 && o->phase == BDW_FRAME_RETURNED);
        assert(o->begin < o->planned && o->planned < o->end && o->end < o->binding.deadline);
    } else {
        assert(o->phase == BDW_FRAME_REFUSED && o->failed && !o->end);
        assert(f.steps <= o->failed && (!stop || stop == o->failed));
    }
    assert(!bdw_frame_held(o,BDW_FRAME_DRAW));
    assert(!bdw_frame_takeover(o,&f,tick,sample,step,step,step));
    return f.samples;
}
int main(void)
{
    unsigned count = run(0,0,0);
    for (unsigned at=1; at<=count; ++at)
        for (unsigned fault=0; fault<=14; ++fault) run(at,fault,0);
    for (unsigned stop=1; stop<=4; ++stop) run(0,0,stop);
    puts("PASS boot frame owner binding, lifetime, child failures and revocation");
}
