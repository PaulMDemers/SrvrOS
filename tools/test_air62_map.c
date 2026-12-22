/* Drive the dedicated kernel path with a simulated Air6,2 controller.
 * Use the real display lease, wake, park, bind and restoration code. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define AIR62_MAP_TEST 1
#define AIR62_SCANOUT_TEST 1
#define SRVROS_AIR62_REHEARSE 1
#define SRVROS_PLATFORM_HOST_TEST 1
static uint32_t mock_read(unsigned);
static uint32_t mock_firmware(unsigned);
#include "../kernel/src/air62_scanout.c"

volatile struct limine_framebuffer_request framebuffer_request;
volatile struct limine_memmap_request memmap_request;
static struct pci_device gpu={.device=2},host,pch={.device=31};
static const char *fault;
static bool scenario(const char *s){return !strcmp(fault,s);}
static uint32_t table[TABLE_WORDS],dma[PRIVATE_RUNS*HSW_COPY_BYTES/4];
static unsigned pinned;
static bool irq_off,awake,parked,saved;
static unsigned stores,invalidates,passes,reserve_checks;
static uint32_t external;
static uint64_t ticks=1;
static uint64_t mappings[64],attrs[64];

bool display_profile_is_air62_board(void){return true;}
#ifdef SRVROS_AIR62_PRESENT
static uint32_t staging[1440*900+1024];
static uint64_t root_now=1;
static bool client_root,held,freed;
#else
bool display_present_handoff_idle(void){return true;}
#endif
unsigned intel_boot_policy(void){return INTEL_BOOT_BLOCKED;}
unsigned intel_boot_claimed_client(void){return scenario("owner");}
bool timer_reference_ready(void){return true;}
uint64_t timer_monotonic_us(void){return ticks++;}
bool timer_delay_us(uint64_t us){ticks+=us;return true;}
static uint64_t disable_irqs(void){assert(!irq_off);irq_off=true;return 1;}
static void restore_irqs(uint64_t f){assert(irq_off&&f);irq_off=false;}
static bool cache_check(bool first){
    /* vmm_kernel_dma_alias refuses walks with interrupts enabled. */
    if(rh_pa && !irq_off)return false;
#ifdef SRVROS_AIR62_PRESENT
    if(sessions.number>1 && (first || scenario("again-cache")))return false;
