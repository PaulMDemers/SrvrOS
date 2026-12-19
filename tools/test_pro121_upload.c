/* Model the two supervisor views and exercise the exact paired observation code. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <srvros/intel_display_capture.h>
#define SRVROS_INTEL_DISPLAY_HOST_TEST
#define SRVROS_PRO121_UPLOAD
#define SRVROS_PRO121_SCAN_PRESENT
#define CAPTURE_VA 0xffffc001f5000000ull
struct pci_device {unsigned bus,device,function,class_code,subclass;};
struct adapter {
    bool (*verify_pro121)(void);
    const struct pci_device *gpu,*pch;
    uint64_t cr3,physical[9];
    bool owned[9],desktop_upload;
};
static const struct pci_device pci[]={{0,2,0,3,0},{0,31,0,6,1}};
const uint32_t intel_capture_pages[INTEL_CAPTURE_PAGES]={[0]=0x45000,[5]=0x70000};
static unsigned fault,maps,unmaps,reads;
static bool upload_boot_ok,live[9];
static uint64_t clock_us;
static unsigned stamp_delay;
static bool timer_reference_ready(void){return true;}
static bool p121_ring_held(void){return fault!=1;}
static bool intel_bdw_bcs_port_sealed(void){return fault!=2;}
static bool laptop_pro121_identity(void){return true;}
static unsigned pci_device_count(void){return 2;}
static const struct pci_device *pci_device_at(unsigned i){return pci+i;}
static uint64_t vmm_kernel_address_space(void){return 4096;}
static uint64_t vmm_current_address_space(void){return fault==3?8192:4096;}
static bool identity(struct adapter *a,struct intel_capture_identity *id) {
    assert(a->gpu==pci && a->pch==pci+1);
    *id=(struct intel_capture_identity){.id=0x162b8086,.class_rev=0x03000009,
        .subsystem=0x013f106b,.pch=0x9cc38086,.command=7,.power_valid=1,
        .firmware_match=a->verify_pro121(),.mmio_safe=1,.bar={0xc0000004,0,0xb000000c,0}};
    if(fault==4)id->bar[0]=0;
    return true;
}
static bool backing_range_reserved(uint64_t pa,uint64_t bytes){
    assert(bytes==4096 && (pa==0xc0045000 || pa==0xc0070000));
    return true;
}
enum { INTEL_BOOT_OBSERVER=2,VMM_PAGE_NO_EXECUTE=4,VMM_PAGE_CACHE_DISABLE=8 };
static bool intel_boot_check(unsigned policy,const struct pci_device *device) {
    return policy==INTEL_BOOT_OBSERVER && device==pci;
}
static unsigned slot(uint64_t va) {
    assert(va==CAPTURE_VA+0x10000 || va==CAPTURE_VA+0x15000);
    return (va-CAPTURE_VA-0x10000)/4096;
}
static bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *old) {
    assert(root==4096);
    if(va>=CAPTURE_VA && va<CAPTURE_VA+4*4096) {
        *old=0xc1814000+(va-CAPTURE_VA); /* Live audio controller. */
        return true;
    }
    unsigned i=slot(va);
    *old=0xc0000000ull+intel_capture_pages[i];
    return live[i];
}
static bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags) {
    unsigned i=slot(va);
    assert(root==4096 && !live[i] && pa==0xc0000000ull+intel_capture_pages[i]);
    assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE));
    if(fault==5 && i==5)return false;
    maps++;
    return live[i]=true;
}
static bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *old) {
    unsigned i=slot(va);
    assert(vmm_virt_to_phys_in_space(root,va,old));
    if(fault==6 && i==5)return false;
    live[i]=false;unmaps++;
    return true;
}
static bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool rw){
    unsigned i=slot(va);
    assert(root==4096 && bits==39 && !rw && live[i] && pa==0xc0000000ull+intel_capture_pages[i]);
    return true;
}
#include "../kernel/src/drivers/intel_capture_pages.inc"
static uint64_t now(void *ctx){(void)ctx;return ++clock_us;}
static bool read_word(struct adapter *a,unsigned reg,uint32_t *value){
    assert(a->owned[reg<0x70000?0:5]);
    reads++;
    switch(reg) {
    case 0x45400:*value=0xc0000000;break;
    case 0x45404:case 0x45408:case 0x4540c:*value=0x40000000;break;
    case 0x70180:*value=0x98000400;break;
    case 0x70188:*value=fault==7?0:10240;break;
    case 0x7019c:case 0x701a4:case 0x701ac:*value=0;break;
    case 0x70000:
        *value=fault==8?1646:clock_us*537/5440%1646;
        clock_us+=stamp_delay;
        break;
    case 0x70040:*value=(clock_us*537/5440+46)/1646;break;
    default:assert(false);
    }
    return true;
}
static unsigned reports;
static void console_printf(const char *fmt,...) {
    if(strstr(fmt,"pro121-upload-check:"))reports++;
}
#include "../kernel/src/drivers/pro121_upload.inc"

