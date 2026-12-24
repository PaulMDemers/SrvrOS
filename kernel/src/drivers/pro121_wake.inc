/* Sole early CPU, before audio, USB or desktop startup. Cooperative EFI is
 * an explicit assumption, never inferred from quiet OpRegion samples. */
#if defined(SRVROS_AP_PROBE) || defined(SRVROS_ACPI_BATTERY) || defined(SRVROS_INTEL_WAKE_TRIAL)
#error "Pro wake requires its own serialized image"
#endif
#include <srvros/intel_gt_boot.h>
#include <srvros/intel_engine_census.h>
#include "pro121_wake_policy.h"
#include <srvros/intel_completion_audit.h>
#include <srvros/intel_reader_audit.h>
/* BDW PRM vol.12 p.5. Read-only here. Zero is not an ACK. */
#define P121_SA_STATUS 0x101008u

extern volatile struct limine_bootloader_info_request bootloader_info_request;
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
__attribute__((used,section(".limine_requests")))
static volatile struct limine_firmware_type_request p121_efi={.id=LIMINE_FIRMWARE_TYPE_REQUEST_ID};

enum {P_FW,P_ACK,P_THREAD,P_ENGINE,P_TLB=P_ENGINE+INTEL_ENGINE_COUNT,P_SA,P_MSG,P_RESET,P_PIPE,P_REQ=P_PIPE+3,P_COUNT};
struct p121_readers {
    uint32_t plane[2][3][INTEL_READER_WORDS],tp[2],sa[2];
    unsigned samples,primary,cursor,sprite,mismatch,changed,drift;
};
#ifdef SRVROS_PRO121_AUTO
#define SRVROS_PRO121_TIMELINE
#endif
enum p121_entry { P121_BLOCKED, P121_DISABLED, P121_FIRMWARE };
#define P121_PACKET_WORDS 23u
#ifdef SRVROS_PRO121_CONTROLS
#include <srvros/intel_takeover_preflight.h>
#endif
#ifdef PRO121_STREAMLINED
#include "../../diagnostics/pro121_efi_snapshot.h"
#endif
#ifdef SRVROS_PRO121_PAT
#if !defined(SRVROS_PRO121_HELD) || !defined(SRVROS_PRO121_AUTO) || !defined(SRVROS_PRO121_CONTROLS) || defined(PRO121_FIRST)
#error PAT requires the dedicated held reader recipe
#endif
#include "pro121_pat.h"
#endif
struct p121_wake {
#ifdef SRVROS_PRO121_PAT
    struct p121_pat pat;
#endif
#ifdef PRO121_STREAMLINED
    uint64_t point_ticks,release_ticks;
#endif
#ifdef SRVROS_PRO121_CONTROLS
    struct intel_takeover_result controls;
#endif
    uint32_t packet[2][P121_PACKET_WORDS];
    unsigned packets;
#ifdef SRVROS_PRO121_TIMELINE
    unsigned routes;
    struct p121_route {
        uint64_t begin,end;
        uint32_t cmd,bar,high,aude,acpi,pmcon,enable,status,swsci,active,parm,delay;
    } route[3];
    struct p121_stamp {uint64_t start,end;uint32_t word[5];} timeline[6];
    struct p121_stamp guard_sample[10];
    uint64_t awake_us,extra_us[10];
    unsigned guard_count;
    struct p121_bcs_sample {
        uint64_t begin,end;
        uint32_t words[INTEL_ENGINE_WORDS];
    } bcs[5];
    unsigned bcs_count;
    uint64_t ring_serial;
    enum p121_entry inherited;
    bool guard_complete;
    unsigned stamps;
    bool quiet_complete;
#endif
    struct intel_completion_result completion;
    struct p121_readers readers;
    struct pro121_gt *g;
    const struct intel_fw_result *fw;
    struct intel_gt_access lease;
    struct intel_engine_census engines;
    unsigned maps,retired,phase,grants;
    bool released,observed;
};
static uint64_t p121_va(unsigned i) {return BACKING_VA+4096ull*(i+1);}
static uint64_t p121_pa(struct p121_wake *w,unsigned i) {
    if(i==P_FW)return w->g->asls&~4095ull;
    unsigned reg=i==P_ACK?INTEL_GT_ACK:i==P_THREAD?INTEL_GT_THREAD:
                 i==P_REQ?INTEL_GT_REQUEST:i==P_TLB?0x4000:
                 i==P_SA?P121_SA_STATUS:i==P_MSG?0x8000:i==P_RESET?0x9000:
                 i>=P_PIPE?0x70000+(i-P_PIPE)*4096:intel_engine_pages[i-P_ENGINE];
    return 0xc0000000ull+(reg&~4095u);
}
static unsigned p121_cache_index(unsigned i) {
#ifdef SRVROS_PRO121_PAT
    if(i==P_TLB)return 3;
#endif
    return i==P_FW?0u:2u;
}
static bool p121_leaf(struct p121_wake *w,unsigned i) {
    struct vmm_alias_observation leaf={0};
    return vmm_diagnostic_kernel_alias(w->g->a->common.cr3,p121_va(i),p121_pa(w,i),1,39,&leaf,NULL)
        && leaf.pages==1 && leaf.leaf_sizes==1 && leaf.no_execute && !leaf.user
        && leaf.writable==(i==P_REQ) && leaf.pat_index==p121_cache_index(i);
}
static uint32_t p121_load(unsigned i,unsigned reg) {
    return *(volatile const uint32_t *)(p121_va(i)+(reg&4095));
}
#ifdef SRVROS_PRO121_WAKE
static bool p121_irq_off(void) {
    uint64_t f;
    __asm__ volatile("pushfq; popq %0":"=r"(f)::"memory");
    return !(f&512);
}
#endif
static bool p121_live(void *ctx) {
    struct p121_wake *w=ctx;
    struct intel_gt_endpoint ep;
    if(!p121_irq_off() || !p121_gt_guard(w->g) || !p121_gt_endpoint(w->g,&ep) ||
       !w->maps || w->retired)return false;
    for(unsigned i=0;i<w->maps;i++)if(!p121_leaf(w,i))return false;
    for(unsigned i=0;i<INTEL_FW_WORDS;i++)
        if(p121_load(P_FW,w->g->asls+intel_fw_offsets[i])!=w->fw->sample[0].words[i])return false;
    return true;
}
static bool p121_held(void *ctx) {
    struct p121_wake *w=ctx;
    return w->maps==P_COUNT && w->grants==GT_ACCESS_REQUIRED && p121_live(w);
}
static bool p121_map_next(struct p121_wake *w) {
    unsigned i=w->maps;
    struct pro121_gt *g=w->g;
    uint64_t root=g->a->common.cr3,va=p121_va(i),pa=p121_pa(w,i),old;
    g->firmware=i==P_FW;
    if(vmm_virt_to_phys_in_space(root,va,&old) ||
       (i!=P_FW && !backing_range_reserved(pa,4096)) || !p121_gt_page_ok(g,pa))return false;
#ifdef SRVROS_PRO121_PAT
    if(i==P_TLB && (pa!=P121_PAT_PAGE || !p121_pat_before(g)))return false;
#endif
    if(i==P_REQ && (!p121_live(w) || p121_load(P_ACK,INTEL_GT_ACK)))return false;
    if(!vmm_map_page_in_space(root,va,pa,VMM_PAGE_NO_EXECUTE|
            (i==P_FW?0:VMM_PAGE_CACHE_DISABLE)|(p121_cache_index(i)==3?VMM_PAGE_WRITE_THROUGH:0)|
            (i==P_REQ?VMM_PAGE_WRITABLE:0))) {
        if(vmm_virt_to_phys_in_space(root,va,&old))g->uncertain=true;
        return false;
    }
    w->maps++;
    return p121_leaf(w,i);
}
static bool p121_read_wake(void *ctx,uint32_t reg,uint32_t *out) {
    struct p121_wake *w=ctx;
    if(!out || !p121_gt_live(w->g) || w->maps!=P_COUNT || w->retired)return false;
    unsigned i;
    if(reg==INTEL_GT_REQUEST)i=P_REQ;
    else if(reg==INTEL_GT_ACK)i=P_ACK;
    else if(reg==INTEL_GT_THREAD)i=P_THREAD;
    else return false;
    if(!p121_leaf(w,i))return false;
    *out=p121_load(i,reg);
    return true;
}
static enum intel_gt_write p121_store(void *ctx,uint32_t reg,uint32_t value) {
    struct p121_wake *w=ctx;
    static const uint32_t order[]={0xffff0000u,0x10001u,0x10000u};
    unsigned n=w->lease.writes;
    if(reg!=INTEL_GT_REQUEST || n>=3 || value!=order[n] || !w->lease.pinned ||
       !display_access_pinned(&w->g->token) || !p121_held(w) ||
       (p121_load(P_REQ,reg)&65535)!=(n==2) || p121_load(P_ACK,INTEL_GT_ACK)!=(n==2))
        return GT_WRITE_NONE;
    *(volatile uint32_t *)(p121_va(P_REQ)+(INTEL_GT_REQUEST&4095))=value;
    return GT_WRITE_DONE;
}
static void p121_pause(void *p) {(void)p;__asm__ volatile("pause":::"memory");}
#ifdef SRVROS_PRO121_TIMELINE
#include "pro121_routes.inc"
#include "pro121_init.inc"
/* Called only at verified wake/check boundaries. Capture the same BCS
 * register group as the census. Never follow the ring start address. */
