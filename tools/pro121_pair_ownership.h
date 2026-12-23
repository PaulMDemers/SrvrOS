/* Single-threaded host provider. Every simulated outside client must request
 * access here. The native boot has no such broker for firmware or DMA. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL) || !defined(SRVROS_SERVICE_WINDOW_HOST_TEST)
#error Pro pair ownership is restricted to the host display fixture
#endif
#include <srvros/scanout_handoff.h>

static struct scanout_interval protected_ring,ring_seed;
static const struct scanout_space_range ring_span={MODEL_RING,16};
static unsigned supplied[2]; /* Start with no authority, even with a valid PAT. */
static struct {
    uint64_t generation, display_epoch, root;
    uint64_t parent[2], child[2];
    uint64_t physical[2][DESK_BANDS];
    uint32_t *words[2][DESK_BANDS];
    bool lost;
} pair;

static bool pair_available(void) {
    return !pair.generation && supplied[0]==HANDOFF_ALL && supplied[1]==HANDOFF_ALL;
}

/* A cooperating rival cannot acquire even one domain from either member.
 * Report involuntary loss separately, at the source, so restoring all
 * sampled bits before the next guard cannot revive an old generation. */
static bool outside_request(unsigned b,unsigned domains) {
    if(b>=2 || !domains || (domains&~HANDOFF_ALL) || pair.generation ||
       (supplied[b]&domains)!=domains)return false;
    supplied[b]&=~domains;
    return true;
}
static bool pair_lost(uint64_t generation,unsigned b,unsigned domains) {
    if(!generation || generation!=pair.generation || b>=2 ||
       !domains || (domains&~HANDOFF_ALL))return false;
    pair.lost=true;
    supplied[b]&=~domains;
    return true;
}

static bool pair_reserve(void) {
    if(!pair_available() || !scanout_boot_gate_held(&desk,memory_epoch))return false;
    pair.display_epoch=desk.token.epoch;
    pair.root=root;
    for(unsigned b=0;b<2;b++) {
        pair.parent[b]=slots[b].grant_id;
        pair.child[b]=slots[b].loan_id;
        for(unsigned n=0;n<DESK_BANDS;n++) {
            pair.physical[b][n]=desk.band_pa[b][n];
            pair.words[b][n]=allocation[b][n];
        }
    }
    pair.generation=memory_epoch;
    return true;
}

static bool pair_held(uint64_t generation) {
    if(!generation || generation!=pair.generation || pair.lost ||
       pair.display_epoch!=desk.token.epoch || pair.root!=root ||
       !scanout_boot_gate_held(&desk,generation) ||
       !protected_ring.sealed || protected_ring.seed_verified ||
       !scanout_interval_held(&protected_ring,MODEL_ENDPOINT,ring_span))return false;
    for(unsigned b=0;b<2;b++) {
        if(supplied[b]!=HANDOFF_ALL || pair.parent[b]!=slots[b].grant_id ||
           pair.child[b]!=slots[b].loan_id)return false;
        for(unsigned n=0;n<DESK_BANDS;n++) {
            if(pair.physical[b][n]!=desk.band_pa[b][n] || pair.physical[b][n]!=pa[b][n] ||
               pair.words[b][n]!=allocation[b][n] || pair.words[b][n]!=desk.bands[b][n].words ||
               desk.bands[b][n].pages!=pages[n])return false;
        }
    }
    return true;
}

/* Inject loss and immediate restoration between two observations. */
static void pair_interrupt(unsigned point) {
    if(mode!=point || pair.lost)return;
    unsigned index=point-MODEL_PAIR_BASELINE;
    unsigned b=index%2,domain=1u<<(index/2);
    assert(pair_held(memory_epoch) && pair_lost(memory_epoch,b,domain));
    supplied[b]|=domain;
    assert(!pair_held(memory_epoch));
}
