/* Host only. No provider implementation, framebuffer pointer or transfer API.
 * The reader sees generated RAM data. Provider receipts below are assumptions
 * used to test where a new, protected observation could begin. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/scanout_handoff.h>
#include "../kernel/diagnostics/pro121_efi_fixture.h"

#define ENDPOINT 0xc0000000ull,0xb0000000ull,0x10000000ull,8704ull*4096
enum { FIRST=8704, PAGES=4160, WINDOWS=4123 };
static const struct scanout_space_range spare={FIRST,PAGES}, ring={16111,16};
static struct scanout_interval claim, firmware;
static struct display_access_token display;
static uint64_t gate;

/* Cover a superset before learning the current translations. A range
 * inferred only from an earlier GGTT sample cannot bootstrap protection. */
enum scope { CONTROL=1, TABLE=2, APERTURE=4, STOLEN=8, CPU_ALIASES=16, ALL=31 };
struct proof {
    uint64_t boot, release, generation, blocked_at, drained_at, drain_generation;
    unsigned scope, excluded, drained;
};
/* Separate live state from the receipt. Old matching receipts alone must
 * fail after reacquisition or while any earlier operation is outstanding. */
static struct {
    uint64_t generation, last_completion;
    unsigned blocked, pending, scope;
} provider;
static bool request(unsigned actor) {
    if (provider.blocked&actor) return false;
    provider.pending|=actor;
    return true;
}

enum phase { EMPTY, READING, SEALED, LOST };
static struct {
    struct proof proof;
    uint64_t boot, release, now;
    enum phase phase;
    unsigned windows, copied, revoke, drift;
    uint64_t raw[PAGES];
} trial;

static bool software(void) {
    return intel_bdw_bcs_port_sealed() && display_access_pinned(&display) &&
        scanout_boot_gate_held(&claim,gate) &&
        scanout_interval_boot_framebuffer_matches(ENDPOINT) &&
        scanout_interval_held(&claim,ENDPOINT,spare) &&
        scanout_interval_held(&firmware,ENDPOINT,ring);
}

static bool held(void) {
    const struct proof *p=&trial.proof;
    return software() && trial.boot && p->boot==trial.boot &&
        p->release==trial.release && p->generation && p->generation==provider.generation &&
        provider.blocked==HANDOFF_ALL && !provider.pending && provider.scope==ALL &&
        provider.last_completion<=p->drained_at &&
        p->drain_generation==p->generation && p->scope==ALL &&
        p->excluded==HANDOFF_ALL && p->drained==HANDOFF_ALL &&
        p->blocked_at<p->drained_at && p->drained_at<trial.now;
}

static bool read_window(unsigned off,unsigned count,uint32_t *out) {
    if (trial.phase!=READING || !held() || !model_words(off,count,out)) return false;
    unsigned n=++trial.windows;
    if (off>=0x800000) {
        unsigned start=(off-0x800000)/8;
        for (unsigned j=0;j<512;j++) {
            unsigned page=start+j;
            /* A stable, structurally valid change since EFI, or a change
             * just during the second pass. Both must stop acquisition. */
            if (page==FIRST+PAGES-1 && (trial.drift==1 || (trial.drift==2 && n>WINDOWS/2)))
                out[2*j]^=2;
            if (page<FIRST || page>=FIRST+PAGES) continue;
            unsigned index=page-FIRST;
            if (index!=trial.copied%PAGES) return false;
            uint64_t entry=out[2*j] | ((uint64_t)out[2*j+1]<<32);
            if (trial.copied<PAGES) trial.raw[index]=entry;
            else if (trial.raw[index]!=entry) return false;
            ++trial.copied;
        }
    }
    /* A loss and immediate reacquisition leaves identical rights but
     * cannot reuse the original generation or drain receipt. */
    if (trial.revoke==n) ++provider.generation;
    return held();
}

static bool capture(const struct pro121_efi_expected *history,struct proof p,uint64_t now) {
    if (trial.phase!=EMPTY || !history->synthetic || !history->release ||
        !history->nonce || history->nonce>=history->exited ||
        history->exited>=p.blocked_at) return false;
    trial.proof=p;
    trial.release=history->release;
    trial.boot=history->nonce;
    trial.now=now;
    if (!held()) return false;
    trial.phase=READING;
    struct pro121_reader reader=model;
    reader.words=read_window;
    struct pro121_efi_expected fresh=*history;
    memset(&fresh.live,0,sizeof(fresh.live));
    bool ok=pro121_collect(&reader,&fresh);
    if (trial.revoke==WINDOWS+1) ++provider.generation;
    if (!ok || !held() || trial.windows!=WINDOWS || trial.copied!=2*PAGES ||
        memcmp(&fresh.live,&history->initial,sizeof(fresh.live))) {
        trial.phase=LOST;
        return false;
    }
    trial.phase=SEALED;
    return true;
}

/* Check on use without handing out an unguarded pointer to staged data. */
static bool matches(unsigned index,uint64_t expected) {
    if (trial.phase!=SEALED || index>=PAGES) return false;
    if (!held()) {
        trial.phase=LOST;
        return false;
    }
    return trial.raw[index]==expected;
}

