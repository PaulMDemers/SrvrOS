/* Only the dedicated single-pattern kernel may drop forcewake mid-flip.
 * Keep the original transaction deadline and both outer poll budgets. */
#ifdef SRVROS_AIR61_MOTION
#error stationary probe cannot run with a client
#endif
bool air61_stationary_three;
struct stationary_sample {
 uint64_t us;
 uint32_t before,after;
 unsigned off,on;
};
static struct stationary_sample stationary_samples[3];
static unsigned stationary_count;
static bool stationary_identity(const struct hsw_wake_io *io) {
 if(!io->identity() || !vmm_kernel_mmio_page_matches(hsw_wake_root,GFX_VA,gpu_base+0x138000,39,false))return false;
 for(unsigned i=0;i<HSW_WAKE_MAPS;i++)if(!hsw_wake_mapping(i))return false;
 return true;
}
static bool stationary_cycle(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 if(stationary_count>=(air61_stationary_three?3u:1u) ||
    r->writes!=1+2*stationary_count || !stationary_identity(io) || !flip_check(r,io,1))return false;
 struct stationary_sample *sample=&stationary_samples[stationary_count];
 sample->before=graphics_read(0x108);
 struct hsw_wake_result transition={.last=r->last};
 io->request(false);
 r->writes++;
 if(!hsw_wake_wait(&transition,io,false))return false;
 sample->off=transition.polls[1];
 uint64_t start=transition.last;
 /* No engine, surface or PTE access in the gap. Bound stalled clocks too. */
 for(unsigned i=0;i<2500;i++) {
  if(!flip_pause())return false;
  uint64_t now=io->now();
  if(now<transition.last || !hsw_wake_in_budget(r,now,0) || now-start>210000)return false;
  transition.last=now;
  if(now-start>=200000)break;
 }
 if(transition.last-start<200000 || !stationary_identity(io) ||
    !hsw_wake_pair(&transition,io) || transition.req || transition.ack)return false;
 uint64_t end=io->now();
 if(end<transition.last || end-start>210000 || !hsw_wake_in_budget(r,end,0))return false;
 sample->us=end-start;
 transition.last=end;
 io->request(true);
 r->writes++;
 if(!hsw_wake_wait(&transition,io,true))return false;
 sample->on=transition.polls[0];
 r->last=transition.last;
 if(!stationary_identity(io) || !hsw_wake_held(r,io))return false;
 sample->after=graphics_read(0x108);
 if(!flip_check(r,io,1))return false;
 stationary_count++;
 return true;
}
