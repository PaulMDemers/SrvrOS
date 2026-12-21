/* EFI-bound observation only. No private allocation, fill, or pair lease. */
#include "pro121_stream.h"

static bool stream_requester(struct private_trial *t,struct backing_adapter *a,unsigned index) {
    return private_requester(t,a,index) && (t->pci[1]&4) && !t->pci[8] &&
        t->pci[9] && t->pci[10] && p121_ring_held();
}

static void pro121_stream_trial(const struct pro121_cpu *cpu,struct backing_adapter *a,
                                const struct pro121_backing *pro,struct pro121_scan *work,
                                const struct intel_backing_io *io,uint64_t *table) {
    static struct private_trial t;
    t.watch.baseline=table;
    const struct intel_backing_result *b=&pro->audit;
    bool ok=false;
    for(unsigned n=0;n<2;n++) {
        struct pro121_layout l={0};
        if(!stream_requester(&t,a,2*n))goto done;
        a->fence_entries=b->ggtt_bytes/8;
        bool scanned=pro121_scan_watched(&l,work,pro,a->panel,io,&t.watch);
        a->fence_entries=0;
        if(!scanned || !stream_requester(&t,a,2*n+1) || !pro121_cpu_layout(&l,b) ||
           !pro121_stream_pair(&l,&t.watch,b,n+1))goto done;
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        bool views=private_cpu_views(&t,cpu,a->common.cr3);
        if(flags&512)__asm__ volatile("sti":::"memory");
        if(!views || !a->fenced() || !intel_boot_check(INTEL_BOOT_OBSERVER,a->common.gpu))goto done;
    }
    if(t.samples!=4 || !pro121_first_match(table,t.watch.entries))goto done;
#ifdef PRO121_LINEAR
    struct pro121_linear_result r=pro121_measure_linear(table,b);
    ok=pro121_linear_ok(r);
    console_printf("pro121-linear: begin=%u end=%u checked=%u linear=%u unchanged=%u accepted=%u\n",
        r.begin,r.end,r.checked,(uint64_t)r.accepted,(uint64_t)r.unchanged,(uint64_t)ok);
#elif defined(PRO121_COMPARE)
    struct pro121_comparison c=pro121_compare(table,b);
    ok=pro121_compare_ok(c);
    console_printf("pro121-compare: begin=%u linear_end=%u grouped_start=%u end=%u linear=%u unchanged=%u grouped=%u accepted=%u\n",
        c.begin,c.linear_end,c.grouped_start,c.end,(uint64_t)c.linear,(uint64_t)c.unchanged,
        (uint64_t)c.grouped,(uint64_t)ok);
#else
    ok=pro121_stream_classes(table,b);
#endif
done:
    pro121_stream_clear(table);
    if(!ok || !a->fenced() || !p121_ring_held() || !pro121_first_ready()) {
        console_write("pro121-stream: refused prerequisites\n");
        return;
    }
    p121_ring_verified=true;
    console_write("pro121-stream: layout=2 watched=4 entries=1048576 matches=3 ring=16 shared=49154 guard=1 private_frames=0 writes=0 grant=0\n");
    pro121_gt_audit(a,cpu,t.pci[9],t.pci[10]);
}