static bool p121_bcs(struct p121_wake *w,unsigned point,uint32_t *census) {
    const unsigned page=P_ENGINE+4;
    if(point>=5 || point!=w->bcs_count || w->lease.state!=GT_ACCESS_AWAKE ||
       !w->lease.pinned || !display_access_held(&w->lease.exclusion) ||
       p121_pa(w,page)!=0xc0022000ull || !p121_leaf(w,page))return false;
    struct p121_bcs_sample *s=&w->bcs[point];
    uint64_t t=now(w);
    if(t<w->lease.last || t<w->lease.begin || t-w->lease.begin>200000)return false;
    s->begin=t-w->lease.begin;
    if(point && s->begin<=w->bcs[point-1].end)return false;
    for(unsigned i=0;i<INTEL_ENGINE_WORDS;i++) {
        s->words[i]=p121_load(page,intel_engine_offsets[i]);
        if(s->words[i]==UINT32_MAX)return false;
        if(census)census[i]=s->words[i];
    }
    uint64_t end=now(w);
    if(end<t || end-t>1000)return false;
    s->end=end-w->lease.begin;
    /* Keep collecting evidence on drift, but never requalify this boot. */
    p121_track_ring(w,point);
    w->bcs_count++;
    return true;
}
static void p121_bcs_report(const struct p121_wake *w) {
    console_printf("pro121-bcs: samples=%u complete=%u base=139264 writes=0\n",
        (uint64_t)w->bcs_count,(uint64_t)(w->bcs_count==5 && w->guard_complete &&
                                       w->released && w->retired==P_COUNT));
    for(unsigned i=0;i<w->bcs_count;i++) {
        const struct p121_bcs_sample *s=&w->bcs[i];
        const uint32_t *v=s->words;
        console_printf("pro121-bcs: point=%u begin_us=%u end_us=%u tail=%u head=%u start=%u ctl=%u lo=%u hi=%u\n",
            (uint64_t)i,s->begin,s->end,(uint64_t)v[0],(uint64_t)v[1],(uint64_t)v[2],
            (uint64_t)v[3],(uint64_t)v[4],(uint64_t)v[5]);
    }
}
#endif
static bool p121_queue(void *ctx,unsigned e,uint32_t *words) {
    struct p121_wake *w=ctx;
    if(e>=INTEL_ENGINE_COUNT || !intel_gt_access_check(&w->lease))return false;
#ifdef SRVROS_PRO121_TIMELINE
    if(e==4)return p121_bcs(w,2+w->engines.samples,words) && intel_gt_access_check(&w->lease);
#endif
    for(unsigned i=0;i<INTEL_ENGINE_WORDS;i++)words[i]=p121_load(P_ENGINE+e,intel_engine_offsets[i]);
    return intel_gt_access_check(&w->lease);
}
#ifdef SRVROS_PRO121_TIMELINE
#include "pro121_timeline.inc"
#endif
#ifdef SRVROS_PRO121_CONTROLS
#include "pro121_controls.inc"
#endif
#include "pro121_completion.inc"
#include "pro121_traffic.inc"
#ifdef SRVROS_PRO121_PAT
#include "pro121_pat.inc"
#endif
static bool p121_loader(void) {
    const struct limine_bootloader_info_response *b=bootloader_info_request.response;
    if(!b || b->revision || !b->name || !b->version)return false;
    const char *name=b->name,*ver=b->version;
    return p121_match(&name,"Limine") && !*name && p121_match(&ver,"11.4.1") && !*ver;
}
static void p121_run_wake(struct p121_wake *w,const struct intel_gt_preflight_result *gt) {
    struct pro121_gt *g=w->g;
    const struct intel_fw_result *fw=w->fw;
    const struct limine_executable_cmdline_response *cmd=executable_cmdline_request.response;
    const struct limine_firmware_type_response *efi=p121_efi.response;
    static bool attempted;
#ifdef SRVROS_PRO121_TIMELINE
    if(!p121_ring_verified || !p121_ring_held())return;
    w->ring_serial=p121_ring_serial;
#endif
    w->phase=1;
    if(attempted || !cmd || cmd->revision || !p121_recipe(cmd->cmdline))return;
    attempted=true;
    w->phase=2;
    if(!p121_loader() || !efi || efi->revision || efi->firmware_type!=LIMINE_FIRMWARE_TYPE_EFI64)return;
    w->phase=3;
    if(gt->status!=GTP_OBSERVED || gt->maps!=4 || gt->retained || fw->status!=IFW_OBSERVED ||
       fw->retained || fw->maps!=2 || g->retired!=6 || g->view!=2 || !g->nvs ||
       g->swsci!=0x8000 || (g->asls&3) || (g->asls&4095)>4096-0x308 ||
       !p121_irq_off() || !p121_gt_guard(g))return;
    for(unsigned n=0;n<2;n++) {
        if(gt->sample[n].requests!=0x10000 || gt->sample[n].ack ||
           fw->sample[n].reads!=INTEL_FW_WORDS || fw->sample[n].words[5]!=0x02000000 ||
           fw->sample[n].words[6]!=31)return;
        for(unsigned i=7;i<INTEL_FW_WORDS;i++)if(fw->sample[n].words[i])return;
    }
    /* Dedicated compiled image + exact opt-in and handoff + validated Pro
     * profile + CLI/exclusion + complete passive prerequisite samples. */
    w->grants=intel_gt_boot_grants(&(struct intel_gt_boot_facts){
        .compiled=true,.recipe=true,.loader=true,.efi64=true,.profile=true,
        .serialized=p121_irq_off(),.excluded=display_access_held(&g->token),
        .prerequisites=p121_gt_guard(g),.firmware_quiet=true,.requesters_quiet=true});
    if(!w->grants)return;
    w->phase=4;
    while(w->maps<P_COUNT)if(!p121_map_next(w))goto out;
    w->phase=5;
#ifdef SRVROS_PRO121_TIMELINE
    if(!p121_route_sample(w,0))goto out;
#endif
#ifdef PRO121_FIRST
    if(!pro121_first_ready())goto out;
#endif
#ifdef SRVROS_PRO121_HELD
#ifdef SRVROS_PRO121_PAT
    if(!p121_pat_view(w,0))goto out;
#endif
    if(!survey_point(1))goto out;
#endif
    if(!p121_held(w) || !intel_gt_access_open(&w->lease,&g->token,w->grants,
        (struct intel_gt_io){w,p121_held,p121_read_wake,p121_store,now,p121_pause,NULL}))goto out;
    w->phase=6;
#ifdef SRVROS_PRO121_TIMELINE
    w->awake_us=w->lease.last-w->lease.begin;
    if(!p121_bcs(w,0,NULL))goto release;
#ifdef PRO121_STREAMLINED
    /* Same clock as EFI import. Defer output until wake is closed. */
    w->point_ticks=pro121_ticks();
#endif
#if defined(PRO121_FIRST) && !defined(PRO121_INIT_AUDIT)
    goto release;
#endif
    if(!p121_guard_series(w,0) || !p121_bcs(w,1,NULL))goto release;
#endif
    w->observed=intel_engine_observe(&w->engines,&w->lease,
        (struct intel_engine_io){w,p121_held,p121_queue,now});
    if(w->observed && p121_packet(w,0)) {
#ifdef SRVROS_PRO121_PAT
        if(!p121_pat_observe(w,0))goto release;
#endif
        p121_completion(w);
        if(w->readers.samples==2 && p121_packet(w,1)) {
#ifdef SRVROS_PRO121_TIMELINE
#ifdef SRVROS_PRO121_CONTROLS
            if(!p121_controls_observe(w))goto release;
#ifdef SRVROS_PRO121_PAT
            if(!p121_pat_observe(w,1))goto release;
#endif
#endif
            p121_quiet(w);
            if(w->quiet_complete) {
                w->guard_complete=p121_guard_series(w,1);
                if(w->guard_complete && p121_bcs(w,4,NULL))
                    (void)p121_route_sample(w,1);
            }
#endif
        }
    }
#ifdef SRVROS_PRO121_TIMELINE
release:
#endif
    w->phase=7;
    if(intel_gt_access_close(&w->lease) && w->lease.writes==3 && p121_held(w) &&
       !(p121_load(P_REQ,INTEL_GT_REQUEST)&65535) && !p121_load(P_ACK,INTEL_GT_ACK)) {
        w->released=true;
#ifdef PRO121_STREAMLINED
        w->release_ticks=pro121_ticks();
#endif
        w->phase=8;
#ifdef SRVROS_PRO121_TIMELINE
        if(w->routes==2)(void)p121_route_sample(w,2);
#ifdef SRVROS_PRO121_PAT
        if(!p121_pat_view(w,1))w->pat.refused=true;
#endif
#endif
    }
out:
    if(w->lease.pinned || (w->lease.writes && !w->released))g->uncertain=true;
    while(!g->uncertain && w->retired<w->maps) {
        unsigned i=w->maps-1-w->retired;
        uint64_t old,root=g->a->common.cr3;
        if(!p121_leaf(w,i) || !vmm_unmap_page_in_space(root,p121_va(i),&old) ||
           old!=p121_pa(w,i) || vmm_virt_to_phys_in_space(root,p121_va(i),&old))g->uncertain=true;
        else w->retired++;
    }
    if(g->uncertain)console_printf("pro121-wake: STOP phase=%u reason=%u writes=%u\n",
        (uint64_t)w->phase,(uint64_t)w->lease.reason,(uint64_t)w->lease.writes);
}
#ifdef SRVROS_PRO121_HELD
/* An enabled empty inherited BCS is explicitly non-quiescent. It can be
 * recorded only with the exact firmware ring and no control activity. */
