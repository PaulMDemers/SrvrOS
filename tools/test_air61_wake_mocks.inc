#ifdef SRVROS_AIR61_STATIONARY
static unsigned cycle_fault;
#define EXPECTED_WAKE_STORES (air61_stationary_three?8u:4u)
static unsigned fault_store=2;
#elif defined(SRVROS_AIR61_HOME_IDLE)
static unsigned idle_case;
#define EXPECTED_WAKE_STORES (air61_adaptive_home?4006u:2u+2*HOME_MAX_GAPS)
#else
enum { EXPECTED_WAKE_STORES=2 };
#endif
static unsigned wake_mapped,wake_fault,wake_stores;
bool display_profile_is_air61_board(void) {return true;}
bool timer_reference_ready(void) {return true;}
unsigned intel_boot_policy(void) {return INTEL_BOOT_BLOCKED;}
unsigned intel_boot_claimed_client(void) {return 0;}
void console_write(const char *s) {fputs(s,stdout);}
static bool hsw_wake_cache(struct x86_cache_snapshot *s) {
 *s=(struct x86_cache_snapshot){0};
#ifdef SRVROS_AIR61_PARK_ONCE
 return true;
#else
 return wake_fault!=2;
#endif
}
bool x86_cache_equal(const struct x86_cache_snapshot *a,const struct x86_cache_snapshot *b) {
 return !memcmp(a,b,sizeof(*a));
}
static unsigned wake_index(uint64_t va) {
 assert(va>=HSW_WAKE_VA && va<HSW_WAKE_VA+HSW_WAKE_MAPS*4096 && !(va&4095));
 return (va-HSW_WAKE_VA)/4096;
}
static bool wake_translate(uint64_t va,uint64_t *pa) {
 unsigned i=wake_index(va);
 *pa=gpu_base+hsw_wake_pages[i];
 return wake_mapped&(1u<<i);
}
static bool wake_map(uint64_t va,uint64_t pa,uint64_t flags) {
 unsigned i=wake_index(va);
 assert(!(wake_mapped&(1u<<i)) && pa==gpu_base+hsw_wake_pages[i]);
 assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(hsw_writable(i)?VMM_PAGE_WRITABLE:0)));
#ifndef SRVROS_AIR61_PARK_ONCE
 if(wake_fault==3 && i==2)return false;
