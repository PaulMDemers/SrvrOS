/* MacBookPro12,1 host-only lease rehearsal. Synthetic provider inputs,
 * private arrays and the real software gates. No device or kernel entry.
 * One process per case: a fault never resets or releases its resources. */
#include <assert.h>
#include "pro121_simulated_readers.h"
#include "pro121_irq_lease.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/scanout_transfer.h>

#define ENDPOINT 0xc0000000ull,0xb0000000ull,0x10000000ull,8704ull*4096
enum { IMAGE=4000, FETCH=4128, PAGES=4160, FIRST=8704, RING=16111,
       SPARE=FIRST*4096, CHUNK=64, WORDS=1024 };
_Static_assert(FIRST%64==0 && FIRST+PAGES<RING && PAGES==FETCH+32,"Pro spare");
static const struct scanout_space_range spare={FIRST,PAGES},ring={RING,16};
static const uint64_t generation=73;
static const unsigned owner=0x121;
static struct scanout_interval firmware;
static struct scanout_space_pool pool;
static struct scanout_transfer transfer;
static struct scanout_transfer_pool transfers;
static struct scanout_transfer_token lease;
static unsigned phases[3];
static uint64_t clock_us;
_Static_assert(PAGES==SCANOUT_TRANSFER_PAGES,"complete translation snapshot");
static struct scanout_space_token token;
static struct display_access_token display;
static uint64_t gate,serial,ring_serial;

/* No original image pointer exists. Only its translation observations are
 * represented. Every image copy below has a fixed destination and extent. */
static uint32_t image[PAGES * WORDS],saved[IMAGE * WORDS];
static struct {
    uint64_t original[FETCH],spare[PAGES],epoch,now;
    unsigned rights,alias_count,programmed,live[2],frame,receipt;
    bool writers_blocked,previous_dma_complete,route,visible,spare_idle;
} source;
static struct {
    unsigned checks,backed,painted,restored,posts;
    uint64_t previous_time;
    bool mapped,failed,closed,injected;
} trial;
static struct simulated_readers readers;
static struct irq_model irq;
static struct irq_lease monitor;
static bool routed;
static const char *mode;
static unsigned revoke_at;
static bool silent,observed_corruption,observed_reader;
static unsigned revoked_backed,revoked_painted,revoked_posts,revoked_restored;
static bool fault(const char *name) {
    if(strcmp(mode,name))return false;
    assert(!trial.injected);
    trial.injected=true;
    return true;
}
/* Synthetic distinct page identities, including all fetch/padding entries. */
static uint64_t entry(unsigned page) { return ((uint64_t)(page+1)<<12)|1; }
static uint32_t pattern(unsigned i) { return 0xd1326000u ^ (i*17u); }

