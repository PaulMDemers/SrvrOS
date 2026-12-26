/* No physical I/O. Use the local DSDT capture as argv[1]. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#define PRO113_HOST
static uint32_t level,version,maximum,latch,record;
static unsigned ready,stuck,writes,ports,delays;
static bool board=true;
static uint8_t get8(uint16_t p) {
    ports++;
    if(p==0x7d0){ready=0;return 0;}
    assert(p==0x7d4);
    return stuck?0:ready;
}
static void put8(uint16_t p,uint8_t v) {
    ports++;
    assert(!ready);
    if(p==0x7d0){
        assert(v==4 || v==0x70 || v==0x74);
        record=v==4?version:v==0x70?maximum:level;
        ready=1;
    } else if(p==0x7d4) {
        assert(v==0x74 && latch>=51 && latch<=1023);
        level=latch;ready=1;writes++;
    } else {
        assert(p>=0x7c2 && p<=0x7c5);
        if(p==0x7c2)latch=0;
        latch|=(uint32_t)v<<(8*(p-0x7c2));
    }
}
static uint32_t value32(void){assert(!ready);return record;}
#include "../kernel/diagnostics/pro113.c"
static struct pci_device devices[]={
    {.vendor_id=0x8086,.class_code=6,.device_id=0x0d04},
    {.vendor_id=0x8086,.class_code=6,.subclass=1,.device=31,.device_id=0x8c4b},
    {.vendor_id=0x10de,.bus=1,.class_code=3,.device_id=0x0fe9,.revision=0xa1}
};
static uint8_t dsdt[27681];
static uint32_t subsystem=0x0130106b;
static struct acpi_table_info table={.signature="DSDT",.length=sizeof dsdt};
uint64_t pci_device_count(void){return 3;}
const struct pci_device *pci_device_at(uint64_t i){return &devices[i];}
uint32_t pci_read_config32(const struct pci_device *d,uint8_t offset){
    assert(d==devices+2 && offset==0x2c);return subsystem;
}
bool pro113_board(void){return board;}
uint64_t acpi_table_count(void){return 1;}
const struct acpi_table_info *acpi_table_at(uint64_t i){assert(!i);return &table;}
void *pmm_phys_to_virt(uint64_t a){assert(!a);return dsdt;}
bool timer_reference_ready(void){return true;}
bool timer_delay_us(uint64_t t){assert(t==100);delays++;return true;}
void console_printf(const char *fmt,...){(void)fmt;}
static void reset(void){
    panel=(__typeof__(panel)){0};level=342;version=0x04000800;maximum=1023;
    writes=ready=delays=stuck=0;
}
int main(int argc,char **argv) {
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb");
    assert(f && fread(dsdt,1,sizeof dsdt,f)==sizeof dsdt && fgetc(f)==EOF);
    fclose(f);
    board=false;assert(!pro113_identify());board=true;
    subsystem++;assert(!pro113_identify());subsystem--;
    table.length--;assert(!pro113_identify());table.length++;
    dsdt[60]++;dsdt[61]--;assert(!pro113_identify());dsdt[60]--;dsdt[61]++;
    pro113_panel_open();assert(!ports && pro113_percent(45)<0);
    assert(pro113_identify());
    reset();version=0;pro113_panel_open();assert(!panel.active && !writes);
    reset();maximum=4095;pro113_panel_open();assert(!panel.active && !writes);
    reset();level=0;pro113_panel_open();assert(!panel.active && !writes);
    reset();stuck=1;pro113_panel_open();assert(!panel.active && delays==200 && !writes);
    reset();pro113_panel_open();assert(panel.active && !writes && pro113_percent(0)==33);
    assert(pro113_percent(4)<0 && pro113_percent(101)<0 && !writes);
    for(unsigned i=5;i<=100;i++)assert(pro113_percent(i)==(int)i);
    assert(writes==96 && pro113_percent(100)==100 && writes==96);
    pro113_panel_close();assert(level==342 && writes==97 && !panel.failed && pro113_percent(40)<0);
    reset();pro113_panel_open();level++;assert(pro113_percent(40)<0 && !writes);
    reset();pro113_panel_open();stuck=1;assert(pro113_percent(40)<0 && !writes);
    stuck=0;assert(pro113_percent(50)<0 && !writes);
    puts("PASS Pro11,3 identity, no I/O on mismatch, GMUX limits, timeout, drift and exact restore");
}
