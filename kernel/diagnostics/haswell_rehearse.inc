/* Air6 cooperative boot. Plane stores only in visible trials. The original
 * table is the journal. Never retry or unpin after possible publication. */
#ifdef SRVROS_AIR62_REHEARSE
enum { RH_FIRST=0x14000000/4096, RH_PAGES=1356, RH_PTE_MAP=8, RH_FLUSH_MAP=10 };
_Static_assert(RH_PAGES*4096==6144*904 && RH_PAGES*4<=8192 &&
               HSW_SLOT0==0x200000+RH_FIRST*4,"Air6,2 padded geometry");
#else
enum { RH_FIRST=0x14000000/4096, RH_PAGES=1056, RH_PTE_MAP=8, RH_FLUSH_MAP=10 };
_Static_assert(HSW_SLOT0==0x200000+RH_FIRST*4 && RH_PAGES*4<=8192 &&
               RH_PAGES*1024==AIR_PADDED,"Air slot geometry");
#endif
#if defined(SRVROS_AIR61_MOTION) || defined(SRVROS_AIR62_MOTION)
enum { RH_SLOTS=2, RH_RETAINED=3 };
_Static_assert(HSW_SLOT1==HSW_SLOT0+8192 && HSW_WAKE_MAPS==16,"second private slot");
#else
enum { RH_SLOTS=1, RH_RETAINED=1 };
#endif
enum { RH_TOTAL=RH_SLOTS*RH_PAGES, RH_STEP=2048 };
static unsigned rh_slot_index(unsigned i) {return i/RH_PAGES*RH_STEP+i%RH_PAGES;}
static uint32_t rh_expected(unsigned i) {
 return (uint32_t)rh_pa+(i/RH_PAGES)*0x800000+(i%RH_PAGES)*4096+1;
}
static unsigned rh_bound,rh_restored,rh_flushes;
static bool rh_done;
#ifdef SRVROS_PLATFORM_HOST_TEST
static uint32_t rh_read(unsigned i);
static void rh_store(unsigned i,uint32_t word);
static bool rh_invalidate(void);
#else
static uintptr_t rh_address(unsigned i) {
 return HSW_WAKE_VA+4096ull*(i>=RH_STEP?14:RH_PTE_MAP)+4ull*(i%RH_STEP);
}
static uint32_t rh_read(unsigned i) {
 return *(volatile const uint32_t *)rh_address(i);
}
static void rh_store(unsigned i,uint32_t word) {
 *(volatile uint32_t *)rh_address(i)=word;
}
static bool rh_invalidate(void) {
 volatile uint32_t *reg=(volatile uint32_t *)(HSW_WAKE_VA+4096ull*RH_FLUSH_MAP+8);
 *reg=1;
 return *reg!=UINT32_MAX; /* Posting read only, no retirement inference. */
}
#endif

static bool rh_pin_ok(void) {
#ifdef SRVROS_AIR62_MOTION
 if(!motion_pinned())return false;
#endif
 return rh_pa>=0x10000000 && rh_pa<=0x80000000-HSW_COPY_BYTES && !(rh_pa&0x7fffff) &&
        pmm_frames_have_tag(rh_pa,HSW_SLOT_PAGES,PMM_FRAME_DMA);
}
static bool rh_ready(void) {
 if(!rh_pin_ok() || !hsw_park_pages())return false;
#if defined(SRVROS_AIR61_MOTION) || defined(SRVROS_AIR62_MOTION)
 if(!motion_guards() || hsw_wake_pages[14]!=HSW_SLOT1 || hsw_wake_pages[15]!=HSW_SLOT1+4096)return false;
#endif
 for(unsigned slot=0;slot<RH_SLOTS;slot++)
  for(unsigned i=0;i<HSW_SLOT_PAGES;i++)
   if(hsw_snapshot[RH_FIRST+slot*RH_STEP+i]!=0x8da00001 || hsw_slots[slot][i]!=0x8da00001)return false;
 for(unsigned i=0;i<HSW_ENTRIES;i++) {
  uint32_t word=hsw_snapshot[i];
  uint64_t pa=(word&0xfffff000u)|((uint64_t)(word&0x7f0)<<28);
  if((word&1) && pa>=rh_pa && pa<rh_pa+(RH_RETAINED-1)*0x800000ull+HSW_COPY_BYTES)return false;
 }
 return true;
}
static bool rh_guard(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 if(!hsw_park_check(r,io,true))return false;
#ifdef SRVROS_PLATFORM_HOST_TEST
 extern void platform_test_hsw_endpoint_start(void);
 platform_test_hsw_endpoint_start();
#endif
#ifdef SRVROS_AIR62_REHEARSE
 if(!rh_pin_ok() || !hsw_wake_route())return false;
#else
 for(unsigned i=0;i<9;i++)
  if(resource_read(backing_offsets[i])!=hsw_result.sample[0].endpoint.v[HW_CONTROL+i])return false;
#endif
 return hsw_wake_held(r,io);
}
#if defined(SRVROS_AIR61_FLIP_ONCE) || defined(SRVROS_AIR62_FLIP)
#include "haswell_flip.inc"
#else
_Static_assert(HSW_WAKE_MAPS==11,"rehearsal mappings");
#endif
static bool rh_run(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 if(park_verified!=2 || rh_bound || rh_flushes || !rh_pin_ok() ||
    hsw_wake_pages[RH_PTE_MAP]!=HSW_SLOT0 || hsw_wake_pages[RH_PTE_MAP+1]!=HSW_SLOT0+4096 ||
    hsw_wake_pages[RH_FLUSH_MAP]!=0x101000 || !rh_guard(r,io))return false;
 for(unsigned i=0;i<RH_TOTAL;i++)if(rh_read(rh_slot_index(i))!=hsw_snapshot[RH_FIRST+rh_slot_index(i)])return false;
 for(unsigned pass=0;pass<2;pass++) {
#if defined(SRVROS_AIR61_FLIP_ONCE) || defined(SRVROS_AIR62_FLIP)
  if(pass && !flip_pair(r,io))return false;
#endif
  for(unsigned j=0;j<RH_TOTAL;j++) {
   if(!(j%128) && !rh_guard(r,io))return false;
   unsigned k=pass?RH_TOTAL-1-j:j,i=rh_slot_index(k);
   uint32_t old=hsw_snapshot[RH_FIRST+i];
   /* Haswell uncached present PTE, below 2 GiB. */
   uint32_t entry=rh_expected(k);
   if(old!=0x8da00001 || rh_read(i)!=(pass?entry:old))return false;
   uint32_t next=pass?old:entry;
   rh_store(i,next);
   if(pass)rh_restored++;else rh_bound++;
   if(rh_read(i)!=next)return false;
  }
  if(!rh_guard(r,io) || !rh_invalidate())return false;
  rh_flushes++;
  if(!rh_guard(r,io))return false;
  for(unsigned k=0;k<RH_TOTAL;k++) {
   unsigned i=rh_slot_index(k);
   if(rh_read(i)!=(pass?hsw_snapshot[RH_FIRST+i]:rh_expected(k)))return false;
  }
 }
 rh_done=rh_guard(r,io) && rh_pin_ok();
 return rh_done;
}
