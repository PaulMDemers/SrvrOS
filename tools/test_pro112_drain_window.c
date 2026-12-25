#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#define PRO112_WINDOW_HOST
#include "../kernel/diagnostics/pro112_drain_window.c"

enum { BASE=0x2000000, SIZE=4096 };
enum fault { OK, NO_HOLD, WRONG_ROOT, ALIAS, WRONG_CACHE, DMAR_CHANGED, MCFG_MOVED,
             FIRST, SECOND, BUSY, STALLED, FAILED_LOAD, END_LOSS, PARENT_RACE, FOREIGN, CHANGED_LEAF, BAD_TAG };
static enum fault fault;
static uint64_t memory[6][512];
static struct air61_read_pass_result pass;
static struct ecam_boot_gate_result gate;
static unsigned loads,flushes,ticks,allocated,freed,reports,bad;
static jmp_buf halt;

static void stop(void) { longjmp(halt,1); }
static void invalidate(void) { flushes++; }
static uint32_t load(unsigned off) {
    const uint32_t value[0x110/4]={[0]=16,[2]=0x20660462,[3]=0xd20080,[4]=0xf010da,
        [7]=0x41000000,[8]=0x7af7b000,[11]=0x08000000,[0xb8/4]=0x7af7a007,[0x10c/4]=0x02000000};
    assert(off<=0x10c && !(off&3) && flushes==1 && !freed && allocated==2);
    assert(memory[1][7]==((BASE+2*SIZE)|0x23));
    assert(memory[2][PD]==((BASE+3*SIZE)|0x23) && memory[3][PT]==AIR61_READ_LEAF);
    loads++;
    if (fault==FAILED_LOAD && loads==bad) return UINT32_MAX;
    if (fault==FOREIGN) memory[1][7]^=2;
    if (fault==CHANGED_LEAF) memory[3][PT]|=2;
    if (fault==DMAR_CHANGED) memory[5][1]++;
    return value[off/4];
}

const struct air61_read_pass_result *vmm_air61_read_window_pass(unsigned i) {
    assert(i==1); return &pass;
}
const struct ecam_boot_gate_result *air61_read_gate_result1(void) { return &gate; }
bool pro112_drain_hold(void) { return fault!=NO_HOLD && !(fault==END_LOSS && loads==66); }
uint64_t timer_monotonic_us(void) { return fault==STALLED ? 1 : ++ticks; }
void console_printf(const char *fmt,...) { assert(strstr(fmt,"pro112-draincheck:")); reports++; }
bool air61_sample_cache1(struct air61_sample_admission *a) {
    a->cache.cpu.physical_bits=39; a->cache.cpu.cr0=0x10000; a->efer=0x800;
    return true;
}
bool x86_cache_equal(const struct x86_cache_snapshot *a,const struct x86_cache_snapshot *b) {
    return a && b==&gate.cache[1];
}
bool x86_cache_page(const struct x86_cache_snapshot *a,uint64_t addr,unsigned index,
                    unsigned *m,unsigned *p,unsigned *e) {
    assert(a && addr==0xfed91000 && index==3);
    *m=*p=0; *e=fault==WRONG_CACHE; return true;
}
uint64_t vmm_kernel_address_space(void) { return BASE; }
bool vmm_diagnostic_sole_kernel_root(uint64_t root) { return root==BASE && fault!=WRONG_ROOT; }
bool vmm_diagnostic_kernel_physical_unmapped(uint64_t root,const struct vmm_physical_span *b,
 unsigned n,unsigned bits,const struct vmm_alias_ram *ranges,unsigned count,
 struct vmm_alias_inventory *out,struct vmm_unmapped_detail *why) {
    assert(root==BASE && n==1 && b->physical==0xfed91000 && b->pages==1);
    assert(bits==39 && ranges && count==1 && out && why && !memory[1][7]);
    return fault!=ALIAS;
}
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa) {
    assert(root==BASE);
    *pa=va-(uintptr_t)memory+BASE;
    if (fault==MCFG_MOVED && *pa==gate.mcfg_pa[0]) (*pa)++;
    return true;
}
void *pmm_phys_to_virt(uint64_t pa) {
    assert(pa>=BASE && pa<BASE+sizeof memory);
    return (unsigned char *)memory+(pa-BASE);
}
uint64_t pmm_alloc_frames_above_tagged(uint64_t n,uint64_t min,enum pmm_frame_tag tag) {
    assert(n==1 && min==BASE && tag==PMM_FRAME_PAGE_TABLE && allocated<2);
    if ((unsigned)fault==FIRST+allocated) return 0;
    if (fault==PARENT_RACE && allocated==1) memory[1][7]=0x2002023;
    return BASE+SIZE*(2+allocated++);
}
bool pmm_frame_has_tag(uint64_t pa,enum pmm_frame_tag tag) {
    if (fault==BAD_TAG && flushes==2) return false;
    return tag==(pa<BASE+SIZE*(2+allocated-freed)?PMM_FRAME_PAGE_TABLE:PMM_FRAME_FREE);
}
void pmm_free_frame(uint64_t pa) {
    assert(!memory[1][7] && pa==BASE+SIZE*(1+allocated-freed));
    for (unsigned j=0;j<512;j++) assert(!memory[(pa-BASE)/SIZE][j]);
    freed++;
}

static void run(enum fault f) {
    struct limine_memmap_entry range={.base=BASE,.length=sizeof memory,.type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry *entry=&range;
    struct limine_memmap_response map={.entry_count=1,.entries=&entry};
    memset(&w,0,sizeof w);
    memset(memory,0,sizeof memory);
    fault=f;
    loads=flushes=allocated=freed=ticks=reports=0;
    pass.evidence.retired=true;
    pass.reads=12;
    pass.values[9]=0x7af7b000;
    pass.window.pdpt=BASE+SIZE;
    pass.evidence.pt[PT]=AIR61_READ_LEAF;
    memory[0][384]=pass.evidence.root_retired[384]=pass.window.pdpt|0x23;
    if (f==BUSY) memory[1][7]=1;
    gate.phases=2;
    gate.mcfg_pa[0]=BASE+4*SIZE;
    gate.firmware[0].sample[0].table_pa=BASE+5*SIZE;
    if (setjmp(halt)) {
        assert(f>=PARENT_RACE && !freed && !reports);
        return;
    }
    pro112_drain_check(&map);
    pro112_drain_check(&map);
    assert(f<PARENT_RACE && allocated==freed && memory[1][7]==(f==BUSY));
    assert(reports==1+w.result.samples && flushes==(loads?2u:0u));
    assert(w.result.observed==(f==OK) && w.retired==!!loads);
    if (f==OK) assert(loads==66 && w.result.reads==66 && w.result.samples==2);
    if (f==DMAR_CHANGED) assert(loads==1);
    if (f==FAILED_LOAD) assert(loads==bad);
    uint32_t value;
    assert(!read_register(&w,0x108,&value));
}

int main(void) {
    for (unsigned f=0;f<=BAD_TAG;f++)
        if (f!=FAILED_LOAD) run(f);
    for (bad=1;bad<=66;bad++) run(FAILED_LOAD);
    puts("PASS two read-only observations, all 66 failed loads, cache, firmware, hold and cleanup");
}
