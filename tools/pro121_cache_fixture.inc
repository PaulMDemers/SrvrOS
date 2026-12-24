/* Exercise the native checkpoint and real cache evaluator on synthetic VMM results. */
#include <srvros/vmm.h>
#include <srvros/x86_cache.h>
struct pro121_cpu {
    struct vmm_alias_ram ram[1];
    struct x86_cache_snapshot before,after;
    unsigned count;
};
static unsigned fault,walks,reads,roots;
static bool read_cpu(void *ctx,struct x86_cache_cpu *c) {
    (void)ctx;
    *c=(struct x86_cache_cpu){{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x11000,39,0};
    return true;
}
static bool read_msr(void *ctx,uint32_t reg,uint64_t *v) {
    (void)ctx;
    switch(reg) {
    case 0xfe:*v=1;break;
    case 0x277:*v=(fault==7 && ++reads>2)?0x0007040600070400ull:0x0007040600070406ull;break;
    case 0x2ff:*v=0x806;break;
    case 0x200:*v=0xc0000000;break;
    case 0x201:*v=((1ull<<39)-(1ull<<24))|(fault==8?0:0x800);break;
    default:return false;
    }
    return true;
}
static uint64_t now(void *ctx) {
    (void)ctx;
    static uint64_t clock_us;
#ifdef PRO121_PATHS_HOST_CLOCK
    /* Linux-only CPU benchmark. Keep synthetic fault time outside the
     * measurements and continue monotonically at the second census. */
    if(time_updates) {
        struct timespec ts;
        assert(!clock_gettime(CLOCK_MONOTONIC_RAW,&ts));
        uint64_t us=ts.tv_sec*1000000ull+ts.tv_nsec/1000;
        assert(us>=clock_us);
        return clock_us=us;
    }
#endif
    if(fault==9 && walks==3){clock_us+=250001;walks++;}
    return ++clock_us;
}
static bool p121_ring_held(void){return fault!=10;}
bool vmm_diagnostic_sole_kernel_root(uint64_t root) {
    return root==4096 && !(fault==6 && ++roots==2);
}
bool vmm_diagnostic_kernel_physical_unmapped(uint64_t root,const struct vmm_physical_span *q,
 unsigned count,unsigned bits,const struct vmm_alias_ram *ram,unsigned nr,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *d) {
    (void)ram;(void)nr;(void)out;
    assert(root==4096 && count==2 && bits==39);
    assert(q[0].pages==(walks==2?1u:9u) && q[1].pages==q[0].pages-(walks==1));
    assert(q[0].physical+4096ull*q[0].pages<=q[1].physical);
    if(++walks==fault){d->walk.reason=VMM_ALIAS_PRESENT;d->bytes=4096;return false;}
    return true;
}
bool vmm_diagnostic_unique_kernel_aliases(uint64_t root,const struct vmm_alias_span *span,
 unsigned count,unsigned bits,const struct vmm_alias_ram *ram,unsigned nr,
 struct vmm_alias_inventory *out,struct vmm_alias_detail *d) {
    (void)ram;(void)nr;(void)d;
    assert(root==4096 && count==1 && bits==39);
    out->pages[0]=span->pages;out->matches[0]=1;
    return fault!=4;
}
bool vmm_diagnostic_kernel_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t pages,
 unsigned bits,struct vmm_alias_observation *leaf,struct vmm_range_observation *detail) {
    (void)va;(void)detail;
    assert(root==4096 && pa>=1ull<<32 && bits==39);
    *leaf=(struct vmm_alias_observation){.pages=pages,.leaves=pages,.writable=1,.leaf_sizes=1,.pat_index=fault==5?2:0};
    return true;
}
