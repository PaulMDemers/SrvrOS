/* Linux host. Use the kernel bitmap and mapping implementations together.
 * Only the frame store, CPU state and allocation pause are synthetic. */
#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static _Thread_local uint64_t simulated_if, start, longest;
static uint64_t now(void) {
    struct timespec t;
    assert(!clock_gettime(CLOCK_MONOTONIC,&t));
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
static uint64_t pmm_test_irq_save(void) {
    uint64_t saved=simulated_if;
    simulated_if=0;
    return saved;
}
static void pmm_test_irq_restore(uint64_t saved) { simulated_if=saved; }
#define SRVROS_PMM_HOST_TEST
#include "../kernel/src/memory/pmm.c"
void latency_enter(enum latency_site site) {
    assert(site==LATENCY_PMM && !simulated_if && !start);
    start=now();
}
void latency_leave(enum latency_site site) {
    assert(site==LATENCY_PMM && start);
    uint64_t elapsed=now()-start;
    if (elapsed>longest) longest=elapsed;
    start=0;
}
void console_printf(const char *fmt,...) { (void)fmt; abort(); }
void console_write(const char *s) { (void)s; abort(); }
void halt_forever(void) { abort(); }

static uint64_t cr3;
static uint64_t vmm_test_cr3(void) { return cr3; }
static void vmm_test_write_cr3(uint64_t value) { cr3=value; }
static uint64_t vmm_test_rflags(void) { return simulated_if; }
static void vmm_test_cpuid(uint32_t leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    (void)leaf;
    *a=*b=*c=*d=0;
}
static uint64_t vmm_test_efer(void) { return 0; }
static pthread_barrier_t gate;
static void meet(void) {
    int rc=pthread_barrier_wait(&gate);
    assert(!rc || rc==PTHREAD_BARRIER_SERIAL_THREAD);
}
static _Thread_local bool pause_alloc;
static uint64_t allocate(uint64_t n,uint64_t min,enum pmm_frame_tag tag) {
    if (pause_alloc) {
        pause_alloc=false;
        meet();
        meet();
    }
    return pmm_alloc_frames_above_tagged(n,min,tag);
}
#define vmm_test_irq_save pmm_test_irq_save
#define vmm_test_irq_restore pmm_test_irq_restore
#define pmm_alloc_frames_above_tagged allocate
static unsigned test_cpu;
static uint64_t flushed_va[5];
#define SRVROS_VMM_TEST_INVLPG(addr) (flushed_va[test_cpu]=(addr))
#define SRVROS_VMM_REUSE_TEST
#define SRVROS_VMM_HOST_TEST
#include "../kernel/src/memory/vmm.c"
#undef pmm_alloc_frames_above_tagged

enum { N=16384, WORKERS=4 };
static unsigned char bits[N/8], tags[N], owners[N];
static void *stress(void *arg) {
    uintptr_t id=(uintptr_t)arg;
    simulated_if=(id&1)*512;
    for (unsigned i=0;i<5000;i++) {
        unsigned count=1+(i+id)%4;
        uint64_t pa=pmm_alloc_frames_tagged(count,PMM_FRAME_GENERAL);
        assert(pa && pmm_frames_have_tag(pa,count,PMM_FRAME_GENERAL));
        for (unsigned j=0;j<count;j++)
            assert(!__atomic_exchange_n(&owners[pa/4096+j],id,__ATOMIC_SEQ_CST));
        assert(pmm_tagged_frames(PMM_FRAME_GENERAL)>=count);
        for (unsigned j=0;j<count;j++)
            assert(__atomic_exchange_n(&owners[pa/4096+j],0,__ATOMIC_SEQ_CST)==id);
        pmm_free_frame_range(pa,count);
        assert(simulated_if==(id&1)*512 && !start);
    }
    return NULL;
}

static uint64_t root;
static const uint64_t va=1ull<<39;
static bool success[2];
static void *claim(void *arg) {
    uintptr_t id=(uintptr_t)arg;
    pause_alloc=true;
    success[id]=vmm_map_page_in_space(root,va,0x1000*(id+1),VMM_PAGE_USER);
    return NULL;
}
static void compete(void) {
    pthread_t pair[2];
    assert(!pthread_barrier_init(&gate,NULL,2));
    for (unsigned i=0;i<64;i++) {
        uint64_t baseline=pmm_free_frames(),pa;
        assert(vmm_create_address_space(&root));
        for (uintptr_t j=0;j<2;j++) assert(!pthread_create(&pair[j],NULL,claim,(void *)j));
        for (unsigned j=0;j<2;j++) assert(!pthread_join(pair[j],NULL));
        assert(success[0]!=success[1] && pmm_free_frames()+4==baseline);
        assert(vmm_virt_to_phys_in_space(root,va,&pa) && pa==(success[0]?4096:8192));
        assert(vmm_ensure_page_in_space(root,va,pa,VMM_PAGE_USER));
        assert(!vmm_ensure_page_in_space(root,va,pa,VMM_PAGE_USER|VMM_PAGE_WRITABLE));
        assert(!find_address_space_record(root)->pins && !reserved_mutations);
        assert(vmm_try_destroy_address_space(root)==VMM_RETIRED && pmm_free_frames()==baseline);
        assert(!vmm_unmap_page_in_space(root,va,NULL) && !vmm_protect_page_in_space(root,va,0));
    }
}
static void invalidate(void) {
    for (unsigned i=0;i<4;i++) {
        uint64_t baseline=pmm_free_frames(),gen;
        assert(vmm_create_process_space(&root,&gen));
        struct address_space_record *r=find_address_space_record(root);
        uint64_t *slot=(uint64_t *)pmm_phys_to_virt(root)+1;
        pthread_t thread;
        assert(!pthread_create(&thread,NULL,claim,NULL));
        meet();
        assert(r->pins==1 && !*slot && !r->table_count);
        if (i==0) assert(vmm_root_drain(root,gen)==VMM_RETIRE_BUSY);
        if (i==1) r->table_count=VMM_MAX_TRACKED_TABLES;
        if (i==2) *slot=kernel_cr3|VMM_PAGE_PRESENT;
        if (i==3) r->generation++;
        meet();
        assert(!pthread_join(thread,NULL));
        assert(!success[0] && !r->pins && pmm_free_frames()+1==baseline);
        assert(*slot==(i==2?(kernel_cr3|VMM_PAGE_PRESENT):0));
        assert(r->table_count==(i==1?VMM_MAX_TRACKED_TABLES:0));
        if (i==1) assert(!vmm_map_page_in_space(root,va,4096,0));
        r->table_count=0;
        r->generation=gen;
        *slot=0;
        if (i) assert(vmm_map_page_in_space(root,va,4096,0));
        assert(vmm_root_drain(root,gen)==VMM_RETIRED);
        assert(vmm_finish_drain(root,gen)==VMM_RETIRED && pmm_free_frames()==baseline);
    }
    assert(!pthread_barrier_destroy(&gate));
}
static void propagation(void) {
    uint64_t a,b,pa,high=0xffff800000000000ull;
    assert(vmm_create_address_space(&a) && vmm_create_address_space(&b));
    uint64_t *last=(uint64_t *)pmm_phys_to_virt(b)+256;
    uint64_t baseline=pmm_free_frames();
    *last=b|VMM_PAGE_PRESENT;
    assert(!vmm_map_page(high,4096,0));
    assert(!kernel_pml4[256] && !((uint64_t *)pmm_phys_to_virt(a))[256]);
    assert(!kernel_mapping_count && pmm_free_frames()==baseline);
    *last=0;
    assert(vmm_map_page(high,4096,0));
    assert(vmm_virt_to_phys_in_space(a,high,&pa) && pa==4096);
    assert(vmm_virt_to_phys_in_space(b,high,&pa) && pa==4096);
    vmm_destroy_address_space(a);
    vmm_destroy_address_space(b);
    assert(pmm_free_frames()+1==baseline && !address_space_count);
}
/* Model distinct CR3s and APIC IDs. Exercise more simultaneous holders
 * than the two-CPU guest, including a CPU running a different root. */
static uint64_t roots[5];
static void select_cpu(unsigned cpu) {
    roots[test_cpu]=cr3;
    test_cpu=cpu;
    cr3=roots[cpu] ? roots[cpu] : kernel_cr3;
}
static void reuse_barrier(void) {
    uint64_t baseline=pmm_free_frames(), previous=0, old_generation=0, stale=0;
    const uint64_t shared_va=0xffff800000001000ull;
    struct vmm_invalidation ticket;
    for (unsigned round=0;round<2;round++) {
        uint64_t a,b,gen,other;
        assert(vmm_create_process_space(&a,&gen) && vmm_create_process_space(&b,&other));
        assert(!previous || (previous==a && gen!=old_generation));
        uint64_t user=pmm_alloc_frame_tagged(PMM_FRAME_USER);
        uint64_t shared=pmm_alloc_frame_tagged(PMM_FRAME_GENERAL);
        assert(user && shared && vmm_map_page_in_space(a,va,user,VMM_PAGE_USER));
        assert(vmm_map_page(shared_va,shared,VMM_PAGE_WRITABLE));
        for (unsigned cpu=1;cpu<=3;cpu++) {
            select_cpu(cpu);
            assert(vmm_tlb_online() && !vmm_tlb_online());
            assert(!vmm_tlb_enter(a,old_generation));
            assert(cpu==3 ? vmm_tlb_enter(b,other) : vmm_tlb_enter(a,gen));
        }
        select_cpu(0);
        assert(!vmm_unmap_page_in_space(a,va,NULL) && !vmm_unmap_page(shared_va,NULL));
        assert(vmm_try_unmap_user_page(a,va,user)==VMM_RETIRE_BUSY);
        assert(vmm_tlb_pending(&ticket) && ticket.waiting==6 && ticket.generation==gen);
        assert(vmm_try_unmap_shared_page(shared_va,shared)==VMM_RETIRE_BUSY);
        assert(vmm_root_drain(a,gen)==VMM_RETIRE_BUSY && vmm_finish_drain(a,gen)==VMM_RETIRE_BUSY);
        select_cpu(4);
        assert(!vmm_tlb_online());
        select_cpu(3);
        assert(!vmm_tlb_flush(ticket.sequence));
        select_cpu(1);
        assert(!vmm_tlb_flush(stale) && vmm_tlb_flush(ticket.sequence));
        assert(!vmm_tlb_flush(ticket.sequence) && flushed_va[1]==va);
        write_cr3(kernel_cr3);
        assert(vmm_tlb_depart(a,gen) && !vmm_tlb_enter(b,other));
        select_cpu(2);
        write_cr3(kernel_cr3);
        assert(!vmm_tlb_depart(a,gen) && !vmm_tlb_offline());
        select_cpu(0);
        assert(vmm_tlb_pending(&ticket) && ticket.waiting==4);
        assert(vmm_try_unmap_user_page(a,va,user)==VMM_RETIRE_BUSY);
        assert(pmm_frame_has_tag(user,PMM_FRAME_USER));
        uint64_t probe=pmm_alloc_frame_tagged(PMM_FRAME_USER);
        assert(probe && probe!=user);
        pmm_free_frame(probe);
        select_cpu(2);
        assert(vmm_tlb_flush(ticket.sequence) && vmm_tlb_depart(a,gen));
        select_cpu(0);
        assert(vmm_finish_drain(a,gen)==VMM_RETIRE_BUSY);
        assert(vmm_try_unmap_user_page(a,va,user)==VMM_RETIRED);
        assert(vmm_try_unmap_user_page(a,va,user)==VMM_RETIRE_MISMATCH);
        pmm_free_frame(user);
        assert(pmm_alloc_frame_tagged(PMM_FRAME_USER)==user);
        pmm_free_frame(user);
        assert(vmm_finish_drain(a,gen)==VMM_RETIRED);
        previous=a;
        old_generation=gen;
        stale=ticket.sequence;
        assert(vmm_try_unmap_shared_page(shared_va,shared)==VMM_RETIRE_BUSY);
        assert(vmm_tlb_pending(&ticket) && ticket.waiting==14 && ticket.sequence>stale);
        for (unsigned cpu=3;cpu;cpu--) {
            select_cpu(cpu);
            assert(!vmm_tlb_offline() && !vmm_tlb_flush(stale));
            assert(vmm_tlb_flush(ticket.sequence) && flushed_va[cpu]==shared_va);
            if (cpu==3) {
                write_cr3(kernel_cr3);
                assert(vmm_tlb_depart(b,other));
            }
            assert(vmm_tlb_offline() && !vmm_tlb_online());
            select_cpu(0);
            if (cpu>1) assert(vmm_try_unmap_shared_page(shared_va,shared)==VMM_RETIRE_BUSY);
        }
        assert(vmm_try_unmap_shared_page(shared_va,shared)==VMM_RETIRED);
        assert(!vmm_tlb_pending(&ticket) && !online_cpus && !private_cpus && !reserved_mutations);
        pmm_free_frame(shared);
        assert(vmm_root_drain(b,other)==VMM_RETIRED && vmm_finish_drain(b,other)==VMM_RETIRED);
        assert(pmm_free_frames()==baseline);
    }
    puts("PASS multiple holders, shared aliases, late flush, offline, re-entry, generation and frame reuse");
}
int main(void) {
    bitmap=bits;
    frame_tags=tags;
    hhdm=(uintptr_t)aligned_alloc(4096,N*4096);
    assert(hhdm);
    frame_count=N;
    memset(bits,255,sizeof bits);
    memset(tags,PMM_FRAME_RESERVED,sizeof tags);
    tag_counts[PMM_FRAME_RESERVED]=N;
    for (unsigned i=256;i<N;i+=2) {
        bitmap_set(i,false);
        set_frame_tag(i,PMM_FRAME_FREE);
    }
    for (unsigned i=0;i<32;i++) {
        memset(run_hints,0,sizeof run_hints);
        assert(!pmm_alloc_frames(2));
    }
    printf("32-sample maxima, fragmented scan %lu ns, ",longest);
    for (unsigned i=257;i<N;i+=2) {
        bitmap_set(i,false);
        set_frame_tag(i,PMM_FRAME_FREE);
    }
    memset(run_hints,0,sizeof run_hints);
    uint64_t worst=0;
    for (unsigned i=0;i<32;i++) {
        uint64_t run=pmm_alloc_frames(256);
        assert(run);
        memset(pmm_phys_to_virt(run),0,256*4096);
        longest=0;
        pmm_free_frame_range(run,256);
        if (longest>worst) worst=longest;
    }
    printf("256-frame poison and release %lu ns (host)\n",worst);
    pthread_t threads[WORKERS];
    for (uintptr_t i=0;i<WORKERS;i++) assert(!pthread_create(&threads[i],NULL,stress,(void *)(i+1)));
    for (unsigned i=0;i<WORKERS;i++) assert(!pthread_join(threads[i],NULL));
    assert(pmm_free_frames()==N-256 && !pmm_tagged_frames(PMM_FRAME_GENERAL));
    cr3=kernel_cr3=pmm_alloc_frame_tagged(PMM_FRAME_PAGE_TABLE);
    kernel_pml4=pmm_phys_to_virt(cr3);
    zero_page(kernel_pml4);
    compete();
    invalidate();
    propagation();
    reuse_barrier();
    assert(pmm_tagged_frames(PMM_FRAME_PAGE_TABLE)==4 && !reserved_mutations);
    free((void *)hhdm);
    puts("PASS allocator contention, duplicate writers, drain, capacity, parent, generation, propagation");
}
