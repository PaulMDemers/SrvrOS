#include "pro112_limits.h"
#ifdef SRVROS_PRO112_WIFI
#include "pro112_cpu.h"
#endif
/* Pre-init only. Linear staging and tiled mirrors stay private to the
 * broker. Only the live build publishes through the pinned flip callback. */
#include <srvros/display_access.h>
#include "pro112_broker_tiles.h"
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
#include "pro112_delta.h"
struct b112_delta delta112;
#endif
#include "pro112_wake_recipe.h"

#ifdef SRVROS_PRO112_PRESENT
#include "pro112_queue.h"
struct q112 *queue112;
static unsigned replay112,unique112;
#endif
#if defined(SRVROS_PRO112_PRESENT) || defined(SRVROS_PRO112_LIVE)
static bool qualified112;
#ifdef SRVROS_PRO112_INTERACTIVE
static uint64_t home112_hold;
static bool unified112;
#endif
#endif
#ifdef SRVROS_PRO112_LIVE
#include "pro112_live.h"
static unsigned repeats112;
#endif
static struct {
    struct display_access_token token;
    struct limine_framebuffer fb;
    struct b112_tiles tiles;
    uint64_t pa,pid,staging,frames,damages,copied,audits,begins,ends;
    unsigned status;
    bool vm,active,stage_free,fault,prepared,exited,clean,excluded,stale,freed;
} broker112;

#ifdef SRVROS_PRO112_FORCED
#include "pro112_forced.inc"
#endif
enum { B112_STAGE_PAGES=(B112_W*B112_H*4+4095)/4096 };
static bool b112_tags(uint64_t pa,unsigned pages,enum pmm_frame_tag tag) {
    for (unsigned j=0;j<pages;j+=4096)
        if (!pmm_frames_have_tag(pa+4096ull*j,pages-j>4096 ? 4096 : pages-j,tag)) return false;
    return true;
}
static bool b112_context(void) {
    return vmm_kernel_root_current(vmm_kernel_address_space()) &&
        display_access_pinned(&broker112.token) && !display_access_allowed();
}
static bool b112_prepare(uint64_t pa,uint32_t w,uint32_t h) {
    return pa==broker112.pa && w==B112_W && h==B112_H && b112_context();
}
static bool b112_active(void) { return broker112.active; }
/* A failed copy has no hardware side effects. Permit broker teardown
 * while refusing any further begin or frame with this lease. */
