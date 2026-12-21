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
static struct private_page original[PRIVATE_LIMIT];
static bool user_trial,cancelling;
static unsigned phase;
static uint64_t status_pending,trial_root,trial_thread;
static unsigned retry_count;
static bool retained_image(void){
    return image && image->allocated && image->pid==pid && image->image_generation==generation &&
           image->address_space==trial_root && image->mappings==storage;
}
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
        if(user_trial && i==1)flags=VMM_PAGE_USER;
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
       image->address_space!=root || image->mappings!=storage || image->mapping_count>((user_trial && (phase==1 || phase==2))?PRIVATE_LIMIT:PRIVATE_PAGES) ||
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
       (user_trial && (!retained_image() || phase!=5 || watch->active_waits || watch->wait_queue.waiters)) ||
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
       (user_trial && (!retained_image() || phase!=5 || watch->active_waits || watch->wait_queue.waiters ||
                       image->exit_status!=status_pending || process_exit_status(pid,NULL))) ||
       !image->exiting || image->active || heap_used_bytes()!=heap_live ||
       !window_release_ready(image->address_space))return false;
    process_futex_cleanup_process(image);
    cleanup_process_address_space(image);
    if(image->address_space || image->mappings || image->image_generation || watch->used ||
       image->mmap_regions[0].used || image->mmap_next!=USER_MMAP_BASE)return false;
    release_process(image);
    if(user_trial)process_record_exit_status(pid,status_pending);
    if(image->allocated || process_slots_busy[image-processes] || heap_used_bytes()!=heap_baseline)return false;
    image=NULL;storage=NULL;watch=NULL;
    return true;
}

/* A suspended syscall holds the original mapping boundary until its
 * checked rollback succeeds. No process can be released on that stack. */
extern const unsigned char window_program[],window_program_end[];
extern bool window_bind(void *,uint64_t,struct fpu_state *);
extern bool window_blocked(struct scheduler_wait_queue *);
_Static_assert(SYS_EXIT==2 && SYS_MMAP==62 && SYS_FUTEX_WAIT==85,"VM program ABI");
#define REQUIRE(x) do {if(!(x)){console_write("FAIL " #x "\n");halt_forever();}}while(0)

