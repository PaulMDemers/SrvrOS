/* Exact 11,3 desktop trial. Protocol reference: Linux apple-gmux.c
 * and include/linux/apple-gmux.h. Only panel brightness is writable. */
#include "pro113.h"
#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/timer.h>

bool pro113_table(const uint8_t *data,size_t size) {
    if(!data || size!=27681)return false;
    uint64_t hash=14695981039346656037ull;
    uint8_t sum=0;
    for(size_t i=0;i<size;i++) {
        hash=(hash^data[i])*1099511628211ull;
        sum+=data[i];
    }
    return !sum && hash==0xa5241274ccb8ccbfull;
}

/* The explicit trial selects controller retirement even under QEMU.
 * SMC commands independently require exact native admission. */
static bool selected,range_selected;
void pro113_range_select(void) { selected=range_selected=true; }
bool pro113_range_selected(void) { return range_selected; }
void pro113_keys_select(void) { selected=true; }
bool pro113_keys_selected(void) { return selected; }
static bool admitted;
bool pro113_admitted(void) { return admitted; }
bool pro113_identify(void) {
    bool board=pro113_board(),host=false,pch=false,nvidia=false,matched=false;
    unsigned tables=0;
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(d->function)continue;
        if(d->vendor_id==0x8086 && !d->bus) {
            /* EFI can hide the integrated GPU. Never require or enable it. */
            if(!d->device && d->class_code==6 && d->device_id==0x0d04)host=true;
            if(d->device==31 && d->class_code==6 && d->subclass==1 && d->device_id==0x8c4b)pch=true;
        }
        if(d->bus==1 && !d->device && d->class_code==3 &&
           d->vendor_id==0x10de && d->device_id==0x0fe9 && d->revision==0xa1)
            nvidia=pci_read_config32(d,0x2c)==0x0130106b;
    }
    for(uint64_t i=0;i<acpi_table_count();i++) {
        const struct acpi_table_info *t=acpi_table_at(i);
        const char *s=t->signature;
        if(s[0]=='D' && s[1]=='S' && s[2]=='D' && s[3]=='T') {
            tables++;
            matched=pro113_table(pmm_phys_to_virt(t->physical_address),t->length);
        }
    }
    admitted=board && host && pch && nvidia && tables==1 && matched && timer_reference_ready();
    console_printf("pro113: board=%u host=%u pch=%u nvidia=%u dsdt=%u tables=%u admitted=%u\n",
        (uint64_t)board,(uint64_t)host,(uint64_t)pch,(uint64_t)nvidia,
        (uint64_t)matched,(uint64_t)tables,(uint64_t)admitted);
    return admitted;
}

enum { VALUE=0x7c2, READ_INDEX=0x7d0, WRITE_INDEX=0x7d4,
       VERSION=4, MAXIMUM=0x70, PANEL=0x74, FULL=1023 };
#ifndef PRO113_HOST
static uint8_t get8(uint16_t port) {
    uint8_t v;
    __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(port));
    return v;
}
static uint32_t value32(void) {
    uint32_t v;
    __asm__ volatile("inl %1,%0":"=a"(v):"Nd"((uint16_t)VALUE));
    return v;
}
static void put8(uint16_t port,uint8_t v) {
    __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(port));
}
#endif
static struct {
    uint32_t initial,current,writes,version,maximum;
    bool active,failed;
} panel;

/* Require a fresh completion edge. Never retry an ambiguous transaction. */
static bool wait_index(bool complete) {
    for(unsigned i=0;i<200;i++) {
        bool done=(get8(WRITE_INDEX)&1)!=0;
        if(done==complete) {
            if(done)(void)get8(READ_INDEX);
            return true;
        }
        if(!complete)(void)get8(READ_INDEX);
        if(!timer_delay_us(100))break;
    }
    return false;
}
static bool read_index(uint8_t index,uint32_t *result) {
    if(!wait_index(false))return false;
    put8(READ_INDEX,index);
    if(!wait_index(true))return false;
    *result=value32();
    return true;
}
static bool write_level(uint32_t next) {
    if(!panel.active || next<51 || next>FULL || !wait_index(false))return false;
    for(unsigned i=0;i<4;i++)put8(VALUE+i,(uint8_t)(next>>(8*i)));
    put8(WRITE_INDEX,PANEL);
    panel.writes++;
    return wait_index(true) && read_index(PANEL,&panel.current) && panel.current==next;
}
void pro113_panel_open(void) {
    if(!admitted || panel.active || panel.failed)return;
    uint32_t confirm;
    panel.active=read_index(VERSION,&panel.version) && (panel.version>>8)==0x040008 &&
        read_index(MAXIMUM,&panel.maximum) && panel.maximum==FULL &&
        read_index(PANEL,&panel.initial) && panel.initial>=51 && panel.initial<=FULL &&
        read_index(PANEL,&confirm) && confirm==panel.initial;
    panel.current=panel.initial;
    panel.failed=!panel.active;
    console_printf("pro113-gmux: version=%x maximum=%u initial=%u active=%u\n",
        (uint64_t)panel.version,(uint64_t)panel.maximum,(uint64_t)panel.initial,(uint64_t)panel.active);
}
int pro113_percent(unsigned percent) {
    if(!panel.active || percent>100 || (percent && percent<5))return -1;
    if(percent && percent!=(panel.current*100+FULL/2)/FULL) {
        unsigned target=(percent*FULL+50)/100;
        uint32_t actual;
        if(!read_index(PANEL,&actual) || actual!=panel.current || !write_level(target)) {
            panel.active=false;
            panel.failed=true;
            return -1;
        }
    }
    return (int)((panel.current*100+FULL/2)/FULL);
}
void pro113_panel_close(void) {
    if(panel.active && panel.writes) {
        uint32_t actual;
        if(!read_index(PANEL,&actual) || actual!=panel.current ||
           (actual!=panel.initial && !write_level(panel.initial)))panel.failed=true;
    }
    console_printf("pro113-gmux-end: initial=%u final=%u writes=%u restored=%u failed=%u\n",
        (uint64_t)panel.initial,(uint64_t)panel.current,(uint64_t)panel.writes,
        (uint64_t)(panel.active && !panel.failed && panel.current==panel.initial),(uint64_t)panel.failed);
    panel.active=false;
}
