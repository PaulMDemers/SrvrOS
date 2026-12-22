/* Private scheduler build. Keep the normal thread admission, process
 * binding and switch paths. Suppress only recursive cancellation while
 * the guest deliberately interrupts an exit already in progress. */
#define process_should_exit_current vm_should_exit
#include "../src/scheduler.c"
#undef process_should_exit_current
extern bool process_should_exit_current(void);
extern bool window_exit_interrupt(void);
extern volatile uint64_t timer_irq_ticks;
bool vm_should_exit(void){
    return !window_exit_interrupt() && process_should_exit_current();
}
uint64_t timer_monotonic_us(void){return timer_ticks()*10000;}
bool timer_reference_ready(void){return false;}
void serial_write(const char *s){console_write(s);}

uint64_t window_spawn(scheduler_thread_fn fn,uint64_t root) {
    if(current_thread || !scheduler_spawn("window peer",fn,NULL))return 0;
    struct thread *peer=thread_at(1);
    if(peer->state!=THREAD_READY || !peer->stack_physical || peer->entry!=fn)return 0;
    if (root!=vmm_kernel_address_space()) {
        peer->root_generation=vmm_root_generation(root);
        if (!vmm_root_pin(root,peer->root_generation)) return 0;
    }
    peer->address_space=root;
    return peer->identity;
}
uint64_t window_switches(void){return context_switches;}
bool window_stale_resume(uint64_t root) {
    struct thread *peer=thread_at(1);
    uint64_t gen=vmm_root_generation(root),before=context_switches;
    if (current_thread || !gen || peer->state!=THREAD_READY || peer->address_space!=root ||
        peer->resume_address_space!=root || peer->root_generation!=gen ||
        peer->resume_generation!=gen) return false;
    for (unsigned i=0;i<2;i++) {
        uint64_t *field=i ? &peer->root_generation : &peer->resume_generation;
        *field=gen-1;
        scheduler_yield();
        *field=gen;
        if (current_thread || switching || context_switches!=before ||
            thread_at(0)->state!=THREAD_RUNNING || peer->state!=THREAD_READY ||
            vmm_current_address_space()!=vmm_kernel_address_space() ||
            !vmm_root_pinned(root,gen)) return false;
    }
    return true;
}
void window_quantum(void) {
    for(unsigned i=0;i<SCHEDULER_PREEMPT_QUANTUM_TICKS;i++){
        ++timer_irq_ticks;
        scheduler_preempt_tick();
    }
}
bool window_pinned(uint64_t root) {
    for(unsigned i=0;i<thread_capacity;i++){
        struct thread *t=thread_at(i);
        if(t->state!=THREAD_UNUSED && t->state!=THREAD_DEAD &&
           (t->address_space==root || t->resume_address_space==root))return true;
    }
    return false;
}
bool window_reap(uint64_t id) {
    struct thread *t=thread_at(1);
    if(current_thread || switching || t->identity!=id || t->state!=THREAD_DEAD ||
       !t->stack_physical || thread_storage_bytes!=SCHEDULER_STACK_SIZE)return false;
    fpu_invalidate_user_trap(&t->kernel_fpu);
    pmm_free_frame_range(t->stack_physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE);
    thread_storage_bytes-=SCHEDULER_STACK_SIZE;
    *t=(struct thread){0};
    return true;
}

/* No device, signal delivery or I/O services in this guest. Fail loudly
 * if teardown unexpectedly reaches one of those dependencies. */
void net_process_wake(struct process *p){(void)p;halt_forever();}
void keyboard_wake_waiters(void){halt_forever();}
void pty_wake(void){halt_forever();}
void sync_commit_owner_end(uint64_t seq,uint64_t thread,uint64_t start,uint64_t end){
    (void)seq;(void)thread;(void)start;(void)end;halt_forever();
}

bool window_blocked(struct scheduler_wait_queue *q,unsigned count){
    if(q->waiters!=count || count>2)return false;
    for(unsigned i=1;i<=count;i++){
        struct thread *t=thread_at(i);
        if(t->state!=THREAD_BLOCKED || t->blocked_queue!=q)return false;
    }
    return true;
}
/* Observe the actual worker published by scheduler_spawn_user_thread.
 * No guest-side population of its identity, stack, FPU or root. */
uint64_t window_worker_id(void *worker,uint64_t root,uint64_t generation){
    const struct thread *main=thread_at(1),*t=thread_at(2);
    if(current_thread!=1 || t->state!=THREAD_READY || !t->stack_physical ||
       t->user_context!=main->user_context || t->user_thread_context!=worker ||
       t->arg!=worker || t->address_space!=root || t->image_generation!=generation ||
       !t->user_fpu || t->user_fpu==main->user_fpu || t->stack==main->stack)return 0;
    return t->identity;
}
bool window_reap_sibling(uint64_t id){
    struct thread *t=thread_at(2);
    if(current_thread || switching || t->identity!=id || t->state!=THREAD_DEAD ||
       t->blocked_queue || !t->stack_physical || thread_storage_bytes!=2*SCHEDULER_STACK_SIZE)return false;
    fpu_invalidate_user_trap(&t->kernel_fpu);
    pmm_free_frame_range(t->stack_physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE);
    thread_storage_bytes-=SCHEDULER_STACK_SIZE;
    *t=(struct thread){0};
    return true;
}

#ifdef SRVROS_PRO121_COMBINED_VM
/* The remote membership and the scheduler binding are separate references.
 * A suspended allocator owns private frames. Cancellation must unwind it
 * before the scheduler discards the stack. */
bool window_bind_loan(uint64_t id,uint64_t root,uint64_t generation) {
    struct thread *t=thread_at(current_thread);
    if (!guest_cpu() || current_thread!=1 || switching || t->identity!=id ||
        t->state!=THREAD_RUNNING || t->root_generation || t->user_context ||
        t->address_space!=vmm_kernel_address_space() || vmm_current_address_space()!=root ||
        !vmm_root_pin(root,generation)) return false;
    t->address_space=root;
    t->root_generation=generation;
    return true;
}
bool window_release_loan(uint64_t id,uint64_t root,uint64_t generation) {
    struct thread *t=thread_at(current_thread);
    if (!guest_cpu() || current_thread!=1 || switching || t->identity!=id ||
        t->state!=THREAD_RUNNING || t->address_space!=root || t->root_generation!=generation ||
        vmm_current_address_space()!=vmm_kernel_address_space() || t->temporary.top) return false;
    release_thread_root(t);
    t->address_space=vmm_kernel_address_space();
    return true;
}
bool window_cancel_loan(uint64_t id,uint64_t root,uint64_t generation) {
    struct thread *t=thread_at(1);
    if (!guest_cpu() || current_thread || switching || t->state!=THREAD_READY ||
        t->identity!=id || t->address_space!=root || t->resume_address_space!=root ||
        t->root_generation!=generation || t->resume_generation!=generation ||
        t->loan_cancel || !vmm_root_pinned(root,generation)) return false;
    t->loan_cancel=true;
    return true;
}
bool window_loan_cancelled(void) {
    return guest_cpu() && current_thread==1 && thread_at(1)->loan_cancel;
}
#endif