#endif
    return first||!scenario("cache");
}
void *kmalloc(size_t size){return malloc(size);}
void kfree(void *ptr){free(ptr);}
uint64_t pmm_free_frames(void){return 943057;}
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag){
    if(tag==PMM_FRAME_RESERVED) {
        assert(pa==external && count==1267);
        reserve_checks++;
        return !scenario("reserved") && !(scenario("after-pin")&&reserve_checks==2) &&
            !(scenario("before-wake")&&reserve_checks==3) && !(scenario("after-restore")&&reserve_checks==4);
    }
    if(tag==PMM_FRAME_DMA)return pa>=0x10000000 && pa<0x10000000+pinned*CHUNK &&
        !(pa%CHUNK) && count==HSW_SLOT_PAGES;
    return tag==PMM_FRAME_FREE&&!pinned;
}
uint64_t pmm_alloc_frames_above_tagged(uint64_t count,uint64_t pa,enum pmm_frame_tag tag){
    assert(pinned<PRIVATE_RUNS&&count==HSW_SLOT_PAGES&&pa==0x10000000+pinned*CHUNK&&tag==PMM_FRAME_DMA);
    if(pinned==1&&scenario("second"))return 0;
    pinned++;return pa;
}
void *pmm_phys_to_virt(uint64_t pa){
#ifdef SRVROS_AIR62_PRESENT
    if(pa==0x30000000)return staging;
#endif
    assert(pa>=0x10000000 && pa<0x10000000+pinned*CHUNK && !(pa%CHUNK));
    return dma+(pa-0x10000000)/CHUNK*(HSW_COPY_BYTES/4);
}
const struct pci_device *pci_find_by_class(uint8_t c,uint8_t sub){return c==6?(sub?&pch:&host):&gpu;}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t off){
    if(p==&pch)return 0x9c438086;
    if(p==&host){
        if(!off)return 0x0a048086;
        if(off==0xb0)return 0x8da00000;
        if(off==0xb4)return 0x8d800000;
        assert(off==0xbc);return 0x8fa00000;
    }
    switch(off){
    case 0:return 0x0a268086;
    case 8:return 0x03000009;
    case 0x2c:return 0x011b106b;
    case 0x10:return MMIO|4;
    case 0x18:return APERTURE|12;
    case 0x5c:return 0x8da00000;
    case 0xfc:return 0x8cd18190;
    case 0xe8:return 0x8000;
    default:assert(off==0x14||off==0x1c);return 0;
    }
}
uint16_t pci_read_config16(const struct pci_device *p,uint8_t o){(void)p;return o==0x50?0x209:o==4?2:0;}
uint8_t pci_read_config8(const struct pci_device *p,uint8_t o){assert(p==&gpu&&o==0xd0);return 1;}
#ifdef SRVROS_AIR62_PRESENT
uint64_t vmm_current_address_space(void){return root_now;}
#else
uint64_t vmm_current_address_space(void){return 1;}
#endif
uint64_t vmm_kernel_address_space(void){return 1;}
#ifndef SRVROS_AIR62_PRESENT
bool vmm_diagnostic_sole_kernel_root(uint64_t root){return irq_off&&root==1;}
#endif
#define FB 0xffff8000a0000000ull
static unsigned index_of(uint64_t va){assert(va>=WINDOW&&va<WINDOW+64*4096);return (va-WINDOW)/4096;}
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa){
    assert(root==1);
    if(va>=FB&&va<FB+5529600){*pa=APERTURE+(va-FB);return true;}
    *pa=mappings[index_of(va)];return *pa!=0;
}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags){
    unsigned i=index_of(va);
    assert(root==1&&!display_access_allowed()&&!mappings[i]&&(flags&VMM_PAGE_NO_EXECUTE));
#ifdef SRVROS_AIR62_FLIP
    if(pa==MMIO+0x70000)assert(!!(flags&VMM_PAGE_WRITABLE)==(va==HSW_WAKE_VA+11*4096));
    else
#endif
    if(flags&VMM_PAGE_WRITABLE)
        assert(pa==MMIO+0xa000 || pa==MMIO+0x22000 || pa==MMIO+0x250000 ||
               pa==MMIO+0x251000 || pa==MMIO+0x101000 ||
               (PRIVATE_SLOTS==2 && (pa==MMIO+0x252000 || pa==MMIO+0x253000)));
    mappings[i]=pa;attrs[i]=flags;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *pa){
    unsigned i=index_of(va);assert(root==1&&mappings[i]);
    *pa=mappings[i];mappings[i]=0;return true;
}
bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool wr){
    unsigned i=index_of(va);assert(root==1&&bits==39&&irq_off);
    return mappings[i]==pa&&attrs[i]==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(wr?VMM_PAGE_WRITABLE:0));
}
static uint32_t mock_firmware(unsigned i){return scenario("firmware")?1:fw_expected[i];}
#ifdef SRVROS_AIR62_FLIP
static uint32_t surface,live,counter=7;
static uint32_t frame_pixel(unsigned i){
    assert(i<1536*900 && i%1536<1440 && !display_access_allowed());
    return i+1+(scenario("changed") && pixel_checks==1 && i==899*1536+1439);
}
static uint32_t flip_read(unsigned off){return mock_read(off);}
static uint32_t flip_original(unsigned i){assert(i<HSW_SLOT_PAGES);return table[i];}
static void flip_store(uint32_t to){
    assert(awake&&parked&&irq_off&&stores==RH_TOTAL&&invalidates==1);
#ifdef SRVROS_AIR62_PRESENT
    assert(root_now==1 && broker_callback && held && live==surface && live!=to);
    if(to){
        assert(to==FLIP_PRIVATE+(motion_draws%2)*CHUNK);
        const uint32_t *p=dma+(motion_draws%2)*(HSW_COPY_BYTES/4);
        /* Check full images at both ends of a long history rollover. */
        if(scenario("sustain") && motion_draws>=3 && motion_draws<MOTION_N-1) {
            surface=to;
            return;
        }
        for(unsigned y=0;y<904;y++)for(unsigned x=0;x<1536;x++){
            unsigned off=(y&~7u)*1536+(x&~127u)*8+y%8*128+x%128;
            assert(p[off]==(x<1440&&y<900?staging[y*1440+x]:0));
        }
    }
#elif defined(SRVROS_AIR62_MOTION)
    unsigned n=flip_arms-1;
    assert(n<=180 && live==surface && to!=live && to==(n==180?0:0x14000000+(n%2)*CHUNK));
    if(to && (scenario("ok") || n==1)){
        const uint32_t *pixels=dma+(n%2)*(HSW_COPY_BYTES/4);
        unsigned phase=n%120,left=12+22*(phase<60?phase:120-phase);
        for(unsigned y=0;y<904;y++)for(unsigned x=0;x<1536;x++){
            unsigned dx=x-left,off=(y&~7u)*1536+(x&~127u)*8+(y%8)*128+x%128;
            uint32_t want=x>=1440||y>=900?0:dx>=96?0x00383e:dx<8||dx>=88?0xffffff:0xff8018;
            assert(pixels[off]==want);
        }
    }
    if(n==79 && scenario("guard"))dma[HSW_COPY_BYTES/4+TILE_PAGES*1024]^=1;
    if(n==79 && scenario("pte"))table[SLOT+STEP+22]^=4096;
#else
    assert(flip_arms<=2 && to==(flip_arms==1?FLIP_PRIVATE:0) && live==surface);
    if(to){
        for(unsigned i=0;i<TILE_PAGES*1024;i++){
            unsigned y=i/12288*8+(i/128)%8,x=i/1024%12*128+i%128;
            assert(dma[i]==(y<900&&x<1440?y*1536+x+1:0));
        }
    }
#endif
    if(!scenario("posting"))surface=to;
}
static bool flip_pause(void){
    if(scenario("stall"))return false;
    if(flip_arms==80 && scenario("lost"))live=0x1c000000;
    /* Register reads also advance the simulated clock. Count from the
     * arm frame so a boundary between polls still latches the request. */
    unsigned before=flip_first[(flip_arms-1)%FLIP_N];
    if((scenario("late") || scenario("sustain")) && flip_arms==(RH_SLOTS==2 && FLIP_N>181?3:80))before++;
    ticks+=100;
    if(ticks*60/1000000>before && live!=surface && !scenario("miss") &&
       !(scenario("stuck")&&!surface)){
        live=surface;
        counter+=scenario("jump")?2:1;
    }
    return true;
}
#endif
static uint32_t mock_read(unsigned off){
    assert(!display_access_allowed());
    if(off>=0x200000){
        assert(mappings[5]==MMIO+(off&~4095u));
        unsigned i=(off-0x200000)/4;
        if(!i)passes++;
        if(i==TABLE_WORDS-1&&((passes==3&&scenario("journal"))||(passes==4&&scenario("post"))))return 2;
        return table[i];
    }
    if(off==0x101000)return 0;
    if(off>=0x100000&&off<0x100100)return off==0x100000?1:off==0x100004?0xfff02f:0;
    switch(off){
    case 0x45000:return 0x16661056;
    case 0x45400:return 0xc0000000;
    case 0x45404:case 0x45408:case 0x4540c:return 0x40000000;
    case 0x7f008:return 0xc0000018;
    case 0x6f400:return 0x82200000;
    case 0x6f000:return 0x063f059f;
    case 0x6f00c:case 0x6f010:return 0x039d0383;
    case 0x6001c:return 0x059f0383;
    case 0x70180:return 0xd8004400;
    case 0x70188:return 6144;
#ifdef SRVROS_AIR62_FLIP
    case 0x7019c:return surface;
    case 0x701ac:return live;
    case 0x70044:
        if(scenario("drift") && confirmed_count==9)return 10;
        return scenario("wrap")?UINT32_MAX:counter;
#endif
    case 0x70040:return ticks*60/1000000;
    case 0x60400:case 0x61400:case 0x62400:return 0x30000;
    case 0x68080:return 0x800000;
    case 0x64000:return 0x80000011;
    case 0x64400:return 0x80;
    case 0x41000:return scenario("route")?1:0x80002900;
    default:return 0;
    }
}
static uint32_t wake_read(unsigned off){
    assert(irq_off);
    if(off==HSW_REQ)return awake;
    if(off==HSW_ACK)return awake&&!scenario("timeout");
    if(off==HSW_THREAD)return 0;
    if(off>=0x40000&&off!=0x120000&&off!=0x120008)return mock_read(off);
    assert(awake);
    switch(off){
    case 0x120008:return 63;
    case 0x2209c:return 0x200;
    case 0x22030:case 0x22074:return 0x760;
    case 0x22034:return scenario("busy")?0x758:0x760;
    case 0x22038:return 0x1ef0000;
    case 0x2203c:return parked&&!scenario("park")?0xf000:0xf001;
    default:return 0;
    }
}
static void request_bit(bool on){assert(irq_off&&on!=awake);awake=on;}
static void hsw_disable_bcs(void){assert(awake&&!parked&&irq_off);parked=true;}
static uint32_t rh_read(unsigned i){assert(i/STEP<RH_SLOTS&&i%STEP<HSW_SLOT_PAGES&&awake&&parked&&irq_off);return table[SLOT+i];}
static void rh_store(unsigned i,uint32_t word){
    assert(pinned&&irq_off&&awake&&parked&&i/STEP<RH_SLOTS&&i%STEP<TILE_PAGES);
#ifdef SRVROS_AIR62_PRESENT
    if(stores>=RH_TOTAL)assert(!client_root && !live && !surface && counter==desk.initial+flip_latches && desk.clean);
#elif defined(SRVROS_AIR62_FLIP)
    if(stores>=RH_TOTAL)assert(!live&&!surface&&counter==7+FLIP_N&&flip_latches==FLIP_N);
#endif
    unsigned j=stores<RH_TOTAL?stores:2*RH_TOTAL-1-stores;
    assert(i==j/TILE_PAGES*STEP+j%TILE_PAGES);
    assert(word==(stores<RH_TOTAL?0x10000001+4096*i:0x8da00001));
    stores++;
    if((scenario("bind")&&stores==100)||(scenario("restore")&&stores==RH_TOTAL+644))return;
    table[SLOT+i]=word;
}
static bool rh_invalidate(void){assert(stores==++invalidates*RH_TOTAL);return !scenario("invalidate");}
void platform_test_hsw_endpoint_start(void){}
bool workspace_active(void){return true;}
bool fs_is_writable(const char *p){return !strcmp(p,"/work");}
bool fs_statfs(const char *p,struct fs_info *f){(void)p;f->block_size=512;f->blocks_available=100;return true;}
const struct vfs_node *vfs_lookup(const char *p){
#ifdef SRVROS_AIR62_PRESENT
    if(scenario("repeat-boot") && !strcmp(p,"/work/srvros-work/air62-scanout-0123456789abcdef.log"))
        return (const struct vfs_node *)p;
#endif
    (void)p;return NULL;
}
bool fs_write_file(const char *p,const uint8_t *data,uint64_t size){
#ifdef SRVROS_AIR62_PRESENT
    if(scenario("repeat-boot")) {
        assert(!strcmp(p,"/work/srvros-work/air62-scanout-0123456789abcdef-b0002.log"));
    } else if(sessions.number>1) {
        char name[80];
        snprintf(name,sizeof name,"/work/srvros-work/air62-scanout-0123456789abcdef-%04u.log",sessions.number);
        assert(!strcmp(p,name));
    } else
#endif
    assert(!strcmp(p,"/work/srvros-work/air62-scanout-0123456789abcdef.log"));
    assert(display_access_allowed()&&!awake&&!irq_off);
    for(unsigned i=0;i<N(mappings);i++)assert(!mappings[i]);
    saved=true;return fwrite(data,1,size,stdout)==size;
}
#ifdef SRVROS_AIR62_PRESENT
#include "test_air62_present.inc"
#else
bool workspace_sync(void){return saved;}
#endif
bool console_sync(void){return true;}
void console_write(const char *p){(void)p;}
void console_printf(const char *fmt,...){(void)fmt;}
int main(int argc,char **argv){
    fault=argc>1?argv[1]:"ok";
    external=scenario("above")?0x82000000:scenario("below")?0x80000000-1267*4096:
        scenario("over-table")?0x8d700000:scenario("nvs")?0x8cd00000:0x7fcbe000;
    trial.external=external;trial.external_end=external+1267*4096;
    assert(outside_external(external-HSW_COPY_BYTES));
    assert(!outside_external(external-HSW_COPY_BYTES+4096)); /* guard page only */
    assert(!outside_external(trial.external_end-4096));
    assert(outside_external(trial.external_end));
    assert(!outside_external(UINT64_MAX-4095));
    trial.external=trial.external_end=0;
    static struct limine_framebuffer f={.address=(void *)FB,.width=1440,.height=900,.pitch=6144,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.green_mask_size=8,
        .blue_mask_size=8,.red_mask_shift=16,.green_mask_shift=8},*fp=&f;
    static struct limine_framebuffer_response fr={.framebuffer_count=1,.framebuffers=&fp};
    static struct limine_memmap_entry entries[]={
        {.base=APERTURE,.length=5529600,.type=LIMINE_MEMMAP_FRAMEBUFFER},
        {.base=0x8da00000,.length=0x2000000,.type=LIMINE_MEMMAP_RESERVED},
        {.base=0x10000000,.length=3*CHUNK,.type=LIMINE_MEMMAP_USABLE},
        {.base=0x8cd14000,.length=0x3f000,.type=LIMINE_MEMMAP_ACPI_NVS}
    },*ep[]={entries,entries+1,entries+2,entries+3};
    static struct limine_memmap_response mr={.entry_count=N(ep),.entries=ep};
    framebuffer_request.response=&fr;memmap_request.response=&mr;
    for(unsigned i=0;i<TABLE_WORDS;i++)
        table[i]=i<8192?0x8da00001+4096*i:i-8193<1267?external+1+4096*(i-8193):0x8da00001;
    if(scenario("hole"))table[8193+834]+=4096;
    if(scenario("flags"))table[8193]|=0x10;
    if(scenario("layout"))table[SLOT+STEP+2]=3;
    bool ok=air62_scanout_observe("0123456789abcdef",true,true,true);
#ifdef SRVROS_AIR62_PRESENT
    if(!strncmp(fault,"again",5)) {
        assert(ok && saved && sessions.ready && pinned==3 && parked && !awake && counter==14);
        assert(!mount_owner);
        mount_owner=2;
        bool invalid=true;
        assert(air62_scanout_reopen("0123456789abcdef",1,false,&invalid) && !invalid && sessions.ready);
        for(unsigned session=2;session<=3;session++) {
            assert(air62_scanout_can_reopen());
            uint64_t epoch=sessions.epoch;
            stores=invalidates=passes=reserve_checks=0;
            saved=freed=false;
            if(scenario("again-guard"))dma[TILE_PAGES*1024]^=1;
            if(scenario("again-counter"))counter++;
            if(scenario("again-engine"))parked=false;
            if(scenario("again-owner"))client_root=true;
            if(scenario("again-leak"))fault="leak";
            bool closed=true;
            bool safe=air62_scanout_reopen("0123456789abcdef",2,session==3,&closed);
            assert(mount_owner==2);
            if(scenario("again-engine") || scenario("again-drain") || scenario("leak")) {
                assert(!safe && !closed && !saved && !sessions.ready && !display_access_allowed());
                return 0;
            }
            if(scenario("again-init")) {
                assert(safe && !closed && saved && !live_tokens && !desk.started && !sessions.ready);
                assert(display_access_allowed() && !irq_off && !awake && rh_restored==RH_TOTAL);
                return 0;
            }
            if(!scenario("again")){
                assert(safe && !closed && !air62_scanout_can_reopen() && !stores && !awake && !invalidates && !irq_off);
                return 0;
            }
            assert(safe && closed && saved && freed && !awake && parked && !held && pinned==3);
            assert(sessions.number==session && sessions.epoch>epoch && sessions.ready);
            assert(stores==2*RH_TOTAL && invalidates==2 && reserve_checks==4 && passes==4);
            assert(counter==7*(session+1) && desk.clean && desk.ended && display_access_allowed());
        }
        return 0;
    }
    if(scenario("sustain")){
        assert(ok && saved && freed && desk.clean && desk.ended && !client_root && !held);
        assert(stores==2*RH_TOTAL && invalidates==2 && motion_draws==4102 && flip_latches==4103);
        assert(desk.partial==4100 && pixel_checks==3 && display_access_allowed());
    }else if(scenario("ok") || scenario("stale-power") || scenario("repeat-boot") || scenario("renew") || scenario("wheel") || scenario("stale") || scenario("client-error") || scenario("late")){
        assert(ok && saved && freed && desk.clean && desk.ended && !client_root && !held);
        assert(stores==2*RH_TOTAL && invalidates==2 && motion_draws==6 && flip_latches==7);
        assert(desk.partial==4 && pixel_checks==3 && display_access_allowed());
    }else if(scenario("owner")||scenario("changed")||scenario("second")||scenario("wrap")||scenario("busy")){
        assert(ok&&saved&&!stores&&!parked);
    }else if(scenario("no-staging")){
        assert(ok && saved && desk.clean && !flip_arms && !desk.started);
    }else{
        assert(!ok && !saved && pinned && !display_access_allowed());
        if(scenario("stuck")||scenario("guard")||scenario("miss")||scenario("drift")||scenario("leak"))
            assert(irq_off && awake && stores==RH_TOTAL && invalidates==1);
    }
#else
    if(scenario("ok")||scenario("above")||scenario("late")){
#ifdef SRVROS_AIR62_FLIP
        assert(pixel_checks==3&&flip_arms==FLIP_N&&flip_latches==FLIP_N&&!live&&!surface);
#endif
        assert(reserve_checks==4);
        assert(ok&&saved&&parked&&pinned&&invalidates==2&&stores==2*RH_TOTAL&&passes==4);
        for(unsigned i=0;i<RH_SLOTS*STEP;i++)assert(table[SLOT+i]==0x8da00001);
#ifdef SRVROS_AIR62_FLIP
    }else if(scenario("pte")||scenario("guard")||scenario("lost")){
        assert(!ok&&pinned==3&&parked&&!saved&&!display_access_allowed()&&irq_off&&awake);
        assert(stores==RH_TOTAL&&invalidates==1&&flip_arms==80);
    }else if(scenario("miss")||scenario("stuck")||scenario("jump")||scenario("stall")||scenario("posting")||scenario("drift")){
        assert(!ok&&pinned&&parked&&!saved&&!display_access_allowed()&&irq_off&&awake);
        assert(stores==RH_TOTAL && invalidates==1 && flip_arms==(scenario("stuck")?FLIP_N:scenario("drift")?2:1));
#endif
    }else if(scenario("bind")||scenario("restore")||scenario("invalidate")||scenario("post")||scenario("park")||scenario("after-restore")){
        assert(!ok&&pinned&&parked&&!saved&&!display_access_allowed());
    }else {
        assert(ok&&saved&&!stores&&!parked);
        if(scenario("after-pin")||scenario("before-wake"))assert(pinned&&!trial.wake.writes);
        if(scenario("reserved")||scenario("hole")||scenario("flags")||scenario("below")||
           scenario("over-table")||scenario("nvs"))assert(!pinned&&!trial.wake.writes);
    }
#endif
}