int main(void) {
    /* Reproduce the old collision, then keep audio present for every test. */
    struct adapter boot={.cr3=4096,.gpu=pci};
    assert(!map_page(&boot,0,0xc0045000) && !maps && !unmaps);
    assert(pro121_upload_close() && reports==1);
    const char *reasons[]={NULL,"ring",NULL,"kernel-root","identity-field",
                           "map",NULL,"mode",NULL,"boot",NULL,"map","map"};
    for(fault=0;fault<=12;fault++) {
        reports=0;
        memset(&upload,0,sizeof(upload));memset(live,0,sizeof(live));
        maps=unmaps=reads=0;
        upload_boot_ok=fault!=9;
        if(fault==11)live[0]=true;
        if(fault==12)live[5]=true;
        pro121_upload_open();
        assert(upload.active==(fault==0 || fault==2 || fault==6 || fault==8 || fault==10));
        assert(!pro121_upload_begin(0,0,1,1,2) && !pro121_upload_begin(2559,0,2,1,1));
        unsigned n=pro121_upload_begin(0,0,2560,1600,1);
        clock_us+=4500;
        pro121_upload_end(n);
        if(fault==0) {
            assert(n==1 && reads==15 && upload.pair[0].post.line>400);
            assert(!upload.failed);
        }
        if(fault==2 || fault==8)assert(upload.failed);
        if(fault==10) {
            for(unsigned i=1;i<=UP_LIMIT;i++)pro121_upload_end(pro121_upload_begin(0,0,16,16,1));
            assert(upload.count==UP_LIMIT && upload.dropped==1);
        }
        assert(pro121_upload_close()==(fault!=6));
        assert(!upload.active && (maps==unmaps || fault==6));
        assert(reports==(fault>0 && fault!=10));
        if(fault==11)assert(live[0] && !maps && !unmaps);
        if(fault==12)assert(live[5] && maps==1 && unmaps==1);
        if(reasons[fault])assert(upload.reason && !strcmp(upload.reason,reasons[fault]));
        if(fault==7)assert(upload.field==0x70188 && upload.value==0);
        if(fault==4)assert(upload.field==9);
        if(fault==5)assert(upload.field==UP_PIPE);
    }
    memset(&upload,0,sizeof(upload));
    memset(live,0,sizeof(live));
    fault=0;
    assert(pro121_current_line()==-1);
    pro121_upload_open();
    clock_us=0;
    assert(pro121_current_line()==0);
    clock_us=10000;
    assert(pro121_current_line()==(int)(10001*537/5440));
    clock_us=10000;
    stamp_delay=5;
    assert(pro121_current_line()==-1 && !upload.failed);
    /* Frame counter advances at line 1600, separately from line wrap. */
    clock_us=16206;
    stamp_delay=3;
    assert(pro121_current_line()==-1 && !upload.failed);
    stamp_delay=0;
    assert(pro121_current_line()==1600);
    fault=7;
    assert(pro121_current_line()==-1 && upload.failed);
    fault=0;
    assert(pro121_current_line()==-1);
    assert(pro121_upload_close() && pro121_current_line()==-1);
    puts("Pro upload observer: PASS");
}
