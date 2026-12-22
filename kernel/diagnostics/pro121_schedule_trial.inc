#include "../src/root_scope.h"
/* The bootstrap inspector schedules one worker and at most one sibling.
 * No switch is legal during a borrow, even between same-root contexts. */
extern uint64_t window_spawn(scheduler_thread_fn,uint64_t),window_switches(void);
extern bool window_reap(uint64_t);
extern void window_quantum(void);
#ifdef SRVROS_PRO121_COMBINED_VM
#include "../src/arch/x86_64/pro121_cpu.h"
static bool combined_retire;
static void combined_race(void);
static void remote_steps(unsigned);
#endif
static uint64_t worker,owner,turns,denials,permit,sibling;
static bool exiting;
static bool window_owner(void){return owner && scheduler_current_thread_id()==owner;}
static bool empty_slot(unsigned expected_writers){
    return !reserved_guard.io_borrower && reserved_mutations==expected_writers && !tables[2][1] && !tables[2][2];
}
bool window_select(uint64_t id,uint64_t dest) {
    uint64_t current=read_cr3();
#ifdef SRVROS_PRO121_COMBINED_VM
    if(guest_cpu()){
        if(!(id>>63) || reserved_guard.owner || (reserved_guard_flags()&512))return false;
        if(current==kernel_cr3 && dest==kernel_cr3)return true;
        struct address_space_record *r=find_address_space_record(peer_root);
        return r && r->remote==2 && r->pins==1 &&
            ((current==peer_root && dest==kernel_cr3 && id==((1ull<<63)|1)) ||
             (current==kernel_cr3 && dest==peer_root && id!=((1ull<<63)|1)));
    }
#endif
    if(!id || !worker || permit || !empty_slot(0) || !twin() || (reserved_guard_flags()&512) ||
       (reserved_guard.owner && (reserved_guard.state!=VMM_GUARD_ACTIVE || !reserved_guard_identity(&guard))) ||
       (current!=kernel_cr3 && current!=peer_root) ||
       !((id==owner && dest==kernel_cr3) || (id==sibling && dest==peer_root) || (id==worker && (dest==peer_root || dest==kernel_cr3)))) {
        ++denials;
        return false;
    }
    if(reserved_guard.owner)permit=dest;
    return true;
}
static bool window_root(unsigned kind,uint64_t root) {
    if(!twin() || (reserved_guard_flags()&512) ||
       (read_cr3()!=kernel_cr3 && read_cr3()!=peer_root))return false;
    if(kind==RESERVED_SWITCH){
        /* Selection required zero writers. The switch now holds one
         * reserved_mutation_enter reference, and consumes its permit. */
        if(!root || permit!=root || !empty_slot(1))return false;
        permit=0;
        return true;
    }
    return root==read_cr3() && (root==kernel_cr3 || root==peer_root);
}
static void blocked_switch(void) {
    uint64_t before=window_switches();
    scheduler_yield();
    CHECK(denials==1 && !permit && window_switches()==before && window_owner());
    CHECK(read_cr3()==kernel_cr3 && reserved_guard.io_borrower==&serial);
    CHECK(!window_select(worker,kernel_cr3) && !permit);
    trace("PASS live leaf blocked selection before switch\n");
}
static void peer(void *arg) {
    (void)arg;
    CHECK(read_cr3()==peer_root && scheduler_current_thread_id()==worker);
    for(unsigned i=0;i<8;i++){
        CHECK(!exiting && !permit && twin() && empty_slot(0) && !(reserved_guard_flags()&512));
        CHECK(read_cr3()==peer_root && pro121_window_read(SLOT)==1);
        CHECK(image_touch(i) && pro121_window_write(0x401000)==1);
        CHECK(image_denied() && !image_step() && twin());
        CHECK(!vmm_protect_page_in_space(peer_root,0x401000,RW|VMM_PAGE_USER));
        uint64_t old=0,unused=1;
        CHECK(!vmm_create_address_space(&unused) && !unused);
        CHECK(!vmm_prepare_user_kernel_mappings(peer_root));
        CHECK(!vmm_map_page_in_space(peer_root,SLOT,frames[3],RW));
        CHECK(!vmm_map_page_in_space(peer_root,OTHER,bar,RO));
        CHECK(!vmm_unmap_page_in_space(peer_root,SLOT,&old));
        CHECK(!vmm_protect_page_in_space(peer_root,SLOT,RW));
        CHECK(!vmm_reserved_guard_close(&guard,&inventory,&detail));
        CHECK(vmm_map_page_in_space(peer_root,OTHER,frames[3],RW));
        *(volatile uint64_t *)OTHER=100+i;
        CHECK(vmm_unmap_page_in_space(peer_root,OTHER,&old) && old==frames[3]);
        CHECK(pro121_window_read(OTHER)==1);
        vmm_destroy_address_space(peer_root);
        CHECK(twin());
        /* Suspend twice in the kernel CR3 despite the worker binding. */
        bool temporary=i==2 || i==5;
        struct root_scope scope={0};
        if(temporary){
            CHECK(window_select(worker,kernel_cr3));
            CHECK(root_scope_begin(&scope) && find_address_space_record(peer_root)->pins==2);
            struct root_scope nested={0};
            CHECK(root_scope_begin(&nested) && !root_scope_move(&scope,false,true));
            root_scope_end(&nested);
            struct root_scope copy=scope;
            CHECK(!root_scope_move(&copy,false,true));
            scope.generation++;
            CHECK(!root_scope_move(&scope,false,true) && read_cr3()==kernel_cr3);
            scope.generation--;
            CHECK(read_cr3()==kernel_cr3 && !inspect(request(0)));
            CHECK(!vmm_reserved_guard_close(&guard,&inventory,&detail));
        }
        ++turns;
        scheduler_yield();
        CHECK(scheduler_current_thread_id()==worker && !permit);
        CHECK(read_cr3()==(temporary?kernel_cr3:peer_root));
        if(temporary){
            CHECK(window_select(worker,peer_root));
            root_scope_end(&scope);
            CHECK(read_cr3()==peer_root && find_address_space_record(peer_root)->pins==1);
            CHECK(!root_scope_move(&scope,false,true));
        }
    }
    CHECK(exiting && !reserved_guard.owner && read_cr3()==peer_root);
}
static void handoff(void) {
    CHECK(empty_slot(0) && window_owner() && twin());
    uint64_t before=window_switches(),n=turns,free=pmm_free_frames();
    if(n%2)window_quantum();else scheduler_yield();
    CHECK(window_switches()==before+2 && turns==n+1 && window_owner() && !permit);
    CHECK(read_cr3()==kernel_cr3 && twin() && empty_slot(0) && window_pinned(peer_root));
    CHECK(find_address_space_record(peer_root)->pins==((n==2 || n==5)?2u:1u));
    CHECK(*(volatile uint64_t *)pmm_phys_to_virt(frames[3])==100+n);
    CHECK(pro121_window_read(OTHER)==1 && pro121_window_read(SLOT)==1);
    vmm_destroy_address_space(peer_root);
    CHECK(twin() && free==pmm_free_frames() && vmm_reserved_guard_check(&guard,&inventory,&detail));
}
static void private_root_test(void) {
    uint64_t free=pmm_free_frames(),old=0;
    CHECK(vmm_create_address_space(&peer_root) && twin());
    /* This extra lower branch is outside the kernel inventory. Refuse
     * admission even though its data frame is ordinary unrelated RAM. */
    CHECK(vmm_map_page_in_space(peer_root,0x400000,frames[3],RW));
    struct vmm_reserved_guard rejected={0};
    CHECK(!twin() && !admit(&rejected) && detail.walk.reason==VMM_ALIAS_ROOT &&
          !reserved_guard.owner && !window_pinned(peer_root));
    CHECK(vmm_unmap_page_in_space(peer_root,0x400000,&old) && old==frames[3]);
    CHECK(address_space_records[0].table_count==3);
    vmm_destroy_address_space(peer_root);
    peer_root=0;
    CHECK(vmm_diagnostic_sole_kernel_root(kernel_cr3) && pmm_free_frames()==free);
    trace("PASS untracked private branch refused, 3 child tables reclaimed\n");
}
static void schedule_start(void) {
    CHECK(fpu_init());
    scheduler_init();
    owner=scheduler_current_thread_id();
    private_root_test();
    CHECK(image_drain_test() && vmm_diagnostic_sole_kernel_root(kernel_cr3));
    trace("PASS pinned leaf retained through process release, drain blocked new pins and recovered frames\n");
    CHECK(owner && vmm_create_address_space(&peer_root) && twin());
    CHECK(image_create(peer_root));
    CHECK(twin());
    /* A tracked leaf with unexpected permissions and an extra leaf in
     * the same PT must each prevent admission before either is used. */
    struct vmm_reserved_guard drift={0},extra={0};
    CHECK(vmm_protect_page_in_space(peer_root,0x401000,RW|VMM_PAGE_USER));
    CHECK(!admit(&drift) && detail.walk.reason==VMM_ALIAS_ROOT && !reserved_guard.owner);
    CHECK(vmm_protect_page_in_space(peer_root,0x401000,VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE) && twin());
    uint64_t removed=0;
    CHECK(vmm_map_page_in_space(peer_root,0x402000,frames[3],RW|VMM_PAGE_USER));
    CHECK(!admit(&extra) && detail.walk.reason==VMM_ALIAS_ROOT && !reserved_guard.owner);
    CHECK(vmm_unmap_page_in_space(peer_root,0x402000,&removed) && removed==frames[3] && twin());
    trace("PASS private process image, permission drift and extra leaf refused\n");
    worker=window_spawn(peer,peer_root);
    CHECK(worker && worker!=owner && window_pinned(peer_root));
    CHECK(!window_select(worker+1,peer_root) && !window_select(worker,peer_root+4096));
    CHECK(denials==2);
    denials=0;
}
static void replacement(void *arg) {
    (void)arg;
    CHECK(read_cr3()==peer_root && scheduler_current_thread_id()==worker);
    CHECK(pro121_window_read(SLOT)==1 && image_touch(0));
    /* The abandoned stack cannot perform either release itself. */
    struct root_scope outer={0},inner={0};
    CHECK(root_scope_begin(&outer));
    root_scope_caller(&outer);
    CHECK(root_scope_begin(&inner) && find_address_space_record(peer_root)->pins==3);
    CHECK(vmm_root_drain(peer_root,outer.generation)==VMM_RETIRE_BUSY);
    root_scope_caller(&inner);
    struct root_scope denied={0};
    CHECK(!root_scope_begin(&denied) && read_cr3()==peer_root);
    root_scope_kernel(&inner);
    scheduler_exit_current();
    CHECK(false);
}
/* With one CPU, IRQs masked and I/O services disabled, no writer or
 * new scheduler pin can intervene between admission and destruction. */