static bool originals(void) {
    for(unsigned i=0;i<FETCH;i++)
        if(source.original[i]!=entry(i))return false;
    for(unsigned i=0;i<PAGES;i++)
        if(source.spare[i]!=entry(FIRST+i))return false;
    return true;
}
static bool provider(void) {
    return source.epoch==generation && source.rights==HANDOFF_ALL &&
           source.previous_dma_complete && source.route && source.writers_blocked &&
           source.alias_count==(unsigned)trial.mapped && originals();
}
static uint64_t now(void *ctx) {
    assert(ctx==&source);
    return ++clock_us;
}
static bool revalidate(void *ctx,const struct scanout_transfer_manifest *m,
                       enum scanout_transfer_phase phase) {
    assert(ctx==&source && m->original==transfer.original && m->original!=source.spare);
    assert(m->first==FIRST && m->pages==PAGES && m->source_epoch==generation);
    assert(display_access_pinned(&display) && scanout_boot_gate_held(&transfer.interval,gate));
    assert(scanout_interval_held(&transfer.interval,ENDPOINT,spare));
    assert(scanout_interval_held(&firmware,ENDPOINT,ring) && intel_bdw_bcs_port_sealed());
    ++phases[phase];
    if(phase==TRANSFER_RETIRE && fault("retire-tail"))source.spare[PAGES-1]^=4096;
    if(phase==TRANSFER_RETIRE && fault("aux-release"))readers.next=PSR_BUSY;
    if(phase==TRANSFER_RETIRE && fault("irq-release"))irq_raise(&irq,4);
    if(!reader_pair(&readers) || !irq_check(&monitor) || !provider() ||
       memcmp(m->original,source.spare,sizeof source.spare))return false;
    if(phase!=TRANSFER_RETIRE)return true;
    /* Only this final provider callback may disarm before ownership drops. */
    unsigned cut=fault("irq-unwind")?1:0;
    return irq_restore(&monitor,cut) && !monitor.revoked;
}
static bool software(void) {
    return display_access_pinned(&display) && display.owner==owner &&
           scanout_boot_gate_held(&transfer.interval,gate) && intel_bdw_bcs_port_sealed() &&
           transfer.interval.serial==serial && firmware.serial==ring_serial &&
           scanout_interval_boot_framebuffer_matches(ENDPOINT) &&
           scanout_interval_held(&firmware,ENDPOINT,ring) &&
           scanout_interval_held(&transfer.interval,ENDPOINT,spare) &&
           transfer.space.state==SPACE_ACTIVE && transfer.space.owner==owner &&
           transfer.space.originals==transfer.original && transfer.space.original_range.first==FIRST &&
           transfer.space.original_range.pages==PAGES && token.object==&transfer.space &&
           token.epoch==transfer.space.epoch && token.pages==PAGES && token.first==FIRST &&
           token.slot<SCANOUT_SPACE_LEASES && transfer.space.leases[token.slot].use==SPACE_EXPOSED &&
           scanout_space_verify_original(&transfer.space,&token,PAGES-1,transfer.original[PAGES-1]);
}
static bool check(void) {
    if(trial.failed || trial.closed)return false;
    ++trial.checks;
    /* Simulate a transient loss followed by reacquisition. Rights are
     * identical again, but the original provider generation is gone. */
    if(trial.checks==revoke_at) {
        trial.injected=true;
        revoked_backed=trial.backed;
        revoked_painted=trial.painted;
        revoked_posts=trial.posts;
        revoked_restored=trial.restored;
        ++source.epoch;
    }
    ++source.now;
    if(!scanout_transfer_check(&transfer,&lease) || !software() ||
       source.now<=trial.previous_time || source.now>100000)
        return false;
    trial.previous_time=source.now;
    return true;
}
static bool original_live(void) {
    return !source.programmed && !source.live[0] && !source.live[1] && source.spare_idle;
}
static bool open_lease(void) {
    if(trial.failed || trial.closed || gate || !provider() || !original_live())return false;
    if(!reader_pair(&readers) || !display_access_acquire(owner,&display))return false;
    gate=scanout_boot_gate_enter(&transfer.interval,ENDPOINT);
    if(!gate)goto unlock;
    if(!irq_acquire(&monitor,&irq,routed,0))goto leave;
    const struct scanout_transfer_manifest m={
        .mmio=0xc0000000,.aperture=0xb0000000,.aperture_bytes=0x10000000,
        .fence_end=FIRST*4096,.source_epoch=generation,.first=FIRST,.pages=PAGES,
        .assurances=source.rights,.original=source.spare
    };
    struct scanout_transfer_io io={.ctx=&source,.now=now,.revalidate=revalidate};
    if(!scanout_transfer_open(&transfer,&transfers,&pool,&display,&m,io,&lease))goto leave;
    serial=transfer.interval.serial;
    if(!scanout_space_reserve(&transfer.space,owner,transfer.arena_epoch,PAGES,64,&token))goto close;
    for(unsigned i=0;i<PAGES;i++) {
        uint64_t raw=0;
        assert(scanout_transfer_original(&transfer,&lease,FIRST+i,&raw) && raw==source.spare[i]);
        assert(scanout_space_verify_original(&transfer.space,&token,i,raw));
    }
    if(scanout_space_expose(&transfer.space,&token))return true;
    assert(scanout_space_release(&transfer.space,&token));
close:
    assert(scanout_transfer_close(&transfer,&lease));
leave:
    if(monitor.state!=IRQ_FREE)assert(irq_restore(&monitor,0));
    assert(scanout_boot_gate_leave(&transfer.interval,gate));gate=0;
unlock:
    assert(display_access_release(&display,true));
    return false;
}
static bool pixels_ok(void) {
    return check() && trial.mapped && original_live();
}
static bool alias(bool enable) {
    if(!check() || !original_live() || trial.mapped==enable)return false;
    trial.mapped=enable;
    source.alias_count=enable;
    return check();
}
enum operation { BACKUP, PAINT, RESTORE };
static bool copy_image(enum operation op) {
    if(op!=BACKUP && trial.backed!=IMAGE)return false;
    if(op!=BACKUP)source.visible=false;
    if(op==RESTORE) {
        if(trial.posts!=2 || !pixels_ok())return false;
        for(unsigned i=0;i<IMAGE*WORDS;i++)if(saved[i]!=pattern(i))return false;
    }
    for(unsigned page=0;page<IMAGE;page+=CHUNK) {
        unsigned count=IMAGE-page<CHUNK?IMAGE-page:CHUNK;
        if(page==CHUNK) {
            if(op==PAINT && fault("irq-paint"))irq_raise(&irq,1);
            if(op==RESTORE && fault("irq-restore"))irq_raise(&irq,2);
            if(op==BACKUP && fault("aux-backup"))readers.next=VGA_ACTIVE;
            if(op==PAINT && fault("aux-paint"))readers.next=FBC_ACTIVE;
            if(op==RESTORE && fault("aux-restore"))readers.next=FBC_SEGMENT;
            if(op==BACKUP && fault("backup-alias"))source.alias_count++;
            if(op==PAINT && fault("paint-peer"))source.rights&=~HANDOFF_DMA;
            if(op==RESTORE && fault("restore-reader"))source.spare_idle=false;
        }
        if(!pixels_ok())return false;
        unsigned pos=page*WORDS;
        size_t bytes=count*4096u;
        if(op==BACKUP) {
            memcpy(saved+pos,image+pos,bytes);
            trial.backed+=count;
        } else if(op==PAINT) {
            memset(image+pos,0x35,bytes);
            trial.painted+=count;
        } else {
            memcpy(image+pos,saved+pos,bytes);
            trial.restored+=count;
        }
        if(op==RESTORE && trial.restored==IMAGE && fault("aux-last-copy"))readers.next=PSR_ENABLED;
        if(!pixels_ok())return false;
    }
    return true;
}
static bool publish(bool restoring) {
    if(!pixels_ok())return false;
    if(!fault(restoring?"restore-visibility":"paint-visibility"))source.visible=true;
    if(!source.visible)return false;
    for(unsigned i=0;i<IMAGE*WORDS;i++)
        if(image[i]!=(restoring?pattern(i):0x35353535u))return false;
    return alias(false);
}