#endif
 wake_mapped|=1u<<i;
 return true;
}
static bool wake_unmap(uint64_t va,uint64_t *pa) {
 assert(wake_translate(va,pa));
 if(wake_fault==5)return false;
 wake_mapped&=~(1u<<wake_index(va));
 return true;
}
bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool writable) {
 assert(root==0x1000 && bits==39);
 if(va==GFX_VA)return !writable && pa==gpu_base+0x138000;
 uint64_t actual;
 return wake_translate(va,&actual) && actual==pa && writable==hsw_writable(wake_index(va)) && wake_fault!=4;
}
static void hsw_request_bit(bool on) {
 assert(wake_mapped==(1u<<HSW_WAKE_MAPS)-1 && wake_stores<EXPECTED_WAKE_STORES && (wake_stores&1)==(on?0u:1u));
 wake_stores++;
}
#ifdef SRVROS_AIR61_PARK_ONCE
static unsigned mock_disables,mode_reads,active_reads;
static void hsw_disable_bcs(void) {
 assert((wake_stores&1) && wake_mapped==(1u<<HSW_WAKE_MAPS)-1 && !mock_disables && park_attempts==1);
 mock_disables++;
}
#endif
static uint32_t hsw_wake_read(unsigned off) {
 assert(wake_mapped==(1u<<HSW_WAKE_MAPS)-1);
#ifdef SRVROS_AIR61_PARK_ONCE
#ifdef SRVROS_AIR61_STATIONARY
 if(wake_stores && !(wake_stores&1))assert(off==HSW_REQ || off==HSW_ACK);
 if(wake_stores==fault_store) {
  if(cycle_fault==1 && off==HSW_ACK)return 1;
  if(cycle_fault==2 && stationary_samples[stationary_count].off)return 2;
 }
 if(wake_stores==fault_store+1 && cycle_fault==3 && off==HSW_ACK)return 0;
 if(wake_stores==fault_store+1 && cycle_fault==4 && off==HSW_THREAD)return 7;
#endif
#ifdef SRVROS_AIR61_HOME_IDLE
 if(wake_stores && !(wake_stores&1))assert(off==HSW_REQ || off==HSW_ACK);
 if(wake_stores==2 && off==HSW_ACK && idle_case==1)return 1;
 if(wake_stores==2 && home_idle.pending && idle_case==2)return 2;
 if(wake_stores==3 && off==HSW_ACK && idle_case==3)return 0;
 if(wake_stores==3 && off==HSW_THREAD && idle_case==4)return 7;
#endif
 if(off==HSW_ACK && wake_fault==9 && mock_disables)return 0;
 if(off==0x120000)return wake_fault==7;
 if(off==0x120008)return wake_fault==6?20:32;
 if(off==0x2209c)return wake_fault==3 || (wake_fault==8 && ++mode_reads==3)?0:0x200;
 if(off==0x22074 && wake_fault==10 && ++active_reads==4)return 0x658;
 if(off==0x22074 || off==0x22034)return 0x868;
 if(off==0x22030)return wake_fault==2?0:0x868;
 if(off==0x22038)return 0x1ef0000;
 if(off==0x2203c)return mock_disables && wake_fault!=5?0xf000:0xf001;
#endif
 if(off==HSW_REQ || off==HSW_ACK)return (wake_stores&1);
 assert((wake_stores&1));
#ifdef SRVROS_AIR61_PARK_ONCE
 return 0;
#else
 return wake_fault==6 && off==0x203c;
#endif
}
#ifdef SRVROS_AIR61_REHEARSE
static uint32_t rh_mock[RH_SLOTS*RH_STEP];
static unsigned rh_fault,rh_calls;
static uint32_t rh_read(unsigned i) {
#ifdef SRVROS_AIR61_FLIP_ONCE
 if(i%RH_STEP>=RH_PAGES) {assert(i%RH_STEP<HSW_SLOT_PAGES);return hsw_snapshot[RH_FIRST+i];}
#endif
 assert(i<RH_STEP*RH_SLOTS && i%RH_STEP<RH_PAGES && (wake_stores&1) && wake_mapped==(1u<<HSW_WAKE_MAPS)-1 && mock_disables==1);
 if((rh_fault==1 && !rh_calls && i==5) ||
    (rh_fault==2 && rh_calls==1025) || (rh_fault==4 && rh_calls==RH_PAGES+1) ||
    (rh_fault==6 && rh_flushes==1 && i==10))return UINT32_MAX;
 return rh_mock[i];
}
static void rh_store(unsigned i,uint32_t word) {
 assert(i<RH_STEP*RH_SLOTS && i%RH_STEP<RH_PAGES && (wake_stores&1) && wake_mapped==(1u<<HSW_WAKE_MAPS)-1 && mock_disables==1);
 assert(rh_pin_ok() && park_verified==2);
 unsigned k=rh_calls<RH_TOTAL?rh_calls:2*RH_TOTAL-1-rh_calls;
 assert(i==k/1056*2048+k%1056);
 if(rh_calls<RH_TOTAL)assert(word==0x10000001+4096*i && !rh_flushes);
 else assert(word==0x8da00001 && rh_flushes==1);
 rh_calls++;
 rh_mock[i]=word;
}
static bool rh_invalidate(void) {
 assert(rh_calls==RH_TOTAL*(rh_flushes+1) && rh_flushes<2);
 for(unsigned k=0;k<RH_TOTAL;k++) {
  unsigned i=k/1056*2048+k%1056;
  assert(rh_mock[i]==(rh_flushes?0x8da00001:0x10000001+4096*i));
 }
 return rh_fault!=(rh_flushes?5u:3u);
}
#endif
#ifdef SRVROS_AIR61_FLIP_ONCE
static unsigned flip_fault,sim_frame=100,sim_count=7,sim_surf,sim_live,sim_ticks;
static uint32_t flip_read(unsigned off) {
 if(off==FLIP_SURF)return flip_fault==6 && flip_arms?1:sim_surf;
 if(off==FLIP_LIVE)return sim_live;
 if(off==FLIP_COUNT)return sim_count;
 if(off==FLIP_FRAME)return sim_frame;
 for(unsigned i=0;i<9;i++)if(backing_offsets[i]==off)
  return hsw_result.sample[0].endpoint.v[HW_CONTROL+i];
 assert(0);return 0;
}
static void flip_store(uint32_t to) {
 assert(rh_bound==RH_TOTAL && !rh_restored && rh_flushes==1 && (wake_stores&1));
 assert(flip_arms==flip_latches+1 && (FLIP_SESSION || flip_arms<=FLIP_N) && sim_surf==sim_live);
#ifdef SRVROS_AIR61_MOTION
 unsigned last=FLIP_N;
#ifdef SRVROS_AIR61_DESKTOP
 last=air61_session?2004:air61_home?128:motion_target()+1;
 if(flip_fault==10)last=4;
#ifdef SRVROS_AIR61_HOME_IDLE
 if(idle_case==7)last=3;
#endif
#endif
 assert(to==(flip_arms==last?0:FLIP_PRIVATE+((flip_arms-1)&1)*0x800000));
 assert(to!=sim_live);
 if(to) {
#ifdef SRVROS_AIR61_DESKTOP
  assert(motion_cpu[(flip_arms-1)&1][0]==flip_arms);
#else
  unsigned x=motion_x(flip_arms-1);
  uint32_t *pixels=motion_cpu[(flip_arms-1)&1];
  for(unsigned y=0;y<768;y+=71)for(unsigned j=0;j<1366;j++) {
   unsigned pos=(y/8*11+j/128)*1024+(y%8)*128+j%128;
   unsigned expected=j<x || j>=x+84?0x00383e:j<x+8 || j>=x+76?0xffffff:0xff8018;
   assert(pixels[pos]==expected);
  }
#endif
 }
#else
 assert(to==(flip_arms==1?FLIP_PRIVATE:0));
#endif
 sim_surf=to;
#ifdef SRVROS_AIR61_MOTION
 if(flip_fault==8 && flip_arms==4)rh_mock[RH_STEP+1040]^=4096;
#endif
}
static bool flip_pause(void) {
#ifdef SRVROS_AIR61_STATIONARY
 if(wake_stores==fault_store) {
  if(cycle_fault==5)return true;
  if(cycle_fault==6)test_ticks-=500;
  if(cycle_fault==7)rh_mock[10]=0;
  if(cycle_fault==8)sim_live=0;
  if(cycle_fault==9)test_ticks+=220000;
 }
#endif
 if(flip_fault==5)return false;
 test_ticks+=100;
 if(++sim_ticks%164==0) {
  sim_frame++;
  if(sim_surf!=sim_live && flip_fault!=2 && !(flip_fault==4 && flip_arms==2)) {
   sim_live=sim_surf;
   sim_count+=flip_fault==3?2:1;
  }
  if(flip_fault==7 && sim_frame==105)sim_live=0;
 }
 return true;
}
static uint32_t flip_original(unsigned i) {
 assert(i<HSW_SLOT_PAGES);
 if(i==HSW_SLOT_PAGES-1 && flip_fault==9)return 0;
 if(i==1000 && flip_fault==1)return 0;
#ifndef SRVROS_AIR61_MOTION
 if(i==1000 && flip_fault==8 && flip_arms)return 0;
#endif
 return hsw_snapshot[i];
}
#endif