bool window_release_ready(uint64_t root){
    return root==peer_root && read_cr3()==kernel_cr3 && window_owner() &&
           !(reserved_guard_flags()&512) && !reserved_guard.owner && !permit &&
           empty_slot(0) && !window_pinned(root) && twin();
}
static void retire(void) {
    CHECK(!window_pinned(peer_root) && window_reap(worker));
    uint64_t old=peer_root;
#ifdef SRVROS_PRO121_COMBINED_VM
    if(combined_retire) {
        combined_race();
        remote_steps(1);
    } else
#endif
    CHECK(twin() && image_step() && twin());
    /* A fresh guard interrupts retirement after one page. No runnable
     * context pins the root here, so this refusal must come from VMM. */
    struct vmm_reserved_guard retry={0};
    CHECK(admit(&retry) && image_denied() && !image_step() && twin());
    CHECK(vmm_reserved_guard_close(&retry,&inventory,&detail));
#ifdef SRVROS_PRO121_COMBINED_VM
    if(combined_retire)remote_steps(PRIVATE_PAGES-1);
    else
#endif
    for(unsigned i=1;i<PRIVATE_PAGES;i++)CHECK(image_step() && twin());
    struct vmm_reserved_guard late={0};
    CHECK(admit(&late) && !image_finish() && twin());
    CHECK(vmm_reserved_guard_close(&late,&inventory,&detail));
    CHECK(image_finish());
    CHECK(!find_address_space_record(old) && pmm_frame_has_tag(old,PMM_FRAME_FREE));
    peer_root=0;
    CHECK(vmm_diagnostic_sole_kernel_root(kernel_cr3));
}
static void schedule_finish(void) {
    CHECK(turns==8 && denials==2 && scheduler_preemptions()==4 && window_switches()==16);
    /* Even after close, a continuation still pins the root. */
    CHECK(window_stale_resume(peer_root) && twin());
    trace("PASS stale binding and resume generations refused before scheduler commit\n");
    exiting=true;
    CHECK(window_pinned(peer_root) && !image_step());
    CHECK(vmm_try_destroy_address_space(peer_root)==VMM_RETIRE_BUSY);
    vmm_destroy_address_space(peer_root);
    CHECK(twin());
    scheduler_yield();
    CHECK(window_switches()==18 && window_owner());
    uint64_t stale=worker;
    retire();
    CHECK(vmm_create_address_space(&peer_root) && twin());
    CHECK(image_create(peer_root));
    CHECK(twin());
    worker=window_spawn(replacement,peer_root);
    CHECK(worker>stale && !window_select(stale,peer_root));
    scheduler_yield();
    CHECK(window_switches()==20 && window_owner() && !find_address_space_record(peer_root)->pins);
    trace("PASS scoped CR3 suspension, nested refusal, drain and cancelled stack pin recovery\n");
    retire();
    trace("PASS 2 process lifetimes, 10 pages, guarded retry, futex and heap cleanup\n");
    trace("PASS 20 switches, 4 injected quanta, 2 kernel CR3 resumptions, 2 lifetimes, stale ID refused\n");
}

