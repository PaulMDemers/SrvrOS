/* Dedicated Air6,1 profiles. Only the flip build has a writable plane page. */
#include <srvros/intel_boot_claim.h>
#include "haswell_wake_core.h"
#define HSW_WAKE_VA 0xffffc001f3260000ull
static const unsigned hsw_wake_pages[]={0xa000,0x130000,0x2000,0x12000,0x1a000,0x22000,0x4000
#ifdef SRVROS_AIR61_PARK_ONCE
 ,0x120000
#ifdef SRVROS_AIR61_REHEARSE
 ,HSW_SLOT0,HSW_SLOT0+4096,0x101000
#ifdef SRVROS_AIR61_FLIP_ONCE
 ,0x70000,0x200000,0x201000
#ifdef SRVROS_AIR61_MOTION
 ,HSW_SLOT1,HSW_SLOT1+4096
#endif
#endif
#endif
#endif
};
static bool hsw_writable(unsigned i) {
#ifdef SRVROS_AIR61_PARK_ONCE
 if(i==5)return true;
#ifdef SRVROS_AIR61_REHEARSE
 if(i>=8 && i<=10)return true;
#ifdef SRVROS_AIR61_FLIP_ONCE
 if(i==11)return true;
#ifdef SRVROS_AIR61_MOTION
 if(i==14 || i==15)return true;
#endif
#endif
#endif
#endif
 return i==0;
}
enum { HSW_WAKE_MAPS=sizeof hsw_wake_pages/sizeof hsw_wake_pages[0] };
static uint64_t hsw_wake_root;
static bool hsw_wake_used;

