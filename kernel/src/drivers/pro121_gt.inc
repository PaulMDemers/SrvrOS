/* Passive Pro12,1 observation after the private RAM trial. No GT access
 * token, ring/context reads, SCI invocation, mailbox or register stores. */
#include <srvros/intel_gt_preflight.h>
#include <srvros/intel_gt_firmware.h>
#include <srvros/display_access.h>

struct pro121_gt {
    struct backing_adapter *a;
    const struct pro121_cpu *cpu;
    struct display_access_token token;
    uint32_t asls,swsci;
    unsigned retired,view,refusal;
    bool firmware,nvs,uncertain;
};
static bool p121_gt_live(struct pro121_gt *g) {
    struct backing_adapter *a=g->a;
    return !g->uncertain && a->fenced() && display_access_held(&g->token) &&
           intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu) &&
           vmm_current_address_space()==a->common.cr3;
}
static bool p121_gt_guard(void *ctx) {
    struct pro121_gt *g=ctx;
    struct backing_adapter *a=g->a;
    struct intel_capture_identity id;
    uint64_t old;
    return !a->mapped && p121_gt_live(g) && vmm_diagnostic_sole_kernel_root(a->common.cr3) &&
           !vmm_virt_to_phys_in_space(a->common.cr3,BACKING_VA,&old) &&
           identity(&a->common,&id) && id.id==0x162b8086 && id.subsystem==0x013f106b &&
           id.class_rev==0x03000009 && id.firmware_match && id.power_valid && !id.pm &&
           id.mmio_safe && id.command==7 && id.bar[0]==0xc0000004 && !id.bar[1] &&
           id.bar[2]==0xb000000c && !id.bar[3] && a->panel->mmio_base==0xc0000000;
}
static bool p121_gt_endpoint(void *ctx,struct intel_gt_endpoint *e) {
    struct pro121_gt *g=ctx;
    const struct pci_device *gpu=g->a->common.gpu;
    if(!p121_gt_live(g) || g->a->mapped)return false;
    *e=(struct intel_gt_endpoint){g->a->panel->mmio_base,
        pci_read_config32(gpu,0xfc),pci_read_config32(gpu,0xe8)};
    return e->asls==g->asls && e->swsci==g->swsci;
}
static bool p121_fw_endpoint(void *ctx,struct intel_fw_endpoint *out) {
    struct pro121_gt *g=ctx;
    struct intel_gt_endpoint e;
    const struct limine_memmap_response *m=memmap_request.response;
    if(!p121_gt_endpoint(ctx,&e) || !m || !m->entries || !m->entry_count ||
       m->entry_count>4096 || e.asls<4096 || e.asls>0xffffe000u)return false;
    uint64_t first=e.asls&~4095ull,last=(uint64_t)e.asls+8192;
    unsigned overlaps=0;
    *out=(struct intel_fw_endpoint){.asls=e.asls,.swsci=e.swsci};
    for(uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *p=m->entries[i];
        if(!p || !p->length || p->base>UINT64_MAX-p->length)return false;
        if(p->base>=last || p->base+p->length<=first)continue;
        if(++overlaps!=1 || p->type!=LIMINE_MEMMAP_ACPI_NVS ||
           p->base>first || last>p->base+p->length)return false;
        out->base=p->base;out->length=p->length;out->type=p->type;
    }
    g->nvs=overlaps==1;
    return g->nvs;
}
static bool p121_gt_page_ok(struct pro121_gt *g,uint64_t pa) {
    struct backing_adapter *a=g->a;
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    struct x86_cache_snapshot fresh;
    struct vmm_physical_span span={pa,1};
    struct vmm_alias_inventory inv={0};
    struct vmm_unmapped_detail detail={0};
    unsigned m,p,e;
    g->refusal=1;
    if(!p121_gt_guard(g))return false;
    g->refusal=2;
    if(!x86_cache_snapshot(&fresh,&io) || !x86_cache_equal(&fresh,&g->cpu->before))return false;
    g->refusal=3;
    if(!x86_cache_page(&fresh,pa,g->firmware?0:2,&m,&p,&e) ||
       (g->firmware?(m!=6 || p!=6 || e!=6):(m!=0 || e!=0)))return false;
    g->refusal=4;
    unsigned view=1;
    if(!vmm_diagnostic_kernel_physical_unmapped(a->common.cr3,&span,1,39,
            g->cpu->ram,g->cpu->count,&inv,&detail)) {
        /* Limine maps NVS in the higher-half direct map. Only accept that
         * exact, unique supervisor WB alias. Never read through it or change
         * its permissions. MMIO still requires zero pre-existing aliases. */
        if(!g->firmware || !g->nvs || detail.walk.reason!=VMM_ALIAS_PRESENT)return false;
        uint64_t va=(uintptr_t)pmm_phys_to_virt(pa);
        struct vmm_alias_span direct={va,pa,1};
        struct vmm_alias_observation leaf={0};
        g->refusal=5;
        if(va<0xffff800000000000ull || va==BACKING_VA ||
           !vmm_diagnostic_unique_kernel_aliases(a->common.cr3,&direct,1,39,
                g->cpu->ram,g->cpu->count,&inv,NULL))return false;
        g->refusal=6;
        if(!vmm_diagnostic_kernel_alias(a->common.cr3,va,pa,1,39,&leaf,NULL) ||
           leaf.user || leaf.pages!=1 || leaf.pat_index!=0)return false;
        view=2;
    }
    if(g->firmware) {
        g->refusal=7;
        if(g->view && view!=g->view)return false;
        g->view=view;
    }
    g->refusal=0;
    return true;
}
static bool p121_gt_view(struct pro121_gt *g,uint64_t pa,uint32_t offset) {
    struct backing_adapter *a=g->a;
    uint64_t old;
    if(!p121_gt_page_ok(g,pa))return false;
    g->refusal=8;
    if(!vmm_map_page_in_space(a->common.cr3,BACKING_VA,pa,
           VMM_PAGE_NO_EXECUTE|(g->firmware?0:VMM_PAGE_CACHE_DISABLE))) {
        g->uncertain=vmm_virt_to_phys_in_space(a->common.cr3,BACKING_VA,&old);
        return false;
    }
    g->refusal=0;
    a->physical=pa;a->page=offset;a->mapped=true;
    return true;
}
static bool p121_gt_map(void *ctx,uint32_t offset) {
    struct pro121_gt *g=ctx;
    uint64_t pa=0xc0000000ull+offset;
    return !g->firmware && (offset==(INTEL_GT_REQUEST&~4095u) || offset==(INTEL_GT_ACK&~4095u)) &&
           backing_range_reserved(pa,4096) && p121_gt_view(g,pa,offset);
}
static bool p121_fw_map(void *ctx,uint64_t pa) {
    struct pro121_gt *g=ctx;
    return g->firmware && g->nvs && pa==(g->asls&~4095ull) && p121_gt_view(g,pa,0);
}
static bool p121_gt_read(void *ctx,uint32_t off,uint32_t *out) {
    struct pro121_gt *g=ctx;
    uint64_t pa;
    if(!out || !p121_gt_live(g) || !g->a->mapped ||
       !vmm_virt_to_phys_in_space(g->a->common.cr3,BACKING_VA,&pa) || pa!=g->a->physical)return false;
    if(!g->firmware)return (off==INTEL_GT_REQUEST || off==INTEL_GT_ACK) &&
        pa==0xc0000000ull+(off&~4095u) && backing_read(g->a,off,out);
    if(pa!=(g->asls&~4095ull) || (g->asls&4095)>4096-0x308)return false;
    for(unsigned i=0;i<INTEL_FW_WORDS;i++)if(off==intel_fw_offsets[i]) {
        *out=*(volatile const uint32_t *)(BACKING_VA+(g->asls&4095)+off);
        return true;
    }
    return false;
}
static bool p121_gt_unmap(void *ctx) {
    struct pro121_gt *g=ctx;
    if(!backing_unmap(g->a)){g->uncertain=true;return false;}
    g->retired++;
    return true;
}
/* Early boot only, before any GUI client. A muted console cannot present
 * or sync. Preserve the mute and require the same exclusive token either
 * way: an in-flight presenter still blocks acquisition. */