/* QEMU only, with topology checked. Never expose the local APIC to CPL3. */
#include "../src/arch/x86_64/lapic.h"
#include "../src/arch/x86_64/irq.h"
#define TIMER_VA (SLOT-4096)
static volatile uint32_t *const apic=(volatile uint32_t *)TIMER_VA;
static volatile unsigned deliveries;
static volatile bool irq_resumed,exit_irq;
bool window_exit_interrupt(void){return exit_irq;}
extern void idt_init(void);
extern volatile uint64_t timer_irq_ticks;
extern void __real_irq_dispatch(uint64_t);
void window_publish_worker(uint64_t id){
    CHECK(!sibling && id>worker && scheduler_current_thread_id()==worker);
    sibling=id;
}
extern bool window_reap_sibling(uint64_t);

static void timer_map(void){
    uint32_t a,d;
    __asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(0x1b));
    CHECK(!d && (a&0xfffffc00u)==0xfee00800u);
    /* Replace the early fault-only IDT with the production gates. */
    idt_init();
    irq_init();
    CHECK(irq_legacy_pic_mask()==0xffff && !kernel_mapping_count && lapic_init());
    CHECK(kernel_mapping_count==1 && kernel_mappings[0].virtual_address==TIMER_VA &&
        vmm_kernel_mmio_page_matches(kernel_cr3,TIMER_VA,0xfee00000,bits,true));
    apic[0x320/4]=1u<<16;
    apic[0x80/4]=0;
}
static void timer_unmap(void){
    uint64_t old;
    apic[0x320/4]=1u<<16;
    apic[0x380/4]=0;
    CHECK(!(reserved_guard_flags()&512) && vmm_diagnostic_sole_kernel_root(kernel_cr3) &&
          kernel_mapping_count==1 && kernel_mappings[0].virtual_address==TIMER_VA);
    CHECK(vmm_unmap_page_in_space(kernel_cr3,TIMER_VA,&old) && old==0xfee00000);
    kernel_mappings[--kernel_mapping_count]=(struct kernel_mapping){0};
}
static void arm(void){
    apic[0x3e0/4]=3;
    apic[0x320/4]=32;
    apic[0x380/4]=625000;
}
#ifdef SRVROS_PRO121_COMBINED_VM
#include "pro121_schedule_combined.inc"
#endif
void window_arm_timer(void){
    CHECK(scheduler_current_thread_id()==sibling && !deliveries && !irq_resumed);
    arm();
}
/* Interrupt the exit continuation while a dequeued sibling still owns
 * its wait reference. The sibling must drain before the reaper can run. */
