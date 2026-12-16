/* A temporary CPU alias exclusion, never a hardware ownership grant.
 * The inspected GGTT remains firmware state. Do not follow it to memory. */
#include <srvros/x86_cache.h>
#ifndef PRO121_OWNER_TEST
#include "intel_cache_cpu.inc"
#endif

struct pro121_policy {unsigned mt,pt,et;};
struct pro121_cpu {
    struct vmm_alias_ram ram[VMM_ALIAS_RAM_LIMIT];
    struct vmm_reserved_guard guard;
    struct x86_cache_snapshot before,after;
    struct pro121_policy policy[2][4];
    unsigned count,tagged,alias[2],pat[2],guard_error;
    bool stable,entered,checked,closed;
};

static bool pro121_ram(struct pro121_cpu *s,const struct limine_memmap_response *m) {
    if(!m || !m->entries || !m->entry_count || m->entry_count>4096)return false;
    for(uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if(!e || !e->length || e->base>=1ull<<39 || e->length>(1ull<<39)-e->base)return false;
        if(e->type!=LIMINE_MEMMAP_USABLE && e->type!=LIMINE_MEMMAP_ACPI_RECLAIMABLE &&
           e->type!=LIMINE_MEMMAP_ACPI_NVS && e->type!=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE &&
           e->type!=LIMINE_MEMMAP_EXECUTABLE_AND_MODULES)continue;
        if(s->count==VMM_ALIAS_RAM_LIMIT)return false;
        unsigned at=s->count;
        while(at && s->ram[at-1].base>e->base){s->ram[at]=s->ram[at-1];--at;}
        s->ram[at]=(struct vmm_alias_ram){e->base,e->length};
        ++s->count;
    }
    for(unsigned i=1;i<s->count;i++)
        if(s->ram[i-1].base+s->ram[i-1].length>s->ram[i].base)return false;
    return s->count!=0;
}

/* Both VMM and cache APIs cap each extent at 4096 pages. Keep image,
 * display translation tail and alignment padding in one exclusion epoch. */
static struct pro121_policy pro121_policy_for(const struct x86_cache_snapshot *c,
                                              const struct vmm_physical_span p[2],unsigned index) {
    unsigned m,t,e,checks;
    struct pro121_policy first={255,255,255};
    for(unsigned i=0;i<2;i++) {
        if(!x86_cache_range(c,p[i].physical,p[i].pages,index,&m,&t,&e,&checks) ||
           !checks || (i && (first.mt!=m || first.pt!=t || first.et!=e)))
            return (struct pro121_policy){255,255,255};
        first=(struct pro121_policy){m,t,e};
    }
    return first;
}

static bool pro121_cpu_layout(const struct pro121_layout *l,const struct intel_backing_result *b) {
    if(l->reason!=6 || l->aux!=4 || l->readers || l->psr_control!=0x00100001 ||
       l->psr_status!=0x04000000 || l->entries!=1048576 || l->passes!=2 || l->retained ||
       l->enabled!=1 || l->primary || l->windows[0].first || l->windows[0].end!=8704 ||
       l->windows[0].stride!=10240 || l->windows[0].y || l->usable!=16128 ||
       l->span_gpu!=8704 || l->span_data!=8705 || l->longest!=7423 ||
       l->run_gpu!=l->span_gpu || l->run_data!=l->span_data ||
       b->stolen_base==0 || b->stolen_base>=0x100000000ull ||
       b->stolen_end!=b->stolen_base+0x4000000 || b->stolen_end>0xb0000000ull)return false;
    return true;
}

/* Sole kernel root, interrupts excluded throughout. No console, MMIO
 * remapping, logging to storage or memory allocations while the guard lives. */
