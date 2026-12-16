#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_LAPTOP_PROBE_HOST_TEST
#include "../kernel/src/drivers/laptop_probe.c"
static bool match=true;
static unsigned reads;
static bool complete,refused,reported;
static struct pci_device devices[]={
 {.vendor_id=0x8086,.device_id=0x0a26,.device=2,.class_code=3},
 {.vendor_id=0x8086,.device_id=0x9c43,.device=31,.class_code=6,.subclass=1}};
static struct acpi_table_info tables[]={
 {.signature="DSDT",.physical_address=1,.length=31777},
 {.signature="ECDT",.physical_address=2,.length=83},
 {.signature="FACP",.physical_address=3,.length=244}};
uint64_t pci_device_count(void){return 2;}
const struct pci_device *pci_device_at(uint64_t i){assert(i<2);return devices+i;}
uint64_t acpi_table_count(void){return 3;}
const struct acpi_table_info *acpi_table_at(uint64_t i){assert(i<3);return tables+i;}
void *pmm_phys_to_virt(uint64_t a){assert(a>=1&&a<=3);return (void *)(uintptr_t)a;}
bool laptop_air61_power_resources(uint16_t gpu,uint16_t pch,const uint8_t *d,size_t dn,const uint8_t *e,size_t en,const uint8_t *f,size_t fn){
 assert((uintptr_t)d==1&&dn==31777&&(uintptr_t)e==2&&en==83&&(uintptr_t)f==3&&fn==244);
 return match&&gpu==0x0a26&&pch==0x9c43;
}
bool laptop_air71_power_resources(uint16_t gpu,uint16_t pch,uint32_t sub,const uint8_t *d,size_t dn,const uint8_t *e,size_t en,const uint8_t *f,size_t fn){
 assert((uintptr_t)d==1&&dn==35034&&(uintptr_t)e==2&&en==83&&(uintptr_t)f==3&&fn==244);
 return match&&gpu==0x1626&&pch==0x9cc3&&sub==0x011a106b;
}
static uint8_t read8(uint16_t port){
 assert(port==0x66||(port>=0x1880&&port<0x18a0));reads++;return 0;
}
static uint16_t read16(uint16_t port){assert(port==0x1800||port==0x1802||port==0x1804);reads++;return 0;}
void console_write(const char *s){if(strstr(s,"complete reads=36 writes=0"))complete=true;if(strstr(s,"reads=4 writes=0 mappings=0"))reported=true;if(strstr(s,"REFUSED"))refused=true;}
void console_printf(const char *fmt,...){(void)fmt;}
/* The shared Air6 DSDT must never turn an Air6,2 probe into a provider. */
static bool air62 = true, occupied, fail_second;
static unsigned mapped, samples, binds;
static bool admitted,change,allow_bind;
static const uint64_t window = 0xffffc001f3100000ull;
bool display_profile_is_air62(void) { return air62; }
bool laptop_air61_display_match(uint16_t gpu,uint16_t pch,const uint8_t *d,size_t n) {
    return !air62 && gpu==0x0a26 && pch==0x9c43 && (uintptr_t)d==1 && n==31777;
}
bool laptop_air62_probe_match(uint16_t gpu,uint16_t pch,uint32_t sub,const uint8_t *d,size_t n) {
    return match && air62 && gpu==0x0a26 && pch==0x9c43 && sub==0x011b106b && (uintptr_t)d==1 && n==31777;
}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t offset) {
    assert(p==devices && offset==0x2c); return p->device_id==0x1626 ? 0x011a106b : 0x011b106b;
}
uint16_t pci_read_config16(const struct pci_device *p,uint8_t offset) {
    assert(p==devices && offset==4); return 2;
}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa) {
    assert(pa && (va==window || va==window+4096)); return occupied;
}
bool vmm_map_page(uint64_t va,uint64_t pa,uint64_t flags) {
    assert(mapped<2 && va==window+4096*mapped);
    assert(pa==0xb0000000u+(mapped ? 0xc8000 : 0x48000));
    assert(flags==(VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE|((mapped && (!air62 || (admitted && samples==4)))?VMM_PAGE_WRITABLE:0)));
    if(mapped && fail_second) return false;
    mapped++; return true;
}
bool vmm_unmap_page(uint64_t va,uint64_t *pa) {
    assert(!pa && mapped && va==window+4096*(mapped-1)); mapped--; return true;
}
static uint32_t air6_read(uint64_t va) {
    const unsigned offsets[]={0x250,0x254,0x1250,0x1254};
    assert(mapped==2 && samples<8 && va==window+offsets[samples%4]);
    if(admitted) {
        const uint32_t pwm[]={0,0,0xc0000000u,(2777u<<16)|1400};
        unsigned i=samples++;
        return pwm[i%4]+(change && i==7);
    }
    return ++samples;
}
struct laptop_backlight laptop_backlight_decode(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    if(admitted) return (struct laptop_backlight){1400,2777,2};
    assert(a==1 && b==2 && c==3 && d==4); return (struct laptop_backlight){0};
}
bool backlight_bind_profile(struct backlight_io io,enum backlight_profile profile) {
    if(air62) {assert(admitted && profile==BACKLIGHT_AIR6_2 && io.write_duty && samples==8);binds++;return allow_bind;}
    assert(!air62 && profile==BACKLIGHT_AIR6_1 && io.write_duty); binds++; return false;
}
int backlight_percent(unsigned value) { (void)value; assert(0); return -1; }
static void check_air6_display(void) {
    devices[0].bar[0]=0xb0000004;
    assert(air6_display_probe(true) && !mapped && !samples && !binds);
    match=false;
    assert(air6_display_probe(false) && !mapped && !samples);
    match=true;
    devices[0].bar[0]=0xb0000001; /* I/O BAR */
    assert(air6_display_probe(false) && !mapped && !samples);
    devices[0].bar[0]=0xb0001004; /* Not aligned to the captured aperture */
    assert(air6_display_probe(false) && !mapped && !samples);
    devices[0].bar[0]=0xb0000004;
    occupied=true;
    assert(air6_display_probe(false) && !mapped && !samples);
    occupied=false; fail_second=true;
    assert(air6_display_probe(false) && !mapped && !samples);
    fail_second=false;
    assert(air6_display_probe(false) && !mapped && samples==4 && !binds && reported);
    samples=0;
    struct air62_pwm_sample sample=laptop_air62_brightness_start();
    assert(sample.sampled && !sample.bound && sample.released && !mapped && !binds && samples==4);
    admitted=true;change=true;samples=0;
    sample=laptop_air62_brightness_start();
    assert(!sample.bound && sample.released && !mapped && samples==8 && !binds);
    change=false;samples=0;sample=laptop_air62_brightness_start();
    assert(!sample.bound && sample.released && !mapped && binds==1);
    allow_bind=true;samples=0;sample=laptop_air62_brightness_start();
    assert(sample.bound && !sample.released && mapped==2 && binds==2);
    assert(laptop_air62_brightness_release() && !mapped);
    admitted=false;binds=0;
    air62=false; samples=0;
    assert(air6_display_probe(true) && samples==4 && binds==1);
    puts("Air6 probe: PASS read-only Air6,2, cleanup, refusal and Air6,1 provider separation");
}
int main(void){
 check_air6_display();
 match=false;laptop_battery_preflight(false);assert(refused&&!reads&&!complete);
 match=true;refused=false;laptop_battery_preflight(false);assert(reads==36&&complete&&!refused);
 reads=0;complete=false;devices[1].bus=1;laptop_battery_preflight(false);assert(refused&&!reads&&!complete);
 devices[1].bus=0;devices[0].device_id=0x1626;devices[1].device_id=0x9cc3;tables[0].length=35034;
 match=false;refused=false;laptop_battery_preflight(true);assert(refused&&!reads&&!complete);
 match=true;refused=false;laptop_battery_preflight(true);assert(reads==36&&complete&&!refused);
 puts("battery-preflight: PASS refused identities perform zero reads; admitted capture reads only passive ports");
}