/* Plane observations are synthetic. A post does not update the live base.
 * Both leases remain held beyond the latch until a separate reader check. */
static bool flip(bool returning) {
    unsigned from=returning?SPARE:0,to=returning?0:SPARE;
    unsigned frame=source.frame;
    if(fault(returning?"irq-return-arm":"irq-arm"))irq_raise(&irq,1);
    if(fault(returning?"aux-return-arm":"aux-arm"))readers.next=AIR_ROUTE;
    if(fault(returning?"reverse-epoch":"forward-epoch"))source.epoch++;
    if(!check() || trial.mapped || !source.visible || trial.posts!=(unsigned)returning ||
       source.programmed!=from || source.live[0]!=from || source.live[1]!=from ||
       source.spare_idle==returning || trial.painted!=IMAGE)return false;
    ++trial.posts;
    source.programmed=to;
    source.spare_idle=false;
    if(fault(returning?"irq-return-post":"irq-post")) {
        irq_raise(&irq,4);
        assert(irq_deliver(&monitor,monitor.ticket)==routed);
    }
    if(fault(returning?"aux-return-post":"aux-post"))readers.next=PSR_ENABLED;
    if(fault(returning?"reverse-uncertain":"forward-uncertain"))return false;
    if(fault(returning?"reverse-firmware":"forward-firmware"))source.rights&=~HANDOFF_FIRMWARE;
    if(!check())return false;
    source.now+=16667;
    ++source.frame;
    source.live[0]=source.live[1]=to;
    source.receipt=trial.posts;
    if(fault(returning?"irq-return-latch":"irq-latch"))irq_raise(&irq,2);
    if(fault(returning?"aux-return-latch":"aux-latch"))readers.next=PANEL_CHANGED;
    if(fault(returning?"reverse-stale":"forward-stale"))--source.receipt;
    if(fault(returning?"reverse-mixed":"forward-mixed"))source.live[1]=from;
    if(fault(returning?"reverse-timeout":"forward-timeout"))source.now+=100000;
    if(!check() || source.receipt!=trial.posts || source.programmed!=to ||
       source.live[0]!=to || source.live[1]!=to || source.frame==frame)return false;
    if(fault(returning?"irq-return-drain":"irq-drain"))irq_raise(&irq,3);
    if(fault(returning?"aux-return-drain":"aux-drain"))readers.next=PSR_BUSY;
    if(fault(returning?"reverse-reader":"forward-reader"))source.rights&=~HANDOFF_READERS;
    if(fault(returning?"reverse-drift":"forward-drift"))source.live[0]=from;
    if(!check() || source.live[0]!=to || source.live[1]!=to)return false;
    source.spare_idle=returning;
    return true;
}

