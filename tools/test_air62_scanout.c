#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#define AIR62_SCANOUT_TEST 1
static uint32_t mock_read(unsigned);
#include "../kernel/src/air62_scanout.c"

volatile struct limine_framebuffer_request framebuffer_request;
volatile struct limine_memmap_request memmap_request;
static struct pci_device gpu={.device=2};
static unsigned maps,reads,frames;
static bool bad_gpu,off,broken,delay_fail,fail_map,fail_unmap,exists,saved;
static uint64_t now=1;
bool display_profile_is_air62_board(void){return true;}
const struct pci_device *pci_find_by_class(uint8_t c,uint8_t sub){assert(c==3&&!sub);return &gpu;}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t o){
    assert(p==&gpu);
    switch(o){
    case 0:return bad_gpu?0:0x0a268086;
    case 8:return 0x03000009;
    case 0x2c:return 0x011b106b;
    case 0x10:return MMIO|4;
    case 0x18:return APERTURE|12;
    default:assert(o==0x14||o==0x1c);return 0;
    }
}
uint16_t pci_read_config16(const struct pci_device *p,uint8_t o){assert(p==&gpu);return o==4?2:0;}
uint8_t pci_read_config8(const struct pci_device *p,uint8_t o){assert(p==&gpu&&o==0xd0);return 1;}
uint64_t vmm_current_address_space(void){return 1;}
uint64_t vmm_kernel_address_space(void){return 1;}
#define FB 0xffff8000a0000000ull
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa){
    assert(root==1);
    if(va>=FB && va<FB+5529600){*pa=APERTURE+(va-FB);return !(broken&&va==FB+4096);}
    assert(va>=WINDOW&&va<WINDOW+5*4096);
    unsigned i=(va-WINDOW)/4096;
    if(i>=maps)return false;
    *pa=MMIO+pages[i];return true;
}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags){
    assert(root==1&&!display_access_allowed()&&va==WINDOW+maps*4096&&pa==MMIO+pages[maps]);
    assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE));
    if(fail_map&&maps==2)return false;
    maps++;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *pa){
    assert(root==1&&maps&&!display_access_allowed());
    maps--;assert(va==WINDOW+maps*4096);*pa=MMIO+pages[maps];return !fail_unmap;
}
static uint32_t mock_read(unsigned reg){
    assert(maps==5&&!display_access_allowed());reads++;
    switch(reg){
    case 0x45400:case 0x45404:case 0x45408:case 0x4540c:return off?0:1u<<30;
    case 0x7f008:return 3u<<30;
    case 0x6f400:return 0x82010006;
    case 0x6f000:return (1599<<16)|1439;
    case 0x6f00c:case 0x6f010:return (929<<16)|899;
    case 0x6001c:return (1439<<16)|899;
    case 0x70180:return 0x98004400;
    case 0x70188:return 6144;
    case 0x70184:case 0x7019c:case 0x701a4:case 0x701ac:return 0;
    case 0x70040:return UINT32_MAX-2+6*frames++;
    default:assert(0);
    }
}
uint64_t timer_monotonic_us(void){return now;}
bool timer_delay_us(uint64_t us){assert(us==100000);now+=us;return !delay_fail;}
bool workspace_active(void){return true;}
bool fs_is_writable(const char *p){return !strcmp(p,"/work");}
bool fs_statfs(const char *p,struct fs_info *f){
    assert(fs_is_writable(p));f->block_size=512;f->blocks_available=100;return true;
}
const struct vfs_node *vfs_lookup(const char *p){
    assert(!strcmp(p,"/work/srvros-work/air62-scanout-0123456789abcdef.log"));
    return exists?(const struct vfs_node *)p:NULL;
}
bool fs_write_file(const char *p,const uint8_t *data,uint64_t n){
    assert(!vfs_lookup(p)&&!maps&&display_access_allowed());saved=true;
    return fwrite(data,1,n,stdout)==n;
}
bool workspace_sync(void){return saved;}
void console_write(const char *p){(void)p;}
void console_printf(const char *fmt,...){(void)fmt;}
static void check(bool panel,const char *why,unsigned expected){
    bool safe;
    struct survey s={0};
    reads=0;frames=0;
    assert(!strcmp(capture(&s,panel,&safe),why));
    assert(safe&&!maps&&display_access_allowed()&&reads==expected);
}
int main(int argc,char **argv){
    struct limine_framebuffer f={.address=(void *)FB,.width=1440,.height=900,.pitch=6144,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.green_mask_size=8,
        .blue_mask_size=8,.red_mask_shift=16,.green_mask_shift=8},*fp=&f;
    struct limine_framebuffer_response fr={.framebuffer_count=1,.framebuffers=&fp};
    struct limine_memmap_entry e={.base=APERTURE,.length=5529600,.type=LIMINE_MEMMAP_FRAMEBUFFER},*ep=&e;
    struct limine_memmap_response mr={.entry_count=1,.entries=&ep};
    framebuffer_request.response=&fr;memmap_request.response=&mr;
    check(false,"board",0);
    bad_gpu=true;check(true,"pci",0);bad_gpu=false;
    f.width=1366;check(true,"framebuffer",0);f.width=1440;
    broken=true;check(true,"framebuffer",0);broken=false;
    e.type=LIMINE_MEMMAP_USABLE;check(true,"framebuffer",0);e.type=LIMINE_MEMMAP_FRAMEBUFFER;
    assert(display_access_enter());check(true,"busy",0);display_access_leave();
    off=true;check(true,"route",1);off=false;
    delay_fail=true;check(true,"timer",25);delay_fail=false;
    const char id[]="0123456789abcdef";
    exists=true;assert(air62_scanout_observe(id,true)&&!saved);exists=false;
    reads=frames=0;
    if(argc>1){
        fail_map=!strcmp(argv[1],"map");fail_unmap=!strcmp(argv[1],"unmap");
        assert(!air62_scanout_observe(id,true)&&!display_access_allowed()&&!saved&&!maps);
    }else assert(air62_scanout_observe(id,true)&&saved&&reads==75&&frames==3);
}
