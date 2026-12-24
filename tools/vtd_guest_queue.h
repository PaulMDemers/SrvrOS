/* Transport for test_vtd_legacy.c. Only the Q35 supervisor handles guest
 * physical addresses. The kernel decides if and when to notify IQT and
 * whether the completion is sufficient to release the retired allocation. */
#include <srvros/vtd_queue.h>

static bool exchange(const char *op,uint32_t arg,uint32_t *out) {
    printf("%s %u\n",op,arg);
    fflush(stdout);
    return scanf("%u",out)==1;
}

static uint64_t lease(void *ctx) {
    uint32_t now;
    return ctx==&peers[0] && exchange("lease",0,&now) ? now : 0;
}
static bool reg_read(void *ctx,uint32_t reg,uint32_t *word) {
    return ctx==&peers[0] && exchange("reg",reg,word);
}
static bool image_check(void *ctx,const struct vtd_job *job,const struct vtd_batch *batch,bool done) {
    return ctx==&peers[0] && job->target.source==0x200 &&
        !memcmp(batch,batches+1,sizeof *batch) && event("compare",done);
}
static bool notify_tail(void *ctx,uint32_t tail) {
    return ctx==&peers[0] && event("notify",tail);
}
static bool wait_word(void *ctx,uint64_t address,uint32_t *word) {
    return ctx==&peers[0] && address==ROOT+3*PAGE+64 && exchange("wait",address,word);
}

static bool invalidate(void) {
    if (!live) return true;
    if (!event("stage",0)) return false;
    const struct vtd_job job={requesters[0],ROOT,ROOT+PAGE,ROOT+2*PAGE,
                              ROOT+3*PAGE+64,15000,0x51494452,64};
    const struct vtd_queue_io io={peers,lease,reg_read,image_check,notify_tail,wait_word};
    static struct vtd_ticket ticket;
    bool ok=vtd_queue_submit(&ticket,&job,&io);
    assert(ticket.attempts<=1 && ticket.state==(ok ? VTD_CONFIRMED : VTD_RETAINED));
    assert(!vtd_queue_submit(&ticket,&job,&io));
    return ok;
}
