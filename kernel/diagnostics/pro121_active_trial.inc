/* Fixed CPU1 run queue, using the kernel's scheduler_switch.S ABI. No
 * concurrent entry into the production scheduler's single-CPU globals. */
struct active_context {
    uint64_t rbx,rbp,r12,r13,r14,r15,rsp,rip;
};
extern void scheduler_context_switch(struct active_context *,struct active_context *);
extern uint64_t pro121_active_work(uint64_t);
extern uint64_t pro121_work_ready;
extern unsigned char pro121_fx_before[512],pro121_fx_after[512];
static struct active_context dispatcher,contexts[2];
static uint64_t stacks[2][4096] __attribute__((aligned(16)));
static uint64_t runs[2],active_seq,returned_seq,allow_ack;
static unsigned selected;
uint64_t pro121_saved_r10;
unsigned char pro121_damage;
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static void active_profile(void){
    CHECK(executable_cmdline_request.response && executable_cmdline_request.response->cmdline);
    const char *arg=executable_cmdline_request.response->cmdline;
    const char *names[]={"bad-r10","bad-xmm"};
    for(unsigned k=0;k<2;k++){
        unsigned j=0;
        while(arg[j] && arg[j]==names[k][j])++j;
        if(!arg[j] && !names[k][j])pro121_damage=k+1;
    }
}

#include "pro121_recovery_trial.inc"
#include "pro121_allocation_trial.inc"
static void active_worker(void){
    unsigned id=selected;
    for(;;){
        uint64_t seq=active_seq;
        CHECK(selected==id && seq==2+id+2*runs[id]);
        uint64_t fault;
        __asm__ volatile("mov %%cr2,%0":"=r"(fault));
        CHECK(pro121_active_work(seq) && acquire(&pro121_work_ready)==seq);
        uint64_t after;
        __asm__ volatile("mov %%cr2,%0":"=r"(after));
        CHECK(fault==after && !(reserved_guard_flags()&512));
        int changed=memcmp(pro121_fx_before,pro121_fx_after,416);
        if(pro121_damage){
            CHECK(seq==2 && acquire(&channel.ack)==1 && deliveries==1);
            if(pro121_damage==1 && pro121_saved_r10==0x70b && !changed)
                stop(18,"REFUSED corrupt R10 before acknowledgement\n");
            if(pro121_damage==2 && pro121_saved_r10==0x70a && changed &&
               !memcmp(pro121_fx_before,pro121_fx_after,400) &&
               memcmp(pro121_fx_before+400,pro121_fx_after+400,16))
                stop(18,"REFUSED corrupt XMM15 before acknowledgement\n");
            stop(17,"FAIL incorrect corruption signature\n");
        }
        CHECK(pro121_saved_r10==0x70a && !changed);
        CHECK(stacks[id][0]==0x121000+id && deliveries==seq-1);
        if(channel.op==ENTER_ROOT)compete(1);
        ++runs[id];
        scheduler_context_switch(&contexts[id],&dispatcher);
    }
}
static void run_worker(uint64_t seq){
    selected=(seq-2)%2;
    unsigned id=selected;
    if(!runs[id]){
        stacks[id][0]=0x121000+id;
        contexts[id].rsp=(uintptr_t)&stacks[id][4095];
        contexts[id].rip=(uintptr_t)active_worker;
    }
    active_seq=seq;
    scheduler_context_switch(&dispatcher,&contexts[id]);
    while(recovery.phase)resume_writer(id);
    CHECK(runs[id]==(seq-2)/2+1 && contexts[id].rsp>(uintptr_t)stacks[id] &&
          contexts[id].rsp<(uintptr_t)&stacks[id][4096]);
    /* Keep the old root pinned even after the hardware CR3 switch, until
     * CPU0 observes a completed worker and explicitly permits its ack. */
    if(channel.op==LEAVE_ROOT){
        publish(&returned_seq,seq);
        await_seq(&allow_ack,seq);
    }
}
