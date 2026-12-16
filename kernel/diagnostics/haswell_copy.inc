/* CPU-only. No graphics address is followed or published. All destinations
 * are fresh PMM allocations in the direct map, never inherited pixels. */
#include "../src/drivers/air61_tiles.h"
enum { HSW_WORDS_PER_RUN=HSW_SLOT_PAGES*1024, HSW_COPY_BYTES=HSW_SLOT_PAGES*4096 };

static bool hsw_copy_recheck(void) {
 uint64_t begin=hsw_now(NULL);
 for(unsigned start=0;start<=HSW_ENTRIES;start+=1024) {
  if(!(start%32768)) {
   struct hwb_endpoint e;
   if(!hsw_endpoint(NULL,&e))return false;
   for(unsigned i=0;i<HWB_WORDS;i++)
    if(e.v[i]!=hsw_result.sample[0].endpoint.v[i])return false;
  }
  if(start<HSW_ENTRIES && !hsw_table_page(1,start))return false;
  if(hsw_now(NULL)-begin>2000000)return false;
 }
 return !hsw_window_live && !hsw_window_poison;
}

static bool hsw_check_pixels(const volatile uint32_t *dest,const uint32_t *src) {
 for(unsigned y=0;y<AIR_HEIGHT;y++) {
  for(unsigned x=0;x<AIR_STRIDE;x++) {
   unsigned off=(y&~7u)*AIR_STRIDE+(x&~127u)*8+(y&7)*128+(x&127);
   if(dest[off]!=(x<AIR_WIDTH?src[y*AIR_WIDTH+x]:0))return false;
  }
 }
 return true;
}

static bool hsw_copy_pixels(uint32_t *p[3],uint64_t *full_us) {
 struct air61_tiles tiles={0};
 uint32_t *src=p[2];
 for(unsigned k=0;k<3;k++)
  for(unsigned i=0;i<HSW_WORDS_PER_RUN;i++)p[k][i]=0xfeedcafeu+k;
 for(unsigned i=0;i<AIR_PIXELS;i++)src[i]=i+1;
 if(!air61_damage(&tiles,0,0,AIR_WIDTH,AIR_HEIGHT))return false;
 uint64_t begin=hsw_now(NULL);
 for(unsigned k=0;k<2;k++)
  if(air61_pack(&tiles,k,p[k],AIR_PADDED,src,AIR_PIXELS)!=1056)return false;
 *full_us=hsw_now(NULL)-begin;
 if(!hsw_check_pixels(p[0],src) || !hsw_check_pixels(p[1],src))return false;
 src[7*AIR_WIDTH+127]^=0xff;
 src[8*AIR_WIDTH+128]^=0xff;
 if(!air61_damage(&tiles,127,7,2,2) ||
    air61_pack(&tiles,0,p[0],AIR_PADDED,src,AIR_PIXELS)!=4 || !hsw_check_pixels(p[0],src))return false;
 src[AIR_PIXELS-1]^=0xff;
 if(!air61_damage(&tiles,AIR_WIDTH-1,AIR_HEIGHT-1,1,1) ||
    air61_pack(&tiles,1,p[1],AIR_PADDED,src,AIR_PIXELS)!=5 ||
    air61_pack(&tiles,0,p[0],AIR_PADDED,src,AIR_PIXELS)!=1 ||
    !hsw_check_pixels(p[0],src) || !hsw_check_pixels(p[1],src))return false;
 for(unsigned k=0;k<3;k++)
  for(unsigned i=k==2?AIR_PIXELS:AIR_PADDED;i<HSW_WORDS_PER_RUN;i++)
   if(((volatile uint32_t *)p[k])[i]!=0xfeedcafeu+k)return false;
 return true;
}

