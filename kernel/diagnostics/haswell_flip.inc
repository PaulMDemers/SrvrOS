/* Synchronous primary surface changes. Never unbind on an uncertain
 * latch. Page 11 is the only display page mapped writable in this build. */
enum { FLIP_SURF=0x7019c, FLIP_LIVE=0x701ac, FLIP_COUNT=0x70044,
       FLIP_FRAME=0x70040, FLIP_PRIVATE=0x14000000 };
_Static_assert(HSW_WAKE_MAPS==12+2*RH_SLOTS && FLIP_PRIVATE==RH_FIRST*4096,"flip mappings");
_Static_assert(!(FLIP_PRIVATE & 0x3ffff) && HSW_SLOT_PAGES==RH_PAGES+128 &&
               HSW_SLOT_PAGES<=2048,"Haswell primary prefetch coverage");
static uint64_t flip_arms,flip_latches;
#ifdef SRVROS_AIR62_PRESENT
#include "../src/drivers/air62_input.h"
static uint64_t desk_arm_us,desk_latch_us;
#endif
#ifdef SRVROS_AIR61_DESKTOP
extern bool air61_session;
static uint64_t flip_late;
#define FLIP_SESSION air61_session
#else
#define FLIP_SESSION false
#endif
#if defined(SRVROS_AIR61_MOTION) || defined(SRVROS_AIR62_MOTION)
enum { FLIP_N=MOTION_N+1 };
#else
enum { FLIP_N=2 };
#endif
static uint32_t flip_counts[FLIP_N+1],flip_first[FLIP_N],flip_latch[FLIP_N],flip_last[FLIP_N];
#ifdef SRVROS_PLATFORM_HOST_TEST
static uint32_t flip_read(unsigned off);
static void flip_store(uint32_t to);
static bool flip_pause(void);
static uint32_t flip_original(unsigned i);
#else
#ifdef SRVROS_AIR62_FLIP
static uint32_t flip_read(unsigned off) {return reg(trial.s,4,off-0x70000);}
#else
static uint32_t flip_read(unsigned off) {return resource_read(off);}
#endif
static void flip_store(uint32_t to) {
 *(volatile uint32_t *)(HSW_WAKE_VA+11*4096+0x19c)=to;
}
static bool flip_pause(void) {return timer_delay_us(100);}
static uint32_t flip_original(unsigned i) {
 return ((volatile const uint32_t *)(HSW_WAKE_VA+12*4096))[i];
}
#endif