static bool round_trip(void) {
    if(!check())return false;
    if(fault("old-write"))source.previous_dma_complete=false;
    if(fault("competing-writer"))source.writers_blocked=false;
    if(fault("unretired"))source.spare_idle=false;
    if(!alias(true) || !copy_image(BACKUP))return false;
    if(fault("backup-corrupt"))saved[IMAGE*WORDS-1]^=1;
    if(!pixels_ok() || memcmp(saved,image,sizeof saved))return false;
    if(fault("engine"))source.rights&=~HANDOFF_ENGINES;
    if(fault("image-entry"))source.spare[IMAGE-1]^=4096;
    if(fault("entry-4096"))source.spare[4096]^=4096;
    if(fault("fetch-end"))source.spare[FETCH-1]^=4096;
    if(fault("padding"))source.spare[FETCH]^=4096;
    if(fault("last-entry"))source.spare[PAGES-1]^=4096;
    if(fault("primary-entry"))source.original[0]^=4096;
    if(fault("primary-tail"))source.original[FETCH-1]^=4096;
    if(fault("snapshot"))transfer.original[0]^=4096;
    if(fault("clock"))source.now=0;
    if(!copy_image(PAINT) || !publish(false))return false;
    if(fault("route"))source.route=false;
    if(!flip(false))return false;
    if(fault("irq-perf"))++irq.perf;
    if(fault("irq-entry"))++irq.entries;
    if(fault("irq-route-loss"))irq.exclusive=false;
    if(fault("irq-live")) {
        /* No completed entry or remaining change in the paired samples. */
        irq_raise(&irq,1);
        irq_raise(&irq,2);
    }
    if(fault("while-live"))source.spare[0]^=4096;
    /* Counterexample to polling. Only the independent simulated reader
     * sees this change between provider checks. Both endpoints agree. */
    if(fault("live-firmware") || fault("live-dma")) {
        unsigned right=!strcmp(mode,"live-dma")?HANDOFF_DMA:HANDOFF_FIRMWARE;
        assert(source.live[0]==SPARE && source.live[1]==SPARE && provider());
        source.rights&=~right;
        volatile uint32_t *pixel=&image[IMAGE*WORDS-1];
        uint32_t old=*pixel;
        *pixel=~old;
        observed_corruption=(*pixel!=old);
        *pixel=old;
        source.rights|=right;
        assert(observed_corruption && provider());
        if(!silent)++source.epoch;
    }
    /* A separate witness samples a pre-entry state (no completed sleep) while the spare
     * is live. The next pair alone cannot reveal the intervening change. */
    if(fault("live-psr")) {
        assert(source.live[0]==SPARE && source.live[1]==SPARE && provider());
        /* Counterexample when the exclusive-provider assumption fails.
         * A competing actor masks entry and restores the same configuration. */
        uint32_t prior=irq.config[SOURCE_MASK];
        irq.config[SOURCE_MASK]|=1;
        irq_raise(&irq,1);
        readers.next=PSR_BUSY;
        struct simulated_readers witness=readers;
        observed_reader=!reader_pair(&witness) && witness.blockers==(PRO121_READER_DRIFT | (1u<<5));
        assert(observed_reader);
        readers.next=READER_NORMAL;
        irq.config[SOURCE_MASK]=prior;
        assert(!irq_pending(&irq));
        if(!silent)++source.epoch;
    }
    /* Completed entry leaves a counter even when the live state is idle. */
    if(fault("aux-completed-entry"))++readers.entries;
    if(!flip(true))return false;
    if(fault("aux-before-restore"))readers.next=PAIR_STALE;
    if(fault("late-backup"))saved[0]^=1;
    if(fault("late-translation"))source.spare[PAGES-1]^=4096;
    if(!alias(true) || !copy_image(RESTORE))return false;
    if(fault("verify"))image[IMAGE*WORDS-1]^=1;
    if(!publish(true))return false;
    if(fault("aux-close"))readers.next=PAIR_MISSING;
    if(fault("close-cache"))source.rights&=~HANDOFF_CACHE;
    if(fault("close-alias"))++source.alias_count;
    if(fault("close-reader"))source.spare_idle=false;
    if(fault("close-identity"))source.original[FETCH-1]^=4096;
    if(!check() || trial.mapped || !original_live() || trial.restored!=IMAGE)return false;
    /* Retire the child before the provider's final complete-vector check.
     * Keep the boot gate and display owner until that check succeeds. */
    assert(scanout_space_retire(&transfer.space,&token,SCANOUT_SPACE_RETIRE_ALL));
    assert(scanout_space_release(&transfer.space,&token));
    if(!scanout_transfer_close(&transfer,&lease))return false;
    assert(transfer.state==TRANSFER_CLOSED && !transfer.pinned);
    assert(scanout_boot_gate_leave(&transfer.interval,gate));
    assert(display_access_release(&display,true));
    trial.closed=true;
    return true;
}

