#include <assert.h>
#include <stdio.h>
#include <srvros/mt76_bringup.h>
struct op {char kind;uint32_t address,value;};
static const struct op expected[]={
 {'r',0x730,0},{'r',0x80,0x5a120000},{'w',0x80,0x5a120003},{'d',20,0},{'r',0x80,0x5a120003},{'r',0x20,0xc00000},{'r',0x238,0},{'w',0x238,0xc00000},{'w',0x1004,0x20},{'r',0x1004,0x20},
 {'r',0x238,0xc00000},{'w',0x238,0xc00020},{'x',0,0},{'d',5000,0},
 {'w',0x800,1},{'w',0x9a0,0x400230},{'w',0x9a4,1},{'w',0x9c4,0x44},
 {'w',0xa6c,3},{'r',0x238,0xc00020},{'w',0x238,0xc10020},{'w',0x238,0xc00020},{'r',0x1004,0x20}
};
/* Only the WLAN/RF block receives a pulse. The MCU loader, USB controller
 * and RF commands remain outside the startup callback. */
static const struct op resident[]={
 {'r',0x730,1},{'r',0x80,0xff000002},{'w',0x80,0xff000003},{'d',20,0},
 {'r',0x80,0xff000003},{'r',0x20,0xc017ff},{'r',0x1004,0},
 {'r',0x238,0xc00020},{'r',0x208,0x40000050},{'r',0x1200,0},
 {'r',0x730,1},{'r',0x1004,0},
 {'r',0x80,0xff000003},{'w',0x80,0xff00000f},{'d',20,0},{'w',0x80,0xff000003},{'d',20,0},
 {'r',0x80,0xff000003},{'r',0x20,0xc017ff},{'r',0,0x76100002},{'r',0x1000,0x76502000},
 {'r',0x1004,0},{'r',0x238,0xc00020},{'r',0x208,0x40000050},{'r',0x1200,0},
 {'r',0x730,1},{'r',0x730,1},{'r',0x1004,0},
 {'r',0x238,0xc00020},{'r',0x208,0x40000050},{'r',0x1200,0},
 {'w',0x1004,0x20},{'r',0x1004,0x20},
 {'w',0x238,0xc00000},{'r',0x238,0xc00000},
 {'r',0x238,0xc00000},{'r',0x208,0x40000050},{'r',0x1200,0},
 {'r',0x1004,0x20},{'r',0x730,1}
};
struct fake {unsigned calls,fail,bad_read,busy;uint32_t bad_value;bool clock_wait,startup,home,air,reload,mac_reset;};
static bool operation(struct fake *f,char kind,uint32_t address,uint32_t *value) {
 unsigned i=f->calls++;
 if(f->clock_wait && i>=5) {
  assert(address==((i-5)%2?20u:0x20u) && kind==((i-5)%2?'d':'r'));
  if(kind=='r')*value=0;
  return f->calls!=f->fail;
 }
 if(f->home){
  unsigned idle_start=f->mac_reset?20:7;
  if(f->busy && i>=idle_start) {
   unsigned j=(i-idle_start)%4;
   if(j==3){assert(kind=='d' && address==20);return true;}
   assert(kind=='r' && address==resident[7+j].address);
   *value=j+1==f->busy?(uint32_t[]){1u<<31,2,1}[j]:0;
   return true;
  }
  if(f->air && i>=2)i+=2; /* already enabled on this Air */
  if(f->mac_reset && i>=21) {
   /* Air post-pulse MAC, idle checks, live confirmation and disabled readback. */
   static const struct op release[]={
    {'r',0x1004,0x7003},{'r',0x238,0xc00000},{'r',0x208,0x30},{'r',0x1200,0},
    {'r',0x1004,0x7003},{'w',0x1004,0x20},{'r',0x1004,0x20}
   };
   if(i<28){
    const struct op *op=&release[i-21];
    assert(kind==op->kind && address==op->address);
    if(kind=='w')assert(*value==op->value);
    else *value=f->bad_read==f->calls?f->bad_value:op->value;
    return f->calls!=f->fail;
   }
   i-=6;
  }
  if(f->reload && i>=26){
   if(i==26){assert(kind=='d' && address==5000);return f->calls!=f->fail;}
   i--;
  }
  assert(i<sizeof resident/sizeof resident[0]);
  assert(kind==resident[i].kind && address==resident[i].address);
  uint32_t v=resident[i].value;
  if(f->air && address==0x80)v=(v|0x13);
  if(f->air && address==0x20 && i<12)v=0xe007c9;
  if(f->air && address==0x208 && i<12)v=0x30;
  if(f->air && address==0x238 && i<12)v=0xc00000;
  if(f->mac_reset && i==27)v=0x20;
  if(f->reload && (i==25 || i==26))v=0;
  if(kind=='w')assert(*value==v);
  if(kind=='r')*value=f->bad_read==f->calls?f->bad_value:v;
  return f->calls!=f->fail;
 }
 if(f->startup && i==22) {
  assert(kind=='w' && address==0x1004 && *value==0x20);
  return f->calls!=f->fail;
 }
 if(f->startup && i>22)i--;
 assert(i<sizeof expected/sizeof expected[0]);
 assert(kind==expected[i].kind && address==expected[i].address);
 uint32_t v=f->startup && (i==8 || i==9)?0x2c:expected[i].value;
 if(kind=='w')assert(*value==v);
 if(kind=='r')*value=f->bad_read==f->calls?f->bad_value:v;
 return f->calls!=f->fail;
}
static bool readreg(void *p,uint32_t a,uint32_t *v){return operation(p,'r',a,v);}
static bool writereg(void *p,uint32_t a,uint32_t v){return operation(p,'w',a,&v);}
static bool reset(void *p){return operation(p,'x',0,0);}
static bool delay(void *p,uint32_t us){return operation(p,'d',us,0);}
static enum mt76_upload_status run(struct fake *f,struct mt76_prepare_session *s) {
 struct mt76_prepare_io io={{f,readreg,writereg,delay},reset};
 struct mt76_identity id={0x76100002,0x76502000};
 return mt76_prepare_firmware(s,&io,&id);
}
static void check_home(void) {
 const struct mt76_identity id={0x76100002,0x76502000};
 struct fake f={.home=true};
 struct mt76_register_io r={&f,readreg,writereg,delay};
 struct mt76_home_state s={0};
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_RESIDENT && s.step==8);
 unsigned total=sizeof resident/sizeof resident[0];
 assert(f.calls==total && s.pulsed && s.wlan==s.released && s.mcu_after==1);
 for(unsigned reload=0;reload<2;reload++){
  f=(struct fake){.home=true,.air=true,.reload=reload};s=(struct mt76_home_state){0};
  assert(mt76_home_startup(&s,&r,&id)==(reload?MT76_HOME_COLD:MT76_HOME_RESIDENT));
  assert(s.step==(reload?MT76_HOME_RELOAD:8) && s.mcu==1 && s.mcu_after==!reload && s.pulsed);
  assert(s.wlan==0xff000013 && s.released==s.wlan && s.mac_after==id.mac && s.asic_after==id.asic);
  assert(f.calls==(reload?30:38));
 }
 for(unsigned reload=0;reload<2;reload++){
  struct fake air={.home=true,.air=true,.mac_reset=true,.reload=reload};
  f=air;s=(struct mt76_home_state){0};
  assert(mt76_home_startup(&s,&r,&id)==(reload?MT76_HOME_COLD:MT76_HOME_RESIDENT));
  assert(s.post_mac==0x7003 && s.disabled_mac==0x20 && s.mac_sampled && s.mcu_sampled && s.mcu_after==!reload);
  assert(f.calls==(reload?36:44));
  for(unsigned fail=20;fail<=30;fail++){
   f=air;f.fail=fail;s=(struct mt76_home_state){0};
   assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==fail && !s.mcu_sampled);
  }
  for(unsigned i=1;i<=3;i++) {
   f=air;f.busy=i;s=(struct mt76_home_state){0};
   assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && s.step==MT76_HOME_MAC_RELEASE);
   assert(f.calls==420 && s.post_mac==0x7003 && !s.disabled_mac && !s.mcu_sampled);
  }
  f=air;f.bad_read=reload?33:32;f.bad_value=0;s=(struct mt76_home_state){0};
  assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && s.step==58 && s.mcu_sampled);
  for(unsigned i=0;i<6;i++){
   f=air;f.bad_read=(unsigned[]){5,20,20,20,24,26}[i];
   f.bad_value=(uint32_t[]){0x7003,0x7007,0x700b,0x7001,0x20,0x7003}[i];
   s=(struct mt76_home_state){0};
   assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==f.bad_read && !s.mcu_sampled);
  }
 }
 f=(struct fake){.home=true,.reload=true,.bad_read=28,.bad_value=1};s=(struct mt76_home_state){0};
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==28);
 f=(struct fake){.home=true,.reload=true,.fail=27};s=(struct mt76_home_state){0};
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==27);
 f=(struct fake){.home=true};s=(struct mt76_home_state){0};
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_RESIDENT);
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==total);
 for(unsigned i=1;i<=total;i++) {
  f=(struct fake){.home=true,.fail=i};s=(struct mt76_home_state){0};
  assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==i+2*(i==15));
  assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==i+2*(i==15));
  if(resident[i-1].kind=='r'){
   f=(struct fake){.home=true,.bad_read=i,.bad_value=UINT32_MAX};s=(struct mt76_home_state){0};
   assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==i);
  }
 }
 const unsigned reject[]={1,7,11,12,13,18,20,21,22,26,27,28,33,35,36,39,40};
 const unsigned bad[]={3,0xc,0,0x20,0xff000013,0xff00000f,1,1,0xc,2,0,0x20,0x2c,0xc00020,0xc00020,0,0};
 for(unsigned i=0;i<sizeof reject/sizeof reject[0];i++) {
  f=(struct fake){.home=true,.bad_read=reject[i],.bad_value=bad[i]};s=(struct mt76_home_state){0};
  assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED);
 }
 for(unsigned i=0;i<3;i++){
  f=(struct fake){.home=true,.busy=i+1};s=(struct mt76_home_state){0};
  assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && s.step==4 && f.calls==407);
 }
 f=(struct fake){.home=true,.bad_read=1};s=(struct mt76_home_state){0};
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_COLD && f.calls==1);
 f=(struct fake){.home=true,.clock_wait=true};s=(struct mt76_home_state){0};
 assert(mt76_home_startup(&s,&r,&id)==MT76_HOME_REFUSED && f.calls==204);
 puts("mt76 Home PASS warm WLAN pulse, resident and reload, cold selection, busy DMA, failed clocks and every transport failure");
}

