/* Post-survey only. Keep the normal xHCI driver and workspace durability
 * protocol. No desktop, audio, networking, or internal storage driver. */
#include "pro121_efi_return.h"
#ifdef PRO121_PARKED_POWER
#include "pro121_cpu.h"
#endif
#include <srvros/arch.h>
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include <srvros/vfs.h>
#include <srvros/workqueue.h>
#include <srvros/workspace.h>
#include <srvros/workspace_log.h>
#include <srvros/xhci.h>

bool lapic_init(void);
void lapic_timer_init(uint8_t,uint32_t);
bool ioapic_init(void);

static void hex(char *out,uint64_t v,unsigned digits) {
    out[digits]=0;
    while (digits) {
        out[--digits]="0123456789abcdef"[v&15];
        v>>=4;
    }
}
static void digest(char out[65],const uint8_t *bytes) {
    for (unsigned i=0;i<32;i++) hex(out+2*i,bytes[i],2);
}
#ifdef PRO121_MAPPING_TRACE
static void stage(const char *name,const struct pro121_mode *m,const struct pro121_regions *p) {
    char base[17],frame[65],ring[65];
    hex(base,m->base,16);
    digest(frame,p->frame);
    digest(ring,p->ring);
    console_printf("pro121-map: stage=%s base=%s width=%u height=%u pitch=%u frame=%s ring=%s\n",
        name,base,m->width,m->height,m->pitch,frame,ring);
}
#endif
static void report(const struct pro121_receipt *r) {
    const struct pro121_efi_expected *x=r->expected;
    char release[17],registers[65],ggtt[65];
    hex(release,r->release,16);
    console_printf("pro121-efi: v=2 release=%s synthetic=%u status=%u matched=%u surveyed=%u maps=%u unmaps=%u uncertain=%u grants=0\n",
        release,(uint64_t)x->synthetic,(uint64_t)r->result,(uint64_t)(r->result==PRO121_EFI_CONSISTENT),
        (uint64_t)r->surveyed,(uint64_t)r->opened,(uint64_t)r->closed,(uint64_t)r->uncertain);
    console_printf("pro121-efi-boot: start=%u exit=%u cpu=%u smi=%u\n",x->nonce,x->exited,(uint64_t)x->cpu,(uint64_t)x->smi);
#ifdef PRO121_MAPPING_TRACE
    if (x->nonce) {
        const struct pro121_mapping *t=&x->mapping;
        digest(registers,t->early.registers);
        digest(ggtt,t->early.ggtt);
        console_printf("pro121-map: loaded=%u prepared=%u observed=%u registers=%s ggtt=%s\n",
            t->loaded,t->prepared,x->observed,registers,ggtt);
        stage("preload",&t->before,&t->first);
        stage("prestart",&t->after,&t->last);
        if (r->surveyed) stage("kernel",&x->loader,&x->kernel);
    }
#endif
    if (x->nonce) {
        digest(registers,x->initial.registers);
        digest(ggtt,x->initial.ggtt);
        console_printf("pro121-efi-before: registers=%s ggtt=%s\n",registers,ggtt);
    }
    if (r->surveyed) {
        digest(registers,x->live.registers);
        digest(ggtt,x->live.ggtt);
        console_printf("pro121-efi-after: registers=%s ggtt=%s aliases=%u\n",registers,ggtt,(uint64_t)x->live.aliases);
    }
}

bool pro121_save_receipt(const struct pro121_receipt *r,bool (*safe)(bool)) {
    if (!r || !r->expected || !r->release || !safe || r->uncertain ||
        r->opened!=r->closed || (unsigned)r->result>=PRO121_EFI_READY ||
        (r->surveyed && r->opened!=(r->expected->synthetic ? 0u : 4123u)) ||
        (r->result==PRO121_EFI_CONSISTENT && (!r->surveyed || r->expected->release!=r->release)) || !safe(false)) return false;
    report(r);
    block_init();
    vfs_init();
    scheduler_init();
    workqueue_init();
    if (!scheduler_start_idle_worker()) return false;
    timer_wall_init();
#ifdef PRO121_CPU_WAKE
    extern bool pro121_lapic_ready;
    if (!pro121_lapic_ready && !lapic_init()) return false;
#else
    if (!lapic_init()) return false;
#endif
    lapic_timer_init(32,10000000);
    ioapic_init();
    xhci_init();
    arch_enable_interrupts();
    if (!timer_wait_ticks_bounded(5,100000000) || !safe(true)) return false;
    scheduler_enable_io_services();
#ifdef PRO121_PARKED_POWER
    pro121_parked_measure(safe);
    if (!safe(true)) return false;
#endif
    if (!workspace_mount("8adf57e0")) return false;
    bool started=workspace_log_start_capture();
    bool checkpoint=started && workspace_log_pause();
    bool verified=checkpoint && safe(true);
    console_printf("pro121-efi-return: checkpoint=%u guards=%u workspace=8adf57e0\n",
                   (uint64_t)checkpoint,(uint64_t)verified);
    bool saved=started && workspace_log_stop();
    bool clean=workspace_unmount();
    if (!verified || !saved || !clean || workspace_active() || !safe(true)) return false;
    console_write("pro121-efi-return: saved=1 unmounted=1 guards=1 resetting\n");
    console_sync();
    return true;
}