static bool b112_available(void) { return display_access_pinned(&broker112.token); }
static bool b112_begin(void) {
    uint64_t pid=process_pid(process_current());
    if (!pid || broker112.fault || broker112.begins || !b112_context()) return false;
    broker112.pid=pid;
    broker112.begins++;
    broker112.active=b112_damage(&broker112.tiles,0,0,B112_W,B112_H);
    return broker112.active;
}
static void b112_mark(uint32_t x,uint32_t y,uint32_t w,uint32_t h) {
    uint64_t pid=broker112.pid;
    /* Damage originates on the writer's root. Never touch a surface here. */
    if (!broker112.active || pid!=process_pid(process_current()) || !display_access_pinned(&broker112.token) ||
        !display_present_owned_staging(pid) || display_present_can_write(pid==1 ? 2 : 1) ||
        !b112_damage(&broker112.tiles,x,y,w,h)) broker112.fault=true;
    else broker112.damages++;
}
static bool b112_frame(const void *pixels,uint64_t pitch) {
    uint64_t n=broker112.frames,pa;
#ifdef SRVROS_PRO112_APPS
    uint64_t entry=timer_monotonic_us();
#endif
    if (!b112_context() || !broker112.active || broker112.fault || n>=PRO112_CLIENT_LIMIT ||
        process_pid(process_current())!=broker112.pid || !pixels || pitch!=B112_W*4 ||
        !vmm_virt_to_phys((uint64_t)pixels,&pa) || (pa&4095) ||
        pixels!=pmm_phys_to_virt(pa) || (n && broker112.staging!=pa) ||
        !(pa+B112_STAGE_PAGES*4096ull<=broker112.pa || pa>=broker112.pa+2*B112_WORDS*4ull)) goto bad;
    broker112.staging=pa;
    unsigned back=n&1;
    bool audit=n<2 || (n+1)%30==0;
#if defined(SRVROS_PRO112_PRESENT) || defined(SRVROS_PRO112_LIVE)
    static uint32_t dirty[B112_ROWS];
    for (unsigned i=0;i<B112_ROWS;i++) dirty[i]=broker112.tiles.dirty[back][i];
#endif
    uint32_t *mirror=(uint32_t *)broker112.fb.address+back*B112_WORDS;
    int copied;
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
    if (n>=2)
        copied=b112_delta_pack(&broker112.tiles,back,mirror,pixels,audit,dirty,&delta112);
    else
#endif
        copied=b112_pack(&broker112.tiles,back,mirror,pixels,audit);
    if (copied<0 || (n<2 && copied!=B112_PAGES) || !b112_context()) goto bad;
#ifdef SRVROS_PRO112_APPS
    pipeline112[n].entry=entry;
    pipeline112[n].tiles=copied;
    pipeline112[n].candidates=n<2 ? B112_PAGES : delta112.candidates;
    pipeline112[n].writes=n<2 ? B112_PAGES*64 : delta112.writes;
    pipeline112[n].packed=timer_monotonic_us();
#endif
#ifndef SRVROS_PRO112_LIVE
    if (!copied) goto bad;
#else
    /* Waiting for a button or release can generate a paced present with
     * no changed pixels. Both slots must already have been initialized. */
    if (!copied) repeats112++;
#endif
#ifdef SRVROS_PRO112_PRESENT
    if (!q112_append(queue112,n,(uint64_t *)broker112.fb.address+back*(B112_WORDS/2),dirty)) goto bad;
#endif
#ifdef SRVROS_PRO112_LIVE
    if (!broker112.vm && !live112_frame(n,broker112.fb.address,dirty)) goto bad;
#endif
#ifdef SRVROS_PRO112_APPS
    pipeline112[n].complete=timer_monotonic_us();
#endif
    broker112.audits+=audit;
    broker112.copied+=copied;
    broker112.frames++;
    return true;
bad:
    broker112.fault=true;
    return false;
}
static bool b112_end(void) {
    if (!b112_context() || !broker112.active) return false;
#ifdef SRVROS_PRO112_LIVE
#ifdef SRVROS_PRO112_WIFI
    pro112_cpu_dim(false);
#endif
    if (!broker112.vm && !live112_end(broker112.fb.address,broker112.frames,broker112.fault)) return false;
#endif
#ifdef SRVROS_PRO112_FORCED
    forced112.automatic=forced112.in_cleanup && forced112.sent && broker112.frames==90;
#endif
    broker112.active=false;
    broker112.ends++;
    return true;
}
static void b112_retired(bool restored) {
    broker112.stage_free=restored && broker112.staging &&
        !display_present_owned_staging(broker112.pid) &&
        b112_tags(broker112.staging,B112_STAGE_PAGES,PMM_FRAME_FREE);
}
#ifdef SRVROS_PRO112_INTERACTIVE
#include "pro112_panel.inc"
#endif
static const struct display_present_backend b112_backend={
#ifdef SRVROS_PRO112_INTERACTIVE
    .pro112_desktop=true,.brightness=pwm112_level,.idle_dim=pwm112_idle,
#ifdef SRVROS_PRO112_WIFI
    .idle_begin=pwm112_idle_begin,.idle_minimum=pwm112_idle_minimum,
#endif
#endif
#ifdef SRVROS_PRO112_LIVE
    .set_checkpoint=live112_checkpoint,
#endif
    .prepare=b112_prepare,.available=b112_available,.active=b112_active,
    .begin=b112_begin,.damage=b112_mark,.frame=b112_frame,.end=b112_end,.report_end=b112_retired
};

