/* No new CPU mapping. The shared observer's map/unmap pair brackets
 * a borrowed direct-map view. Never follow an embedded pointer. */
#include <srvros/intel_gt_firmware.h>
enum { OP112=0x7ad18190, OP_PAGE112=0x7ad18000, OP_NVS112=0x7ad14000, OP_SIZE112=0x3f000 };
#define OP_VA112 (0xffff800000000000ull+OP_PAGE112)
extern bool pro112_opregion_wb(uint64_t);
struct op112 {
    struct gt112 *gt;
    const struct limine_memmap_response *mem;
    bool active;
    unsigned checks;
};
static bool op_identity(struct op112 *f) {
    struct intel_gt_endpoint e;
    return gt_endpoint(f->gt,&e) && e.asls==OP112 && e.swsci==0x8000;
}
static bool op_guard(void *ctx) {
    struct op112 *f=ctx;
    return !f->active && op_identity(f);
}
static bool op_endpoint(void *ctx,struct intel_fw_endpoint *out) {
    struct op112 *f=ctx;
    if (!op_guard(f) || !gt_nvs(f->mem,OP112)) return false;
    for (unsigned i=0;i<f->mem->entry_count;i++) {
        const struct limine_memmap_entry *e=f->mem->entries[i];
        if (e->base==OP_NVS112 && e->length==OP_SIZE112 && e->type==LIMINE_MEMMAP_ACPI_NVS) {
            *out=(struct intel_fw_endpoint){e->base,e->length,e->type,OP112,0x8000};
            return true;
        }
    }
    return false;
}
static bool op_leaf(struct op112 *f) {
    struct vmm_alias_observation a;
    return vmm_diagnostic_kernel_alias(f->gt->o->cr3,OP_VA112,OP_PAGE112,1,39,&a,NULL) &&
        a.pages==1 && a.leaves==1 && a.leaf_sizes==2 && !a.user && !a.pat_index;
}
static bool op_cache(struct op112 *f) {
    if (!op_guard(f) || !op_leaf(f) || !pro112_opregion_wb(f->gt->o->cr3)) return false;
    f->checks++;
    return true;
}
static bool op_open(void *ctx,uint64_t pa) {
    struct op112 *f=ctx;
    if (pa!=OP_PAGE112 || !op_cache(f)) return false;
    f->active=true;
    return true;
}
static bool op_close(void *ctx) {
    struct op112 *f=ctx;
    bool ok=f->active && op_leaf(f);
    f->active=false;
    return ok;
}
static bool op_read(void *ctx,uint32_t off,uint32_t *out) {
    struct op112 *f=ctx;
    unsigned i=0;
    while (i<INTEL_FW_WORDS && intel_fw_offsets[i]!=off) i++;
    if (i==INTEL_FW_WORDS || off>0x304 || !f->active || !op_identity(f) || !op_leaf(f)) return false;
#ifdef PRO112_HOST
    extern uint32_t pro112_test_fw(unsigned);
    *out=pro112_test_fw(i);
#else
    *out=*(volatile const uint32_t *)(OP_VA112+(OP112-OP_PAGE112)+off);
#endif
    return *out!=UINT32_MAX;
}
static bool op_probe(struct op112 *f,struct intel_fw_result *r) {
    const struct intel_fw_io io={f,op_guard,op_endpoint,op_open,op_read,op_close,gt_now};
    return intel_fw_observe(r,&io) && op_cache(f) && f->checks==3;
}
static bool op_idle112(const struct intel_fw_result *r) {
    if (r->sample[0].reads!=13 || r->sample[1].reads!=13 ||
        r->sample[0].words[5]!=0x02000000 || r->sample[0].words[6]!=31) return false;
    for (unsigned i=7;i<13;i++) if (r->sample[0].words[i]) return false;
    return true;
}
static bool op_report(struct gt112 *g,const struct limine_memmap_response *m,bool quiet) {
    struct op112 f={.gt=g,.mem=m};
    struct intel_fw_result r={0};
#ifndef PRO112_HOST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    bool ok=quiet && op_probe(&f,&r);
#ifndef PRO112_HOST
    __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
#endif
    console_printf("pro112-opregion: v=1 complete=%u status=%u checks=%u views=%u active=%u mappings=0 writes=0 ownership=0\n",
        (uint64_t)ok,(uint64_t)r.status,(uint64_t)f.checks,(uint64_t)r.maps,(uint64_t)f.active);
    if (!ok) return false;
    for (unsigned n=0;n<2;n++) {
        const struct intel_fw_sample *s=&r.sample[n];
        console_printf("pro112-fw-sample: phase=%u reads=%u begin=%u end=%u\n",
            (uint64_t)n,(uint64_t)s->reads,s->begin_us,s->end_us);
        for (unsigned i=0;i<INTEL_FW_WORDS;i++)
            console_printf("pro112-fw-word: phase=%u index=%u value=%x\n",
                (uint64_t)n,(uint64_t)i,(uint64_t)s->words[i]);
    }
    return op_idle112(&r);
}
