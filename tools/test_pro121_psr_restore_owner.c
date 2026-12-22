/* Exercise the VM's RAM provider under a deliberately broken exclusivity
 * assumption. No physical register adapter is linked. */
#include <assert.h>
#include <stdio.h>
#define PRO121_PSR_SOURCE_VM
#include "../kernel/diagnostics/pro121_psr_vm.c"

static void takeover(bool lost_reply,bool invalidate) {
    struct bank b=baseline;
    struct psr_source first={0},second={0};
    b.lose_reply=lost_reply;
    assert(begin(&b,&first)==!lost_reply);
    b.lose_reply=false;
    uint32_t mask;
    assert(sample(&b,0x64834,&mask) && mask==PSR_OPEN);
    assert(!begin(&b,&second)); /* Already open, no second admission. */
    assert(b.requests==1);

    /* A foreign actor restores the baseline. A new user can now open
     * the source with the same observed configuration. */
    b.mask=PSR_INHERITED;
    assert(begin(&b,&second) && b.mask==PSR_OPEN && b.requests==2);
    if (invalidate) {
        /* A provider that fences the old generation prevents stale
         * cleanup. Neither RAM session has the new generation. */
        ++b.generation;
        assert(!psr_stop(&first) && first.phase==PSR_RECOVER);
        assert(!psr_stop(&second) && second.phase==PSR_RECOVER);
        assert(b.requests==2 && !b.posted && b.mask==PSR_OPEN);
    } else {
        /* An equal mask and a reused ticket cannot identify its owner. */
        assert(psr_stop(&first) && first.revoked==lost_reply);
        assert(b.requests==3 && b.mask==PSR_INHERITED);
        assert(!psr_poll(&second) && second.revoked);
    }
}
int main(void) {
    takeover(false,false);
    takeover(true,false);
    takeover(false,true);
    takeover(true,true);
    puts("PASS stale restore reproduced in active and recovery phases; generation loss blocked both");
}
