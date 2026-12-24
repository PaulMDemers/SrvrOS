/* Disposable Q35 guest. Synthetic physical addresses, cache, ring, reader
 * callbacks and GGTT. Real RAM fill, loan, hold and survey state machines. */
#include <limine.h>
#include <srvros/pmm.h>
#include "../src/drivers/pro121_fences.h"
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static _Noreturn void stop(unsigned code,const char *s) {
    while(*s)__asm__ volatile("outb %0,$0xe9"::"a"(*s++));
    __asm__ volatile("outl %0,$0xf4"::"a"(code));
    for(;;)__asm__ volatile("cli; hlt");
}
#define assert(x) do { if(!(x))stop(17,"FAIL " #x "\n"); } while(0)
#define PRO121_PRIVATE_TEST
#ifdef SRVROS_PRO121_PUBLISH
#define SRVROS_PRO121_CACHE_INVENTORY
#define PRO121_PUBLISH_MODEL
#include "pro121_publish_model.inc"
#ifdef SRVROS_PRO121_SELECT
#define PRO121_SELECT_MODEL
#include "pro121_select_model.inc"
#endif
#else
#define SRVROS_PRO121_HELD
#endif
#include "../../tools/pro121_cache_fixture.inc"
#include "../src/drivers/pro121_private.inc"
static uint64_t root=4096;
uint64_t vmm_current_address_space(void){return root;}
static struct private_trial t;
static unsigned allocations,frees;
static _Alignas(4096) uint32_t storage[6][1400*1024];
static bool active[6];
static uint64_t base(unsigned n){return (1ull<<32)+n*0x1000000ull;}
static unsigned slot(uint64_t pa) {
    for(unsigned i=0;i<6;i++)if(pa==base(i))return i;
    assert(0);return 3;
}
uint64_t pmm_alloc_frames_above_tagged(uint64_t count,uint64_t min,enum pmm_frame_tag tag) {
    assert(min==base(0) && tag==PMM_FRAME_GENERAL && allocations<6);
    assert(count==(allocations%3==2?1360:1400));
    active[allocations]=true;
    return base(allocations++);
}
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag) {
    unsigned n=slot(pa);
    return count==(n%3==2?1360:1400) && tag==(active[n]?PMM_FRAME_GENERAL:PMM_FRAME_FREE);
}
void *pmm_phys_to_virt(uint64_t pa){assert(active[slot(pa)]);return storage[slot(pa)];}
void pmm_free_frame_range(uint64_t pa,uint64_t count) {
    assert(slot(pa)==5-frees && pmm_frames_have_tag(pa,count,PMM_FRAME_GENERAL));
    active[slot(pa)]=false;++frees;
}
static uint32_t fw(unsigned selector,unsigned bytes) {
    __asm__ volatile("outw %w0,%w1"::"a"(selector),"d"(0x510));
    uint32_t value=0;
    for(unsigned i=0;i<bytes;i++) {
        uint8_t b;
        __asm__ volatile("inb %w1,%0":"=a"(b):"d"(0x511));
        value|=(uint32_t)b<<(8*i);
    }
    return value;
}

