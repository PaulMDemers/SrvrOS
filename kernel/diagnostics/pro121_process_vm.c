/* Real process slots and mapping storage. No userspace dispatch or devices. */
#include "pro121_process_vm.h"
#include <srvros/halt.h>
#include "../src/process.c"

uint64_t latency_clock(void){return 0;}
void latency_work_record(enum latency_work_site s,uint64_t t,bool masked){
    (void)s;(void)t;(void)masked;
}
void latency_owner_begin(void){halt_forever();}
void latency_owner_end(void){halt_forever();}

static struct process *image;
static struct process_mapping *storage;
static struct process_futex *watch;
static uint64_t pid,generation,heap_baseline,heap_live;
static struct private_page original[PRIVATE_PAGES];
static const uint64_t pages[PRIVATE_PAGES]={0x400000,0x401000,0x800000,0x40000000,0x8000000000};

/* The kernel heap retains chunks. Establish the free-frame baseline only
 * after growing the real allocator to fit a full process mapping array. */
bool image_heap_start(void){
    heap_init();
    void *warm=kmalloc(PROCESS_MAX_MAPPINGS*sizeof(*storage));
    if(!warm)return false;
    kfree(warm);
    heap_baseline=heap_used_bytes();
    return !heap_baseline;
}
bool image_create(uint64_t root){
    if(image || !root || !(image=alloc_process("vm-private",true)))return false;
    image->address_space=root;
    if(process_prepare_image(image) || image->pid<=pid || image->image_generation<=generation)return false;
    pid=image->pid;
    generation=image->image_generation;
    for(unsigned i=0;i<PRIVATE_PAGES;i++){
        uint64_t flags=VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE|(i==1?0:VMM_PAGE_WRITABLE);
        if(!map_process_page(image,pages[i],flags))return false;
        original[i]=(struct private_page){pages[i],image->mappings[i].physical_address,flags};
    }
    image->mmap_regions[0]=(struct process_mmap_region){true,true,pages[0],8192};
    image->mmap_next=pages[0]+8192;
    storage=image->mappings;
    heap_live=heap_used_bytes();
    if(heap_live<PROCESS_MAX_MAPPINGS*sizeof(*storage))return false;
    watch=process_futex_find(image,pages[3],true);
    return watch && !watch->invalidated && image->peak_mapped_bytes==PRIVATE_PAGES*PAGE_SIZE;
}
bool image_records(uint64_t root,struct private_page *out,unsigned *count){
    *count=0;
    if(!image)return true;
    if(!image->allocated || image->active==image->exiting || image->pid!=pid || image->image_generation!=generation ||
       image->address_space!=root || image->mappings!=storage || image->mapping_count>PRIVATE_PAGES ||
       !image->mmap_regions[0].used || image->mmap_regions[0].base!=pages[0] ||
       image->mmap_regions[0].length!=8192 || image->mmap_next!=pages[0]+8192)return false;
    for(unsigned i=0;i<image->mapping_count;i++){
        struct process_mapping m=storage[i];
        if(m.virtual_address!=original[i].va || m.physical_address!=original[i].pa ||
           m.flags!=original[i].flags)return false;
        out[i]=original[i];
    }
    *count=image->mapping_count;
    return true;
}
bool image_touch(unsigned turn){
    if(!image || vmm_current_address_space()!=image->address_space)return false;
    for(unsigned i=0;i<PRIVATE_PAGES;i++){
        volatile uint64_t *p=(volatile uint64_t *)pages[i];
        if(!vmm_user_range_mapped(pages[i],4096,false) ||
           vmm_user_range_mapped(pages[i],4096,true)!=(i!=1))return false;
        if(i==1){if(*p)return false;continue;}
        if(*p!=(turn?turn*16+i:0))return false;
        *p=(turn+1)*16+i;
    }
    return true;
}
/* Exercise the actual checked unmap while the VMM denies removal.
 * The page and the wait key must both survive an unsuccessful attempt. */
bool image_denied(void){
    uint64_t before=pmm_free_frames(),pa=0;
    unsigned n=image->mapping_count;
    if(n<4 || process_unmap_tracked_page_checked(image,pages[3]))return false;
    /* A denied new mapping must also return the unpublished frame. */
    if(image->active && map_process_page_mode(image,0x402000,VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE,false))
        return false;
    return image->mapping_count==n && storage==image->mappings && pmm_free_frames()==before &&
           watch->used && !watch->invalidated && process_futex_find(image,pages[3],false)==watch &&
           vmm_virt_to_phys_in_space(image->address_space,pages[3],&pa) &&
           pa==original[3].pa && pmm_frame_has_tag(pa,PMM_FRAME_USER);
}
/* Single CPU, interrupts masked. Never release storage or a root on
 * partial progress. A successful step publishes exactly one retirement. */
bool image_step(void){
    uint64_t irq=process_irq_save();
    if(!image || !image->mapping_count || window_pinned(image->address_space) ||
       image->address_space==vmm_current_address_space() || (irq&512)){
        process_irq_restore(irq);
        return false;
    }
    image->active=false;
    image->exiting=true;
    unsigned i=image->mapping_count-1;
    uint64_t physical=0;
    bool ok=i<PRIVATE_PAGES && image->mappings==storage &&
        storage[i].physical_address==original[i].pa && storage[i].virtual_address==pages[i] &&
        pmm_frame_has_tag(original[i].pa,PMM_FRAME_USER) &&
        process_unmap_tracked_page_checked(image,pages[i]) && image->mapping_count==i &&
        pmm_frame_has_tag(original[i].pa,PMM_FRAME_FREE) &&
        !vmm_virt_to_phys_in_space(image->address_space,pages[i],&physical) &&
        watch->invalidated==(i<=3);
    process_irq_restore(irq);
    return ok;
}
bool image_finish(void){
    if(!image || image->mapping_count || !watch->invalidated || window_pinned(image->address_space) ||
       !image->exiting || image->active || heap_used_bytes()!=heap_live ||
       !window_release_ready(image->address_space))return false;
    process_futex_cleanup_process(image);
    cleanup_process_address_space(image);
    if(image->address_space || image->mappings || image->image_generation || watch->used ||
       image->mmap_regions[0].used || image->mmap_next!=USER_MMAP_BASE)return false;
    release_process(image);
    if(image->allocated || process_slots_busy[image-processes] || heap_used_bytes()!=heap_baseline)return false;
    image=NULL;storage=NULL;watch=NULL;
    return true;
}
