#include <assert.h>
#include "../kernel/diagnostics/haswell_wake_core.h"

enum fault { GOOD,BUSY,OLD_ACK,NO_ACK,THREAD_BUSY,LOST,DRIFT,ONES,FOREIGN,
             NO_RELEASE,IDENTITY_LOST,FROZEN,JUMP,BACKWARD,DELAY,ENABLED };
static enum fault fault;
static unsigned stores,reads,checks,acks;
static uint64_t now;
static bool identity(void) {return ++checks==1 || fault!=IDENTITY_LOST;}
static uint64_t clock_us(void) {
 if(stores==1 && fault==JUMP)now+=6000;
 if(stores==1 && fault==BACKWARD)return 1;
 return fault==FROZEN?100:++now;
}
static void request(bool on) {
 assert(stores==(on?0u:1u));
 stores++;
}
static uint32_t read_word(unsigned offset) {
 if(offset==HSW_REQ) {
  if(!stores && fault==BUSY)return 2;
  if(stores==1 && fault==FOREIGN)return 3;
  return stores==1;
 }
 if(offset==HSW_ACK) {
  if(!stores)return fault==OLD_ACK;
  if(stores==2)return fault==NO_RELEASE;
  if(fault==LOST && reads==3)return 0;
  if(fault==NO_ACK || fault==FROZEN)return 0;
  if(fault==DELAY && acks++<2)return 0;
  return 1;
 }
 assert(stores==1);
 if(offset==HSW_THREAD)return fault==THREAD_BUSY?7:0;
 unsigned i=reads++%17;
 assert(offset==(i==16?0x4030:hsw_engines[i/4]+0x30+4*(i%4)));
 if(fault==DRIFT && reads==34)return 32;
 if(fault==ONES && reads==1)return UINT32_MAX;
 if(fault==ENABLED && i==3)return 1;
 return i==2?0x2001000:0;
}
int main(void) {
 const struct hsw_wake_io io={identity,read_word,request,clock_us};
 for(fault=GOOD;fault<=ENABLED;fault++) {
  struct hsw_wake_result r;
  stores=reads=checks=acks=0;now=100;
  bool ok=hsw_wake_run(&r,&io);
  assert(ok==(fault==GOOD || fault==DELAY || fault==ENABLED));
  assert(stores==r.writes && stores==(fault==BUSY || fault==OLD_ACK?0u:fault==IDENTITY_LOST?1u:2u));
  assert(r.released==(stores==2 && fault!=NO_RELEASE));
  if(ok)assert(r.samples==2 && r.stable && reads==34);
  if(fault==FROZEN)assert(r.polls[0]==HSW_POLL_LIMIT);
  if(fault==LOST)assert(reads==3);
  if(fault==DRIFT)assert(r.samples==2 && !r.stable);
  if(fault==THREAD_BUSY || fault==NO_ACK || fault==FOREIGN)assert(reads==0);
 }
}
