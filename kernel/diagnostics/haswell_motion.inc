/* One short CPU-rendered sequence. Both private images and the linear
 * staging allocation stay reserved until reset. Update only an inactive
 * image after checking the current live mapping. */
#if defined(SRVROS_AIR61_DESKTOP)
extern bool air61_sustained;
enum { MOTION_N=900 };
static unsigned motion_target(void) {return air61_sustained?MOTION_N:180;}
#else
enum { MOTION_N=180, BAR_WIDTH=84, BAR_STEP=21 };

#endif
static uint64_t motion_pa[3];
static uint32_t *motion_cpu[3];
static struct air61_tiles motion_dirty;
static unsigned motion_copies;
static uint64_t motion_slowest;
#ifndef SRVROS_AIR61_DESKTOP
static unsigned motion_tiles;
static unsigned motion_x(unsigned frame) {
 unsigned phase=frame%120;
 return 11+BAR_STEP*(phase<=60?phase:120-phase);
}
_Static_assert(11+60*BAR_STEP+BAR_WIDTH<=AIR_WIDTH,"bar stays on screen");

#endif
static bool motion_pinned(void) {
 for(unsigned k=0;k<3;k++)
  if(motion_pa[k]!=motion_pa[0]+0x800000ull*k ||
     !pmm_frames_have_tag(motion_pa[k],HSW_SLOT_PAGES,PMM_FRAME_DMA) ||
     pmm_phys_to_virt(motion_pa[k])!=motion_cpu[k])return false;
 return motion_pa[0]==rh_pa && motion_pa[2]<=0x80000000-HSW_COPY_BYTES;
}
static bool motion_prepare(const uint64_t pa[3],uint32_t *p[3]) {
 for(unsigned k=0;k<3;k++) {
  if(!p[k] || pa[k]!=pa[0]+0x800000ull*k)return false;
  motion_pa[k]=pa[k];
  motion_cpu[k]=p[k];
 }
 for(unsigned i=0;i<AIR_PIXELS;i++)p[2][i]=0x00383e;
 return air61_damage(&motion_dirty,0,0,AIR_WIDTH,AIR_HEIGHT);
}
#ifndef SRVROS_AIR61_DESKTOP
static bool motion_draw(unsigned n) {
 if(n!=motion_copies || n>=MOTION_N || !motion_pinned())return false;
 const unsigned x=motion_x(n),old=n?motion_x(n-1):x,back=n&1;
 uint64_t begin=timer_monotonic_us();
 for(unsigned y=0;y<AIR_HEIGHT;y++) {
  uint32_t *row=motion_cpu[2]+y*AIR_WIDTH;
  for(unsigned i=0;i<BAR_WIDTH;i++)row[old+i]=0x00383e;
  for(unsigned i=0;i<BAR_WIDTH;i++)row[x+i]=(i<8 || i>=BAR_WIDTH-8)?0xffffff:0xff8018;
 }
 if(!air61_damage(&motion_dirty,old,0,BAR_WIDTH,AIR_HEIGHT) ||
    !air61_damage(&motion_dirty,x,0,BAR_WIDTH,AIR_HEIGHT))return false;
 int tiles=air61_pack(&motion_dirty,back,motion_cpu[back],AIR_PADDED,motion_cpu[2],AIR_PIXELS);
 if(tiles<=0 || (n<2 && tiles!=1056))return false;
 hsw_flush_surface(motion_cpu[back]);
 uint64_t end=timer_monotonic_us();
 if(end<begin)return false;
 if(end-begin>motion_slowest)motion_slowest=end-begin;
 motion_copies++;
 motion_tiles+=tiles;
 return true;
}
#endif
static bool motion_guards(void) {
 if(!motion_pinned())return false;
 for(unsigned k=0;k<3;k++)
  for(unsigned i=k==2?AIR_PIXELS:AIR_PADDED;i<HSW_WORDS_PER_RUN;i++)
   if(((volatile uint32_t *)motion_cpu[k])[i]!=0xfeedcafeu+k)return false;
 return true;
}