int main(void) {
 check_home();
 struct fake f={0};struct mt76_prepare_session s={0};
 assert(run(&f,&s)==MT76_UPLOAD_OK && s.prepared && f.calls==23);
 assert(run(&f,&s)==MT76_UPLOAD_REFUSED && f.calls==23);
 for(unsigned fail=1;fail<=23;fail++) {
  f=(struct fake){.fail=fail};s=(struct mt76_prepare_session){0};
  assert(run(&f,&s)!=MT76_UPLOAD_OK && !s.prepared && f.calls==fail);
  assert(run(&f,&s)==MT76_UPLOAD_REFUSED && f.calls==fail);
 }
 for(unsigned i=0;i<6;i++) {
  unsigned call=(unsigned[]){1,7,10,11,20,23}[i];
  for(unsigned n=0;n<2;n++) {
   f=(struct fake){.bad_read=call,.bad_value=n?0xffffffffu:(call==1?1:0xc0000000)};
   s=(struct mt76_prepare_session){0};
   assert(run(&f,&s)==MT76_UPLOAD_REFUSED && !s.prepared && f.calls==call);
  }
 }
 for(unsigned i=0;i<2;i++) {
  f=(struct fake){.bad_read=i?23:10,.bad_value=0x2c};s=(struct mt76_prepare_session){0};
  assert(run(&f,&s)==MT76_UPLOAD_REFUSED && !s.prepared && f.calls==f.bad_read);
 }
 for(unsigned i=0;i<5;i++) {
  f=(struct fake){.bad_read=(unsigned[]){2,2,5,5,6}[i],
      .bad_value=(uint32_t[]){0xffffffffu,0x5a120004,0x5a120001,0x5b120003,0xffffffffu}[i]};
  s=(struct mt76_prepare_session){0};
  assert(run(&f,&s)==MT76_UPLOAD_REFUSED && !s.prepared && f.calls==f.bad_read);
 }
 f=(struct fake){.bad_read=5,.bad_value=0x5a12ff03};s=(struct mt76_prepare_session){0};
 assert(run(&f,&s)==MT76_UPLOAD_OK); /* Live GPIO input changes allowed. */
 f=(struct fake){.clock_wait=true};s=(struct mt76_prepare_session){0};
 assert(run(&f,&s)==MT76_UPLOAD_TIMEOUT && f.calls==205 && !s.prepared);
 assert(run(&f,&s)==MT76_UPLOAD_REFUSED && f.calls==205);
 f=(struct fake){.clock_wait=true,.fail=7};s=(struct mt76_prepare_session){0};
 assert(run(&f,&s)==MT76_UPLOAD_CANCELLED && !s.prepared && f.calls==7);
 for(unsigned fail=0;fail<=24;fail++) {
  f=(struct fake){.startup=true,.fail=fail};s=(struct mt76_prepare_session){.mac_startup=true};
  assert(run(&f,&s)==(fail?MT76_UPLOAD_IO:MT76_UPLOAD_OK) || (fail && !s.prepared));
  assert(f.calls==(fail?fail:24) && s.prepared==!fail);
  assert(run(&f,&s)==MT76_UPLOAD_REFUSED);
 }
 for(unsigned call=10;call<=24;call+=14) {
  f=(struct fake){.startup=true,.bad_read=call,.bad_value=call==10?0x20:0x2c};
  s=(struct mt76_prepare_session){.mac_startup=true};
  assert(run(&f,&s)==MT76_UPLOAD_REFUSED && !s.prepared && f.calls==call);
 }
 puts("mt76-prepare: PASS exact reset/DMA ordering, every-operation failure, no retry, already-running/unreadable/busy refusal");
}
