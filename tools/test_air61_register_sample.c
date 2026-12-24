/* Actual ECAM/admission/VMM/R2 producer. Device DWORDs are fixture-only. */
#include <stdlib.h>
#define AIR61_REGISTER_SAMPLE_FIXTURE
#include "test_air61_read_combined.c"
#include "test_air61_sample_priming.inc"
static jmp_buf sample_halt;
static const char *sample_mode;
static unsigned calls;
void window_test_halt(void){longjmp(sample_halt,1);}
bool air61_sample_test_load(unsigned pass,unsigned slot,uint32_t offset,uint32_t *out){
#ifdef SRVROS_PRO112_VTD_STATE
 static const uint32_t data[]={0x41000000,0x10,0xd20080,0x20660462,0xd20080,0,0xf010da,0,
    0,0x2000000,0,0x41000000, 0,0,64,0,0,64,0,0,0x2100000,0,0,0x2200007,0,0,0x41000000};
 static const uint32_t offsets[]={0x1c,0,0xc,8,0xc,0x14,0x10,0x14,0x24,0x20,0x24,0x1c,
    0x34,0x84,0x80,0x84,0x8c,0x88,0x8c,0x94,0x90,0x94,0xbc,0xb8,0xbc,0x34,0x1c};
 _Static_assert(sizeof data/sizeof *data==AIR61_READ_SLOTS && sizeof data==sizeof offsets,"queue fixture");
#else
 static const uint32_t data[12]={0,0x10,0,0x123456,0,0,0x40,0,0,0x2000000,0,0};
 static const uint32_t offsets[12]={0x1c,0,0xc,8,0xc,0x14,0x10,0x14,0x24,0x20,0x24,0x1c};
#endif
 assert(pass<2 && slot<AIR61_READ_SLOTS && offset==offsets[slot] && calls==pass*AIR61_READ_SLOTS+slot);
 assert(!(irq_flags&512) && rw.current==pass && rw.pass[pass].view.window.claimed && rw.pass[pass].view.window.state==AIR61_WINDOW_ACTIVE);
 assert(text_reads==16 && gate_touches[0]>16 && gate_touches[1]>16);
 calls++;*out=data[slot];
#ifdef SRVROS_PRO112_VTD_STATE
 if(!strncmp(sample_mode,"loss-",5) && calls==(unsigned)atoi(sample_mode+5))return false;
 if(!strncmp(sample_mode,"drift-",6) && calls==(unsigned)atoi(sample_mode+6))*out^=1;
#endif
 if(!strcmp(sample_mode,"partial") && slot==3)return false;
 if(!strcmp(sample_mode,"unavailable") && slot==3)*out=UINT32_MAX;
 if(!strcmp(sample_mode,"zero-ver") && slot==1)*out=0;
 if(!strcmp(sample_mode,"torn") && slot==4)*out^=1;
 if(!strcmp(sample_mode,"changed") && pass)*out^=1;
 if(!strcmp(sample_mode,"deadline") && slot==3)clock_ticks+=1600000;
 if(!strcmp(sample_mode,"root") && slot==3)cr3+=4096;
 if(!strcmp(sample_mode,"dirty") && slot==3)pages[7][80]|=64;
 return true;
}
int main(int argc,char **argv){
 sample_mode=argc>1?argv[1]:"normal";
 bool failure=!strcmp(sample_mode,"partial") || !strcmp(sample_mode,"unavailable") || !strcmp(sample_mode,"zero-ver") || !strcmp(sample_mode,"torn") || !strcmp(sample_mode,"changed") || !strcmp(sample_mode,"deadline") || !strcmp(sample_mode,"root") || !strcmp(sample_mode,"dirty");
#ifdef SRVROS_PRO112_VTD_STATE
 failure=failure || !strncmp(sample_mode,"loss-",5) || !strncmp(sample_mode,"drift-",6);
#endif
 if(failure){
  if(!setjmp(sample_halt)){sample_producer_main(argc,argv);assert(false);}
  assert(rw.result.state==AIR61_READ_POISONED && !(irq_flags&512));
  unsigned old=calls;assert(!haswell_air61_register_sample() && calls==old);
  assert(!rw.result.retired || rw.result.retired==1);
  printf("sample-fixture: expected terminal poison calls=%u fault=%s\n",calls,rw.result.fault);return 0;
 }
 int result=sample_producer_main(argc,argv);assert(calls==2*AIR61_READ_SLOTS);return result;
}
