#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Haswell diagnostics. Wake transitions are serialized with interrupts
 * excluded on the boot CPU. No generic write callback. */
enum { HSW_REQ=0xa188, HSW_ACK=0x130044, HSW_THREAD=0x13805c, HSW_ARB=0x4030,
       HSW_POLL_LIMIT=4096, HSW_WAIT_US=5000 };
static const unsigned hsw_engines[4]={0x2000,0x12000,0x1a000,0x22000};
/* ARB_MODE, then BCS MI_MODE, ACTHD, INSTPM, BBSTATE and BBADDR. */
static const unsigned hsw_extra[]={HSW_ARB,0x2209c,0x22074,0x220c0,0x22110,0x22140,
#ifdef SRVROS_PRO112_WAKE
 /* GT FIFO debug/free, then Gen7 fault registers in RCS,VCS,VECS,BCS order. */
 0x120000,0x120008,0x4094,0x4194,0x4394,0x4294,
#endif
};
enum { HSW_EXTRA=sizeof hsw_extra/sizeof hsw_extra[0], HSW_WORDS=16+HSW_EXTRA };
struct hsw_wake_io {
 bool (*identity)(void);
 uint32_t (*read)(unsigned);
 void (*request)(bool);
 uint64_t (*now)(void);
};
struct hsw_wake_result {
 uint32_t words[2][HSW_WORDS],req,ack,thread;
 uint32_t first_req,first_ack,on_req,on_ack,on_thread;
 uint64_t writes;
 unsigned samples,polls[2];
 bool acknowledged,released,stable;
 uint64_t start,last;
#ifdef SRVROS_AIR62_PRESENT
 uint64_t desktop_begin,desktop_us,desktop_progress;
#endif
#ifdef SRVROS_AIR61_DESKTOP
 bool interactive;
 uint64_t client_us;
#elif defined( SRVROS_PRO112_INTERACTIVE)
 uint64_t verified_frame;
#endif
};
static bool hsw_wake_pair(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 r->req=io->read(HSW_REQ);
 r->ack=io->read(HSW_ACK);
 return r->req!=UINT32_MAX && r->ack!=UINT32_MAX;
}
static bool hsw_wake_wait(struct hsw_wake_result *r,const struct hsw_wake_io *io,bool on) {
 uint64_t begin=io->now();
 if(!begin || begin<r->last)return false;
 r->last=begin;
 unsigned *poll=&r->polls[!on];
 while(*poll<HSW_POLL_LIMIT) {
  (*poll)++;
  bool valid=hsw_wake_pair(r,io);
  if(on) {
   if(*poll==1) {r->first_req=r->req;r->first_ack=r->ack;}
   r->on_req=r->req;r->on_ack=r->ack;
  }
  /* Allow either kernel bit to lag within the existing deadline. Never
   * proceed on a foreign bit or sample engines without both bits set. */
  if(!valid || ((r->req|r->ack)&~1u))return false;
  bool ready=r->req==(unsigned)on && r->ack==(unsigned)on;
  if(ready && on) {
   r->on_thread=r->thread=io->read(HSW_THREAD);
   if(r->thread==UINT32_MAX)return false;
   ready=!(r->thread&7);
  }
  uint64_t t=io->now();
  if(t<r->last || t-begin>HSW_WAIT_US)return false;
  r->last=t;
  if(ready)return true;
  __asm__ volatile("pause");
 }
 return false;
}
#ifdef SRVROS_AIR61_MOTION
#if defined(SRVROS_AIR61_DESKTOP)
extern bool air61_sustained;
#define HSW_HELD_US (air61_sustained?26000000u:8000000u)
#else
enum { HSW_HELD_US=8000000 };
#endif
#elif defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
enum { HSW_HELD_US=68000000 }; /* 60 s desktop plus setup and rollback. */
#elif defined(SRVROS_PRO112_MOTION)
enum { HSW_HELD_US=8000000 };
#elif defined(SRVROS_AIR62_PRESENT)
enum { HSW_HELD_US=8000000, HSW_DESKTOP_US=55000000 };
#elif defined(SRVROS_AIR62_MOTION)
enum { HSW_HELD_US=8000000 }; /* Bounded 180 frames plus original restore. */
#elif defined(SRVROS_AIR62_FLIP)
enum { HSW_HELD_US=2000000 }; /* One second on the copy and three frames back. */
#elif defined(SRVROS_AIR61_FLIP_ONCE) || defined(SRVROS_PRO112_FLIP)
enum { HSW_HELD_US=6000000 }; /* Includes 300 private and 3 restored frames. */
#else
#ifdef SRVROS_PRO112_REHEARSE
enum { HSW_HELD_US=200000 }; /* Up to 10,350 entries twice plus readback and guards. */
#else
enum { HSW_HELD_US=10000 };
#endif
#endif
static inline uint64_t hsw_progress_origin(const struct hsw_wake_result *r) {
#ifdef SRVROS_PRO112_INTERACTIVE
 if(r->verified_frame)return r->verified_frame;
#endif
 return r->start;
}
/* Only the interactive client can outlive the transaction budget. Keep
 * entry, retirement, acknowledgement and individual latch bounds intact. */