static bool p121_held_receipt(const struct p121_wake *w) {
    enum p121_entry state=p121_initialize(w);
    const struct intel_takeover_result *r=&w->controls;
#ifdef SRVROS_PRO121_PAT
    if(!p121_pat_complete(w))return false;
#endif
    return state!=P121_BLOCKED && w->g->retired==6 && w->completion.reads==92 &&
        r->complete && r->blocked && r->returned && r->stable && r->reads==12 &&
        !r->reason && !r->busy && !r->reserved && !r->words[0][5] &&
        ((state==P121_DISABLED && r->geometry==31 && r->quiescent) ||
         (state==P121_FIRMWARE && r->geometry==15 && !r->quiescent));
}
#endif
#ifdef SRVROS_PRO121_UPLOAD
static bool upload_boot_ok;
#endif
static void p121_report_wake(const struct p121_wake *w) {
#ifdef SRVROS_PRO121_TIMELINE
    p121_route_report(w);
#ifdef PRO121_STREAMLINED
    if(w->released && w->point_ticks && w->retired==w->maps)
        console_printf("pro121-clock: point0_done=%u released=%u\n",w->point_ticks,w->release_ticks);
#endif
#endif
    const struct intel_engine_census *c=&w->engines;
    console_printf("pro121-wake: phase=%u maps=%u retired=%u writes=%u reason=%u released=%u mapping_writes=0\n",
        (uint64_t)w->phase,(uint64_t)w->maps,(uint64_t)w->retired,(uint64_t)w->lease.writes,
        (uint64_t)w->lease.reason,(uint64_t)w->released);
    console_printf("pro121-wake: request=%u ack=%u thread=%u polls=%u elapsed_us=%u reads=%u observed=%u stable=%u enabled=%u pending=%u\n",
        (uint64_t)w->lease.requests,(uint64_t)w->lease.ack,(uint64_t)w->lease.thread,
        (uint64_t)w->lease.polls,w->lease.last-w->lease.begin,(uint64_t)c->reads,
        (uint64_t)w->observed,(uint64_t)c->stable,(uint64_t)c->enabled,(uint64_t)c->pending);
    if(w->observed)for(unsigned n=0;n<2;n++)for(unsigned e=0;e<INTEL_ENGINE_COUNT;e++) {
        const uint32_t *v=c->words[n][e];
        console_printf("pro121-queue: pass=%u base=%u tail=%u head=%u start=%u ctl=%u lo=%u hi=%u\n",
            (uint64_t)n,(uint64_t)intel_engine_pages[e],(uint64_t)v[0],(uint64_t)v[1],
            (uint64_t)v[2],(uint64_t)v[3],(uint64_t)v[4],(uint64_t)v[5]);
    }
#if defined(PRO121_FIRST) && !defined(PRO121_INIT_AUDIT)
    console_printf("pro121-first: awake_us=%u samples=%u protected=%u backing=%u sealed=%u retire=0 grant=0\n",
        w->awake_us,(uint64_t)w->bcs_count,(uint64_t)p121_ring_held(),
        (uint64_t)p121_ring_verified,(uint64_t)intel_bdw_bcs_port_sealed());
    p121_bcs_report(w);
    console_printf("pro121-first: inherited=%u first=16111 pages=16 stable=0 writes=0 retire=0 grant=0\n",
        (uint64_t)p121_disposition(w,1));
    return;
#endif
    p121_completion_report(w);
    p121_packet_report(w);
#ifdef SRVROS_PRO121_CONTROLS
    p121_controls_report(w);
#ifdef SRVROS_PRO121_PAT
    p121_pat_report(w);
#endif
#endif
#ifdef SRVROS_PRO121_TIMELINE
    p121_timeline_report(w);
    p121_guard_report(w);
    p121_bcs_report(w);
    console_printf("pro121-port: bcs_sealed=%u firmware_excluded=0 peers_excluded=0 grant=0\n",
        (uint64_t)intel_bdw_bcs_port_sealed());
#ifdef SRVROS_PRO121_UPLOAD
    upload_boot_ok=p121_initialize(w)!=P121_BLOCKED;
#endif
    console_printf("pro121-init: state=%u first=16111 pages=16 protected=%u backing=%u writes=0 retire=0 grant=0\n",
        (uint64_t)p121_initialize(w),(uint64_t)p121_ring_held(),(uint64_t)p121_ring_verified);
#endif
}