static bool run(void) {
    if(trial.failed || trial.closed)return false;
    if(round_trip())return true;
    trial.failed=true;
    /* Recover route configuration separately. The image stays pinned
     * even when a retry restores the interrupt masks successfully. */
    if(monitor.state!=IRQ_FREE) {
        bool recovered=irq_restore(&monitor,0);
        assert(recovered==(strcmp(mode,"irq-route-loss")!=0));
    }
    if(transfer.space.state!=SPACE_CLOSED)assert(scanout_space_quarantine(&transfer.space,&token));
    assert(!scanout_transfer_close(&transfer,&lease));
    assert(transfer.state==TRANSFER_FAULT && transfer.pinned);
    return false;
}

struct scenario { const char *name; unsigned backup,paint,posts,restore; };
#define BEFORE(name) {name,IMAGE,0,0,0}
#define FORWARD(name) {name,IMAGE,IMAGE,1,0}
#define REVERSE(name) {name,IMAGE,IMAGE,2,0}
#define END(name) {name,IMAGE,IMAGE,2,IMAGE}
static const struct scenario cases[]={
    END("clean"),
    {"irq-paint",IMAGE,CHUNK,0,0},{"irq-arm",IMAGE,IMAGE,0,0},
    FORWARD("irq-post"),FORWARD("irq-latch"),FORWARD("irq-drain"),
    FORWARD("irq-live"),FORWARD("irq-perf"),FORWARD("irq-entry"),
    FORWARD("irq-route-loss"),FORWARD("irq-return-arm"),
    REVERSE("irq-return-post"),REVERSE("irq-return-latch"),REVERSE("irq-return-drain"),
    {"irq-restore",IMAGE,IMAGE,2,CHUNK},END("irq-release"),END("irq-unwind"),
    {"aux-backup",CHUNK,0,0,0},{"aux-paint",IMAGE,CHUNK,0,0},{"aux-arm",IMAGE,IMAGE,0,0},
    FORWARD("aux-completed-entry"),FORWARD("aux-post"),FORWARD("aux-latch"),FORWARD("aux-drain"),FORWARD("aux-return-arm"),
    REVERSE("aux-return-post"),REVERSE("aux-return-latch"),REVERSE("aux-return-drain"),
    REVERSE("aux-before-restore"),{"aux-restore",IMAGE,IMAGE,2,CHUNK},
    END("aux-last-copy"),END("aux-close"),END("aux-release"),
    {"old-write",0,0,0,0},{"competing-writer",0,0,0,0},{"unretired",0,0,0,0},
    {"backup-alias",CHUNK,0,0,0},BEFORE("backup-corrupt"),BEFORE("engine"),
    BEFORE("image-entry"),BEFORE("entry-4096"),BEFORE("fetch-end"),
    BEFORE("padding"),BEFORE("last-entry"),BEFORE("primary-entry"),
    BEFORE("primary-tail"),BEFORE("snapshot"),BEFORE("clock"),
    {"paint-peer",IMAGE,CHUNK,0,0},{"paint-visibility",IMAGE,IMAGE,0,0},
    {"route",IMAGE,IMAGE,0,0},{"forward-epoch",IMAGE,IMAGE,0,0},
    FORWARD("forward-uncertain"),FORWARD("forward-firmware"),FORWARD("forward-stale"),
    FORWARD("forward-mixed"),FORWARD("forward-timeout"),FORWARD("forward-reader"),
    FORWARD("forward-drift"),FORWARD("while-live"),
    FORWARD("live-firmware"),FORWARD("live-dma"),FORWARD("live-psr"),FORWARD("reverse-epoch"),
    REVERSE("reverse-uncertain"),REVERSE("reverse-firmware"),REVERSE("reverse-stale"),
    REVERSE("reverse-mixed"),REVERSE("reverse-timeout"),REVERSE("reverse-reader"),
    REVERSE("reverse-drift"),REVERSE("late-backup"),REVERSE("late-translation"),
    {"restore-reader",IMAGE,IMAGE,2,CHUNK},END("verify"),END("restore-visibility"),
    END("close-cache"),END("close-alias"),END("close-reader"),END("close-identity"),END("retire-tail")
};
#define COUNT (sizeof cases/sizeof cases[0])

