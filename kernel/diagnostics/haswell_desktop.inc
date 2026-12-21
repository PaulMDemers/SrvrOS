/* One user process borrows the two rehearsed surfaces. Only the broker's
 * kernel-root callbacks may touch them while user address spaces exist. */
#include <srvros/display_access.h>
#include <srvros/display_present.h>
#include "../src/drivers/air61_present.h"
extern struct limine_framebuffer *air61_desktop_fb(void);
extern bool air61_desktop_client(void);
static struct air61_pair desk_pair;
static struct display_access_token desk_token;
static struct hsw_wake_result *desk_wake;
static const struct hsw_wake_io *desk_io;
static bool desk_exited,desk_clean,desk_started;
static uint64_t desk_begin_us;
static void (*desk_service)(void *);
static void *desk_service_arg;
static uint64_t desk_checkpoints;
#ifndef SRVROS_PLATFORM_HOST_TEST
#include <srvros/backlight.h>
#include <srvros/battery_service.h>
extern bool air61_laptop_services;
extern bool air61_drag_trial;
extern void air61_presented(void);
/* Read the same RC6 counter as the platform audit, only at the two
 * kernel-root handoff boundaries. Never issue a wake or map from a logger. */
static uint32_t desk_rc6[2];
static unsigned desk_rc6_count;
static void desk_sample_rc6(void) {
 if(!air61_laptop_services || desk_rc6_count>=2 ||
    !display_access_pinned(&desk_token) || vmm_current_address_space()!=hsw_wake_root ||
    !vmm_kernel_mmio_page_matches(hsw_wake_root,GFX_VA,gpu_base+0x138000,39,false))return;
 desk_rc6[desk_rc6_count++]=graphics_read(0x108);
}
#endif
extern bool air61_home;

static void desk_set_checkpoint(void (*fn)(void *),void *arg) {
#ifndef SRVROS_PLATFORM_HOST_TEST
 if(!air61_drag_trial)fn=NULL;
#endif
 desk_service=fn;
 desk_service_arg=fn?arg:NULL;
}

/* At both boundaries the surface is stable. The broker switches back
 * to the process root for its I/O service window, then restores ours.
 * Do not yield between the arm and the confirmed latch. */
static bool desk_checkpoint(void) {
 if(!desk_service)return true;
 if(flip_arms!=flip_latches)return false;
 desk_service(desk_service_arg);
 desk_checkpoints++;
 return vmm_current_address_space()==hsw_wake_root &&
        display_access_pinned(&desk_token) && motion_pinned();
}

#ifdef SRVROS_AIR61_HOME_IDLE
#include "haswell_home_idle.inc"
#include <srvros/scheduler.h>
/* Serialized by the display broker. Record only successful slow backend
 * calls, never the handback. Emit after retirement, outside the flip path.
 * Each span includes any scheduling or interrupts inside it. */
