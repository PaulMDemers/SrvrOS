/* Invoke the production STA posting and shutdown paths. No vendor object. */
#define SRVROS_PRO112_STA_REPLAY
#include "../kernel/diagnostics/bcm4360_sta.c"

void test_sta_post(const struct sta_bus *ops,struct sta_result *r,const unsigned *addresses) {
    bus=ops;
    result=r;
    for (unsigned i=0;i<POSTED;i++) posted_rx[i]=addresses[i];
    clear_sample();
    post_receive((volatile uint32_t *)bus->regs);
}

bool test_sta_close(uint8_t *first,uint8_t *last,uint8_t *unused) {
    bool ok=close_receive();
    *first=saved_rx[0][0];
    *last=saved_rx[1][2047];
    /* Include the unused part of the short frame and every unsampled
     * slot in the check for leaked guard bytes or late packet data. */
    *unused=0;
    for (unsigned j=40+31;j<2048;j++) *unused|=saved_rx[0][j];
    for (unsigned i=2;i<SAMPLE_LIMIT;i++)
        for (unsigned j=0;j<2048;j++) *unused|=saved_rx[i][j];
    clear_sample();
    return ok;
}

extern void fixture_samples(const uint8_t [8][2048]);
void fixture_progress(unsigned id,const char *name) {
    if (id==22) fixture_samples(saved_rx);
}

#include "test_pro112_sta_trace.inc"
#include "pro112_start_queue.h"
#ifdef PRO112_PRIVATE_START
#include "test_pro112_sta_start.inc"
#else
#include "test_pro112_sta_vendor.inc"
#endif
