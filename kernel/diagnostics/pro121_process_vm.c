/* Disposable user images with production syscall and interrupt dispatch. */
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
static bool sibling_drained,wake_dispatched,invalid_stack_refused,worker_created;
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
/* Terminal cleanup with a real, still-mapped leaf. The foreground
 * parent hold uses the same VMM lifetime as scheduled continuations. */
bool image_drain_test(void) {
    uint64_t free=pmm_free_frames(),actual=0;
    struct process *p=alloc_process("vm-drain",true);
    if (!p || !create_process_root(p) || !map_process_page(p,pages[0],VMM_PAGE_USER) ||
        !hold_parent_root(p)) return false;
    uint64_t root=p->address_space,gen=p->root_generation,pa=p->mappings[0].physical_address;
    p->active=false;
    cleanup_process_address_space(p);
    if (p->address_space || p->mappings || p->root_generation || vmm_root_pin(root,gen)) return false;
    release_process(p);
    retry_retired_images();
    if (!vmm_virt_to_phys_in_space(root,pages[0],&actual) || actual!=pa ||
        !pmm_frame_has_tag(pa,PMM_FRAME_USER) || !vmm_root_unpin(root,gen)) return false;
    retry_retired_images();
    retry_retired_images();
    return !vmm_root_generation(root) && pmm_frame_has_tag(pa,PMM_FRAME_FREE) &&
        pmm_frame_has_tag(root,PMM_FRAME_FREE) && heap_used_bytes()==heap_baseline &&
        pmm_free_frames()==free;
}

