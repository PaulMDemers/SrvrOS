#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef SRVROS_BATTERY_AIR71
#define SRVROS_BATTERY_AIR61
#endif
#include "../ports/srvros/uacpi/runtime/battery_native_platform.c"
static struct acpi_table_info captured[8];
static uint8_t *blobs[8];
static unsigned count;
uint64_t acpi_table_count(void){return count;}
const struct acpi_table_info *acpi_table_at(uint64_t i){assert(i<count);return captured+i;}
void *pmm_phys_to_virt(uint64_t p){return (void *)(uintptr_t)p;}
uint64_t pmm_hhdm_offset(void){return 0;}
#ifdef SRVROS_BATTERY_AIR71
#include <stdarg.h>
static bool board;
static bool display_profile_is_air71_board(void){return board;}
#include "../kernel/src/air71_battery_tables.inc"
static unsigned rows;
static uint64_t sum,full,body;
void console_printf(const char *f,...){
 if(!strstr(f,"air71-ssdt: phase=%s slot="))return;
 va_list ap;va_start(ap,f);
 (void)va_arg(ap,const char *);
 (void)va_arg(ap,uint64_t);
 (void)va_arg(ap,uint64_t);
 sum=va_arg(ap,uint64_t);full=va_arg(ap,uint64_t);body=va_arg(ap,uint64_t);
 va_end(ap);rows++;
}
static void check_observation(void){
 uint8_t bytes[40]={0};
 captured[0]=(struct acpi_table_info){.signature="SSDT",.length=sizeof bytes,.physical_address=(uintptr_t)bytes};
 count=1;
 air71_battery_tables("discovery");assert(!rows);
 board=true;
 air71_battery_tables("discovery");
 assert(rows==1 && !sum && full==fingerprint(bytes,sizeof bytes) && body==fingerprint(bytes+36,4));
 uint64_t first=full,aml=body;
 bytes[9]=1;
 air71_battery_tables("preflight");assert(rows==2 && sum==1 && full!=first && body==aml);
 bytes[37]=255;
 air71_battery_tables("retired");assert(rows==3 && !sum && full!=first && body!=aml);
 captured[0].length=35;air71_battery_tables("short");
 captured[0].length=65537;air71_battery_tables("long");
 captured[0].length=40;captured[0].physical_address=UINT64_MAX;air71_battery_tables("overflow");
 captured[0].physical_address=0;air71_battery_tables("absent");
 assert(rows==3);count=0;
}
#else
void console_printf(const char *f,...){(void)f;}
#endif
static uint8_t *load(const char *dir,const char *name,size_t *n){
 char path[512];snprintf(path,sizeof(path),"%s/%s.dat",dir,name);FILE *f=fopen(path,"rb");assert(f);
 assert(!fseek(f,0,SEEK_END));long z=ftell(f);assert(z>0&&z<=65536);rewind(f);
 uint8_t *p=malloc(z);assert(p&&fread(p,1,z,f)==(size_t)z);fclose(f);*n=z;return p;
}
int main(int argc,char **argv){
#ifdef SRVROS_BATTERY_AIR71
 check_observation();
#endif
 assert(!aml_tables_match());
 struct battery_platform p={0};platform=&p;
 assert(battery_platform_map(0xfed1c000,0x4000)==(void *)(HPTC_VA-0x3000));
 assert(battery_platform_map(0xfed1f404,4)==(void *)(HPTC_VA+0x404));
 assert(!battery_platform_map(0xfed1bfff,0x4000));
 assert(!battery_platform_map(0xfed1c000,0x4001));
 assert(!battery_platform_map(0xfed1c000,0));
 assert(!battery_platform_map(UINT64_MAX,2));
 uint64_t value=0x80;
 for(unsigned i=0;i<0x4000;i++){
  void *ptr=battery_platform_map(0xfed1c000+i,1);assert(ptr);
  assert(!battery_platform_memory(ptr,32,true,&value));
  if(i!=0x3404)assert(!battery_platform_memory(ptr,32,false,&value));
 }
 for(unsigned bits=0;bits<=128;bits++)if(bits!=32)
  assert(!battery_platform_memory((void *)(HPTC_VA+0x404),bits,false,&value));
#ifdef SRVROS_BATTERY_AIR71
 assert(battery_platform_io_map(0x800,0x400));
 assert(!battery_platform_io_map(0x800,0x401));
 assert(!battery_platform_io_map(0x801,0x400));
 assert(!strcmp(NATIVE_NAME,"Air7,1"));
#else
 assert(!battery_platform_io_map(0x800,0x400));uint32_t v=8;
 assert(!battery_platform_io(0xb90,8,true,&v));assert(!battery_platform_io(0xa74,8,false,&v));
#endif
 bool air62 = argc==3 && !strcmp(argv[2],"air62");
 assert(argc==1 || argc==2 || air62);
 if(argc==2 || air62){
  for(unsigned i=0;i<8;i++){
   char name[16];snprintf(name,sizeof(name),"SSDT%u",i+1);size_t n;blobs[i]=load(argv[1],name,&n);
   memcpy(captured[i].signature,"SSDT",4);captured[i].length=n;captured[i].physical_address=(uintptr_t)blobs[i];
  }
  count=8;
  if(air62) {
   assert(!aml_tables_match());
   for(unsigned i=0;i<8;i++)free(blobs[i]);
   puts("air61-battery-profile: PASS Air6,2 SSDT set refused");
   return 0;
  }
#ifdef SRVROS_BATTERY_AIR71
  rows=0;air71_battery_tables("discovery");assert(rows==8);
#endif
  assert(aml_tables_match());
  for(unsigned i=0;i<8;i++){blobs[i][10]^=1;assert(!aml_tables_match());blobs[i][10]^=1;}
  count=7;assert(!aml_tables_match());count=8;
  uint64_t original=captured[7].physical_address;captured[7]=captured[6];assert(!aml_tables_match());captured[7].physical_address=original;
  for(unsigned i=0;i<8;i++)free(blobs[i]);
 }
 puts(NATIVE_NAME " battery profile: PASS SSDT refusal, RCRB/HPTC bounds and GPIO map policy");
}
