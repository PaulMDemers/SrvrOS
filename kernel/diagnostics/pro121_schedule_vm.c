/* Private scheduler build. Use real thread stacks, scheduler selection,
 * FPU state and switch assembly, with deterministic ticks and no devices. */
/* Keep synthetic scheduler callbacks distinct from process.c symbols. */
#define process_should_exit_current vm_should_exit
#define process_current_kill_status vm_kill_status
#define process_exit vm_exit
#define process_pid vm_pid
#define process_admit_prepared_child vm_admit_child
#define process_admit_user_worker vm_admit_worker
#define process_resolve_user_binding vm_resolve_binding
#include "../src/scheduler.c"

static uint64_t ticks;
uint64_t timer_ticks(void){return ticks;}
uint64_t timer_monotonic_us(void){return ticks*10000;}
bool timer_reference_ready(void){return false;}
bool process_should_exit_current(void){return false;}
uint64_t process_current_kill_status(void){halt_forever();}
void process_exit(uint64_t status){(void)status;halt_forever();}
uint64_t process_pid(const struct process *p){(void)p;halt_forever();}
bool process_admit_prepared_child(void *p,void *c,uint64_t g,uint64_t r,struct process_user_binding *b){
    (void)p;(void)c;(void)g;(void)r;(void)b;halt_forever();
}
bool process_admit_user_worker(void *p,void *w,uint64_t g,uint64_t r,struct process_user_binding *b){
    (void)p;(void)w;(void)g;(void)r;(void)b;halt_forever();
}
bool process_resolve_user_binding(void *p,void *w,uint64_t g,uint64_t r,struct process_user_binding *b){
    (void)p;(void)w;(void)g;(void)r;(void)b;halt_forever();
}
void serial_write(const char *s){console_write(s);}

uint64_t window_spawn(scheduler_thread_fn fn,uint64_t root) {
    if(current_thread || !scheduler_spawn("window peer",fn,NULL))return 0;
    struct thread *peer=thread_at(1);
    if(peer->state!=THREAD_READY || !peer->stack_physical || peer->entry!=fn)return 0;
    peer->address_space=root;
    return peer->identity;
}
uint64_t window_switches(void){return context_switches;}
void window_quantum(void) {
    for(unsigned i=0;i<SCHEDULER_PREEMPT_QUANTUM_TICKS;i++){
        ++ticks;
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

bool window_bind(void *process,uint64_t generation,struct fpu_state *fpu){
    struct thread *t=thread_at(1);
    if(current_thread || t->state!=THREAD_READY || !process || !generation || !fpu)return false;
    t->user_context=process;
    t->image_generation=generation;
    t->user_fpu=fpu;
    return true;
}
bool window_blocked(struct scheduler_wait_queue *q,unsigned count){
    if(q->waiters!=count || count>2)return false;
    for(unsigned i=1;i<=count;i++){
        struct thread *t=thread_at(i);
        if(t->state!=THREAD_BLOCKED || t->blocked_queue!=q)return false;
    }
    return true;
}
extern void window_enter_peer(void *);
static struct fpu_state peer_fpu;
uint64_t window_sibling(uint64_t root){
    struct thread *main=thread_at(1);
    if(current_thread || main->state!=THREAD_BLOCKED || main->address_space!=root ||
       !scheduler_spawn("second waiter",window_enter_peer,NULL))return 0;
    struct thread *t=thread_at(2);
    if(t->entry!=window_enter_peer || t->state!=THREAD_READY)return 0;
    fpu_init_state(&peer_fpu);
    t->user_context=main->user_context;
    t->user_fpu=&peer_fpu;
    t->address_space=root;
    t->image_generation=main->image_generation;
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
void window_irq_tick(bool kernel){
    ++ticks;
    if(kernel)scheduler_preempt_tick();
    else scheduler_preempt_user_return_tick();
}