/* Reset only the private experiment between scenarios. No release or
 * reacquisition of a failed native claim is modeled. */
static void reset_trial(void) {
    memset(&trial,0,sizeof(trial));
    provider.generation=73;
    provider.blocked=HANDOFF_ALL;
    provider.pending=0;
    provider.last_completion=0;
    provider.scope=ALL;
}

int main(void) {
    struct pro121_efi_expected x={.synthetic=true,.release=1,.nonce=44,.exited=55,
                                  .page=0x203000,.cpu=0,.smi=5};
    assert(pro121_collect(&model,&x));
    x.initial=x.live;
    memset(&x.live,0xa5,sizeof(x.live)); /* No reuse of earlier live data. */
    const struct proof complete={.boot=44,.release=1,.generation=73,.blocked_at=60,.drained_at=70,
        .drain_generation=73,.scope=ALL,.excluded=HANDOFF_ALL,.drained=HANDOFF_ALL};
    const uint64_t first=0x90001001ull+FIRST*4096ull;
    reset_trial();
    assert(!capture(&x,complete,80) && !trial.windows);
    assert(intel_bdw_bcs_port_seal());
    assert(scanout_interval_protect_boot_framebuffer(ENDPOINT));
    assert(scanout_interval_import_firmware(&firmware,ENDPOINT,ring));
    assert(display_access_acquire(0x121,&display) && display_access_pin(&display));
    gate=scanout_boot_gate_enter(&claim,ENDPOINT);
    assert(gate && scanout_interval_claim(&claim,ENDPOINT,spare));
    assert(software() && !display_access_enter());

    unsigned denied=0;
#define DENY(field,value) do { reset_trial(); struct proof bad=complete; bad.field=(value); \
    assert(!capture(&x,bad,80) && !trial.windows && !matches(0,first)); ++denied; } while (0)
    for (unsigned mask=0;mask<HANDOFF_ALL;mask++) {
        DENY(excluded,mask);
        DENY(drained,mask);
    }
    for (unsigned mask=0;mask<ALL;mask++) DENY(scope,mask);
    DENY(release,2); DENY(boot,43); DENY(generation,0); DENY(drain_generation,72);
    DENY(blocked_at,55); DENY(drained_at,59); DENY(drained_at,60); DENY(drained_at,80);
    reset_trial();
    ++provider.generation;
    assert(!capture(&x,complete,80) && !trial.windows);
    for (unsigned bit=1;bit<=CPU_ALIASES;bit<<=1) {
        reset_trial();
        provider.scope^=bit;
        assert(!capture(&x,complete,80) && !trial.windows);
    }
    for (unsigned bit=1;bit<=HANDOFF_CACHE;bit<<=1) {
        reset_trial();
        provider.blocked^=bit;
        assert(!capture(&x,complete,80) && !trial.windows);
        assert(request(bit));
        provider.blocked|=bit;
        assert(!request(bit));
        /* Blocking new work does not complete the earlier request. */
        assert(!capture(&x,complete,80) && !trial.windows);
    }
    for (unsigned i=1;i<=2;i++) {
        reset_trial();
        trial.drift=i;
        assert(!capture(&x,complete,80) && trial.phase==LOST && !matches(0,first));
        assert(!capture(&x,complete,80));
    }
    /* First, middle, last and publication boundaries in the real collector. */
    unsigned points[]={1,10,28,2057,2060,2085,4114,WINDOWS,WINDOWS+1};
    for (unsigned i=0;i<sizeof(points)/sizeof(points[0]);i++) {
        reset_trial();
        trial.revoke=points[i];
        assert(!capture(&x,complete,80) && trial.phase==LOST && !matches(0,first));
        assert(trial.windows==(points[i]>WINDOWS ? WINDOWS : points[i]));
    }
    /* An old drain receipt remains stale after the last in-flight
     * request finishes. Only the later receipt covers that completion. */
    reset_trial();
    provider.blocked=0;
    assert(request(HANDOFF_DMA));
    provider.blocked=HANDOFF_ALL;
    assert(!request(HANDOFF_DMA));
    provider.pending=0;
    provider.last_completion=72;
    assert(!capture(&x,complete,80) && !trial.windows);
    struct proof refreshed=complete;
    refreshed.drained_at=75;
    assert(capture(&x,refreshed,80) && !capture(&x,refreshed,80));
    for (unsigned bit=1;bit<=HANDOFF_CACHE;bit<<=1) assert(!request(bit));
    for (unsigned i=0;i<PAGES;i++) assert(matches(i,first+i*4096ull));
    assert(!matches(PAGES,0) && !matches(0,first+1));
    ++provider.generation;
    assert(!matches(0,first) && trial.phase==LOST && software());
    provider.generation=complete.generation; /* Even a faulty rollback cannot reopen LOST. */
    assert(!matches(0,first) && !capture(&x,complete,80));
    printf("Pro post-exit RAM baseline PASS receipt_refusals=%u live_refusals=17 windows=%u pages=%u native_grants=0\n",
           denied,trial.windows,PAGES);
}