static bool hsw_wake_mapping(unsigned i) {
 return vmm_kernel_mmio_page_matches(hsw_wake_root,HSW_WAKE_VA+4096ull*i,
          gpu_base+hsw_wake_pages[i],39,hsw_writable(i));
}
static bool hsw_wake_identity(void) {
 return hsw_wake_root==vmm_current_address_space() && gpu_base==0xb0000000 &&
        pci_read_config32(gpu,0)==0x0a268086 && pci_read_config32(gpu,0x10)==0xb0000004 &&
        !pci_read_config32(gpu,0x14) && graphics_access_valid() && hsw_wake_mapping(0);
}
#ifdef SRVROS_PLATFORM_HOST_TEST
static uint32_t hsw_wake_read(unsigned off);
static void hsw_request_bit(bool on);
static bool hsw_wake_cache(struct x86_cache_snapshot *s);
#else
static uint32_t hsw_wake_read(unsigned off) {
 if(off==HSW_THREAD)return graphics_read(0x5c);
 bool allowed=off==HSW_REQ || off==HSW_ACK;
#ifdef SRVROS_AIR61_PARK_ONCE
 if(off==0x120000 || off==0x120008)allowed=true;
#endif
 for(unsigned i=0;i<HSW_EXTRA;i++)if(off==hsw_extra[i])allowed=true;
 for(unsigned i=0;i<4;i++)
  if(off-hsw_engines[i]>=0x30 && off-hsw_engines[i]<=0x3c && !(off&3))allowed=true;
 if(allowed)for(unsigned i=0;i<HSW_WAKE_MAPS;i++)
  if((off&~4095u)==hsw_wake_pages[i])
   return *(volatile const uint32_t *)(HSW_WAKE_VA+4096ull*i+(off&4095));
 return UINT32_MAX;
}
static void hsw_request_bit(bool on) {
 *(volatile uint32_t *)(HSW_WAKE_VA+0x188)=on?0x00010001u:0x00010000u;
 /* Post the masked write to the same device before polling. */
 (void)hsw_wake_read(HSW_REQ);
}
static bool hsw_wake_cache(struct x86_cache_snapshot *s) {
 const struct x86_cache_io io={NULL,read_cpu,read_msr,hsw_now};
 unsigned m,p,e;
 if(!x86_cache_snapshot(s,&io) || s->cpu.signature!=0x40651 || s->cpu.physical_bits!=39)return false;
 for(unsigned i=0;i<=HSW_WAKE_MAPS;i++) {
  uint64_t pa=gpu_base+(i==HSW_WAKE_MAPS?0x138000:hsw_wake_pages[i]);
  if(!x86_cache_page(s,pa,2,&m,&p,&e) || e!=0)return false;
 }
 return true;
}
#endif
static bool hsw_wake_route(void) {
 static const uint32_t expected[26]={
  0,0,0,0xc0000018,0x30000,0x30000,0x30000,0x82200000,0x98004400,
  0,0,0,0,0,0,0,0,0x800000,0,0,0x80000011,0,0,0,0x80,0x80002900
 };
 if(!hsw_gt_guard(NULL) || !resource_mapped || !hsw_fw_idle ||
    pci_read_config32(gpu,0xfc)!=HSW_ASLS || pci_read_config32(gpu,0xe8)!=0x8000)return false;
 for(unsigned i=0;i<4;i++)if(well_read(0x400+4*i)!=resources[1].after[i])return false;
 for(unsigned i=0;i<DISPLAY_RESOURCE_COUNT;i++)
  if(resources[1].raw[i]!=expected[i] || resource_read(display_resource_offsets[i])!=expected[i])return false;
 for(unsigned i=0;i<4;i++)if(well_read(0x400+4*i)!=resources[1].after[i])return false;
 return hsw_config_valid();
}
#ifdef SRVROS_AIR61_PARK_ONCE
#include "haswell_park.inc"
#ifdef SRVROS_AIR61_REHEARSE
#ifdef SRVROS_AIR61_FLIP_ONCE
#ifdef SRVROS_AIR61_MOTION
#ifdef SRVROS_AIR61_DESKTOP
#define HSW_VERSION "7"
#else
#define HSW_VERSION "6"
#endif
#else
#define HSW_VERSION "5"
#endif
#else
#define HSW_VERSION "4"
#endif
#else
#define HSW_VERSION "3"
#endif
#else
#define HSW_VERSION "2"
#endif
static uint64_t hsw_clock(void) {return timer_monotonic_us();}
bool air61_wake_once(void) {
 struct hsw_wake_result r={0};
 struct x86_cache_snapshot cache,again;
 const struct hsw_wake_io io={hsw_wake_identity,hsw_wake_read,hsw_request_bit,hsw_clock};
 unsigned maps=0,retired=0;
 bool ok=false,restored=false,uncertain=false;
 const char *stage="entry";
 if(hsw_wake_used)return false;
 hsw_wake_used=true;
 hsw_wake_root=vmm_kernel_address_space();
 if(!hsw_wake_root || !display_profile_is_air61_board() || !timer_reference_ready() ||
    intel_boot_policy()!=INTEL_BOOT_BLOCKED || intel_boot_claimed_client() ||
    !hsw_wake_route() || gpu_base!=0xb0000000 || !hsw_safe_range(gpu_base,0x400000,false) ||
    !hsw_copy_recheck())goto report;
#if defined(SRVROS_AIR61_DESKTOP) && !defined(SRVROS_PLATFORM_HOST_TEST)
 if(air61_session)console_write("air61-session: checking GPU wake\n");
 else if(air61_drag_trial)console_write("hsw-power-progress: wait for the window before dragging\n");
 else
#endif
#ifdef SRVROS_AIR61_STATIONARY
 console_write(air61_stationary_three?
  "hsw-power-progress: three stationary wake cycles, no input required\n":
  "hsw-power-progress: stationary wake cycle, no input required\n");
#else
 console_write("hsw-power-progress: one temporary kernel wake request, no input required\n");
#endif
#ifdef SRVROS_AIR61_PARK_ONCE
 stage="command-pages";
 if(!hsw_park_pages())goto report;
 console_write("hsw-park-progress: checking idle blitter for one disable until reset\n");
#endif
#ifdef SRVROS_AIR61_REHEARSE
 stage="rehearsal";
 if(!rh_ready())goto report;
#ifdef SRVROS_AIR61_MOTION
#ifdef SRVROS_AIR61_DESKTOP
#ifndef SRVROS_PLATFORM_HOST_TEST
 if(air61_session)console_write("air61-session: Home until user exit\n");
 else if(air61_drag_trial)console_write("hsw-bind-progress: click the title bar, drag left and right, release\n");
 else
#endif
 console_write("hsw-bind-progress: watch the moving Type study window, no input needed\n");
#else
 console_write("hsw-bind-progress: watch the orange bar for horizontal breaks or stutter\n");
#endif
#elif defined(SRVROS_AIR61_FLIP_ONCE)
 console_write("hsw-bind-progress: watch for teal, white border and orange square, then return\n");
#else
 console_write("hsw-bind-progress: one off-screen mapping and restore, no flip\n");
#endif
#endif
 stage="cache";
 if(!hsw_wake_cache(&cache))goto report;
 stage="map";
 for(unsigned i=0;i<HSW_WAKE_MAPS;i++) {
  uint64_t va=HSW_WAKE_VA+4096ull*i,old;
  if(vmm_current_address_space()!=hsw_wake_root || vmm_virt_to_phys_in_space(hsw_wake_root,va,&old))goto cleanup;
  if(!vmm_map_page_in_space(hsw_wake_root,va,gpu_base+hsw_wake_pages[i],
     VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(hsw_writable(i)?VMM_PAGE_WRITABLE:0))) {
   uncertain=true;goto cleanup;
  }
  maps++;
 }
 stage="recheck";
 if(!hsw_wake_cache(&again) || !x86_cache_equal(&cache,&again) || !hsw_wake_route())goto cleanup;
#ifndef SRVROS_PLATFORM_HOST_TEST
 uint64_t flags;
 __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
 stage="mapping";
 bool valid=vmm_kernel_mmio_page_matches(hsw_wake_root,GFX_VA,gpu_base+0x138000,39,false);
#if defined(SRVROS_AIR61_DESKTOP) && !defined(SRVROS_PLATFORM_HOST_TEST)
 valid=valid && vmm_diagnostic_sole_kernel_root(hsw_wake_root) &&
       display_access_allowed() && display_present_handoff_idle() && air61_desktop_fb();
#endif
 for(unsigned i=0;i<HSW_WAKE_MAPS;i++)if(!hsw_wake_mapping(i))valid=false;
 if(valid && hsw_wake_route()) {
  stage="transaction";
  ok=hsw_wake_run(&r,&io);
#ifdef SRVROS_AIR61_PARK_ONCE
  if(park_attempts && !ok) {
   uncertain=true;
#ifndef SRVROS_PLATFORM_HOST_TEST
   console_write("GPU transition uncertain. Power cycle required. No retry.\n");
   for(;;)__asm__ volatile("cli; hlt");
#else
   goto report;
#endif
  }
#endif
 }
#ifndef SRVROS_PLATFORM_HOST_TEST
 __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
#endif
cleanup:
 while(retired<maps) {
  /* Remove the writable CPU mapping first. Never follow a changed entry. */
  uint64_t va=HSW_WAKE_VA+4096ull*retired,pa,old;
  if(vmm_current_address_space()!=hsw_wake_root ||
     !vmm_virt_to_phys_in_space(hsw_wake_root,va,&pa) || pa!=gpu_base+hsw_wake_pages[retired] ||
     !vmm_unmap_page_in_space(hsw_wake_root,va,&old) || old!=pa ||
     vmm_virt_to_phys_in_space(hsw_wake_root,va,&old)) {uncertain=true;break;}
  retired++;
 }
 if(r.released && !uncertain) {
  if(ok)stage="restore";
  struct intel_gt_endpoint gt;
  hsw_fw_repeat=true;
  restored=hsw_wake_route() && hsw_copy_recheck() && hsw_gt_endpoint(NULL,&gt) &&
           hsw_opregion(&gt) && hsw_wake_route();
 }
#ifdef SRVROS_AIR61_REHEARSE
 restored=restored && rh_pin_ok();
#ifdef SRVROS_AIR61_MOTION
 restored=restored && motion_guards();
#endif
#endif
 if(ok && restored && !uncertain)stage="observed";
report: ;
#ifdef SRVROS_AIR61_FLIP_ONCE
 uint64_t display_writes=flip_arms;
#ifdef SRVROS_AIR61_STATIONARY
 for(unsigned i=0;i<stationary_count;i++) {
  const struct stationary_sample *sample=&stationary_samples[i];
  if(air61_stationary_three)
   console_printf("hsw-stationary: n=%u gap_us=%u off_polls=%u on_polls=%u before=%u after=%u\n",
    (uint64_t)i,sample->us,(uint64_t)sample->off,(uint64_t)sample->on,
    (uint64_t)sample->before,(uint64_t)sample->after);
  else
   console_printf("hsw-stationary: gap_us=%u off_polls=%u on_polls=%u before=%u after=%u\n",
    sample->us,(uint64_t)sample->off,(uint64_t)sample->on,
    (uint64_t)sample->before,(uint64_t)sample->after);
 }
#endif
#ifdef SRVROS_AIR61_DESKTOP
#ifndef SRVROS_PLATFORM_HOST_TEST
 if(air61_laptop_services && desk_clean && restored && ok && !uncertain)
  console_printf("air61-rc6: samples=%u start=%u end=%u client_us=%u\n",
      (uint64_t)desk_rc6_count,(uint64_t)desk_rc6[0],(uint64_t)desk_rc6[1],r.client_us);
#endif
#ifdef SRVROS_AIR61_HOME_IDLE
 if(air61_adaptive_home)
  console_printf("hsw-home-adaptive: held_frames=%u last_drop_us=%u last_latch=%u\n",
   home_idle.held,home_idle.completed?home_idle.off_at-home_idle.begin:0,home_idle.latch);
 if(air61_adaptive_trial)
  console_printf("hsw-adaptive: begin_us=%u control_us=%u end_us=%u held_frames=%u\n",
   home_idle.begin,(uint64_t)HOME_CONTROL_US,(uint64_t)HOME_ADAPTIVE_END_US,(uint64_t)home_idle.held);
 console_printf("hsw-home-idle: gaps=%u total_us=%u longest_us=%u max_resume_us=%u off_polls=%u on_polls=%u pending=%u failed=%u\n",
  (uint64_t)home_idle.completed,home_idle.total,home_idle.longest,home_idle.max_resume,
  (uint64_t)home_idle.off_polls,(uint64_t)home_idle.on_polls,(uint64_t)home_idle.pending,(uint64_t)home_idle.failed);
#endif
#ifdef SRVROS_AIR61_HOME_IDLE
 if(air61_adaptive_home)phase_report();
#endif
 if(air61_session)console_printf("hsw-session: client_us=%u latches=%u late=%u checkpoints=%u\n",
    r.client_us,flip_latches,flip_late,desk_checkpoints);
 console_printf("air61-service: checkpoints=%u\n",(uint64_t)desk_checkpoints);
#endif
 /* Keep the exit snapshot bounded even after days of presentation. */
 uint64_t first_record=FLIP_SESSION && flip_arms>8?flip_arms-8:0;
 for(uint64_t n=first_record;n<flip_arms;n++)
  console_printf("hsw-flip: n=%u first=%u latch=%u last=%u before=%u after=%u\n",
   (uint64_t)n,(uint64_t)flip_first[n%FLIP_N],(uint64_t)flip_latch[n%FLIP_N],(uint64_t)flip_last[n%FLIP_N],
   (uint64_t)flip_counts[n%(FLIP_N+1)],(uint64_t)flip_counts[(n+1)%(FLIP_N+1)]);
#else
 unsigned display_writes=0;
#endif
#ifdef SRVROS_AIR61_REHEARSE
#ifdef SRVROS_AIR61_MOTION
#ifdef SRVROS_AIR61_DESKTOP
 console_printf("hsw-desktop: v=1 second=343932928 pa=%u frames=%u exited=%u clean=%u max_us=%u guards=%u\n",
  motion_pa[1],(uint64_t)motion_copies,(uint64_t)desk_exited,(uint64_t)desk_clean,motion_slowest,(uint64_t)restored);
#else
 console_printf("hsw-motion: v=1 second=343932928 pa=%u frames=%u tiles=%u max_us=%u guards=%u\n",
  motion_pa[1],(uint64_t)motion_copies,(uint64_t)motion_tiles,motion_slowest,(uint64_t)restored);
#endif
#endif
 console_printf("hsw-bind: v=1 base=335544320 pa=%u bound=%u restored=%u invalidations=%u checked=%u retained=%u display_writes=%u\n",
  rh_pa,(uint64_t)rh_bound,(uint64_t)rh_restored,(uint64_t)rh_flushes,(uint64_t)(rh_done && restored),(uint64_t)RH_RETAINED,(uint64_t)display_writes);
 unsigned ggtt_writes=rh_bound+rh_restored;
#else
 unsigned ggtt_writes=0;
#endif
#ifdef SRVROS_AIR61_PARK_ONCE
 if(!park_attempts)console_printf("hsw-refusal: gate=%s\n",park_gate);
 console_printf("hsw-park: attempts=%u verified=%u control=%u fifo=%u debug=%u\n",
  (uint64_t)park_attempts,(uint64_t)park_verified,(uint64_t)park_control,
  (uint64_t)park_fifo,(uint64_t)park_debug);
#ifndef SRVROS_PLATFORM_HOST_TEST
 if(park_attempts && (!ok || !restored || uncertain)) {
  console_write("BCS handback uncertain. Power cycle required. No retry.\n");
  for(;;)__asm__ volatile("cli; hlt");
 }
#endif
#endif
#ifdef SRVROS_AIR61_DESKTOP
 /* Client failure is reportable only after the handback gate above.
  * Never convert an uncertain hardware transition to an automatic reset. */
 if(ok && restored && !uncertain &&
    (!desk_clean || !desk_exited || !motion_copies || (!air61_session && motion_copies>motion_target()) ||
     (!air61_home && motion_copies!=motion_target()) || flip_latches!=motion_copies+1)) {
  stage="client-incomplete";
  ok=false;
 }
#endif
 if(r.polls[0])
  console_printf("hsw-acquire: first=%u,%u last=%u,%u thread=%u ready=%u\n",
   (uint64_t)r.first_req,(uint64_t)r.first_ack,(uint64_t)r.on_req,(uint64_t)r.on_ack,
   (uint64_t)r.on_thread,(uint64_t)r.acknowledged);
 for(unsigned p=0;p<r.samples;p++) {
  const uint32_t *w=r.words[p];
  for(unsigned i=0;i<4;i++)
   console_printf("hsw-engine: pass=%u base=%u tail=%u head=%u start=%u ctl=%u\n",
    (uint64_t)p,(uint64_t)hsw_engines[i],(uint64_t)w[4*i],(uint64_t)w[4*i+1],
    (uint64_t)w[4*i+2],(uint64_t)w[4*i+3]);
  console_printf("hsw-bcs: pass=%u mode=%u active=%u instpm=%u state=%u batch=%u\n",
   (uint64_t)p,(uint64_t)w[17],(uint64_t)w[18],(uint64_t)w[19],(uint64_t)w[20],(uint64_t)w[21]);
  console_printf("hsw-arb: pass=%u raw=%u\n",(uint64_t)p,(uint64_t)w[16]);
 }
 console_printf("hsw-power: v=" HSW_VERSION " stage=%s maps=%u retired=%u uncertain=%u writes=%u acked=%u samples=%u stable=%u released=%u restored=%u req=%u ack=%u thread=%u polls=%u,%u us=%u display_writes=%u ggtt_writes=%u ownership=0\n",
  stage,(uint64_t)maps,(uint64_t)retired,(uint64_t)uncertain,(uint64_t)r.writes,
  (uint64_t)r.acknowledged,(uint64_t)r.samples,(uint64_t)r.stable,(uint64_t)r.released,
  (uint64_t)restored,(uint64_t)r.req,(uint64_t)r.ack,(uint64_t)r.thread,
  (uint64_t)r.polls[0],(uint64_t)r.polls[1],r.last-r.start,(uint64_t)display_writes,(uint64_t)ggtt_writes);
 return ok && restored && !uncertain;
}
