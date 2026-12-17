/* Model the two supervisor views and exercise the exact paired observation code. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <srvros/intel_display_capture.h>
#define SRVROS_INTEL_DISPLAY_HOST_TEST
#define CAPTURE_VA 0xffffc001f5000000ull
struct pci_device {unsigned bus,device,function,class_code,subclass;};
struct adapter {
    bool (*verify_pro121)(void);
    const struct pci_device *gpu,*pch;
    uint64_t cr3,physical[9];
    bool owned[9];
};
static const struct pci_device pci[]={{0,2,0,3,0},{0,31,0,6,1}};
const uint32_t intel_capture_pages[INTEL_CAPTURE_PAGES]={[0]=0x45000,[5]=0x70000};
static unsigned fault,maps,unmaps,reads;
static bool upload_boot_ok,live[9];
static uint64_t clock_us;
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
static bool map_page(struct adapter *a,unsigned i,uint64_t pa){
    assert(!live[i] && (i==0 || i==5));
    if(fault==5 && i==5)return false;
    a->physical[i]=pa;maps++;
    return live[i]=a->owned[i]=true;
}
static bool unmap_page(struct adapter *a,unsigned i){
    assert(live[i] && a->owned[i]);
    if(fault==6 && i==5)return false;
    live[i]=a->owned[i]=false;unmaps++;
    return true;
}
static bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool rw){
    unsigned i=(va-CAPTURE_VA)/4096;
    assert(root==4096 && bits==39 && !rw && live[i] && pa==0xc0000000ull+intel_capture_pages[i]);
    return true;
}
static bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *old){
    (void)old;assert(root==4096);
    return live[(va-CAPTURE_VA)/4096];
}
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
    case 0x70000:*value=fault==8?1646:clock_us*537/5440%1646;break;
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
    assert(pro121_upload_close() && reports==1);
    const char *reasons[]={NULL,"ring",NULL,"kernel-root","identity-field",
                           "map",NULL,"mode",NULL,"boot",NULL};
    for(fault=0;fault<=10;fault++) {
        reports=0;
        memset(&upload,0,sizeof(upload));memset(live,0,sizeof(live));
        maps=unmaps=reads=0;
        upload_boot_ok=fault!=9;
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
        assert(reports==(fault>0 && fault<10));
        if(reasons[fault])assert(upload.reason && !strcmp(upload.reason,reasons[fault]));
        if(fault==7)assert(upload.field==0x70188 && upload.value==0);
        if(fault==4)assert(upload.field==9);
        if(fault==5)assert(upload.field==UP_PIPE);
    }
    puts("Pro upload observer: PASS");
}
