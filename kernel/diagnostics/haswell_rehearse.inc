/* Single Air6,1 boot, cooperative handoff. Plane stores only in the separate flip build. The original
 * table is the journal. Never retry or unpin after possible publication. */
enum { RH_FIRST=0x14000000/4096, RH_PAGES=1056, RH_PTE_MAP=8, RH_FLUSH_MAP=10 };
_Static_assert(HSW_SLOT0==0x200000+RH_FIRST*4 && RH_PAGES*4<=8192 &&
               RH_PAGES*1024==AIR_PADDED,"Air slot geometry");
static unsigned rh_bound,rh_restored,rh_flushes;
static bool rh_done;
#ifdef SRVROS_PLATFORM_HOST_TEST
static uint32_t rh_read(unsigned i);
static void rh_store(unsigned i,uint32_t word);
static bool rh_invalidate(void);
#else
static uint32_t rh_read(unsigned i) {
 return ((volatile const uint32_t *)(HSW_WAKE_VA+4096ull*RH_PTE_MAP))[i];
}
static void rh_store(unsigned i,uint32_t word) {
 ((volatile uint32_t *)(HSW_WAKE_VA+4096ull*RH_PTE_MAP))[i]=word;
}
static bool rh_invalidate(void) {
 volatile uint32_t *reg=(volatile uint32_t *)(HSW_WAKE_VA+4096ull*RH_FLUSH_MAP+8);
 *reg=1;
 return *reg!=UINT32_MAX; /* Posting read only, no retirement inference. */
}
#endif

static bool rh_pin_ok(void) {
 return rh_pa>=0x10000000 && rh_pa<=0x80000000-HSW_COPY_BYTES && !(rh_pa&0x7fffff) &&
        pmm_frames_have_tag(rh_pa,HSW_SLOT_PAGES,PMM_FRAME_DMA);
}
static bool rh_ready(void) {
 if(!rh_pin_ok() || !hsw_park_pages())return false;
 for(unsigned i=0;i<HSW_SLOT_PAGES;i++)
  if(hsw_snapshot[RH_FIRST+i]!=0x8da00001 || hsw_slots[0][i]!=0x8da00001)return false;
 for(unsigned i=0;i<HSW_ENTRIES;i++) {
  uint32_t word=hsw_snapshot[i];
  uint64_t pa=(word&0xfffff000u)|((uint64_t)(word&0x7f0)<<28);
  if((word&1) && pa>=rh_pa && pa<rh_pa+HSW_COPY_BYTES)return false;
 }
 return true;
}
static bool rh_guard(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 if(!hsw_park_check(r,io,true))return false;
#ifdef SRVROS_PLATFORM_HOST_TEST
 extern void platform_test_hsw_endpoint_start(void);
 platform_test_hsw_endpoint_start();
#endif
 for(unsigned i=0;i<9;i++)
  if(resource_read(backing_offsets[i])!=hsw_result.sample[0].endpoint.v[HW_CONTROL+i])return false;
 return hsw_wake_held(r,io);
}
#ifdef SRVROS_AIR61_FLIP_ONCE
#include "haswell_flip.inc"
#else
_Static_assert(HSW_WAKE_MAPS==11,"rehearsal mappings");
#endif
static bool rh_run(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 if(park_verified!=2 || rh_bound || rh_flushes || !rh_pin_ok() ||
    hsw_wake_pages[RH_PTE_MAP]!=HSW_SLOT0 || hsw_wake_pages[RH_PTE_MAP+1]!=HSW_SLOT0+4096 ||
    hsw_wake_pages[RH_FLUSH_MAP]!=0x101000 || !rh_guard(r,io))return false;
 for(unsigned i=0;i<RH_PAGES;i++)if(rh_read(i)!=hsw_snapshot[RH_FIRST+i])return false;
 for(unsigned pass=0;pass<2;pass++) {
#ifdef SRVROS_AIR61_FLIP_ONCE
  if(pass && !flip_pair(r,io))return false;
#endif
  for(unsigned j=0;j<RH_PAGES;j++) {
   if(!(j%128) && !rh_guard(r,io))return false;
   unsigned i=pass?RH_PAGES-1-j:j;
   uint32_t old=hsw_snapshot[RH_FIRST+i];
   /* Haswell uncached present PTE, below 2 GiB. */
   uint32_t entry=(uint32_t)rh_pa+4096*i+1;
   if(old!=0x8da00001 || rh_read(i)!=(pass?entry:old))return false;
   uint32_t next=pass?old:entry;
   rh_store(i,next);
   if(pass)rh_restored++;else rh_bound++;
   if(rh_read(i)!=next)return false;
  }
  if(!rh_guard(r,io) || !rh_invalidate())return false;
  rh_flushes++;
  if(!rh_guard(r,io))return false;
  for(unsigned i=0;i<RH_PAGES;i++)
   if(rh_read(i)!=(pass?hsw_snapshot[RH_FIRST+i]:(uint32_t)rh_pa+4096*i+1))return false;
 }
 rh_done=rh_guard(r,io) && rh_pin_ok();
 return rh_done;
}
