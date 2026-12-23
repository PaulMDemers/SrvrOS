/* Drive the real process lease, tile rotation, binding loop and primary
 * controller. MMIO, clock, allocator and scheduler are the host boundary. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
static bool interrupts=true, held;
static uint64_t root=0x1000;
uint64_t service_window_test_irq_save(void) { bool old=interrupts; interrupts=false; return old?512:0; }
void service_window_test_irq_restore(uint64_t flags) { interrupts=!!(flags&512); }
#define SRVROS_SERVICE_WINDOW_HOST_TEST
#include "../kernel/src/display_present.c"
#ifndef SRVROS_AIR71_SCANOUT
#define SRVROS_AIR72_DIM
static bool home_frozen,home_muted;
bool scheduler_home_held(void) { return home_frozen; }
bool gui_server_is_owner(uint64_t pid) { return pid==7; }
bool console_framebuffer_muted_by(uint64_t pid) { return home_muted && pid==7; }
#include "../kernel/src/arch/x86_64/air72_home_display.inc"
static bool dark,refuse_light;
static bool desk_blank(bool blank) {
    if (!blank && refuse_light) return false;
    dark=blank;
    return true;
}
static bool desk_dim_end(void) {return !dark;}
static bool desk_idle_dim(bool dim) {(void)dim;return true;}
static int desk_brightness(unsigned level) {return (int)level;}
#endif
#define NATIVE_DUMMY UINT64_C(0x8c001001)
#include "../kernel/src/drivers/intel_bdw_desktop.inc"

#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
static bool input_running;
static unsigned input_waits;
void air62_input_begin(void) {
    assert(!input_running && desk.active && desk.bound);
    input_running=true;
}
void air62_input_poll(enum air62_site site) {
    assert(input_running && site==AIR62_WAIT && desk_pending());
    assert(desk.front!=DESK_ORIGINAL && desk.target!=DESK_ORIGINAL);
    ++input_waits;
}
struct air62_counts air62_input_end(void) {
    input_running=false;
    return (struct air62_counts){.waits=input_waits};
}
#endif

#ifdef SRVROS_AIR71_SCANOUT
_Static_assert(DESK_SOURCE==0x055502ff && DESK_CONTROL==0x98000400 && DESK_STRIDE==5632 &&
               DESK_TILES==1056 && DESK_PAGES==1184,"Air7,1 panel");
#else
_Static_assert(DESK_SOURCE==0x059f0383 && DESK_CONTROL==0xd8000400 && DESK_STRIDE==6144 &&
               DESK_TILES==1356 && DESK_PAGES==1484,"Air7,2 panel");
#endif
static unsigned checkpoints,arms,flushes,waits;
static uint64_t ticks,table[2][DESK_PAGES];
static uint32_t programmed,live,frame=UINT32_MAX-1,latch;
static uint32_t images[2][DESK_BYTES/4],original=0xdeadbeef;
enum { NORMAL, TIMEOUT, UNCERTAIN, DRIFT, LOST, READER, PARTIAL, INVALIDATE, RETURN, STALL_RETIRE,
       STALE, CHANGED_IER, CHANGED_MASK, ACK_STUCK, MASK_STUCK, LOST_ALIAS,
       INHERITED, INTERRUPTS_ENABLED, NO_EVENT, DELAYED, ALREADY_UNMASKED, LATE_LOSS };
static unsigned error,acked,mask_stores;
static uint32_t imr=0xa5a55a5a,ier=0x20,iir=0x80;
static bool desk_event_alias(void) { return error!=LOST_ALIAS; }
static void desk_event_post(uint32_t reg,uint32_t value) {
    assert(desk_guard() && !(ier&DESK_DONE));
    if (reg==DESK_IMR) {
        assert(value==(imr^DESK_DONE) && !(iir&DESK_DONE));
        if (error!=MASK_STUCK) imr=value;
        ++mask_stores;
    } else {
        assert(reg==DESK_IIR && value==DESK_DONE && (iir&value));
        assert(live==programmed && desk.flip.p.state==BDW_FLIP_LATCHED);
        if (error!=ACK_STUCK) iir&=~value;
        acked=arms;
    }
}

static unsigned claim_turns,release_turn;
static bool claim_ready=true;
static bool revoke_ready;
bool scheduler_io_active(void) { return held; }
void scheduler_yield(void) {
    assert(!held && interrupts && display_access_allowed());
    if (++claim_turns==release_turn) {
        display_access_leave();
        if (revoke_ready) claim_ready=false;
    }
}
bool scheduler_io_begin(void) { if (held) return false; return held=true; }
void scheduler_io_end(void) { assert(held);held=false; }
void scheduler_io_checkpoint(void) {
    assert(held && !interrupts && root==0x2000 && !display_present_can_write(7));
    assert(!display_present_frame(7) && !display_present_end(7));
    ++checkpoints;
}
void console_set_graphics_framebuffer(struct limine_framebuffer *fb) { (void)fb;abort(); }
uint64_t vmm_current_address_space(void) { return root; }
uint64_t vmm_kernel_address_space(void) { return 0x1000; }
void vmm_switch_address_space(uint64_t r) { assert(!interrupts); root=r; }
bool vmm_virt_to_phys(uint64_t a,uint64_t *p) { assert(a==(uintptr_t)&original);*p=0xb0000000;return true; }
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag tag) {
    assert(tag==PMM_FRAME_GENERAL);return (uintptr_t)calloc(n,4096);
}
void *pmm_phys_to_virt(uint64_t a) { return (void *)(uintptr_t)a; }
void pmm_free_frame_range(uint64_t a,uint64_t n) {
    /* A failed begin can discard its unpublished linear staging allocation.
     * Both device-visible images must remain pinned in that case. */
    assert(n && !live && a!=(uintptr_t)images[0] && a!=(uintptr_t)images[1]);
    if (desk.bound) assert(error==MASK_STUCK && desk.fault && !arms);
    free(pmm_phys_to_virt(a));
}

