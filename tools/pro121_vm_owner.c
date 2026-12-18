/* VM-only scheduler replacement. Never linked into the staged release. */
static void inject_owner(void);
#define PRO121_VM_INJECT() inject_owner()
#include "../kernel/src/scheduler.c"

static void ram_owner(void *unused) {
    (void)unused;
    uint64_t flags=irq_save();
    unsigned levels=0;
    while(levels<6 && scheduler_io_begin())levels++;
    if(levels==6)yield_to(order.slot);
    while(levels) {scheduler_io_end();levels--;}
    irq_restore(flags);
}

static void inject_owner(void) {
    if(io_depth || !scheduler_spawn("vm-blit-owner",ram_owner,NULL))return;
    for(uint64_t i=0;i<thread_capacity;i++) {
        if(thread_at(i)->entry!=ram_owner || thread_at(i)->state!=THREAD_READY)continue;
        /* Model return to the GUI just before it issues its first blit.
         * No user data has been inspected. Restore exclusion on return. */
        scheduler_io_set_user_safe(true);
        yield_to(i);
        scheduler_io_set_user_safe(false);
        return;
    }
}