#include "haswell_flush.inc"
#ifdef SRVROS_AIR61_REHEARSE
static uint64_t rh_pa;
#ifdef SRVROS_AIR61_MOTION
#include "haswell_motion.inc"
#endif
#endif
static bool hsw_copy_trial(const uint64_t candidate[2],bool flush) {
 uint64_t pa[3]={candidate[0],candidate[1],candidate[1]+0x800000},us=0;
 uint32_t *p[3];
 unsigned held=0;
 const char *stage="preflight";
 bool ok=false;
 /* v8 established exactly four runs. Keep every allocation strictly
  * below stolen memory and the external bootloader mapping. */
 const unsigned count=hsw_external_pages();
 if(count<2 || !pa[0] || pa[1]<pa[0]+HSW_COPY_BYTES || pa[2]+HSW_COPY_BYTES>0x80000000 ||
    (hsw_snapshot[HSW_EXTERNAL_FIRST]&0x7f0) || hsw_snapshot[HSW_EXTERNAL_FIRST]<0x80000000 ||
    !pmm_frames_have_tag(hsw_snapshot[HSW_EXTERNAL_FIRST]&0xfffff000u,count,PMM_FRAME_RESERVED))goto refuse;
 for(unsigned k=0;k<3;k++) {
  if(hsw_memory_kind(pa[k],HSW_SLOT_PAGES)!=LIMINE_MEMMAP_USABLE ||
     !pmm_frames_have_tag(pa[k],HSW_SLOT_PAGES,PMM_FRAME_FREE))goto refuse;
 }
 stage="allocation";
 for(unsigned k=0;k<3;k++) {
  uint64_t got=pmm_alloc_frames_above_tagged(HSW_SLOT_PAGES,pa[k],PMM_FRAME_DMA);
  if(got)held++;
  if(got!=pa[k] || !pmm_frames_have_tag(got,HSW_SLOT_PAGES,PMM_FRAME_DMA))goto refuse;
  p[k]=pmm_phys_to_virt(got);
  if(!p[k])goto refuse;
 }
 stage="before";
 if(!hsw_copy_recheck())goto refuse;
 stage="pixels";
 if(!hsw_copy_pixels(p,&us))goto refuse;
 stage="flush";
 if(flush && !hsw_flush_trial(pa,p))goto refuse;
 stage="after";
 if(!hsw_copy_recheck())goto refuse;
 for(unsigned k=0;k<3;k++)
  if(!pmm_frames_have_tag(pa[k],HSW_SLOT_PAGES,PMM_FRAME_DMA))goto refuse;
#ifdef SRVROS_AIR61_REHEARSE
 if(!flush || rh_pa || !hsw_writeback(pa,p))goto refuse;
#ifdef SRVROS_AIR61_MOTION
 if(!motion_prepare(pa,p))goto refuse;
#else
#ifdef SRVROS_AIR61_FLIP_ONCE
 struct air61_tiles tiles={0};
 for(unsigned y=0;y<AIR_HEIGHT;y++)for(unsigned x=0;x<AIR_WIDTH;x++)
  p[2][y*AIR_WIDTH+x]=(x<20 || y<20 || x>=AIR_WIDTH-20 || y>=AIR_HEIGHT-20)?0xffffff:
                       (x>=555 && x<811 && y>=256 && y<512)?0xff8018:0x008888;
 if(!air61_damage(&tiles,0,0,AIR_WIDTH,AIR_HEIGHT) ||
    air61_pack(&tiles,0,p[0],AIR_PADDED,p[2],AIR_PIXELS)!=1056 ||
    !hsw_check_pixels(p[0],p[2]))goto refuse;
#endif
 hsw_flush_surface(p[0]);
#endif
 rh_pa=pa[0];
#endif
 for(unsigned k=0;k<3;k++) {
#ifdef SRVROS_AIR61_MOTION
  continue;
#elif defined(SRVROS_AIR61_REHEARSE)
  if(!k)continue; /* The first allocation stays pinned through reset. */
#endif
  pmm_free_frame_range(pa[k],HSW_SLOT_PAGES);
  held--;
 }
 ok=true;
 console_printf("hsw-copy: v=1 a=%u b=%u src=%u full_us=%u tiles=1056,1056,4,5,1 guards=3 matched=2 released=%u gpu_writes=0 ownership=0\n",
                pa[0],pa[1],pa[2],us,(uint64_t)(3-held));
refuse:
 if(!ok)console_printf("hsw-copy: REFUSED stage=%s held=%u gpu_writes=0 ownership=0\n",stage,(uint64_t)held);
 return ok;
}
