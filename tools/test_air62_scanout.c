#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define AIR62_SCANOUT_TEST 1
static uint32_t mock_read(unsigned);
#include "../kernel/src/air62_scanout.c"

volatile struct limine_framebuffer_request framebuffer_request;
volatile struct limine_memmap_request memmap_request;
static struct pci_device gpu={.device=2};
static unsigned maps,reads,frames,extra,visits;
static const char *mode="";
static bool scenario(const char *value){return !strcmp(mode,value);}
static struct pci_device host,pch={.device=31};
void *kmalloc(size_t size){assert(size==2097152);return scenario("scratch")?NULL:malloc(size);}
void kfree(void *p){free(p);}
uint64_t pmm_free_frames(void){return 8192;}
bool pmm_frames_have_tag(uint64_t pa,uint64_t n,enum pmm_frame_tag tag){
    assert(pa==CHUNK&&n==4096&&tag==PMM_FRAME_FREE);
    return !scenario("ram");
}
static bool bad_gpu,off,broken,delay_fail,fail_map,fail_unmap,exists,saved;
static uint64_t now=1;
bool display_profile_is_air62_board(void){return true;}
const struct pci_device *pci_find_by_class(uint8_t c,uint8_t sub){if(c==6)return sub?&pch:&host;assert(c==3&&!sub);return &gpu;}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t o){
    if(p==&pch){assert(!o);return 0x9c438086;}
    if(p==&host){
        if(!o)return 0x0a048086;
        if(o==0xb0)return 0x80000000;
        if(o==0xb4)return 0x84000000;
        assert(o==0xbc);return 0x88000000;
    }
    assert(p==&gpu);
    if(o==0x5c)return 0x80000000;
    switch(o){
    case 0:return bad_gpu?0:0x0a268086;
    case 8:return 0x03000009;
    case 0x2c:return 0x011b106b;
    case 0x10:return MMIO|4;
    case 0x18:return APERTURE|12;
    default:assert(o==0x14||o==0x1c);return 0;
    }
}
uint16_t pci_read_config16(const struct pci_device *p,uint8_t o){if(o==0x50)return scenario("bridge")?8:0x208;assert(p==&gpu);return o==4?2:0;}
uint8_t pci_read_config8(const struct pci_device *p,uint8_t o){assert(p==&gpu&&o==0xd0);return 1;}
uint64_t vmm_current_address_space(void){return 1;}
uint64_t vmm_kernel_address_space(void){return 1;}
#define FB 0xffff8000a0000000ull
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa){
    assert(root==1);
    if(va>=FB && va<FB+5529600){*pa=APERTURE+(va-FB);return !(broken&&va==FB+4096);}
    assert(va>=WINDOW&&va<WINDOW+6*4096);
    unsigned i=(va-WINDOW)/4096;
    if(i>=maps)return false;
    *pa=MMIO+(i==5?extra:pages[i]);return true;
}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags){
    if(maps==5){
        extra=pa-MMIO;
        assert(extra==0x100000||extra==0x101000||(extra>=0x200000&&extra<0x400000));
    }
    assert(root==1&&!display_access_allowed()&&va==WINDOW+maps*4096&&pa==MMIO+(maps==5?extra:pages[maps]));
    assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE));
    if(fail_map&&maps==2)return false;
    maps++;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *pa){
    assert(root==1&&maps&&!display_access_allowed());
    maps--;assert(va==WINDOW+maps*4096);*pa=MMIO+(maps==5?extra:pages[maps]);return !fail_unmap && !(maps==5 && scenario("retire"));
}
static uint32_t mock_read(unsigned reg){
    assert(!display_access_allowed());reads++;
    if(maps==6){
        assert((reg&~4095u)==extra);
        if(reg==0x101000)return 0;
        if(reg<0x100100)return reg==0x100000?1:reg==0x100004?0xfff02f:0;
        assert(reg>=0x200000);
        unsigned index=(reg-0x200000)/4;
        if(!index)visits++;
        if(index==TABLE_WORDS-1 && scenario("change") && visits==2)return 2;
        if(index==TABLE_WORDS-1 && scenario("alias"))return CHUNK+1;
        if(index==SLOT+2*STEP-1 && scenario("occupied"))return 2;
        if(index==1355 && scenario("front"))return 0;
        if(index>=TILE_PAGES && scenario("mixed")){
            if(index>=SLOT && index<SLOT+STEP)return 0x80000001;
            if(index>=SLOT+STEP && index<SLOT+2*STEP)return 0x00000002;
            if(index==42*STEP)return 0x80000011;
            if(index==43*STEP)return 0x81000801;
        }
        if(index>=TILE_PAGES && scenario("repeat"))return 0x80000001;
        if(index>=TILE_PAGES && scenario("fragment"))return index%(TILE_PAGES+1)==0?2:0;
        if(index>=TILE_PAGES && scenario("edges")){
            if(index>=32*STEP && index<33*STEP)return 0;
            if(index>=127*STEP && index<129*STEP)return 0;
            if(index>=TABLE_WORDS-STEP)return 0;
            return 2;
        }
        return index<TILE_PAGES?0x80000001+index*4096:0;
    }
    assert(maps==5);
    switch(reg){
    case 0x45000:return 0;
    case 0x45400:return off?0:0xc0000000;
    case 0x45404:case 0x45408:case 0x4540c:return off?0:1u<<30;
    case 0x7f008:return 0xc0000018;
    case 0x6f400:return 0x82200000;
    case 0x6f000:return (1599<<16)|1439;
    case 0x6f00c:case 0x6f010:return (925<<16)|899;
    case 0x6001c:return (1439<<16)|899;
    case 0x70180:return 0xd8004400;
    case 0x70188:return 6144;
    case 0x70184:case 0x7019c:case 0x701a4:case 0x701ac:return 0;
    case 0x70040:return UINT32_MAX-2+6*frames++;
    default:assert(0);
    }
}
uint64_t timer_monotonic_us(void){return now++;}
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
    assert(!strcmp(capture(&s,panel,&safe,NULL,NULL),why));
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
    exists=true;assert(air62_scanout_observe(id,true,false,false)&&!saved);exists=false;
    reads=frames=0;
    if(argc>1)mode=argv[1];
    bool ggtt=argc==3 && !strcmp(argv[2],"ggtt");
    if(argc>1&&!scenario("map")&&!scenario("unmap")){
        struct limine_memmap_entry ram={.base=CHUNK,.length=2*CHUNK,.type=LIMINE_MEMMAP_USABLE};
        struct limine_memmap_entry reserved={.base=0x80000000,.length=0x2000000,.type=LIMINE_MEMMAP_RESERVED};
        struct limine_memmap_entry *entries[]={ep,&ram,&reserved};
        mr.entry_count=scenario("reservation")?2:3;mr.entries=entries;
        if(scenario("retire")){
            assert(!air62_scanout_observe(id,true,true,ggtt)&&!display_access_allowed()&&!saved&&!maps);
        }else assert(air62_scanout_observe(id,true,true,ggtt)&&saved&&display_access_allowed()&&!maps);
    }else if(argc>1){
        fail_map=!strcmp(argv[1],"map");fail_unmap=!strcmp(argv[1],"unmap");
        assert(!air62_scanout_observe(id,true,false,false)&&!display_access_allowed()&&!saved&&!maps);
    }else assert(air62_scanout_observe(id,true,false,false)&&saved&&reads==75&&frames==3);
}