#ifdef SRVROS_PRO112_APPS
#include "pro112_pipeline.inc"
#endif
static void broker112_report(void) {
#ifdef SRVROS_PRO112_APPS
    pipeline112_report();
#endif
    console_printf("pro112-broker: v=1 vm=%u prepared=%u excluded=%u pid=%u begins=%u damage=%u frames=%u tiles=%u audits=%u ends=%u fault=%u\n",
        (uint64_t)broker112.vm,(uint64_t)broker112.prepared,(uint64_t)broker112.excluded,broker112.pid,
        broker112.begins,broker112.damages,broker112.frames,broker112.copied,broker112.audits,broker112.ends,(uint64_t)broker112.fault);
#ifdef SRVROS_PRO112_LIVE
#ifdef SRVROS_PRO112_FORCED
    console_printf("pro112-forced: frame=%u signal=%u cleanup=%u automatic=%u idle=%u\n",
        (uint64_t)forced112.frame,(uint64_t)forced112.sent,(uint64_t)forced112.cleanup,
        (uint64_t)forced112.automatic,(uint64_t)forced112.idle);
#endif
    console_printf("pro112-repeat: frames=%u\n",(uint64_t)repeats112);
    console_printf("pro112-broker-end: exited=%u status=%u clean=%u stale_denied=%u staging_free=%u freed=%u live=%u\n",
        (uint64_t)broker112.exited,(uint64_t)broker112.status,(uint64_t)broker112.clean,(uint64_t)broker112.stale,
        (uint64_t)broker112.stage_free,(uint64_t)broker112.freed,(uint64_t)!broker112.vm);
#else
    console_printf("pro112-broker-end: exited=%u status=%u clean=%u stale_denied=%u staging_free=%u freed=%u gpu_writes=0\n",
        (uint64_t)broker112.exited,(uint64_t)broker112.status,(uint64_t)broker112.clean,(uint64_t)broker112.stale,(uint64_t)broker112.stage_free,(uint64_t)broker112.freed);
#endif
}
#ifdef SRVROS_PRO112_WIFI
#include "bcm4360_sta.h"
#include "pro112_wifi_display.h"
static bool wifi_fb112;
#endif
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
/* Open the first user address space only after the radio controller
 * has mapped its BARs. Drain the desktop before it retires the mapping. */