void window_preempt_exit(void){
    CHECK(scheduler_current_thread_id()==worker && deliveries==2 && irq_resumed && !exit_irq);
    deliveries=0;
    irq_resumed=false;
    exit_irq=true;
    arm();
    for(unsigned i=0;i<2;i++)__asm__ volatile("sti; hlt; cli":::"memory");
    CHECK(deliveries==2 && irq_resumed && scheduler_current_thread_id()==worker);
    exit_irq=false;
}
/* Observe the real IRQ handler before preemption. EOI and tick
 * advancement must have completed when it hands control back to IDT. */
void __wrap_irq_dispatch(uint64_t vector){
#ifdef SRVROS_PRO121_COMBINED_VM
    if(guest_cpu()){
        CHECK(vector==32 || vector==46);
        __real_irq_dispatch(vector);
        CHECK(!(apic[0x110/4]&(1u<<(vector-32))));
        return;
    }
#endif
    CHECK(vector==32 && scheduler_current_thread_id()==(exit_irq?worker:sibling) &&
          read_cr3()==peer_root && !(reserved_guard_flags()&512) &&
          (apic[0x110/4]&1) && deliveries<2);
    uint64_t tick=timer_irq_ticks;
    __real_irq_dispatch(vector);
    CHECK(timer_irq_ticks==tick+1 && timer_ticks()==tick+1 && !(apic[0x110/4]&1));
    if(++deliveries==1)arm();
    else apic[0x320/4]=1u<<16;
}
void window_timer_return(bool kernel){
    CHECK(kernel==exit_irq && scheduler_current_thread_id()==(kernel?worker:sibling));
    if(deliveries==2)irq_resumed=true;
}
static void user_lifetime(bool cancel){
    uint64_t free=pmm_free_frames(),before=window_switches(),previous=worker;
    CHECK(vmm_create_address_space(&peer_root) && image_user_start(peer_root,cancel) && twin());
    worker=window_spawn(image_enter,kernel_cr3);
    CHECK(worker>previous);
    scheduler_yield();
    CHECK(image_user_progress(1) && twin());
    guard=(struct vmm_reserved_guard){0};
    CHECK(admit(&guard));
    uint64_t retained=pmm_free_frames();
    for(unsigned i=0;i<2;i++){
        scheduler_yield();
        CHECK(image_user_progress(2) && twin() && !image_step() && pmm_free_frames()==retained);
    }
    CHECK(vmm_reserved_guard_close(&guard,&inventory,&detail));
    scheduler_yield();
    CHECK(image_user_progress(3) && twin());
    guard=(struct vmm_reserved_guard){0};
    CHECK(admit(&guard) && image_denied() && image_user_progress(3) && !image_step());
    uint64_t switches=window_switches(),preemptions=scheduler_preemptions();
    deliveries=0;
    irq_resumed=false;
    CHECK(sibling>worker && find_address_space_record(peer_root)->pins==2);
    scheduler_yield();
    CHECK(deliveries==2 && !irq_resumed && window_switches()==switches+2 &&
          scheduler_preemptions()==preemptions+1 && image_user_progress(3));
    CHECK(image_resume_peer() && !image_step());
    scheduler_yield();
    CHECK(irq_resumed && image_two_blocked() && image_denied() && image_two_blocked() && !image_step());
#ifdef SRVROS_PRO121_COMBINED_VM
    command(CHECK_GUARD);
    CHECK(image_two_blocked() && twin() && vmm_reserved_guard_check(&guard,&inventory,&detail));
#endif
    CHECK(image_user_wake() && !image_step());
    scheduler_yield();
    CHECK(exit_irq && deliveries==2 && !irq_resumed && scheduler_preemptions()==preemptions+2);
    CHECK(image_user_progress(5) && twin() && window_pinned(peer_root));
    CHECK(!window_reap(worker) && !image_step() && !image_finish());
    vmm_destroy_address_space(peer_root);
    CHECK(twin() && image_user_progress(5));
    scheduler_yield();
    CHECK(!exit_irq && irq_resumed && image_user_progress(5) && twin() && !window_pinned(peer_root));
    CHECK(!find_address_space_record(peer_root)->pins);
    CHECK(window_reap_sibling(sibling));
    sibling=0;
    CHECK(!image_step() && !image_finish() && image_user_progress(5) && twin());
    CHECK(vmm_reserved_guard_close(&guard,&inventory,&detail));
#ifdef SRVROS_PRO121_COMBINED_VM
    combined_retire=true;
#endif
    retire();
#ifdef SRVROS_PRO121_COMBINED_VM
    combined_retire=false;
    trace("PASS guarded CPU1 refusal with two waiters, 5 remote flushes before process frame reuse\n");
#endif
    CHECK(image_user_done() && window_switches()==before+18 && pmm_free_frames()==free);
    trace("PASS SYS_THREAD_CREATE, IDT and IRQ dispatch, 4 tick and EOI checks\n");
    trace("PASS syscall_dispatch, 2 queued waiters, 4 LAPIC interrupts, user and exit preempted\n");
    trace(cancel?"PASS ring3 cancellation, blocked futex, rollback and deferred reap\n":
                 "PASS ring3 exit, blocked futex, rollback and deferred reap\n");
}
