/* Air6,1 only, cooperative boot handoff. HSW register PRM pp. 30-33.
 * No restore store. A failed postcondition requires an operator reset. */
static unsigned park_verified;
static const char *park_gate="entry";
static uint32_t park_fifo,park_debug,park_control;
#ifdef SRVROS_PLATFORM_HOST_TEST
static void hsw_disable_bcs(void);
#else
static void hsw_disable_bcs(void) {
 *(volatile uint32_t *)(HSW_WAKE_VA+5*4096+0x3c)=0xf000u;
}
#endif

static bool hsw_park_expected(const uint32_t *w) {
 /* The boot firmware can leave different amounts of consumed work.
  * Bind the full raw offsets to this boot. Reject wrap bits and flags. */
 uint32_t pos=w[12];
 if(!pos || pos>=0x10000 || (pos&7))return false;
 const uint32_t expected[HSW_WORDS]={
  [12]=pos,[13]=pos,[14]=0x1ef0000,[15]=0xf001,[17]=0x200,[18]=pos
 };
 for(unsigned i=0;i<HSW_WORDS;i++)if(w[i]!=expected[i])return false;
 return true;
}
static bool hsw_park_pages(void) {
 /* Exact command backing in the linear stolen prefix, with no aliases. */
 for(unsigned i=0;i<HSW_ENTRIES;i++) {
  uint32_t word=hsw_snapshot[i];
  if(i>=0x1ef0 && i<0x1f00) {
   if(word!=0x8da00001u+i*4096u)return false;
  } else if((word&1) && !(word&0x7f0) && (word&0xffff0000u)==0x8f8f0000u)return false;
 }
 return true;
}
static bool hsw_park_check(struct hsw_wake_result *r,const struct hsw_wake_io *io,bool disabled) {
 park_gate="route";
 if(!io->identity() || !hsw_wake_route())return false;
 for(unsigned i=0;i<HSW_WAKE_MAPS;i++)if(!hsw_wake_mapping(i))return false;
 if(!hsw_wake_held(r,io))return false;
 park_gate="fifo";
 park_debug=io->read(0x120000);
 park_fifo=io->read(0x120008);
 if(park_debug || park_fifo==UINT32_MAX || (park_fifo&127)<=20)return false;
 park_gate="resample";
 for(unsigned j=0;j<HSW_WORDS;j++) {
  if(!hsw_wake_held(r,io))return false;
  unsigned offset=j<16?hsw_engines[j/4]+0x30+4*(j%4):hsw_extra[j-16];
  if(io->read(offset)!=(disabled && j==15?0xf000:r->words[0][j]))return false;
 }
 park_gate="final";
 uint32_t pos=r->words[0][12];
 return hsw_wake_held(r,io) && io->read(0x2209c)==0x200 &&
        io->read(0x22030)==pos && io->read(0x22034)==pos && io->read(0x22074)==pos &&
        io->read(0x2203c)==(disabled?0xf000u:0xf001u) && hsw_wake_held(r,io);
}
#if defined(SRVROS_AIR61_REHEARSE) || defined(SRVROS_AIR62_REHEARSE)
#include "haswell_rehearse.inc"
#endif
static bool hsw_park(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 park_gate="geometry";
#ifdef SRVROS_AIR62_PRESENT
 /* BCS was disabled once. Require the original position and exact parked
  * register image on every subsequent acquisition. Never disable again. */
 if(sessions.number>1) {
  if(park_attempts!=1 || park_verified || r->words[0][15]!=0xf000 ||
     r->words[0][12]!=sessions.position)return false;
  uint32_t initial[HSW_WORDS];
  for(unsigned i=0;i<HSW_WORDS;i++)initial[i]=r->words[0][i];
  initial[15]=0xf001;
  if(!hsw_park_expected(initial))return false;
  park_control=r->words[0][15];
  for(;park_verified<2;park_verified++)if(!hsw_park_check(r,io,true))return false;
  return rh_run(r,io);
 }
#endif
 if(park_attempts || !hsw_park_expected(r->words[0]) || !hsw_park_check(r,io,false))return false;
 park_attempts=1;
 hsw_disable_bcs();
 if(!hsw_wake_held(r,io))return false;
 park_control=io->read(0x2203c);
 if(park_control!=0xf000)return false;
 for(;park_verified<2;park_verified++)if(!hsw_park_check(r,io,true))return false;
#if defined(SRVROS_AIR61_REHEARSE) || defined(SRVROS_AIR62_REHEARSE)
 return rh_run(r,io);
#else
 return true;
#endif
}