_Noreturn void pro121_held_vm_start(void) {
    uint32_t a,b,c,d;
    __asm__ volatile("cli; cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    if(!(c>>31))for(;;)__asm__ volatile("hlt");
    assert(fw(0,4)==0x554d4551 && fw(5,2)==1);
    uint64_t mode;
    __asm__ volatile("mov %%cr4,%0":"=r"(mode));
    __asm__ volatile("mov %0,%%cr4"::"r"(mode|0x600):"memory");
    __asm__ volatile("mov %%cr0,%0":"=r"(mode));
    __asm__ volatile("mov %0,%%cr0"::"r"((mode&~12ull)|65538):"memory");
    assert(executable_cmdline_request.response);
    const char *arg=executable_cmdline_request.response->cmdline;
#ifdef SRVROS_PRO121_PATHS
#ifdef SRVROS_PRO121_HYBRID
    const char last_cut='c';
#else
    const char last_cut='b';
#endif
    assert(arg && ((*arg>='0' && *arg<='9') || (*arg>='a' && *arg<=last_cut)) && !arg[1]);
    unsigned cut=*arg>='a'?10+*arg-'a':*arg-'0';
#else
    assert(arg && *arg>='0' && *arg<='9' && !arg[1]);
    unsigned cut=*arg-'0';
#endif
    static uint64_t table[P121_MAX_TABLE];
    const uint64_t lo=0x90000000,hi=lo+0x4000000;
    for(unsigned i=0;i<P121_MAX_TABLE;i++)table[i]=(lo+4096ull*(i<16383?i+1:1))|1;
    t.watch.baseline=table;
    t.watch.entries=P121_MAX_TABLE;
    struct pro121_cpu cpu={0};
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    assert(x86_cache_snapshot(&cpu.before,&io) && private_create(&t));
    for(unsigned n=0;n<2;n++) {
        for(unsigned i=0;i<6;i++) {
            struct private_band *band=&t.band[i];
            assert(scanout_memory_hold_begin(&band->memory,&band->token,&band->hold[n]));
        }
        t.samples=t.watch.passes=2+2*n;
        walks=0;
        assert(private_cpu_views(&t,&cpu,root));
#ifdef SRVROS_PRO121_PUBLISH
#ifdef SRVROS_PRO121_SELECT
        select_cut=cut;
        if(n && cut==8)++census[1].run[3].epoch;
        if(n && cut==9)fault=10;
        if(n && cut==8) {
            assert(!cache_same(census,census+1));
            census[1].complete=false;
        }
        if(!private_finish_scan(&t,n,true,lo,hi)) {
            unsigned expected=cut<=7?MODEL_LINE_START+cut-1:SEL_TOTAL;
#ifdef SRVROS_PRO121_PATHS
            if(cut>=10) {
#ifdef SRVROS_PRO121_SHAPES
                expected=cut==10?1:cut==11?SEL_STEPS+2:SEL_STEPS+1;
                if(cut==12)assert(sel.step[expected].whole && !sel.pending.full[0] && sel.pending.full[1]);
#elif defined(SRVROS_PRO121_DAMAGE)
                expected=cut==10?SEL_STEPS+1:cut==11?2:1;
                if(cut==12)assert(sel.step[1].whole && !sel.pending.full[0] && sel.pending.full[1]);
#else
                expected=cut==10?3:12;
#ifdef SRVROS_PRO121_HYBRID
                if(cut==12) {
                    expected=17;
                    assert(sel.step[17].whole && sel.pending.full[0] && !sel.pending.full[1]);
                }
#endif
#endif
                assert(!path_active && sel.failed && sel.step[expected].rows==2 &&
                       sel.step[expected].flushed && sel.step[expected].flushed<44124);
            }
#endif
            assert(cut && observations==12 && sel.done==expected && !frees && !t.returned &&
                !publication.complete && !pair.mapped && !private_return(&t));
            if(cut<=3)assert(skipped);
            stop(18,"REFUSED selective publication, both buffers retained\n");
        }
#else
        inject=cut;
        if(!n && cut==7)++census[0].run[3].epoch;
        if(n && cut==8)table[3999]^=8;
        if(n && cut==9)fault=10;
        if(!private_finish_scan(&t,n,true,lo,hi)) {
            static const unsigned expected[]={12,1,11,1,11,8,6,6,12,12};
            assert(cut && observations==expected[cut] && !frees && !t.returned &&
                   !publication.complete && !pair.mapped && !private_return(&t));
            stop(18,"REFUSED publication, both buffers retained\n");
        }
#endif
#else
        assert(private_finish_scan(&t,n,true,lo,hi));
#endif
    }
#ifdef SRVROS_PRO121_PUBLISH
    assert(!cut && observations==12 && publication.done==12 && publication.complete &&
           t.phase==6 && frees==6 && t.returned==6 && pair_retired(&t) && pair.restored==8320);
#ifdef SRVROS_PRO121_SELECT
    assert(sel.done==SEL_TOTAL && !sel.failed && select_seen==SEL_TOTAL);
#ifdef SRVROS_PRO121_SHAPES
#include "pro121_shape_checks.inc"
    stop(16,"PASS 2234 reversed and matched updates, six returns\n");
#elif defined(SRVROS_PRO121_DAMAGE)
    assert(!path_active && !sel.pending.full[0] && !sel.pending.full[1]);
    assert(SEL_TOTAL==1272 && sel.step[1].whole && !sel.step[632].whole);
    for(unsigned i=0;i<SEL_STEPS;i++) {
        const struct sel_step *a=sel.step+i,*b=a+SEL_STEPS;
        assert(a->precise && !b->precise && a->flushed<=b->flushed &&
               a->tiles==b->tiles && a->rows==b->rows);
    }
    stop(16,"PASS 1272 damage updates, two policies, six returns\n");
#elif defined(SRVROS_PRO121_BALANCED)
    assert(SEL_COMPARE==378);
    for(unsigned i=0;i<SEL_COMPARE;i++)
        assert(sel.step[i].precise==(i%36>=9 && i%36<27));
#ifdef SRVROS_PRO121_PATHS
    assert(!path_active);
#ifdef SRVROS_PRO121_HYBRID
    assert(SEL_TOTAL==384 && !sel.pending.full[0] && !sel.pending.full[1]);
    for(unsigned i=0;i<SEL_TOTAL;i++) {
        bool full=i<SEL_COMPARE?(sel.step[i].precise && i%9>=7):(i!=378 && i!=381);
        assert(sel.step[i].whole==full);
        if(full)assert(sel.step[i].flushed==256000);
    }
    assert(sel.step[381].flushed==1 && sel.step[381].rows==1);
    stop(16,"PASS 378 paired updates, six hybrid transitions, six returns\n");
#else
    stop(16,"PASS 378 complete updates, both slots, six returns\n");
#endif
#else
    stop(16,"PASS 378 alternating updates, both slots, six returns\n");
#endif
#endif
    stop(16,"PASS selective and tile flushes, both slots, six returns\n");
#else
    stop(16,"PASS two CPU patterns, simulated consumer, 8320 shadow restores, six returns\n");
#endif
#else
    assert(survey_begin(&t,lo,hi) && !survey_begin(&t,lo,hi));
    for(unsigned n=1;n<=4;n++) {
        assert(!frees && !private_return(&t));
        for(unsigned i=0;i<6;i++)
            assert(!scanout_memory_hold_end(&t.band[i].hold[1]));
        if(cut==1 && n==2){assert(!survey_point(3));break;}
        if(cut==2 && n==3)++survey.loan[1];
        if(cut==3 && n==4)break;
        if(cut==4 && n==2)root+=4096;
        if(cut==5 && n==3)fault=10;
        if(!survey_point(n)) {
            assert(cut==2 || cut==4 || cut==5);
            if(cut==2)--survey.loan[1];
            root=4096;
            fault=0;
            assert(!survey_point(n));
            break;
        }
    }
    walks=0;
    if(cut==6)fault=1;
    bool views=private_cpu_views(&t,&cpu,root);
    assert(views==(cut!=6));
    if(cut==7)++census[2].run[4].serial;
    struct pro121_watch post=t.watch;
    struct pro121_layout layout={.entries=P121_MAX_TABLE,.passes=2,.maps=4136};
    if(cut==8)++post.drift;
    if(cut==9)++post.hits;
    bool complete=survey_walks(&t,&layout,&post);
    assert(complete==(!cut || cut==6 || cut==7));
    bool closed=survey_close(&t,views && complete);
    if(cut) {
        assert(!closed && survey.failed && !survey.closed && !frees && !t.returned &&
               !pair.mapped && pair_held(&t) && cache_holds(&t,2) && !private_return(&t));
        stop(18,"REFUSED incomplete reader evidence, both buffers retained\n");
    }
    assert(closed && survey.closed && !survey.failed && survey.points==5 &&
           pair_retired(&t) && pair.restored==8320 && t.phase==6 && frees==6 && t.returned==6);
    assert(!survey_close(&t,true) && frees==6);
    stop(16,"PASS five held points, three cache samples, 8320 shadow restores, six returns\n");
#endif
}
