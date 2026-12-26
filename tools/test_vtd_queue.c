#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/vtd_queue.h>

enum fault { NONE, DENY, TIMEOUT, BACKWARD, CORRUPT, LOST, FROZEN, STALE, LATE, REGRESS,
             MISALIGNED, OVERSHOOT, BAD_FAULT, TAIL_LOST, BAD_PAGE, STALE_BEFORE, CHANGED };
static const struct vtd_job plan={{0x200,1,97,0},0x1000000,0x1001000,0x1002000,
                                 0x1003040,1000000,0x51494452,64};

struct fake {
    struct vtd_ticket ticket;
    struct vtd_queue_io io;
    unsigned guards, reads, calls, writes, samples, pages, hit;
    enum fault fault;
    bool triggered,blocking;
    unsigned publications;
};

static uint64_t guard(void *ctx) {
    struct fake *f=ctx;
    assert(!f->triggered);
    ++f->guards;
    if (f->guards==f->hit) {
        if (f->fault==DENY || f->fault==TIMEOUT || f->fault==BACKWARD) f->triggered=true;
        if (f->fault==DENY) return 0;
        if (f->fault==TIMEOUT) return plan.deadline+1;
        if (f->fault==BACKWARD) return 1;
    }
    return f->fault==FROZEN ? 1 : 1+f->guards;
}

static bool proceed(struct fake *f) {
    assert(!f->triggered);
    if (++f->calls==f->hit && f->fault==LOST) f->triggered=true;
    return !f->triggered;
}

static bool read32(void *ctx,uint32_t reg,uint32_t *value) {
    struct fake *f=ctx;
    if (!proceed(f)) return false;
    unsigned polls=f->ticket.polls;
    switch (reg) {
    case 0x1c: *value=0xc7000000; break;
    case 0x20: *value=plan.root; break;
    case 0xb8: *value=plan.interrupts|7; break;
    case 0x90: *value=plan.queue; break;
    case 0x88: *value=polls<2 || (polls==3 && f->fault==TAIL_LOST) ? 64 : 128; break;
    case 0x80:
        *value=polls<2 ? 64 : polls==2 ? 96 : 128;
        if (polls==3 && f->fault==REGRESS) *value=80;
        if (polls==3 && f->fault==MISALIGNED) *value=97;
        if (polls==3 && f->fault==OVERSHOOT) *value=144;
        if (f->fault==FROZEN) *value=64;
        break;
    case 0x34: *value=polls && f->fault==BAD_FAULT ? 2 : 0; break;
    case 0x24: case 0xbc: case 0x94: case 0x8c: case 0x84: *value=0; break;
    default: assert(0);
    }
    if (++f->reads==f->hit && f->fault==CORRUPT) *value^=1;
    return true;
}

static bool verify(void *ctx,const struct vtd_job *job,const struct vtd_batch *batch,bool done) {
    struct fake *f=ctx;
    if (!proceed(f)) return false;
    assert(done==(f->pages++==(f->blocking?2u:1u)) && job->token==plan.token);
    const uint64_t expected[]={0x20000010031,0,0x100e2,0,0x14,0,0x5149445200000065,0x1003040};
    assert(!memcmp(batch->words,expected,sizeof expected));
    return !(f->fault==BAD_PAGE && done);
}

static bool write_tail(void *ctx,uint32_t tail) {
    struct fake *f=ctx;
    assert(!f->writes++ && tail==128 && f->ticket.state==VTD_SUBMITTED);
    assert(!vtd_queue_submit(&f->ticket,&plan,&f->io));
    return proceed(f);
}

static bool sample(void *ctx,uint64_t address,uint32_t *value) {
    struct fake *f=ctx;
    if (!proceed(f)) return false;
    assert(address==plan.completion);
    ++f->samples;
    *value=f->samples<4 ? 0 : plan.token;
    if (f->fault==LATE) *value=0;
    if ((f->fault==STALE && f->samples==2) || (f->fault==STALE_BEFORE && f->samples==1) ||
        (f->fault==CHANGED && f->samples==5)) *value=plan.token-1;
    return true;
}

static void run(struct fake *f, enum fault fault, unsigned hit) {
    *f=(struct fake){.fault=fault,.hit=hit,.io={f,guard,read32,verify,write_tail,sample}};
    bool ok=vtd_queue_submit(&f->ticket,&plan,&f->io);
    assert(ok==(fault==NONE));
    assert(f->ticket.state==(ok ? VTD_CONFIRMED : VTD_RETAINED));
    assert(f->ticket.attempts==f->writes && f->writes<=1 && f->ticket.polls<=256);
    assert(!vtd_queue_submit(&f->ticket,&plan,&f->io));
    if (ok) assert(f->samples==5 && f->ticket.polls==5);
    if (fault==FROZEN || fault==LATE) assert(f->ticket.polls==256);
}