static bool hsw_wake_in_budget(const struct hsw_wake_result *r,uint64_t now,unsigned slack) {
 uint64_t elapsed=now-hsw_progress_origin(r);
#ifdef SRVROS_AIR62_PRESENT
 /* Exclude only client time. Progress is elapsed client time through
  * the last fully verified frame, never an input or a wake poll. */
 uint64_t client=r->desktop_begin?now-r->desktop_begin:r->desktop_us;
 if(client<r->desktop_progress || client-r->desktop_progress>HSW_DESKTOP_US ||
    elapsed<client)return false;
 elapsed-=client;
#endif
#ifdef SRVROS_AIR61_DESKTOP
 if(r->interactive)return true;
 elapsed-=r->client_us;
#endif
 return elapsed<=HSW_HELD_US+slack;
}
static bool hsw_wake_held(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 uint64_t t=io->now();
 if(t<r->last || !hsw_wake_in_budget(r,t,0))return false;
 r->last=t;
 if(!hsw_wake_pair(r,io) || r->req!=1 || r->ack!=1)return false;
 r->thread=io->read(HSW_THREAD);
 return !(r->thread&7);
}
#if defined(SRVROS_AIR61_PARK_ONCE) || defined(SRVROS_PRO112_PARK_ONCE) || defined(SRVROS_AIR62_REHEARSE)
static bool hsw_park(struct hsw_wake_result *,const struct hsw_wake_io *);
static unsigned park_attempts;
#endif
static bool hsw_wake_run(struct hsw_wake_result *r,const struct hsw_wake_io *io) {
 *r=(struct hsw_wake_result){0};
 if(!io->identity() || !hsw_wake_pair(r,io) || r->req || r->ack)return false;
 r->start=r->last=io->now();
 if(!r->start)return false;
 io->request(true);
 r->writes++;
 r->acknowledged=hsw_wake_wait(r,io,true);
 if(r->acknowledged) {
  for(unsigned p=0;p<2;p++) {
   for(unsigned j=0;j<HSW_WORDS;j++) {
    if(!hsw_wake_held(r,io))goto release;
    unsigned offset=j<16?hsw_engines[j/4]+0x30+4*(j%4):hsw_extra[j-16];
    uint32_t value=io->read(offset);
    if(value==UINT32_MAX)goto release;
    r->words[p][j]=value;
   }
   if(!hsw_wake_held(r,io))goto release;
   r->samples++;
  }
  r->stable=true;
  for(unsigned i=0;i<HSW_WORDS;i++)if(r->words[0][i]!=r->words[1][i])r->stable=false;
#if defined(SRVROS_AIR61_PARK_ONCE) || defined(SRVROS_PRO112_PARK_ONCE) || defined(SRVROS_AIR62_REHEARSE)
  if(r->stable && !hsw_park(r,io)) {
   if(park_attempts)return false; /* Retain wake on uncertain disable. */
   r->stable=false;
  }
#endif
 }
release:
 /* Even if acknowledgement was lost, withdraw only our bit when the
  * device identity and writable request mapping still match. */
 if(!io->identity())return false;
 io->request(false);
 r->writes++;
 r->released=hsw_wake_wait(r,io,false);
 return r->released && r->stable && r->samples==2 && r->last>r->start &&
        hsw_wake_in_budget(r,r->last,HSW_WAIT_US);
}