bool image_create(uint64_t root){
    if(image || !root || !(image=alloc_process("vm-private",true)))return false;
    image->address_space=root;
    image->root_generation=vmm_root_generation(root);
    if (!image->root_generation) return false;
    if(process_prepare_image(image) || image->pid<=pid || image->image_generation<=generation)return false;
    pid=image->pid;
    generation=image->image_generation;
    for(unsigned i=0;i<PRIVATE_PAGES;i++){
        uint64_t flags=VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE|(i==1?0:VMM_PAGE_WRITABLE);
        if(user_trial && i==1)flags=VMM_PAGE_USER;
        if(!map_process_page(image,pages[i],flags))return false;
        original[i]=(struct private_page){pages[i],image->mappings[i].physical_address,flags};
    }
    uint64_t actual=0;
    if (vmm_try_unmap_user_page(root,pages[0],original[1].pa)!=VMM_RETIRE_MISMATCH ||
        !vmm_virt_to_phys_in_space(root,pages[0],&actual) || actual!=original[0].pa) return false;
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
    if(!image->allocated || (image->active==image->exiting && !(user_trial && phase==5 && image->active && !sibling_drained)) || image->pid!=pid || image->image_generation!=generation ||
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
    if(n<4 || process_unmap_tracked_page(image,pages[3]))return false;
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
        process_unmap_tracked_page(image,pages[i]) && image->mapping_count==i &&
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
    /* Hold the empty root active through terminal cleanup. The process
     * slot can be detached while the queue retains the registered root. */
    uint64_t root=image->address_space;
    vmm_switch_address_space(root);
    if (vmm_current_address_space()!=root) return false;
    cleanup_process_address_space(image);
    retry_retired_images();
    if (vmm_current_address_space()!=root || !pmm_frame_has_tag(root,PMM_FRAME_PAGE_TABLE)) return false;
    vmm_switch_address_space(vmm_kernel_address_space());
    retry_retired_images();
    retry_retired_images();
    if (!pmm_frame_has_tag(root,PMM_FRAME_FREE)) return false;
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
extern const unsigned char peer_program[];
extern uint64_t window_worker_id(void *,uint64_t,uint64_t);
extern void window_publish_worker(uint64_t);
extern void window_arm_timer(void);
extern bool window_blocked(struct scheduler_wait_queue *,unsigned);
_Static_assert(SYS_EXIT==2 && SYS_MMAP==62 && SYS_FUTEX_WAIT==85 && SYS_FUTEX_WAKE==86 && SYS_THREAD_CREATE==79 && SYS_YIELD==23,"VM program ABI");
#define REQUIRE(x) do {if(!(x)){console_write("FAIL " #x "\n");halt_forever();}}while(0)

bool image_user_start(uint64_t root,bool cancel){
    user_trial=true;
    cancelling=cancel;
    sibling_drained=wake_dispatched=invalid_stack_refused=worker_created=false;
    phase=0;
    status_pending=trial_thread=retry_count=0;
    trial_root=root;
    if(!image_create(root) || !allocate_kernel_stack(image) || process_exit_status(pid,NULL))return false;
    uintptr_t n=(uintptr_t)window_program_end-(uintptr_t)window_program;
    if(!n || n>PAGE_SIZE)return false;
    uint8_t *code=pmm_phys_to_virt(original[1].pa);
    for(uintptr_t i=0;i<n;i++)code[i]=window_program[i];
    return true;
}
_Noreturn void image_enter(void *arg){
    (void)arg;
    scheduler_set_user_context(image,trial_root,image->kernel_stack_top,generation);
    usermode_enter(pages[1],pages[1],0,0,0,0);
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
extern void window_preempt_exit(void);
_Noreturn void window_defer_exit(uint64_t status){
    if(process_current_user_thread()){
        struct process_user_thread *t=process_current_user_thread();
        REQUIRE(t==&image->user_threads[0] && phase==5 && image->exiting && image->active &&
                status==status_pending && !watch->active_waits && !watch->wait_queue.waiters && !sibling_drained);
        t->active=false;
        image->active=false;
        sibling_drained=true;
        scheduler_exit_current();
        halt_forever();
    }
    REQUIRE(user_trial && retained_image() && scheduler_current_thread_id()==trial_thread && phase==4 && image==process_current() && image->active &&
            status==(cancelling?128+SRV_SIGNAL_KILL:42) && watch->active_waits==1 &&
            !watch->wait_queue.waiters && !sibling_drained && wake_dispatched!=cancelling);
    image->exiting=true;
    status_pending=image->exit_status=status;
    phase=5;
    window_preempt_exit();
    REQUIRE(sibling_drained && !watch->active_waits && !watch->wait_queue.waiters);
    scheduler_exit_current();
    halt_forever();
}
extern void __real_isr_dispatch(struct isr_frame *);
extern void window_timer_return(bool);
#ifdef SRVROS_PRO121_COMBINED_VM
#include "../src/arch/x86_64/pro121_cpu.h"
#endif
void __wrap_isr_dispatch(struct isr_frame *frame){
#ifdef SRVROS_PRO121_COMBINED_VM
    if (guest_cpu()) {
        REQUIRE((frame->vector==32 || frame->vector==46) && frame->cs==8 && (frame->rflags&512));
        __real_isr_dispatch(frame);
        return;
    }
#endif
    bool second=scheduler_current_thread_id()!=trial_thread && trial_thread;
    if(frame->vector==32 && frame->cs==8){
        REQUIRE(!second && phase==5 && (frame->rflags&512) && image==process_current() &&
                !sibling_drained && watch->active_waits==1 && !watch->wait_queue.waiters);
        __real_isr_dispatch(frame);
        window_timer_return(true);
        return;
    }
    uint64_t stack=pages[second?2:0];
    REQUIRE(user_trial && image==process_current() && image->address_space==vmm_current_address_space() &&
        frame->cs==0x23 && frame->ss==0x1b && (frame->rflags&512) &&
        frame->rip>=pages[1] && frame->rip<pages[1]+4096 && frame->rsp>=stack && frame->rsp<=stack+4096);
    if(frame->vector==32){
        REQUIRE(second && phase==3);
        __real_isr_dispatch(frame);
        window_timer_return(false);
        return;
    }
    REQUIRE(frame->vector==128);
    uint64_t op=frame->rax,arg=frame->rdi;
    /* Only constrain the device-free trial's inputs. The ordinary kernel
     * object performs dispatch, argument validation and return encoding. */
    if(op==SYS_MMAP){
        REQUIRE(!phase && arg==USER_MMAP_BASE && frame->rsi==8192 &&
                frame->rdx==(SRV_PROT_READ|SRV_PROT_WRITE) &&
                frame->rcx==(SRV_MAP_FIXED|SRV_MAP_ANONYMOUS|SRV_MAP_PRIVATE) &&
                frame->r8==UINT64_MAX && !frame->r9);
        __real_isr_dispatch(frame);
        uint64_t pa;
        REQUIRE(frame->rax==UINT64_MAX && phase==2 && retry_count==2 && image->mapping_count==PRIVATE_PAGES &&
                !vmm_virt_to_phys_in_space(image->address_space,arg,&pa) &&
                !vmm_virt_to_phys_in_space(image->address_space,arg+PAGE_SIZE,&pa) &&
                pmm_frame_has_tag(original[PRIVATE_PAGES].pa,PMM_FRAME_FREE) &&
                mmap_range_free(image,arg,8192));
        phase=3;
        return;
    }
    if(op==SYS_THREAD_CREATE){
        uintptr_t offset=(uintptr_t)peer_program-(uintptr_t)window_program;
        REQUIRE(!second && phase==3 && !worker_created && arg==pages[1]+offset &&
                frame->rsi==0x121 && !frame->rcx &&
                frame->rdx==(invalid_stack_refused?pages[2]:pages[1])+4096);
        uint64_t free=pmm_free_frames();
        __real_isr_dispatch(frame);
        struct process_user_thread *t=&image->user_threads[0];
        if(!invalid_stack_refused){
            REQUIRE(frame->rax==UINT64_MAX && !t->used && image->next_thread_id==2 && pmm_free_frames()==free);
            invalid_stack_refused=true;
        }else{
            REQUIRE(frame->rax==2 && t->tid==2 && t->used && t->active && t->owner==image &&
                    t->entry==arg && t->stack_top==pages[2]+4096 && t->arg==0x121);
            window_publish_worker(window_worker_id(t,trial_root,generation));
            worker_created=true;
        }
        return;
    }
    if(op==SYS_YIELD){
        /* The worker has entered ring 3 with the requested argument and
         * stack. Yield to let bootstrap admit the guard before timing. */
        REQUIRE(second && worker_created && phase==3 && arg==0x121 &&
                process_current_user_thread()==&image->user_threads[0] && frame->rsp==pages[2]+4096);
        __real_isr_dispatch(frame);
        REQUIRE(frame->rax==0 && image_user_progress(3));
        window_arm_timer();
        return;
    }
    if(op==SYS_FUTEX_WAIT){
        REQUIRE(worker_created && phase==3 && arg==pages[3] && !frame->rsi && !frame->rdx);
        __real_isr_dispatch(frame);
        /* Production interrupt return handles both cancellation cases. */
        REQUIRE(!second && !cancelling && phase==4 && frame->rax==0 && watch->active_waits==1);
        return;
    }
    if(op==SYS_FUTEX_WAKE){
        REQUIRE(!second && phase==4 && !cancelling && arg==pages[3] && frame->rsi==1 &&
                watch->wait_queue.waiters==1 && !wake_dispatched);
        __real_isr_dispatch(frame);
        REQUIRE(frame->rax==1 && !watch->wait_queue.waiters && watch->active_waits==1);
        wake_dispatched=true;
        return;
    }
    REQUIRE(op==SYS_EXIT && phase==4 && !second && !cancelling && arg==42);
    __real_isr_dispatch(frame);
    halt_forever();
}
bool image_user_progress(unsigned stage){
    if(phase!=stage || !image || !image->allocated || image->pid!=pid ||
       image->image_generation!=generation || process_exit_status(pid,NULL) ||
       watch->invalidated || !watch->used)return false;
    if(stage<=2)return image->mapping_count==PRIVATE_LIMIT && image->active &&
        pmm_frame_has_tag(original[PRIVATE_PAGES].pa,PMM_FRAME_USER);
    if(stage==3)return window_blocked(&watch->wait_queue,1) && watch->active_waits==1 &&
        image->mapping_count==PRIVATE_PAGES && image->active;
    return stage==5 && sibling_drained && !image->active && image->exiting && image->killed==cancelling &&
        image->mapping_count==PRIVATE_PAGES && !watch->active_waits && !watch->wait_queue.waiters;
}
bool image_resume_peer(void){
    if(!image_user_progress(3))return false;
    __atomic_store_n((uint32_t *)pmm_phys_to_virt(original[2].pa),1,__ATOMIC_RELEASE);
    return true;
}
bool image_two_blocked(void){
    return phase==3 && retained_image() && image->active && !watch->invalidated &&
        watch->active_waits==2 && window_blocked(&watch->wait_queue,2);
}
bool image_user_wake(void){
    if(!image_two_blocked())return false;
    if(cancelling){
        image->killed=true;
        image->kill_signal=SRV_SIGNAL_KILL;
        process_futex_wake_process(image);
    }else{
        __atomic_store_n((uint32_t *)pmm_phys_to_virt(original[3].pa),1,__ATOMIC_RELEASE);
        if(scheduler_wake_count(&watch->wait_queue,1)!=1)return false;
    }
    phase=4;
    return watch->wait_queue.waiters==(cancelling?0u:1u) && watch->active_waits==2 && !watch->invalidated;
}
bool image_user_done(void){
    uint64_t status;
    return !image && process_exit_status(pid,&status) && status==status_pending;
}