enum { DESK_PHASE_LIMIT=384 };
struct desk_phase {
 uint64_t seq,start,prepared,serviced,flipped,checked,end;
 struct scheduler_peer_turn peer;
};
static struct desk_phase phase_now,phase_rows[DESK_PHASE_LIMIT];
static uint64_t phase_count,phase_invalid;
static void phase_finish(void) {
 struct desk_phase *p=&phase_now;
 p->end=timer_monotonic_us();
 if(!p->start || p->start>p->prepared || p->prepared>p->serviced ||
    p->serviced>p->flipped || p->flipped>p->checked || p->checked>p->end) {
  phase_invalid++;return;
 }
 if(p->end-p->start<=20000)return;
 if(phase_count<DESK_PHASE_LIMIT)phase_rows[phase_count]=*p;
 phase_count++;
}
static void phase_report(void) {
 uint64_t kept=phase_count<DESK_PHASE_LIMIT?phase_count:DESK_PHASE_LIMIT;
 console_printf("hsw-phases: v=2 over_20ms=%u dropped=%u invalid=%u\n",
                phase_count,phase_count-kept,phase_invalid);
 for(uint64_t i=0;i<kept;i++) {
  const struct desk_phase *p=&phase_rows[i];
  console_printf("hsw-phase: v2 %u %u %u %u %u %u %u %u %u %u\n",p->seq,p->start,
    p->prepared-p->start,p->serviced-p->prepared,p->flipped-p->serviced,
    p->checked-p->flipped,p->end-p->checked,
    p->peer.identity,p->peer.identity?p->peer.start_us-p->start:0,p->peer.elapsed_us);
 }
}
#endif
static bool desk_prepare(uint64_t pa,uint32_t w,uint32_t h) {
 return pa==0xa0000000 && w==AIR_WIDTH && h==AIR_HEIGHT;
}
static bool desk_ready(void) {return desk_wake && !desk_pair.failed;}
static bool desk_active(void) {return desk_pair.active;}
static bool desk_begin(void) {
 if(desk_started || !desk_ready() || !display_access_pinned(&desk_token))return false;
 desk_started=air61_pair_begin(&desk_pair);
 return desk_started;
}
static void desk_damage(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
 if(!air61_damage(&desk_pair.tiles,x,y,w,h))desk_pair.failed=true;
}
static uint32_t *desk_inactive(enum air61_image front,enum air61_image back) {
 uint64_t n=flip_arms;
 if((!air61_session && n>=motion_target()) || back!=(n&1) || front!=(n?((n-1)&1):AIR61_INHERITED) ||
    !display_access_pinned(&desk_token) || !motion_pinned() ||
    !flip_check(desk_wake,desk_io,n))return NULL;
 desk_begin_us=timer_monotonic_us();
 return motion_cpu[back];
}
static bool desk_publish(enum air61_image from,enum air61_image to) {
 uint64_t n=flip_arms;
 if((!air61_session && n>motion_target()) || from!=desk_pair.front || !display_access_pinned(&desk_token) ||
    !motion_pinned())return false;
 if(to!=AIR61_INHERITED) {
  if((!air61_session && n==motion_target()) || to!=(n&1))return false;
  hsw_flush_surface(motion_cpu[to]);
  uint64_t elapsed=timer_monotonic_us()-desk_begin_us;
  if(elapsed>motion_slowest)motion_slowest=elapsed;
  motion_copies++;
#ifndef SRVROS_PLATFORM_HOST_TEST
  /* The first frame after idle also needs protection at the pre-arm yield. */
  if(air61_session)air61_presented();
#endif
  /* flip_one rechecks live state and every PTE after the checkpoint. */
#ifdef SRVROS_AIR61_HOME_IDLE
  if(air61_adaptive_home)phase_now.prepared=timer_monotonic_us();
#endif
  if(!desk_checkpoint())return false;
#ifdef SRVROS_AIR61_HOME_IDLE
  if(air61_adaptive_home)phase_now.serviced=timer_monotonic_us();
#endif
 }
 if(!flip_one(desk_wake,desk_io,n,to==AIR61_INHERITED))return false;
#ifndef SRVROS_PLATFORM_HOST_TEST
 if(air61_home && to!=AIR61_INHERITED)air61_presented();
#endif
 if(to==AIR61_INHERITED || !desk_service)return true;
#ifdef SRVROS_AIR61_HOME_IDLE
 if(air61_adaptive_home)phase_now.flipped=timer_monotonic_us();
#endif
 if(!desk_checkpoint())return false;
#ifdef SRVROS_AIR61_HOME_IDLE
 if(air61_adaptive_home)phase_now.checked=timer_monotonic_us();
#endif
 if(!flip_state(desk_wake,desk_io,flip_from(n+1),flip_counts[(n+1)%(FLIP_N+1)]))return false;
#ifdef SRVROS_AIR61_HOME_IDLE
 return home_drop();
#else
 return true;
#endif
}
static const struct air61_provider desk_provider={desk_inactive,desk_publish};
static bool desk_frame(const void *src,uint64_t pitch) {
#ifdef SRVROS_AIR61_HOME_IDLE
 bool watching=false;
 if(air61_adaptive_home) {
  phase_now=(struct desk_phase){.seq=flip_arms+1,.start=timer_monotonic_us()};
  watching=scheduler_peer_begin();
 }
 bool ok=home_resume() && air61_pair_frame(&desk_pair,&desk_provider,src,pitch);
 if(air61_adaptive_home) {
  if(!watching || !scheduler_peer_end(&phase_now.peer))phase_invalid++;
  else if(ok)phase_finish();
 }
 return ok;
#else
 return air61_pair_frame(&desk_pair,&desk_provider,src,pitch);
#endif
}
static bool desk_end(void) {
#ifdef SRVROS_AIR61_HOME_IDLE
 if(!home_resume())return false;
#endif
 return air61_pair_end(&desk_pair,&desk_provider);
}
#ifndef SRVROS_PLATFORM_HOST_TEST
static bool desk_idle_dim(bool dim) {
 if(!air61_laptop_services || !display_access_pinned(&desk_token))return false;
 if(dim) {
  struct battery_service_status b;
  battery_service_status(&b);
  unsigned mask=BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH|BATTERY_CACHE_STALE|BATTERY_CACHE_AC_PRESENT;
  if(b.state!=BATTERY_SERVICE_ACTIVE || (b.flags&mask)!=(BATTERY_CACHE_VALID|BATTERY_CACHE_FRESH) ||
     b.age_us>BATTERY_SERVICE_FRESH_US)return false;
 }
 return backlight_air61_idle(dim);
}
#endif
static const struct display_present_backend desk_backend={
#ifndef SRVROS_PLATFORM_HOST_TEST
 .idle_dim=desk_idle_dim,
#endif
 .prepare=desk_prepare,.available=desk_ready,.active=desk_active,.begin=desk_begin,
 .damage=desk_damage,.frame=desk_frame,.end=desk_end,.set_checkpoint=desk_set_checkpoint
};
static bool desk_run(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 struct limine_framebuffer *fb=air61_desktop_fb();
 if(!fb || fb->pitch!=AIR_STRIDE*4 || !flip_check(r,io,0) ||
    !display_access_acquire(61,&desk_token) || !display_access_pin(&desk_token))return false;
 desk_wake=r;
 desk_io=io;
 if(display_present_prepare_owned(fb,&desk_backend,&desk_token)) {
  uint64_t begin=io->now();
  if(begin<r->last || !hsw_wake_in_budget(r,begin,0))return false;
  r->interactive=air61_session;
#ifdef SRVROS_AIR61_HOME_IDLE
  if(!air61_session || !air61_home || !air61_sustained)return false;
  home_idle.begin=begin;
#endif
#ifndef SRVROS_PLATFORM_HOST_TEST
  desk_sample_rc6();
  if(air61_laptop_services)
   console_printf("air61-services: pwm_lease=%u\n",(uint64_t)backlight_air61_open(&desk_token));
#endif
  desk_exited=air61_desktop_client();
#ifdef SRVROS_AIR61_HOME_IDLE
  if(home_idle.failed || home_idle.pending || r->writes!=1+2*home_idle.completed)return home_uncertain();
#endif
#ifndef SRVROS_PLATFORM_HOST_TEST
  if(air61_laptop_services) {
   struct air61_pwm_result p=backlight_air61_close();
   console_printf("air61-panel: initial=%u selected=%u lower=%u dims=%u restores=%u errors=%u restored=%u\n",
    (uint64_t)(p.initial&65535),(uint64_t)(p.selected&65535),(uint64_t)(p.lower&65535),
    (uint64_t)p.dims,(uint64_t)p.restores,(uint64_t)p.errors,(uint64_t)p.restored);
   if(p.initial && !p.restored)desk_exited=false;
  }
#endif
  r->interactive=false;
  uint64_t end=io->now();
  if(end<begin || end<r->last)return false;
  if(air61_session)r->client_us=end-begin;
#ifndef SRVROS_PLATFORM_HOST_TEST
  if(!vmm_diagnostic_sole_kernel_root(hsw_wake_root))return false;
  desk_sample_rc6();
#endif
  if(desk_service || desk_service_arg || !display_present_unprepare_owned(&desk_token))return false;
 }
 desk_wake=NULL;
 desk_io=NULL;
 if(vmm_current_address_space()!=hsw_wake_root || desk_pair.failed || desk_pair.active ||
    flip_latches!=flip_arms || !flip_state(r,io,0,flip_counts[flip_arms%(FLIP_N+1)]) ||
    !display_access_unpin(&desk_token) || !display_access_release(&desk_token,true))return false;
 desk_clean=true;
 return true;
}