static bool desk_guard(void) {
    return root==desk.root && !interrupts && display_access_pinned(&desk.token);
}
static bool desk_readers(void) { return error!=READER; }
static bool desk_vector(bool bound) {
    assert(desk_guard());
    for (unsigned b=0;b<2;b++) for (unsigned i=0;i<DESK_PAGES;i++)
        if (table[b][i]!=desk_entry(b,i,bound)) return false;
    return true;
}
static enum intel_gt_write desk_exchange(unsigned b,unsigned i,uint64_t old,uint64_t next) {
    assert(!live && !programmed && table[b][i]==old);
    table[b][i]=next;
    if (error==PARTIAL && b && i==35) return GT_WRITE_UNCERTAIN;
    return GT_WRITE_DONE;
}
static bool desk_invalidate(void) { ++desk.invalidations;return error!=INVALIDATE; }
static uint32_t desk_load(uint32_t reg) {
    assert(desk_guard());
    switch (reg) {
        case DESK_IMR:return imr;
        case DESK_IER:return ier;
        case DESK_IIR:return iir;
        case 0x70180:return DESK_CONTROL;
        case 0x70188:return DESK_STRIDE;
        case 0x6001c:return DESK_SOURCE;
        case 0x701a4:return 0;
        case 0x7019c:return programmed|8;
        case 0x701ac:return live;
        case 0x70040:return frame;
        default:abort();
    }
}
static uint64_t desk_clock(void) { return ++ticks; }
static enum intel_gt_write desk_arm(uint32_t target) {
    assert(live==programmed && target!=live && desk_vector(true));
    programmed=target;
    ++arms;
    return error==UNCERTAIN || (error==RETURN && !target) ? GT_WRITE_UNCERTAIN:GT_WRITE_DONE;
}
static bool desk_wait(void) {
    ticks+=500;
    if ((++waits%4)==0 && error!=TIMEOUT && !(error==STALL_RETIRE && live==programmed)) {
        ++frame;
        if (live!=programmed) {
            live=programmed;latch=frame;
            if (!(imr&DESK_DONE) && error!=NO_EVENT && error!=DELAYED &&
                error!=STALL_RETIRE && !(error==LATE_LOSS && arms>1)) iir|=DESK_DONE;
            if (error==CHANGED_IER) ier|=DESK_DONE;
            if (error==CHANGED_MASK) imr|=DESK_DONE;
        } else if (error==DELAYED && acked!=arms) iir|=DESK_DONE;
    }
    return true;
}
static void desk_flush(uint32_t *p) {
    unsigned b=desk.front==0?1:0;
    assert(p>=images[b] && p<images[b]+DESK_TILES*1024);
    assert(live!=desk_gpu[b] && live==programmed && (!arms || acked==arms || (uint32_t)(frame-latch)>=2));
    ++flushes;
}
static void desk_fence(void) {}
static void check_image(uint32_t *pixels) {
    assert(desk.front<2 && live==desk_gpu[desk.front] && original==0xdeadbeef);
    for (unsigned y=0;y<DESK_HEIGHT;y++) for (unsigned x=0;x<DESK_WIDTH;x++) {
        unsigned offset=(y/8*DESK_COLS+x/128)*1024+(y%8)*128+x%128;
        assert(images[desk.front][offset]==pixels[y*DESK_WIDTH+x]);
    }
    for (unsigned y=0;y<DESK_ROWS*8;y++)
        for (unsigned x=y<DESK_HEIGHT ? DESK_WIDTH : 0;x<DESK_COLS*128;x++)
            assert(!images[desk.front][(y/8*DESK_COLS+x/128)*1024+(y%8)*128+x%128]);
    for (unsigned i=DESK_TILES*1024;i<DESK_BYTES/4;i++) assert(!images[desk.front][i]);
}