bool image_user_start(uint64_t root,bool cancel){
    user_trial=true;
    cancelling=cancel;
    phase=0;
    status_pending=trial_thread=retry_count=0;
    trial_root=root;
    if(!image_create(root) || process_exit_status(pid,NULL))return false;
    uintptr_t n=(uintptr_t)window_program_end-(uintptr_t)window_program;
    if(!n || n>PAGE_SIZE)return false;
    uint8_t *code=pmm_phys_to_virt(original[1].pa);
    for(uintptr_t i=0;i<n;i++)code[i]=window_program[i];
    return true;
}
bool image_user_bind(void){
    return window_bind(image,generation,&image->fpu);
}
static bool rollback_owner(void){
    uint64_t pa;
    return retained_image() && process_current()==image && scheduler_current_thread_id()==trial_thread &&
        vmm_current_address_space()==trial_root && image->mapping_count==PRIVATE_LIMIT &&
        storage[PRIVATE_PAGES].virtual_address==USER_MMAP_BASE &&
        storage[PRIVATE_PAGES].physical_address==original[PRIVATE_PAGES].pa &&
        vmm_virt_to_phys_in_space(trial_root,USER_MMAP_BASE,&pa) &&
        pa==original[PRIVATE_PAGES].pa && pmm_frame_has_tag(pa,PMM_FRAME_USER);
}
void window_before_append(struct process *p,uint64_t va){
    if(va==USER_MMAP_BASE)return;
    REQUIRE(p==image && user_trial && !phase && va==USER_MMAP_BASE+PAGE_SIZE &&
        p->mapping_count==PRIVATE_LIMIT);
    struct process_mapping m=storage[PRIVATE_PAGES];
    REQUIRE(m.virtual_address==USER_MMAP_BASE && m.flags==(VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE|VMM_PAGE_WRITABLE));
    original[PRIVATE_PAGES]=(struct private_page){m.virtual_address,m.physical_address,m.flags};
    trial_thread=scheduler_current_thread_id();
    phase=1;
    scheduler_yield();
    REQUIRE(rollback_owner());
}
void window_retry_rollback(struct process *p,uint64_t boundary){
    REQUIRE((phase==1 || phase==2) && p==image && boundary==PRIVATE_PAGES && rollback_owner());
    REQUIRE(++retry_count<=2);
    phase=2;
    scheduler_yield();
    REQUIRE(rollback_owner());
}
_Noreturn void window_defer_exit(uint64_t status){
    REQUIRE(user_trial && retained_image() && scheduler_current_thread_id()==trial_thread && phase==4 && image==process_current() && image->active &&
            status==(cancelling?128+SRV_SIGNAL_KILL:42) && !watch->active_waits && !watch->wait_queue.waiters);
    image->active=false;
    image->exiting=true;
    status_pending=image->exit_status=status;
    phase=5;
    scheduler_exit_current();
    halt_forever();
}
int64_t window_user_call(uint64_t op,uint64_t arg,const uint64_t *frame){
    REQUIRE(user_trial && image==process_current() && image->address_space==vmm_current_address_space() &&
        frame[1]==0x23 && frame[4]==0x1b && !(frame[2]&512) &&
        frame[0]>=pages[1] && frame[0]<pages[1]+4096 && frame[3]>=pages[0] && frame[3]<=pages[1]);
    if(op==SYS_MMAP){
        REQUIRE(!phase && arg==USER_MMAP_BASE);
        int64_t rc=process_mmap_impl(image,arg,8192,SRV_PROT_READ|SRV_PROT_WRITE,
            SRV_MAP_FIXED|SRV_MAP_ANONYMOUS|SRV_MAP_PRIVATE,-1,0);
        uint64_t pa;
        REQUIRE(rc==-1 && phase==2 && retry_count==2 && image->mapping_count==PRIVATE_PAGES &&
                !vmm_virt_to_phys_in_space(image->address_space,arg,&pa) &&
                !vmm_virt_to_phys_in_space(image->address_space,arg+PAGE_SIZE,&pa) &&
                pmm_frame_has_tag(original[PRIVATE_PAGES].pa,PMM_FRAME_FREE) &&
                mmap_range_free(image,arg,8192));
        phase=3;
        return rc;
    }
    if(op==SYS_FUTEX_WAIT){
        REQUIRE(phase==3 && arg==pages[3]);
        int64_t result=process_futex_wait((uint32_t *)arg,0,0);
        REQUIRE(phase==4 && result==(cancelling?-1:0) && !watch->active_waits);
        if(cancelling){
            REQUIRE(process_should_exit_current());
            process_exit(process_current_kill_status());
        }
        return result;
    }
    REQUIRE(op==SYS_EXIT && phase==4 && !cancelling && arg==42);
    process_exit(arg);
}
bool image_user_progress(unsigned stage){
    if(phase!=stage || !image || !image->allocated || image->pid!=pid ||
       image->image_generation!=generation || process_exit_status(pid,NULL) ||
       watch->invalidated || !watch->used)return false;
    if(stage<=2)return image->mapping_count==PRIVATE_LIMIT && image->active &&
        pmm_frame_has_tag(original[PRIVATE_PAGES].pa,PMM_FRAME_USER);
    if(stage==3)return window_blocked(&watch->wait_queue) && watch->active_waits==1 &&
        image->mapping_count==PRIVATE_PAGES && image->active;
    return stage==5 && !image->active && image->exiting && image->killed==cancelling &&
        image->mapping_count==PRIVATE_PAGES && !watch->active_waits && !watch->wait_queue.waiters;
}
bool image_user_wake(void){
    if(!image_user_progress(3))return false;
    if(cancelling){
        image->killed=true;
        image->kill_signal=SRV_SIGNAL_KILL;
        process_futex_wake_process(image);
    }else{
        __atomic_store_n((uint32_t *)pmm_phys_to_virt(original[3].pa),1,__ATOMIC_RELEASE);
        if(scheduler_wake_count(&watch->wait_queue,1)!=1)return false;
    }
    phase=4;
    return !watch->wait_queue.waiters && watch->active_waits==1 && !watch->invalidated;
}
bool image_user_done(void){
    uint64_t status;
    return !image && process_exit_status(pid,&status) && status==status_pending;
}
