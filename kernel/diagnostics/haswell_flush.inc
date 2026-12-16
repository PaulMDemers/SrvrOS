/* Runtime check of the current direct map only. No ownership inference. */
#include <srvros/x86_cache.h>
#ifndef SRVROS_PLATFORM_HOST_TEST
#include "../src/drivers/intel_cache_cpu.inc"
static bool hsw_writeback(const uint64_t pa[3],uint32_t *p[3]) {
 const struct x86_cache_io io={NULL,read_cpu,read_msr,hsw_now};
 struct x86_cache_snapshot cache,after;
 uint32_t a,b,c,d;
 cpuid(1,&a,&b,&c,&d);
 if(a!=0x40651 || !(d&(1u<<19)) || ((b>>8)&255)!=8 ||
    !x86_cache_snapshot(&cache,&io) || cache.cpu.physical_bits!=39)return false;
 for(unsigned i=0;i<3;i++) {
  struct vmm_alias_observation alias;
  unsigned m,pat,e,checks;
  uint64_t flags;
  __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
  bool valid=vmm_kernel_dma_alias(vmm_kernel_address_space(),(uintptr_t)p[i],pa[i],HSW_SLOT_PAGES,39,&alias);
  __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
  if(!valid || !x86_cache_range(&cache,pa[i],HSW_SLOT_PAGES,alias.pat_index,&m,&pat,&e,&checks) ||
     m!=6 || pat!=6 || e!=6)return false;
 }
 return x86_cache_snapshot(&after,&io) && x86_cache_equal(&cache,&after);
}
static void hsw_flush_surface(uint32_t *p) {
 for(unsigned i=0;i<AIR_PADDED;i+=16)__asm__ volatile("clflush (%0)"::"r"(p+i):"memory");
 __asm__ volatile("mfence":::"memory");
}
#else
extern bool hsw_writeback(const uint64_t pa[3],uint32_t *p[3]);
extern void hsw_flush_surface(uint32_t *p);
#endif

static bool hsw_frame(uint32_t *frame) {
 if(!graphics_access_valid() || !resource_mapped)return false;
 for(unsigned i=0;i<4;i++)if(well_read(0x400+4*i)!=resources[1].after[i])return false;
 *frame=resource_read(0x70040);
 return true;
}

static bool hsw_flush_failed(const char *why,unsigned index) {
 console_printf("hsw-flush: REFUSED reason=%s sample=%u gpu_writes=0 ownership=0\n",why,(uint64_t)index);
 return false;
}
static bool hsw_flush_trial(const uint64_t pa[3],uint32_t *p[3]) {
 struct air61_tiles tiles={0};
 uint64_t elapsed[12],begin=hsw_now(NULL),window=0;
 uint32_t first,prev,frame,missed=0;
 if(!hsw_writeback(pa,p))return hsw_flush_failed("cache-before",0);
 if(!hsw_frame(&first))return hsw_flush_failed("frame",0);
 prev=first;
 for(unsigned i=0;i<12;i++) {
  unsigned back=i&1;
  /* One bounded wait per sample. Never acknowledge or arm anything. */
  unsigned polls=0;
  uint64_t wait=hsw_now(NULL);
  do {
   if(++polls>100000 || hsw_now(NULL)-wait>50000)return hsw_flush_failed("timeout",i);
   if(!hsw_frame(&frame))return hsw_flush_failed("frame",i);
  } while(frame==prev);
  prev=frame;
  uint64_t start=hsw_now(NULL);
  if(!i) {window=start;first=frame;}
  if(i==11)window=start-window;
  p[2][i]^=0xffffff;
  if(!air61_damage(&tiles,0,0,AIR_WIDTH,AIR_HEIGHT) ||
     air61_pack(&tiles,back,p[back],AIR_PADDED,p[2],AIR_PIXELS)!=1056)return hsw_flush_failed("pack",i);
  hsw_flush_surface(p[back]);
  elapsed[i]=hsw_now(NULL)-start;
  if(!elapsed[i] || !hsw_frame(&frame))return hsw_flush_failed("sample",i);
  missed+=frame!=prev;
  if(!hsw_check_pixels(p[back],p[2]) || hsw_now(NULL)-begin>1000000)return hsw_flush_failed("verify",i);
  for(unsigned j=AIR_PADDED;j<HSW_WORDS_PER_RUN;j++)
   if(((volatile uint32_t *)p[back])[j]!=0xfeedcafeu+back)return hsw_flush_failed("guard",i);
 }
 if(!hsw_writeback(pa,p))return hsw_flush_failed("cache-after",12);
 if(!window || (uint32_t)(prev-first)<11 || (uint32_t)(prev-first)>120)return hsw_flush_failed("delta",12);
 for(unsigned i=0;i<12;i++)
  console_printf("hsw-timing: i=%u us=%u\n",(uint64_t)i,elapsed[i]);
 console_printf("hsw-flush: v=1 wb=3 samples=12 lines=67584 delta=%u crossed=%u window_us=%u gpu_writes=0 ownership=0\n",
  (uint64_t)(uint32_t)(prev-first),(uint64_t)missed,window);
 return true;
}
