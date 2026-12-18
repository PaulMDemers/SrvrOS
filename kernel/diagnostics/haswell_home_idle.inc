/* Air6,1 Home and bounded trial profiles. Only the broker's serialized,
 * kernel-root frame and end callbacks can change this state. No timer,
 * service task or interrupt handler issues a wake request. */
enum { HOME_MAX_GAPS=256, HOME_START_WINDOW_US=120000000 };
#include <srvros/mouse.h>
enum { HOME_CONTROL_US=210000000, HOME_ADAPTIVE_END_US=540000000 };
bool air61_adaptive_trial,air61_adaptive_home;
static struct { uint64_t start,end; } home_gaps[HOME_MAX_GAPS];
static struct {
 uint64_t begin,off_at,latch,total,longest,max_resume;
 uint64_t completed,off_polls,on_polls,held;
 bool pending,failed;
} home_idle;

/* Called after the desktop client has returned. Reconstruct overlap
 * without polling hardware or reading broker state from the logger. */
uint64_t air61_released_at(uint64_t us) {
 if(!air61_adaptive_trial)return 0;
 uint64_t total=0;
 for(unsigned i=0;i<home_idle.completed && home_gaps[i].start<us;i++) {
  uint64_t end=home_gaps[i].end;
  total+=(end<us?end:us)-home_gaps[i].start;
 }
 return total;
}

static bool home_uncertain(void) {
 home_idle.failed=true;
#ifndef SRVROS_PLATFORM_HOST_TEST
 /* Do not return to the client or retire any mappings on uncertainty. */
 console_write("Home GPU wake uncertain. Power cycle required. No retry.\n");
 for(;;)__asm__ volatile("cli; hlt");
#endif
 return false;
}
static bool home_identity(void) {
 if(!desk_wake || !desk_wake->interactive || !air61_session ||
    !display_access_pinned(&desk_token) || !motion_pinned() ||
    !desk_io->identity() || !vmm_kernel_mmio_page_matches(hsw_wake_root,GFX_VA,gpu_base+0x138000,39,false))
  return false;
 for(unsigned i=0;i<HSW_WAKE_MAPS;i++)if(!hsw_wake_mapping(i))return false;
 return true;
}
static bool home_drop(void) {
 struct hsw_wake_result *r=desk_wake;
 if(home_idle.failed || home_idle.pending)return home_uncertain();
 if(!desk_service || flip_latches<2)return true;
 if(!air61_adaptive_home && home_idle.completed>=HOME_MAX_GAPS)return true;
 uint64_t now=desk_io->now();
 if(now<r->last || now<home_idle.begin)return home_uncertain();
 /* Only the two historical trials have start windows and gap limits. */
 uint64_t elapsed=now-home_idle.begin;
 if(air61_adaptive_trial || air61_adaptive_home) {
  if(air61_adaptive_trial && (elapsed<HOME_CONTROL_US || elapsed>=HOME_ADAPTIVE_END_US))return true;
  /* Hold through drags, including a stationary press. A subsequent
   * unheld frame re-arms idle without a timer or extra frame. */
  if(mouse_primary_held()) {
   home_idle.held++;
   return true;
  }
 } else if(elapsed>=HOME_START_WINDOW_US)return true;
 if(!home_identity() || r->writes!=1+2*home_idle.completed ||
    !flip_check(r,desk_io,flip_latches))return home_uncertain();
 struct hsw_wake_result step={.last=r->last};
 desk_io->request(false);
 r->writes++;
 if(!hsw_wake_wait(&step,desk_io,false))return home_uncertain();
 home_idle.off_polls+=step.polls[1];
 home_idle.off_at=r->last=step.last;
 home_idle.latch=flip_latches;
 home_idle.pending=true;
 return true;
}
static bool home_resume(void) {
 if(home_idle.failed)return false;
 if(!home_idle.pending)return true;
 struct hsw_wake_result *r=desk_wake;
 uint64_t begin=desk_io->now();
 if(begin<home_idle.off_at || !home_identity() || flip_arms!=home_idle.latch ||
    flip_latches!=home_idle.latch || r->writes!=2+2*home_idle.completed)
  return home_uncertain();
 struct hsw_wake_result step={.last=begin};
 if(!hsw_wake_pair(&step,desk_io) || step.req || step.ack)return home_uncertain();
 desk_io->request(true);
 r->writes++;
 if(!hsw_wake_wait(&step,desk_io,true))return home_uncertain();
 r->last=step.last;
 if(!home_identity() || !flip_check(r,desk_io,home_idle.latch))return home_uncertain();
 uint64_t gap=begin-home_idle.off_at,resume=r->last-begin;
 home_idle.total+=gap;
 if(gap>home_idle.longest)home_idle.longest=gap;
 if(resume>home_idle.max_resume)home_idle.max_resume=resume;
 home_idle.on_polls+=step.polls[0];
 /* History is only needed for the bounded battery comparison. */
 if(air61_adaptive_trial) {
  home_gaps[home_idle.completed].start=home_idle.off_at;
  home_gaps[home_idle.completed].end=begin;
 }
 home_idle.completed++;
 home_idle.pending=false;
 return true;
}