static bool b112_launch_desktop(void) {
    uint64_t token=process_lifetime_create();
    bool drained=false;
    struct process_lifetime_status tree={0};
    broker112.exited=token && process_lifetime_run(token,"/fat/bin/deskd",
#ifdef SRVROS_PRO112_INTERACTIVE
#ifdef SRVROS_PRO112_WIFI
        wifi_fb112 ? "--home-wifi --internal --scale=2" :
#endif
        home112_hold ? "--home-apps --scale=2" : "--apps --scale=2",
#else
        "--pro112-apps --scale=2",
#endif
        &broker112.status);
    if (token && process_lifetime_revoke(token)) {
        uint64_t start=timer_monotonic_us();
        do {
            if (!process_lifetime_drain(token) || !process_lifetime_status(token,&tree)) break;
            if (!tree.members) { drained=process_lifetime_release(token); break; }
            scheduler_yield();
        } while (timer_monotonic_us()-start<2000000);
    }
    console_printf("pro112-tree: peak=%u remaining=%u retired=%u\n",tree.peak,tree.members,(uint64_t)drained);
    return drained;
}
#endif
static void broker112_run(void) {
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    broker112.vm=(c>>31)!=0;
    if (!broker112.vm && !display_profile_is_pro112_board()) return;
#ifdef SRVROS_PRO112_LIVE
    if (!broker112.vm && !live112_pending()) return;
#else
    console_write("Pro11,2: automated off-screen window and ownership test. No input needed.\n");
    console_sync();
#endif
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    uint64_t root=vmm_kernel_address_space();
    if (!vmm_diagnostic_sole_kernel_root(root) || !display_present_handoff_idle() ||
        !display_access_allowed() || display_present_available()) goto done;
    broker112.pa=pmm_alloc_frames_tagged(2*B112_PAGES,PMM_FRAME_GENERAL);
    if (!broker112.pa) goto done;
    broker112.fb=(struct limine_framebuffer){.address=pmm_phys_to_virt(broker112.pa),
        .width=B112_W,.height=B112_H,.pitch=2944*4,.bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,
        .red_mask_size=8,.red_mask_shift=16,.green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    console_set_graphics_framebuffer(&broker112.fb);
    struct display_access_token *t=&broker112.token,other={0};
    bool owned=display_access_acquire(0x112,&broker112.token);
    bool pinned=owned && display_access_pin(t);
    broker112.prepared=pinned && display_present_prepare_owned(&broker112.fb,&b112_backend,t);
    broker112.excluded=broker112.prepared && !display_access_acquire(0x113,&other) &&
        !display_access_release(t,true) && !display_present_can_write(1);
    broker112.status=255;
    if (broker112.excluded) {
        __asm__ volatile("sti":::"memory");
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
#ifdef SRVROS_PRO112_WIFI
        bool drained=unified112 && !broker112.vm ? pro112_wifi_run(b112_launch_desktop) : b112_launch_desktop();
#else
        bool drained=b112_launch_desktop();
#endif
        if (!drained) { __asm__ volatile("cli":::"memory"); return; }
#else
#ifdef SRVROS_PRO112_FORCED
        const char *args="--pro112-forced --scale=2";
#elif defined(SRVROS_PRO112_LIVE)
        const char *args=broker112.vm ? "--pro112-live-ram --scale=2" : "--pro112-live --scale=2";
#else
        const char *args="--pro112-broker-ram --scale=2";
#endif
        broker112.exited=process_run_elf_args_status("/fat/bin/deskd",args,&broker112.status);
#endif
        __asm__ volatile("cli":::"memory");
    }
    broker112.clean=vmm_diagnostic_sole_kernel_root(root) && !broker112.active &&
        (!broker112.prepared || display_present_unprepare_owned(t)) &&
        (!pinned || display_access_unpin(t)) && (!owned || display_access_release(t,true)) &&
        display_present_handoff_idle() && display_access_allowed() && !display_present_available();
#ifdef SRVROS_PRO112_PRESENT
    if (broker112.clean && broker112.stage_free && !broker112.fault &&
        broker112.exited && !broker112.status && broker112.ends==1 && broker112.frames==Q112_COUNT &&
        broker112.audits==8 && b112_tags(broker112.pa,2*B112_PAGES,PMM_FRAME_GENERAL)) {
        unique112=queue112->used;
        for (;replay112<Q112_OUT;replay112++) {
            uint64_t *out=(uint64_t *)broker112.fb.address+(replay112&1)*(B112_WORDS/2);
            if (!q112_draw(queue112,replay112,out,false)) break;
        }
    }
#endif
    if (broker112.clean) {
        console_set_graphics_framebuffer(NULL);
        broker112.stale=owned && !display_access_held(t) && !display_access_pin(t);
        if (b112_tags(broker112.pa,2*B112_PAGES,PMM_FRAME_GENERAL)) {
            volatile uint64_t *ram=broker112.fb.address;
            for (unsigned i=0;i<B112_WORDS;i++) ram[i]=0;
            broker112.fb.address=NULL;
            pmm_free_frame_range(broker112.pa,2*B112_PAGES);
            broker112.freed=b112_tags(broker112.pa,2*B112_PAGES,PMM_FRAME_FREE);
        }
    }
    if (!broker112.clean || !broker112.freed) {
        broker112_report();
        console_write("Pro11,2 broker cleanup uncertain. Power off without retry.\n");
        halt_forever();
    }
done:
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
#if !defined(SRVROS_PRO112_PRESENT) && !defined(SRVROS_PRO112_LIVE)
    console_write("Pro11,2 RAM trial finished. Saving results and returning automatically.\n");
#endif
}

#ifdef SRVROS_PRO112_PRESENT
enum { Q112_PAGES=(sizeof(struct q112)+4095)/4096 };
static uint64_t queue_pa112;
static bool q112_release(void) {
    if (!queue_pa112) return true;
    if (!b112_tags(queue_pa112,Q112_PAGES,PMM_FRAME_GENERAL)) return false;
    volatile uint64_t *p=(volatile uint64_t *)queue112;
    for (unsigned i=0;i<Q112_PAGES*512;i++) p[i]=0;
    queue112=NULL;
    pmm_free_frame_range(queue_pa112,Q112_PAGES);
    bool freed=b112_tags(queue_pa112,Q112_PAGES,PMM_FRAME_FREE);
    queue_pa112=0;
    console_printf("pro112-queue-end: freed=%u\n",(uint64_t)freed);
    return freed;
}
#endif
#if defined(SRVROS_PRO112_PRESENT) || defined(SRVROS_PRO112_LIVE)
/* User address spaces and USB initialization intervened since the
 * boot-time census. Require a fresh whole-root absence proof for BAR0. */
#include "../src/drivers/intel_alias_ram.inc"
static bool q112_unmapped(void) {
    static struct intel_alias_ram_catalog ram;
    struct vmm_alias_inventory inv={0};
    struct vmm_unmapped_detail why={0};
    const struct vmm_physical_span bar={0xa0000000,1024};
    bool ok=intel_alias_ram_prepare(&ram,memmap_request.response) &&
        vmm_diagnostic_kernel_physical_unmapped(vmm_kernel_address_space(),&bar,1,39,
            ram.ranges,ram.count,&inv,&why);
    console_printf("pro112-post-client: absent=%u tables=%u reason=%u level=%u\n",
        (uint64_t)ok,(uint64_t)inv.tables,(uint64_t)why.walk.reason,(uint64_t)why.walk.level);
    return ok;
}
#endif
#ifdef SRVROS_PRO112_PRESENT
static void present112_run(void) {
    extern bool pro112_display_boot(const struct limine_framebuffer_response *,const struct limine_memmap_response *);
    queue_pa112=pmm_alloc_frames_tagged(Q112_PAGES,PMM_FRAME_GENERAL);
    if (!queue_pa112) return;
    queue112=pmm_phys_to_virt(queue_pa112);
    volatile uint64_t *p=(volatile uint64_t *)queue112;
    for (unsigned i=0;i<Q112_PAGES*512;i++) p[i]=0;
    broker112_run();
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    bool ready=replay112==Q112_OUT && broker112.stale && broker112.freed &&
        display_present_handoff_idle() && display_access_allowed() &&
        vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()) &&
        b112_tags(queue_pa112,Q112_PAGES,PMM_FRAME_GENERAL);
    bool native=ready && qualified112 && !broker112.vm && display_profile_is_pro112_board() && q112_unmapped();
    console_printf("pro112-queue: ready=%u unique=%u replay=%u native=%u\n",
        (uint64_t)ready,(uint64_t)unique112,(uint64_t)replay112,(uint64_t)native);
    if (native) {
        console_write("Watch the desktop window move and retrace. Automatic return.\n");
        console_sync();
        if (!pro112_display_boot(framebuffer_request.response,memmap_request.response)) {
            console_write("Display cleanup uncertain. Power off without retry.\n");
            console_sync();
            halt_forever();
        }
    } else if (!q112_release()) halt_forever();
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
}
#endif