static bool p121_gt_acquire(struct pro121_gt *g) {
    bool quiet=console_framebuffer_muted();
    console_printf("pro121-gt: enter quiet=%u\n",(uint64_t)quiet);
    if(!g->a->fenced()){console_write("pro121-gt: refused fence\n");return false;}
    if(!quiet && !console_sync()){console_write("pro121-gt: refused sync\n");return false;}
    if(!display_access_acquire(0x1214754,&g->token)) {
        console_write("pro121-gt: refused display busy\n");
        return false;
    }
    return true;
}
#ifdef SRVROS_PRO121_WAKE
#ifdef SRVROS_PRO121_HELD
static bool survey_point(unsigned);
#ifdef SRVROS_PRO121_PAT
#include "pro121_pat.h"
static bool p121_pat_survey(unsigned);
static bool p121_pat_before(const struct pro121_gt *g) {
    return p121_pat_uc(&g->cpu->before);
}
static bool p121_pat_unique(struct pro121_gt *g,uint64_t va) {
    struct vmm_alias_span span={va,P121_PAT_PAGE,1};
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    struct x86_cache_snapshot fresh;
    return vmm_kernel_mmio_pat3_matches(g->a->common.cr3,va,P121_PAT_PAGE,39,false) &&
        vmm_diagnostic_unique_reserved_alias(g->a->common.cr3,&span,39,g->cpu->ram,g->cpu->count) &&
        x86_cache_snapshot(&fresh,&io) && x86_cache_equal(&fresh,&g->cpu->before) &&
        p121_pat_uc(&fresh);
}
#endif
#endif
#include "pro121_wake.inc"
#ifdef SRVROS_PRO121_AUTO
#include "pro121_hdau.inc"
#include "pro121_peers.inc"
#endif
#endif
static void pro121_gt_audit(struct backing_adapter *a,const struct pro121_cpu *cpu,
                            uint32_t asls,uint32_t swsci) {
    struct pro121_gt g={.a=a,.cpu=cpu,.asls=asls,.swsci=swsci};
    struct intel_gt_preflight_result gt={0};
    struct intel_fw_result fw={0};
    if(!p121_gt_acquire(&g))return;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    if(intel_gt_preflight(&gt,&(struct intel_gt_preflight_io){
        &g,p121_gt_guard,p121_gt_endpoint,p121_gt_map,p121_gt_read,p121_gt_unmap,now})) {
        g.firmware=true;
        (void)intel_fw_observe(&fw,&(struct intel_fw_io){
            &g,p121_gt_guard,p121_fw_endpoint,p121_fw_map,p121_gt_read,p121_gt_unmap,now});
    }
    /* Wake uses the same page validator. Keep the passive receipt immutable. */
    const unsigned passive_view=g.view,passive_refusal=g.refusal;
#ifdef SRVROS_PRO121_WAKE
    struct p121_wake trial={.g=&g,.fw=&fw};
    p121_run_wake(&trial,&gt);
#ifdef SRVROS_PRO121_AUTO
    struct p121_hdau hdau={.g=&g};
    struct p121_peer_pass peers[2]={0};
    p121_peer_sample(&trial,peers);
    p121_hdau_observe(&hdau,&trial);
    p121_peer_sample(&trial,peers+1);
#endif
#endif
    if(g.uncertain || a->mapped || gt.retained || fw.retained ||
       g.retired!=gt.maps+fw.maps || !display_access_release(&g.token,true)) {
        console_write("pro121-gt: retained, stopped\n");
        for(;;)__asm__ volatile("cli; hlt":::"memory");
    }
#ifdef SRVROS_PRO121_HELD
    if(p121_held_receipt(&trial))(void)survey_point(4);
#endif
    if(flags&512)__asm__ volatile("sti":::"memory");
    unsigned nonzero=0;
    if(fw.status==IFW_OBSERVED)for(unsigned i=7;i<INTEL_FW_WORDS;i++)
        if(fw.sample[0].words[i])nonzero|=1u<<(i-7);
    console_printf("pro121-gt: status=%u maps=%u request=%u ack=%u swsci=%u nvs=%u\n",
        (uint64_t)gt.status,(uint64_t)gt.maps,(uint64_t)gt.sample[0].requests,
        (uint64_t)gt.sample[0].ack,(uint64_t)(swsci&65535),(uint64_t)g.nvs);
    console_printf("pro121-gt: view=%u refusal=%u\n",(uint64_t)passive_view,(uint64_t)passive_refusal);
    console_printf("pro121-gt: fw=%u maps=%u major=%u boxes=%u nonzero=%u retired=%u fenced=%u engine_reads=0 writes=0 grant=0\n",
        (uint64_t)fw.status,(uint64_t)fw.maps,(uint64_t)(fw.status==IFW_OBSERVED?fw.sample[0].words[5]>>24:0),
        (uint64_t)(fw.status==IFW_OBSERVED?fw.sample[0].words[6]:0),(uint64_t)nonzero,
        (uint64_t)g.retired,(uint64_t)a->fenced());
#ifdef SRVROS_PRO121_WAKE
    p121_report_wake(&trial);
#ifdef SRVROS_PRO121_AUTO
    p121_hdau_report(&hdau.result);
    for(unsigned i=0;i<2;i++)p121_peer_report(peers+i,i);
#endif
#endif
}