static bool claim(void) {
    bool prior=interrupts;
    struct service_window window=service_window_begin();
    bool ok=desk_claim_display(&window,&claim_ready);
    assert(held && !interrupts);
    service_window_end(window);
    assert(!held && interrupts==prior);
    return ok;
}

static void check_claim(void) {
    struct display_access_token other;
    assert(display_access_acquire(123,&other));
    assert(!claim() && !claim_turns && display_access_held(&other));
    assert(display_access_release(&other,true));
    assert(display_access_enter());
    interrupts=false;
    assert(!claim() && !claim_turns);
    interrupts=true;
    assert(!claim() && claim_turns==64 && !display_access_held(&desk.token));
    release_turn=claim_turns+1;
    revoke_ready=true;
    assert(!claim() && !claim_ready && desk.claim_yields==1);
    claim_ready=true;
    revoke_ready=false;
    assert(display_access_enter());
    release_turn=claim_turns+2;
    assert(claim() && desk.claim_yields==2 && display_access_held(&desk.token));
    assert(display_access_release(&desk.token,true));
}

int main(int argc,char **argv) {
    check_claim();
    desk.previous_rotation=true;desk.previous_frame=UINT32_MAX;desk.last_latch=100000;
    desk_count_run(0,116667);
    assert(desk.streak==1 && desk.longest==1 && desk.longest_us==16667);
    desk_count_run(1,133333);
    assert(!desk.streak && desk.longest==1);
    desk_count_run(0,200001);
    assert(!desk.streak && desk.longest==1);
    desk.previous_rotation=false;
    struct limine_framebuffer fb={.address=&original,.width=DESK_WIDTH,.height=DESK_HEIGHT,.pitch=DESK_STRIDE,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.red_mask_shift=16,
        .green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    desk.root=root;
    for (unsigned b=0;b<2;b++) {
        desk.image[b]=images[b];desk.physical[b]=0x2000000+b*0x1000000;
        for (unsigned i=0;i<DESK_PAGES;i++) table[b][i]=desk_entry(b,i,false);
    }
    interrupts=false;
    assert(claim() && !desk.claim_yields && display_access_pin(&desk.token));
    assert(display_present_prepare_owned(&fb,&desk_backend,&desk.token));
    interrupts=true;root=0x2000;
    unsigned mode=argc>1?(unsigned)atoi(argv[1]):NORMAL;
    if (mode==INHERITED) iir|=DESK_DONE;
    if (mode==ALREADY_UNMASKED) imr&=~DESK_DONE;
    if (mode==INTERRUPTS_ENABLED) ier|=DESK_DONE;
    uint32_t original_mask=imr,original_iir=iir,original_enable=ier;
    if (mode>=INHERITED && mode<=LATE_LOSS) error=mode;
    if (mode==PARTIAL || mode==INVALIDATE || mode==MASK_STUCK) {
        error=mode;
        assert(!display_present_begin(7) && !arms && !flushes && desk.stores);
    } else {
        assert(display_present_begin(7) && !display_present_begin(8) && !display_present_frame(8));
        uint32_t *pixels=display_present_owned_staging(7)->address;
        assert(!display_present_owned_staging(8) && !display_access_enter());
        for (unsigned i=0;i<DESK_WIDTH*DESK_HEIGHT;i++) pixels[i]=i;
        assert(display_present_frame(7) && flushes==DESK_TILES && frame==1);
        check_image(pixels);
        assert(display_present_frame(7) && arms==1);
        assert(desk.requests==2 && desk.exceptions==1 && desk.noops==1);
        assert(desk.trace[0].request==2 && !desk.trace[0].arm && !desk.trace[0].latch && !desk.trace[0].tiles);
#ifdef SRVROS_AIR72_DIM
        if (mode>=22) {
            assert(!s3_air72_hold_display(7));
            home_frozen=true;
            assert(!s3_air72_hold_display(7) && !air_display_pid);
            home_muted=true;
            assert(!s3_air72_hold_display(8) && s3_air72_hold_display(7));
            assert(air_display_pixels==pixels);
            for(unsigned cycle=0;cycle<3;cycle++) {
                unsigned front=desk.front;
                uint64_t requests=desk.requests,invalidations=desk.invalidations;
                assert(!display_present_blank(8,true) && !dark);
                assert(display_present_blank(7,true) && dark && !desk.bound && desk.parked);
                assert(s3_air72_hold_display(7));
                home_muted=false;
                assert(!s3_air72_hold_display(7));
                home_muted=true;
                struct limine_framebuffer *stage=display_present_owned_staging(7);
                stage->address=&original;
                assert(!s3_air72_hold_display(7));
                stage->address=pixels;
                assert(s3_air72_hold_display(7));
                assert(!display_present_blank(7,true) && !live && !programmed && !desk.events);
                assert(imr==original_mask && desk.active && display_present_owned_staging(7)->address==pixels);
                for(unsigned b=0;b<2;b++)for(unsigned k=0;k<DESK_PAGES;k++)assert(table[b][k]==NATIVE_DUMMY);
                unsigned before=arms;
                if(mode==23)table[1][22]++;
                if(mode==24)error=READER;
                if(mode==25)live=desk_gpu[0];
                if(mode==26)error=INVALIDATE;
                if(mode==27)error=UNCERTAIN;
                if(mode>=23 && mode<=27) {
                    assert(!display_present_blank(7,false) && dark && desk.fault);
                    assert(arms==before+(mode==27));
                    assert(!display_present_blank(7,false) && arms==before+(mode==27));
                    return 0;
                }
                refuse_light=mode==28;
                if(refuse_light)assert(!display_present_blank(7,false) && dark && !desk.parked);
                refuse_light=false;
                assert(display_present_blank(7,false) && !dark && desk.front==front && desk.bound);
                assert(s3_air72_hold_display(7) && air_display_pixels==pixels);
                assert(arms==before+1 && desk.sessions==1 && desk.requests==requests);
                assert(desk.invalidations==invalidations+2 && !desk.parked);
                check_image(pixels);
                pixels[0]++;
                display_present_damage(0,0,1,1);
                assert(display_present_frame(7));
                check_image(pixels);
            }
            assert(display_present_blank(7,true) && display_present_end(7) && !dark && !live);
            return 0;
        }
#endif
        if (mode && mode<INHERITED) {
            error=mode;
            if (mode==STALE) iir|=DESK_DONE;
            if (error==DRIFT) live=desk_gpu[1];
            if (error==LOST) table[1][123]++;
            display_present_damage(3,3,1,1);
            if (mode==RETURN) assert(!display_present_end(7));
            else assert(!display_present_frame(7));
            if (mode==DRIFT || mode==LOST || mode==READER || mode==STALE || mode==LOST_ALIAS) assert(flushes==DESK_TILES && arms==1);
        } else {
            for (unsigned n=1;n<=101;n++) {
                if (n==50) ticks+=10000; /* input gap after steady motion */
                unsigned x=n==1?DESK_WIDTH-1:(n*137)%DESK_WIDTH,y=n==1?DESK_HEIGHT-1:(n*19)%DESK_HEIGHT;
                pixels[y*DESK_WIDTH+x]=0xff000000+n;
                display_present_damage(x,y,n==1?UINT64_MAX:1,n==1?UINT64_MAX:1);
                unsigned before=flushes;
                uint32_t previous=frame;
                assert(display_present_frame(7) && desk.front==n%2);
                uint32_t expected=mode==NORMAL ? 1 : mode==DELAYED ? 2 : 3;
                assert((uint32_t)(frame-previous)==expected);
                assert(flushes-before==(n==1?DESK_TILES:2));
                if (n<=4 || n==101) check_image(pixels);
            }
            assert(desk.longest==(mode==NORMAL ? 100u : 0u));
            assert(!desk.longest || desk.longest_us>0);
            assert(desk.requests==103 && desk.exceptions==(mode==NORMAL ? 2u : 102u));
            const struct desk_gap *first=&desk.trace[1];
            assert(first->request==3 && first->previous<first->start && first->start<first->arm &&
                first->arm<first->latch && first->tiles==DESK_TILES && first->delta==3);
            if(mode!=NORMAL) {
                assert(desk.trace[101].request==103);
                for(unsigned i=0;i<DESK_TRACE_LIMIT;i++)desk_record_gap(2,desk.last_latch);
                assert(desk.exceptions==102+DESK_TRACE_LIMIT && desk.trace[0].request==2);
            }
            if (mode==DELAYED) {
                unsigned before_stop=checkpoints;
                assert(!display_present_end_terminal(7) && desk.active);
                interrupts=false;held=true;
                assert(!display_present_end_terminal(8) && desk.active);
                assert(display_present_end_terminal(7) && !interrupts && held && root==0x2000);
                assert(checkpoints==before_stop && !display_access_allowed());
                held=false;interrupts=true;
            } else display_present_release(7);
            assert(!live && !desk.active && !desk.bound && !switched_physical);
            assert(display_present_begin(7) && display_present_frame(7) && display_present_end(7));
            assert(!desk.longest && !desk.longest_us);
            assert(desk.requests==1 && !desk.exceptions && !desk.noops);
            assert(arms==105 && desk.retired==arms && desk.frames==103 && desk.sessions==2);
            /* An inherited unmasked source records the new event itself.
             * It stays pending because this driver did not claim the bit. */
            if (mode==ALREADY_UNMASKED) original_iir|=DESK_DONE;
            assert(imr==original_mask && iir==original_iir && ier==original_enable && !desk.events);
            assert(desk.early_frames==99 && desk.early_us && desk.prep_us && desk.prep_max);
            assert(desk.early_single==(mode==NORMAL ? 99u : 0u));
            assert(desk.fast+desk.slow==105 && desk.gaps==101 && desk.gap_us && desk.wait_us);
            if (!mode || mode==DELAYED) {
                assert(desk.fast==101 && desk.slow==4 && desk.acknowledgements==105);
                assert(desk.single==(mode==NORMAL?100:0) && desk.double_refresh==(mode==DELAYED?100:0));
                assert(!desk.fallback && mask_stores==4);
            } else {
                assert(!desk.fast && desk.fallback && !desk.single && !desk.double_refresh);
                if (mode==NO_EVENT || mode==LATE_LOSS) assert(mask_stores==4 && desk.fallback==2);
                else assert(!mask_stores && !desk.acknowledgements);
            }
            assert(desk.stores==8*DESK_PAGES && desk.invalidations==4);
            assert(display_present_unprepare_owned(&desk.token) && display_access_unpin(&desk.token));
            assert(display_access_release(&desk.token,true) && display_present_handoff_idle());
        }
    }
    if (mode && mode<INHERITED) {
        unsigned f=flushes,a=arms;
        assert(desk.fault && poisoned && display_access_pinned(&desk.token));
        assert(!display_present_begin(7) && !display_present_frame(7) && !display_present_end(7));
        assert(!display_present_unprepare_owned(&desk.token) && f==flushes && a==arms);
    }
#if defined(SRVROS_AIR71_INPUT) || defined(SRVROS_AIR72_INPUT)
    assert(!input_running);
    if (mode==NORMAL) assert(input_waits && input_waits<=16*desk.frames && desk_input.waits==input_waits);
#endif
    assert(root==0x2000 && interrupts && !held && checkpoints);
    return 0;
}