int main(int argc,char **argv) {
    silent=argc==3 && !strcmp(argv[2],"--silent-provider");
    routed=argc==3 && !strcmp(argv[2],"--routed");
    assert(argc==2 || silent || routed);
    irq=inherited_irq();
    irq.exclusive=true;
    irq.handler=routed;
    mode=argv[1];
    if(silent)assert(!strcmp(mode,"live-firmware") || !strcmp(mode,"live-dma") || !strcmp(mode,"live-psr"));
    if(!strcmp(mode,"--cases")) {
        for(unsigned i=0;i<COUNT;i++)puts(cases[i].name);
        return 0;
    }
    unsigned k=0;
    while(k<COUNT && strcmp(mode,cases[k].name))++k;
    if(k==COUNT) {
        char *end=NULL;
        unsigned long n=strtoul(mode,&end,10);
        assert(*mode && !*end && n && n<=100000);
        revoke_at=(unsigned)n;
    }
    assert(intel_bdw_bcs_port_seal());
    assert(scanout_interval_protect_boot_framebuffer(ENDPOINT));
    assert(scanout_interval_import_firmware(&firmware,ENDPOINT,ring));
    ring_serial=firmware.serial;
    for(unsigned i=0;i<FETCH;i++)source.original[i]=entry(i);
    for(unsigned i=0;i<PAGES;i++)source.spare[i]=entry(FIRST+i);
    for(unsigned i=0;i<PAGES*WORDS;i++)image[i]=pattern(i);
    source.epoch=generation;
    source.writers_blocked=source.previous_dma_complete=source.route=source.spare_idle=true;
    for(unsigned bit=1;bit<=HANDOFF_CACHE;bit<<=1) {
        source.rights=HANDOFF_ALL^bit;
        assert(!open_lease() && !gate && display_access_allowed());
    }
    source.rights=HANDOFF_ALL;
    /* Pre-admission failures must leave the software gates free. Each
     * attempt uses a fresh independent simulated source. */
    for(unsigned i=VGA_ACTIVE;i<=PAIR_MISSING;i++) {
        readers=(struct simulated_readers){.next=i};
        assert(!open_lease() && readers.blockers && !gate && display_access_allowed());
    }
    readers=(struct simulated_readers){0};
    assert(open_lease() && software() && !open_lease());
    assert(!display_access_enter() && !display_access_release(&display,true));
    assert(!scanout_space_release(&transfer.space,&token));
    struct scanout_space_token stale=token;
    ++stale.epoch;
    assert(!scanout_space_verify_original(&transfer.space,&stale,0,transfer.original[0]));
    struct scanout_interval other={0};
    assert(!scanout_interval_claim(&other,ENDPOINT,spare));
    bool ok=run();
    assert(ok==(k==0 || silent) && trial.injected==(k!=0));
    if(silent) {
        assert((observed_corruption || observed_reader) && source.epoch==generation);
        k=0; /* Expect the same copy and post counts as the clean trace. */
    }
    if(revoke_at) {
        assert(trial.checks==revoke_at && trial.backed==revoked_backed &&
               trial.painted==revoked_painted && trial.posts==revoked_posts &&
               trial.restored==revoked_restored);
    } else {
        const struct scenario *s=&cases[k];
        assert(trial.backed==s->backup && trial.painted==s->paint &&
               trial.posts==s->posts && trial.restored==s->restore);
    }
    assert(phases[TRANSFER_ADMIT]==1 && phases[TRANSFER_LIVE]==trial.checks);
    bool late=!strcmp(mode,"retire-tail") || !strcmp(mode,"aux-release") ||
              !strcmp(mode,"irq-release") || !strcmp(mode,"irq-unwind");
    struct irq_model baseline=inherited_irq();
    if(!strcmp(mode,"irq-route-loss")) {
        assert(irq.owner && monitor.state==IRQ_STOPPING && monitor.revoked);
    } else {
        assert(!irq.owner && monitor.state==IRQ_FREE && irq_matches(&irq,baseline.config));
        assert(monitor.writes==(routed?8u:2u));
    }
    if(!strncmp(mode,"irq-",4)) {
        assert(monitor.revoked && !ok && transfer.error==TRANSFER_PROVIDER);
        if(strcmp(mode,"irq-perf") && strcmp(mode,"irq-entry") &&
           strcmp(mode,"irq-route-loss") && strcmp(mode,"irq-unwind")) {
            assert(irq.source_pending && monitor.observed==irq.source_pending);
            assert(irq.misc_pending==(routed?MISC_PSR:0));
        }
        assert(monitor.delivered==(routed && strstr(mode,"-post")!=NULL));
    }
    assert(phases[TRANSFER_RETIRE]==(unsigned)(ok || late));
    assert(readers.checks==1+phases[TRANSFER_ADMIT]+phases[TRANSFER_LIVE]+phases[TRANSFER_RETIRE]);
    if(!strncmp(mode,"aux-",4)) {
        assert(readers.blockers && transfer.error==TRANSFER_PROVIDER);
        if(!strcmp(mode,"aux-completed-entry"))assert(readers.blockers==(1u<<5));
        unsigned checks=readers.checks;
        assert(!reader_pair(&readers) && readers.checks==checks);
    } else assert(!readers.blockers);
    if(ok) {
        assert(trial.closed && !trial.mapped && original_live() && originals());
        assert(display_access_allowed() && !scanout_boot_gate_held(&transfer.interval,gate));
        assert(scanout_interval_claim(&other,ENDPOINT,spare));
        scanout_interval_release(&other);
        if(silent)printf("undetected %s checks=%u native=0\n",mode,trial.checks);
        else printf("single lease PASS pages=%u checks=%u posts=%u restored=%u fault_cases=%zu native=0\n",
               PAGES,trial.checks,trial.posts,trial.restored,COUNT-1);
    } else {
        assert(trial.failed);
        assert(transfer.space.state==(late?SPACE_CLOSED:SPACE_FAULT));
        assert(!scanout_space_release(&transfer.space,&token));
        assert(!display_access_enter() && display_access_pinned(&display));
        assert(scanout_boot_gate_held(&transfer.interval,gate) && scanout_interval_held(&transfer.interval,ENDPOINT,spare));
        assert(!scanout_interval_claim(&other,ENDPOINT,spare));
        assert(!run() && !open_lease() && !trial.closed);
    }
    assert(scanout_interval_held(&firmware,ENDPOINT,ring));
    /* Every untouched word, including all 160 non-image pages, is intact.
     * Verify the exact partial-write prefix, even in retained cases. */
    bool corrupted=!strcmp(mode,"verify");
    for(unsigned i=0;i<PAGES*WORDS;i++) {
        uint32_t expected=i<trial.painted*WORDS && i>=trial.restored*WORDS?0x35353535u:pattern(i);
        if(corrupted && i==IMAGE*WORDS-1)expected^=1;
        assert(image[i]==expected);
    }
}