static unsigned pro121_cpu_check(struct pro121_cpu *s,uint64_t root,uint64_t data,uint64_t aperture,
                                 const struct x86_cache_io *io) {
    if(!vmm_diagnostic_sole_kernel_root(root))return 1;
    if(!x86_cache_snapshot(&s->before,io) || s->before.cpu.signature!=0x306d4 ||
       s->before.cpu.physical_bits!=39)return 2;
    const uint64_t start=s->before.begin_us;
    struct vmm_physical_span q[2][2];
    struct vmm_alias_inventory inventory={0};
    struct vmm_unmapped_detail detail={0};
    for(unsigned i=0;i<P121_SPAN;i++)
        s->tagged+=pmm_frame_has_tag(data+4096ull*i,PMM_FRAME_RESERVED);
    for(unsigned i=0;i<2;i++) {
        uint64_t base=i?aperture:data;
        q[i][0]=(struct vmm_physical_span){base,PRO121_IMAGE};
        q[i][1]=(struct vmm_physical_span){base+4096ull*PRO121_IMAGE,P121_SPAN-PRO121_IMAGE};
        for(unsigned j=0;j<4;j++)s->policy[i][j]=pro121_policy_for(&s->before,q[i],j);
        s->pat[i]=255;
        if(!vmm_diagnostic_kernel_physical_unmapped(root,q[i],2,39,s->ram,s->count,&inventory,&detail)) {
            s->alias[i]=detail.walk.reason;
            if(!s->alias[i])return 3;
            if(s->alias[i]==VMM_ALIAS_PRESENT) {
                unsigned shift=detail.bytes==4096?7:12;
                s->pat[i]=((detail.entry>>3)&3)|(((detail.entry>>shift)&1)<<2);
            }
        }
    }
    if(!x86_cache_snapshot(&s->after,io) || !x86_cache_equal(&s->before,&s->after) ||
       s->after.begin_us<s->before.end_us || s->after.end_us-start>250000)return 4;
    s->stable=true;
    if(s->tagged!=P121_SPAN)return 5;
    if(s->alias[0] || s->alias[1])return 6;
    /* Deny CPU access to both views, all nine GGTT PTE pages, the fence
     * array and primary control page. No mapping or writer is requested. */
    uint64_t ports[11]={0xc0100000,0xc0070000};
    for(unsigned i=0;i<9;i++)ports[2+i]=0xc0800000ull+8704*8+4096*i;
    s->entered=vmm_reserved_guard_begin_dual_aperture_ports(&s->guard,root,q[0],2,39,
        s->ram,s->count,q[1][0],q[1][1],ports,11,&inventory,&detail);
    if(!s->entered){s->guard_error=detail.walk.reason;return 7;}
    s->checked=vmm_reserved_guard_check(&s->guard,&inventory,&detail);
    s->closed=vmm_reserved_guard_close(&s->guard,&inventory,&detail);
    if(!s->closed || !s->checked)return 8;
    if(!x86_cache_snapshot(&s->after,io) || !x86_cache_equal(&s->before,&s->after) ||
       s->after.begin_us<s->before.end_us || s->after.end_us-start>500000) {
        s->stable=false;return 9;
    }
    return 0;
}

#ifndef PRO121_OWNER_TEST
static const struct pro121_cpu *pro121_observe_cpu(const struct pro121_layout *l,const struct intel_backing_result *b,
                               struct backing_adapter *a) {
    static struct pro121_cpu s;
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    const uint64_t data=b->stolen_base+4096ull*l->span_data;
    const uint64_t aperture=0xb0000000ull+4096ull*l->span_gpu;
    unsigned reason=10;
    if(pro121_cpu_layout(l,b) && backing_device_memory(aperture,4096ull*P121_SPAN,true) &&
       pro121_ram(&s,memmap_request.response) && a->fenced()) {
        console_write("pro121-cpu: begin temporary exclusion\n");
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        reason=pro121_cpu_check(&s,a->common.cr3,data,aperture,&io);
        if(s.entered && !s.closed) {
            console_write("pro121-cpu: guard retained, stopped\n");
            for(;;)__asm__ volatile("cli; hlt":::"memory");
        }
        if(flags&512)__asm__ volatile("sti":::"memory");
    }
    if(s.stable)for(unsigned i=0;i<2;i++)for(unsigned j=0;j<4;j++) {
        const struct pro121_policy *p=&s.policy[i][j];
        console_printf("pro121-cpu: view=%u index=%u mtrr=%u pat=%u effective=%u\n",
            (uint64_t)i,(uint64_t)j,(uint64_t)p->mt,(uint64_t)p->pt,(uint64_t)p->et);
    }
    console_printf("pro121-cpu: result=%u stable=%u tagged=%u data=%u aperture=%u data_pat=%u aperture_pat=%u guard_error=%u entered=%u checked=%u closed=%u fenced=%u writes=0 ownership=none\n",
        (uint64_t)reason,(uint64_t)s.stable,(uint64_t)s.tagged,(uint64_t)s.alias[0],(uint64_t)s.alias[1],
        (uint64_t)s.pat[0],(uint64_t)s.pat[1],(uint64_t)s.guard_error,(uint64_t)s.entered,
        (uint64_t)s.checked,(uint64_t)s.closed,(uint64_t)a->fenced());
    return !reason && s.stable && s.closed ? &s : NULL;
}
#endif
