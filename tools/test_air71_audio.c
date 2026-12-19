/* Standalone host harness for the exact Air7,1 PCH reader. */
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <srvros/pci.h>
#include <srvros/vmm.h>
#include <srvros/timer.h>
#include <srvros/console.h>
#include <srvros/audio.h>
#include <srvros/audio_abi.h>
#include <srvros/x86_cache.h>
#define SRVROS_INTEL_DISPLAY_HOST_TEST
#define IHG_CLOSED 4
static struct {struct {unsigned subsystem;} after;} result={{0x011a106b}};
static struct {bool restored;unsigned audio;} wake_census={true,4};
static struct {struct {struct {bool complete;} hda;unsigned state;} scope;struct mock_wake *wake;bool inspection;} joint={.scope.hda.complete=true};
static struct pci_device mock_pch={.device=27},other={0};
static _Alignas(4096) uint8_t mock_mmio[4096];
static bool mapped,writable;
static unsigned mode,maps,command=6;
static uint64_t clock_us=9000000;
#ifdef SRVROS_AIR71_D3HOT
static unsigned pmcsr,pm_writes,decode_writes;
static uint64_t quiet_until;
#endif
bool intel_early_clients_ready(void){return mode!=1;}
static bool hda_irq_off(void){return true;}
static bool air71_wake_recipe(void){return true;}
static bool backing_range_reserved(uint64_t pa,uint64_t size){return pa==0xc1614000 && size==16384;}
uint64_t pci_device_count(void){return 26;}
const struct pci_device *pci_device_at(uint64_t i){return i==7?&mock_pch:&other;}
uint32_t pci_read_config32(const struct pci_device *d,uint8_t off){
    assert(d==&mock_pch);
    switch(off){
    case 0:return 0x9ca08086;
    case 8:return 0x04030003;
    case 0x2c:return 0x72708086;
    case 16:return mode==2?0xc1610004:0xc1614004;
    case 20:return 0;
    default:assert(0);
    }
}
uint16_t pci_read_config16(const struct pci_device *d,uint8_t off){
#ifdef SRVROS_AIR71_D3HOT
    assert(clock_us>=quiet_until);
    if(off==0x54)return pmcsr;
#endif
    if(off==0x52){assert(d==&mock_pch);return mode==12?65535:mode>=20?51267:0x4003;}
    assert(d==&mock_pch && (off==4 || off==0x54));
    return off==4?command:mode==3?11:8;
}
uint8_t pci_read_config8(const struct pci_device *d,uint8_t off){assert(d==&mock_pch && off==0x50);return 1;}
void audio_status(struct srv_audio_status *s){s->state=mode==4?SRV_AUDIO_READY:0;}
void audio_stream_snapshot(struct srv_pcm_status *s,uint64_t *owner){assert(!s);*owner=mode==5;}
bool intel_cache_probe_context(struct x86_cache_snapshot *s){s->cpu.physical_bits=39;return mode!=6;}
bool x86_cache_page(const struct x86_cache_snapshot *s,uint64_t pa,unsigned index,unsigned *m,unsigned *p,unsigned *e){
    assert(s->cpu.physical_bits==39 && pa==0xc1614000 && index==2);*m=*p=*e=0;return true;
}
uint64_t vmm_current_address_space(void){return 4096;}
bool vmm_diagnostic_sole_kernel_root(uint64_t root){return root==4096;}
bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool write){
    assert(root==4096 && bits==39 && va==(uintptr_t)mock_mmio && pa==0xc1614000 && write==writable && mapped);return mode!=7;
}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa){assert(va==(uintptr_t)mock_mmio);*pa=0xc1614000;return mapped;}
bool vmm_map_page(uint64_t va,uint64_t pa,uint64_t flags){
    writable=!!(flags&VMM_PAGE_WRITABLE);
#ifdef TEST_CODEC
    assert(writable==(maps>=1));
    flags&=~VMM_PAGE_WRITABLE;
#else
    assert(!writable);
#endif
    assert(va==(uintptr_t)mock_mmio && pa==0xc1614000 && flags==(VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE));
    maps++;mapped=true;return true;
}
bool vmm_unmap_page(uint64_t va,uint64_t *pa){
    assert(mapped && va==(uintptr_t)mock_mmio);if(mode==8)return false;
    mapped=false;*pa=0xc1614000;return true;
}
#ifdef SRVROS_AIR71_CRST
static unsigned edges,acks,format;
static bool mock_delay(uint64_t delay);
uint64_t timer_monotonic_us(void){
    if(edges==2 && mode==220)clock_us+=10000;
    return clock_us;
}
bool timer_delay_us(uint64_t delay){return mock_delay(delay);}
#else
uint64_t timer_monotonic_us(void){return clock_us;}
bool timer_delay_us(uint64_t delay){clock_us+=delay;return true;}
#endif
void console_write(const char *s){fputs(s,stdout);}
void console_printf(const char *fmt,...){
    va_list ap;va_start(ap,fmt);
    while(*fmt){if(*fmt=='%'){assert(*++fmt=='u');printf("%llu",(unsigned long long)va_arg(ap,uint64_t));}
        else putchar(*fmt);
        fmt++;}
    va_end(ap);
}
#include "../kernel/src/drivers/air71_audio.inc"
#ifdef TEST_CODEC
#include "test_air71_codec.inc"
#elif defined(TEST_PCH)
#include "test_air71_pch.inc"
#elif defined(TEST_LINK)
int main(void){
    mock_mmio[0]=1;mock_mmio[1]=0x44;mock_mmio[8]=1;
    mock_mmio[0x4e]=mock_mmio[0x5e]=0x42;mock_mmio[0x5a]=1;
    mock_mmio[0x62]=0x1f;mock_mmio[0x61]=5;mock_mmio[0x64]=0x33;
    mock_mmio[0xc]=1;mock_mmio[0xe]=3;mock_mmio[0x68]=2;
    mock_mmio[0x40]=16;mock_mmio[0x82]=32;mock_mmio[0x83]=4;
    mock_mmio[0x92]=1;mock_mmio[0x98]=64;
    assert(air71_audio_audit() && !mapped);
    assert(mock_mmio[0xe]==3 && mock_mmio[0x68]==2);
    mock_mmio[0x68]=3;assert(air71_audio_audit() && !mapped);
    mock_mmio[0x68]=0;assert(air71_audio_audit() && !mapped);
    mock_mmio[0x68]=2;mock_mmio[0x4c]=2;assert(air71_audio_audit() && !mapped);
    mode=12;assert(air71_audio_audit() && !mapped);
    mode=0;mock_mmio[8]=0;assert(air71_audio_audit() && !mapped);
}
#else
int main(void){
    mock_mmio[1]=0x44;
    mock_mmio[8]=1;
    for(mode=0;mode<=11;mode++){
        maps=0;mapped=false;clock_us=9000000;
        if(mode==9)mock_mmio[8]=0;
        if(mode==10){mock_mmio[8]=1;mock_mmio[0x80]=2;mock_mmio[0x4c]=2;}
        if(mode==11)mock_mmio[1]=0;
        printf("mode=%u\n",mode);
        assert(air71_audio_audit()==(mode!=8));
        assert(mapped==(mode==8));
        assert(maps==(mode==0 || mode>=7));
    }
}
#endif