static bool flip_state(struct hsw_wake_result *r,const struct hsw_wake_io *io,
                       uint32_t surface,uint32_t count) {
 if(!hsw_park_check(r,io,true) || !rh_pin_ok() ||
    hsw_wake_pages[11]!=0x70000 || hsw_wake_pages[12]!=0x200000 ||
    hsw_wake_pages[13]!=0x201000 || flip_read(FLIP_COUNT)!=count)return false;
#ifdef SRVROS_AIR62_FLIP
 /* hsw_park_check verifies the complete Air6,2 route at the expected surface. */
 if(surface!=expected_surface || flip_read(FLIP_SURF)!=surface || flip_read(FLIP_LIVE)!=surface)return false;
#else
 for(unsigned i=0;i<9;i++) {
  unsigned off=backing_offsets[i];
  uint32_t expected=(off==FLIP_SURF || off==FLIP_LIVE)?surface:
                    (uint32_t)hsw_result.sample[0].endpoint.v[HW_CONTROL+i];
  if(flip_read(off)!=expected)return false;
 }
#endif
 return flip_read(FLIP_COUNT)==count && hsw_wake_held(r,io);
}
static uint32_t flip_from(uint64_t n) {
 return n?FLIP_PRIVATE+((n-1)&1)*0x800000:0;
}
static bool flip_check(struct hsw_wake_result *r,const struct hsw_wake_io *io,uint64_t n) {
#ifndef SRVROS_AIR62_PRESENT
 if(!FLIP_SESSION && n>=FLIP_N)return false;
#endif
 uint32_t from=flip_from(n);
 uint32_t count=flip_counts[n%(FLIP_N+1)];
 if(flip_arms!=n || flip_latches!=n || (!FLIP_SESSION && count>=UINT32_MAX-1) ||
    !flip_state(r,io,from,count))return false;
 /* Intel HSW PRI_SURF: include 128 trailing valid PTEs. Read only
  * the inherited guard entries. No additional mappings or stores. */
 for(unsigned i=0;i<HSW_SLOT_PAGES;i++) {
  if(!(hsw_snapshot[i]&1) || flip_original(i)!=hsw_snapshot[i])return false;
  for(unsigned slot=0;slot<RH_SLOTS;slot++) {
   unsigned index=slot*RH_STEP+i;
   uint32_t pte=i<RH_PAGES?rh_expected(slot*RH_PAGES+i):hsw_snapshot[RH_FIRST+index];
   if(!(pte&1) || rh_read(index)!=pte)return false;
  }
 }
 return flip_state(r,io,from,count);
}
#ifdef SRVROS_AIR61_STATIONARY
#include "haswell_stationary.inc"
#endif
static bool flip_one(struct hsw_wake_result *r,const struct hsw_wake_io *io,uint64_t n,bool restore) {
 if(!flip_check(r,io,n))return false;
 uint32_t count=flip_counts[n%(FLIP_N+1)],from=flip_from(n);
 uint32_t to=restore?0:FLIP_PRIVATE+(n&1)*0x800000,hold=restore?3:0;
 if(from==to)return false;
#if !defined(SRVROS_AIR61_MOTION) && !defined(SRVROS_AIR62_MOTION)
 if(to)hold=60;
#elif !defined(SRVROS_AIR61_DESKTOP) && !defined(SRVROS_AIR62_PRESENT)
 if(to && (!motion_draw(n) || !flip_state(r,io,from,count)))return false;
#endif
 uint32_t first=flip_read(FLIP_FRAME);
 if(!FLIP_SESSION && first>=UINT32_MAX-100)return false;
 flip_first[n%FLIP_N]=first;
 flip_arms++;
#ifdef SRVROS_AIR62_PRESENT
 desk_arm_us=timer_monotonic_us();
#endif
 flip_store(to);
 if(flip_read(FLIP_SURF)!=to)return false;
 bool latched=false;
 for(unsigned poll=0;poll<16000;poll++) {
  if(!flip_pause() || !hsw_wake_held(r,io) || !hsw_wake_mapping(11))return false;
  uint32_t live=flip_read(FLIP_LIVE),delta=flip_read(FLIP_COUNT)-count;
  uint32_t frame=flip_read(FLIP_FRAME);
  if(delta>1 || frame-first>hold+6 || flip_read(FLIP_SURF)!=to ||
     (live!=from && live!=to))return false;
  if(!latched && live==to && delta==1 && frame!=first) {
   if(frame-first>4)return false;
   latched=true;
#ifdef SRVROS_AIR62_PRESENT
   desk_latch_us=timer_monotonic_us();
#endif
   flip_latch[n%FLIP_N]=frame;
   flip_latches++;
#ifdef SRVROS_AIR61_STATIONARY
   if(!restore) {
    flip_counts[1]=count+1;
    for(unsigned i=0;i<(air61_stationary_three?3u:1u);i++)
     if(!stationary_cycle(r,io))return false;
   }
#endif
#ifdef SRVROS_AIR61_DESKTOP
   if(frame-first!=1)flip_late++;
#endif
  }
  if(!latched && frame-first>4)return false;
#ifdef SRVROS_AIR62_PRESENT
  /* No scheduler checkpoint or change of root. The next iteration
   * rechecks wake, mapping and plane state. Never service handback. */
  if(!restore && !latched && poll<160 && poll%5==0)air62_input_poll(AIR62_WAIT);
#endif
  if(latched) {
   if(live!=to || delta!=1 || frame-first<flip_latch[n%FLIP_N]-first)return false;
   if(frame-flip_latch[n%FLIP_N]>=hold) {
    flip_last[n%FLIP_N]=frame;
    flip_counts[(n+1)%(FLIP_N+1)]=count+1;
#ifdef SRVROS_AIR62_FLIP
    confirmed_live[n%LIVE_N]=flip_read(FLIP_LIVE);
    if(confirmed_live[n%LIVE_N]!=to)return false;
    expected_surface=to;
    confirmed_count=count+1;
#endif
    return flip_state(r,io,to,count+1);
   }
  }
 }
 return false;
}
#ifdef SRVROS_AIR61_DESKTOP
#include "haswell_desktop.inc"
#elif defined(SRVROS_AIR62_PRESENT)
#include "../src/air62_present.inc"
#endif
static bool flip_pair(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 if(rh_bound!=RH_TOTAL || rh_restored || rh_flushes!=1 || flip_arms)return false;
 flip_counts[0]=flip_read(FLIP_COUNT);
 if(!FLIP_SESSION && flip_counts[0]>=UINT32_MAX-FLIP_N)return false;
#if defined(SRVROS_AIR61_DESKTOP) || defined(SRVROS_AIR62_PRESENT)
 return desk_run(r,io);
#else
 for(unsigned n=0;n<FLIP_N;n++)if(!flip_one(r,io,n,n==FLIP_N-1))return false;
 return true;
#endif
}
