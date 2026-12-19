/* Execute the native read-only panel gate against two synthetic pages. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static uint32_t pipe_page[1024],mock_page[1024];
#define CAPTURE_VA ((uintptr_t)mock_page)
#define WAKE_VA ((uintptr_t)pipe_page-40960)
#define BOOT_SMI_START 0
#define INTEL_BOOT_OBSERVER 1
static unsigned mode,maps,reports;
static bool mapped;
static uint64_t time_us;
struct pci_device {unsigned bus,device,function;} gpu={0,2,0};
struct wake_adapter {bool mapped[15];} wake;
struct adapter {uint64_t cr3;const struct pci_device *gpu;};
struct x86_cache_snapshot {struct {unsigned physical_bits;} cpu;};
struct package_pci_snapshot {unsigned state,id,class_code,flags,pm,command;};
static struct {struct wake_adapter *wake;} joint={&wake};
static struct {unsigned plane,seed_smi;} air_boot={0x98000400,0};
static struct {bool complete,uncertain,owed,mapped;} pch={true,false,false,false};
static struct {struct {unsigned well_after[4];} sample[2];uint64_t mmio_base;} result;
static unsigned wake_pages[15]={[10]=0x70000};
static bool pch_exclusive(void){return mode!=1;}
static bool wake_mappings_bound(struct wake_adapter *a){return a==&wake && mode!=2;}
bool intel_early_clients_ready(void){return mode!=3;}
static bool hda_irq_off(void){return true;}
static bool vmm_diagnostic_sole_kernel_root(uint64_t root){return root==1;}
static bool display_access_allowed(void){return true;}
static bool display_present_handoff_idle(void){return true;}
static bool intel_vcs1_rolled_back(void){return mode!=4;}
static bool intel_vcs1_rtc_complete(void){return true;}
static bool joint_terminal(void){return mode==5;}
static bool air71_wake_recipe(void){return true;}
static bool intel_boot_check(unsigned n,const struct pci_device *d){return n==1 && d==&gpu;}
static unsigned bootstrap_smi_count(unsigned n){return n+(mode==6 && maps==2);}
#define config_read 0
static void package_pci_read(struct package_pci_snapshot *s,int c,void *p){
    assert(!c && p==&gpu);*s=(struct package_pci_snapshot){1,0x16268086,0x030000,1,mode==7?3:0,7};
}
static uint32_t pci_read_config32(const struct pci_device *p,unsigned off){
    assert(p==&gpu);return off==16?0xc0000004:off==20?0:0x011a106b;
}
static bool package_graphics_bar(unsigned lo,unsigned hi,unsigned cmd,uint64_t *base){
    *base=lo&~15u;return !hi && cmd==7;
}
static bool backing_range_reserved(uint64_t pa,unsigned size){return pa>=0xc0000000 && size==4096;}
static bool intel_cache_probe_edp_uc_page(uint64_t pa,unsigned off,uint64_t base){
    return mode!=8 && pa==base+off && (off==0x45000 || off==0x64000 || off==0x44000 || off==0x41000 || off==0x65000);
}
static bool intel_cache_probe_context(struct x86_cache_snapshot *s){s->cpu.physical_bits=39;return true;}
static bool vmm_virt_to_phys(uint64_t va,uint64_t *p){assert(va==CAPTURE_VA && p);return mapped;}
static bool map_page(struct adapter *a,unsigned i,uint64_t pa){
    assert(a->gpu==&gpu && !i && !mapped);mapped=true;maps++;
    memset(mock_page,0,sizeof mock_page);
    if(mode==9)return false;
    if(maps%6==2){
        mock_page[0]=1u<<31;
        assert(pa==0xc0064000);
        mock_page[0x800/4]=mode==10?UINT32_MAX:0;
        mock_page[0x840/4]=0x20000000;
    }else if(maps%6==3){
        assert(pa==0xc0041000);mock_page[0]=mode==18?UINT32_MAX:1u<<31;
    }else if(maps%6==4){
        assert(pa==0xc0065000);mock_page[0xc0/4]=mode==19?UINT32_MAX:0;
    }else if(maps%6==5){
        assert(pa==0xc0044000);
        mock_page[0x414/4]=mock_page[0x424/4]=UINT32_MAX;
        if(mode==20)mock_page[0x428/4]=UINT32_MAX;
    }else{
        assert(pa==0xc0045000);
        for(unsigned n=0;n<4;n++)mock_page[256+n]=result.sample[1].well_after[n];
        mock_page[0x100/4]=0x00120304;
        mock_page[0x104/4]=mode==16?UINT32_MAX:0;
        mock_page[0x200/4]=0x20000;
        mock_page[0x120/4]=12;
        mock_page[0x124/4]=13;
        mock_page[0x128/4]=14;
        mock_page[0x260/4]=mode==17 && maps==6?0:1;
        if(mode==11)mock_page[256]=0;
        mock_page[0x108/4]=mode==12 && maps==6?0:0x80000000;
    }
    return true;
}
static bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool write){
    assert(root==1 && va==CAPTURE_VA && pa && bits==39 && !write);return mode!=13;
}
static bool unmap_page(struct adapter *a,unsigned i){
    assert(a && !i && mapped);if(mode==14 || (mode==21 && maps==11))return false;
    mapped=false;return true;
}
static unsigned pci_device_count(void){return 26;}
static const struct pci_device *pci_device_at(unsigned i){return i==2?&gpu:NULL;}
static uint64_t vmm_current_address_space(void){return 1;}
static uint64_t timer_monotonic_us(void){return ++time_us;}
static bool timer_delay_us(unsigned us){time_us+=us;return mode!=15;}
static void console_printf(const char *fmt,...){
    reports++;if(mode)return;
    va_list args;va_start(args,fmt);
    for(;*fmt;fmt++){if(*fmt=='%'){fmt++;assert(*fmt=='u');printf("%lu",va_arg(args,uint64_t));}else putchar(*fmt);}
    va_end(args);
}
#include "../kernel/src/drivers/air71_display_power.inc"
int main(void){
    wake.mapped[10]=true;pipe_page[0x180/4]=air_boot.plane;
    result.mmio_base=0xc0000000;
    for(unsigned i=0;i<4;i++)result.sample[1].well_after[i]=i?0x40000000:0xc0000000;
    for(mode=0;mode<=21;mode++){
        bool pass=true;mapped=false;maps=reports=0;
        uint32_t f,p;
        assert(air71_pipe_sample(&f,&p)==(mode!=1 && mode!=2));
        bool safe=air71_display_power(&pass);
        assert(safe==(mode!=9 && mode!=14 && mode!=21) && safe==!mapped);
        assert(pass==(mode<3));
        if(pass)assert(maps==12 && reports==8);
        if(mode>=3 && mode<=8 && mode!=6)assert(!maps);
    }
}