#ifdef SRVROS_PRO112_LIVE
bool live112_pinned(void) {
    return broker112.active && !broker112.vm && b112_context();
}
bool live112_client(void) {
#ifdef SRVROS_PRO112_INTERACTIVE
    if (unified112) pwm112_open();
#endif
    broker112_run();
#ifdef SRVROS_PRO112_INTERACTIVE
    if (unified112 && !pwm112_close()) return false;
#endif
    /* Client status is evidence, never a reason to skip safe rollback. */
    return !broker112.active && !broker112.vm && display_present_handoff_idle() &&
        display_access_allowed() && vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space());
}
#ifdef SRVROS_PRO112_POINTER
#include "pro112_pointer.inc"
#endif
extern bool xhci_pro112_trial_input_ready(void);
static void live112_run(void) {
    extern bool pro112_display_boot(const struct limine_framebuffer_response *,const struct limine_memmap_response *);
    if (!display_profile_is_pro112_board()) {
        broker112_run();
        return;
    }
    bool input=xhci_pro112_trial_input_ready();
    console_printf("pro112-live-input: ready=%u\n",(uint64_t)input);
    if (!input || !qualified112) return;
#ifdef SRVROS_PRO112_INTERACTIVE
#ifdef SRVROS_PRO112_WIFI
    if (unified112) console_write("Built-in Wi-Fi reconnects automatically. For a new network choose Save & join in Settings, type the password and press Enter. Look for Ping OK. Leave USB attached. Return to console to finish.\n");
#else
    if (unified112) console_write("Unified Home. Test brightness, volume and Settings. Keep USB attached. Return to console to finish.\n");
#endif
    else if (home112_hold)
        console_write("USB Home. Save a NEW note in Text, reopen it, then Return to console. Leave USB attached. Power off if halted.\n");
    else console_write("RAM desktop. Drag Text. Open Help with Command-Space, scroll and resize. Return to console to restore and reboot. Power off if halted.\n");
#elif defined(SRVROS_PRO112_APPS)
    console_write("Drag Help and Text. Automatic exit in about 60 seconds.\n");
#elif defined(SRVROS_PRO112_FORCED)
    console_write("Automatic owner exit during cursor sweep. No input needed.\n");
#else
    console_write("Drag left and right immediately. Lift on Release now.\n");
#endif
    console_sync();
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#ifdef SRVROS_PRO112_POINTER
    ptr112_active=true;
#endif
    if (q112_unmapped() && !pro112_display_boot(framebuffer_request.response,memmap_request.response)) {
        console_write("Live display cleanup uncertain. Power off without retry.\n");
        console_sync();
        halt_forever();
    }
#ifdef SRVROS_PRO112_POINTER
    ptr112_active=false;
#endif
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
#ifdef SRVROS_PRO112_POINTER
    ptr112_dump();
#endif
}
#endif