/* Nonzero bus, fixed source-validated MSI, adjacent live peer. */
static uint64_t arena[10*512] __attribute__((aligned(4096)));
static bool publish(void *ctx,uint64_t address) {
    struct fake *f=ctx;
    assert(f->ticket.state==VTD_BLOCKING && f->publications<2);
    assert(address==(f->publications++?plan.interrupts:plan.root+4*4096));
    assert(arena[4*512]==plan.root+5*4096 && arena[512]==(97u<<16));
    return proceed(f);
}
static void prime(struct fake *f) {
    *f=(struct fake){.blocking=true,.io={f,guard,read32,verify,write_tail,sample}};
    memset(arena,0,sizeof arena);
    arena[4]=plan.root+4*4096+1;
    arena[4*512]=plan.root+5*4096+1;
    arena[4*512+1]=0x102;
    arena[512]=(97u<<16)|1;
    arena[513]=0x40200;
    arena[514]=(98u<<16)|1;
    arena[515]=0x40201;
}
static void emergency(void) {
    struct vtd_block block={arena,10,publish};
    struct fake f;
    unsigned words[]={512,513,4*512+1};
    for (unsigned i=0;i<3;i++) for (unsigned bit=0;bit<64;bit++) {
        prime(&f);
        arena[words[i]]^=1ull<<bit;
        assert(!vtd_queue_block_ready(&f.ticket,&plan,&f.io,&block));
        prime(&f);
        arena[words[i]]^=1ull<<bit;
        assert(!vtd_queue_block(&f.ticket,&plan,&f.io,&block));
        assert(!f.publications && !f.writes && f.ticket.state==VTD_RETAINED);
    }
    prime(&f);
    assert(vtd_queue_block_ready(&f.ticket,&plan,&f.io,&block));
    assert(!f.publications && !f.writes && f.ticket.state==VTD_UNUSED);
    prime(&f);
    assert(vtd_queue_block(&f.ticket,&plan,&f.io,&block));
    assert(f.ticket.state==VTD_MSI_BLOCKED && f.writes==1 && f.publications==2);
    unsigned total=f.calls;
    for (unsigned i=1;i<=total;i++) {
        prime(&f);
        f.fault=LOST;
        f.hit=i;
        assert(!vtd_queue_block(&f.ticket,&plan,&f.io,&block));
        assert(f.ticket.state==VTD_RETAINED && f.writes<=1 && f.triggered);
        assert(!vtd_queue_block(&f.ticket,&plan,&f.io,&block));
        assert(!vtd_queue_submit(&f.ticket,&plan,&f.io));
        assert(arena[514]==((98u<<16)|1) && arena[515]==0x40201);
    }
    printf("PASS watched VT-d MSI denial, 192 identity changes, %u callback losses, peer retained\n",total);
}
int main(void) {
    emergency();
    struct fake good,f;
    run(&good,NONE,0);
    for (unsigned i=1;i<=good.guards;++i) {
        run(&f,DENY,i);
        run(&f,TIMEOUT,i);
        if (i>1) run(&f,BACKWARD,i);
    }
    for (unsigned i=1;i<=good.calls;++i) run(&f,LOST,i);
    for (unsigned i=1;i<=good.reads;++i) run(&f,CORRUPT,i);
    for (enum fault fail=FROZEN;fail<=CHANGED;++fail) run(&f,fail,0);
    struct vtd_job bad=plan;
    for (unsigned i=0;i<8;++i) {
        bad=plan;
        switch (i) {
        case 0: bad.completion=bad.root+64; break;
        case 1: bad.tail=4032; break;
        case 2: bad.tail=1; break;
        case 3: bad.token=0; break;
        case 4: bad.queue=bad.interrupts; break;
        case 5: bad.completion++; break;
        case 6: bad.root=0xfee00000; break;
        case 7: bad.target.domain=0; break;
        }
        struct vtd_ticket ticket={0};
        assert(!vtd_queue_submit(&ticket,&bad,&good.io) && ticket.state==VTD_RETAINED && !ticket.attempts);
    }
    printf("PASS VT-d retirement: %u guards, %u callback losses, %u register changes, one tail attempt\n",
           good.guards,good.calls,good.reads);
}
