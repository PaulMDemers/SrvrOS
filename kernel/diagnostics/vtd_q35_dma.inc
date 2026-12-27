/* Q35 only. No physical device is assigned to the VM. The supervisor
 * terminates the guest after any refusal. No reset, unowned root replacement,
 * retry, power transition or reclamation of remapper pages in this test. */
#include "../src/arch/x86_64/msi_pci.h"
#include <srvros/timer.h>
#include "vtd_fault_page.h"
#include "../src/arch/x86_64/lapic.h"

enum { PAGE=4096, PAGES=21, WORDS=PAGES*PAGE/8,
       INPUT=0x400000, OUTPUT=INPUT+PAGE, DATA=0x40000, TOKEN=0x51494452 };
static struct endpoint {
    struct pci_claim claim;
    struct dma_domain domain;
    struct dma_buffer input,output;
    struct msi_route route;
    struct vtd_ticket ticket;
    const struct pci_device *device;
    volatile uint32_t *bar;
    volatile unsigned served;
    volatile uint64_t in_flight;
    bool interrupt_completion;
    unsigned n,maps;
    bool master,switching,enabled;
} dev[2];
static struct vtd_requester targets[]={{0x30,1,97,0},{0x38,2,98,1},
                                               {0xfa,3,0,0},{0xa0,4,0,0}};
static struct vtd_range ranges[6];
static uint64_t root;
static volatile uint64_t *actual;
static uint64_t before[WORDS] __attribute__((aligned(PAGE)));
static uint64_t after[WORDS] __attribute__((aligned(PAGE)));
static volatile uint32_t *unit;
static bool active,retired;
static uint64_t deadline;

static uint32_t rd(unsigned reg) { return unit[reg/4]; }
static void wr(unsigned reg,uint32_t value) {
    __asm__ volatile("mfence":::"memory");
    unit[reg/4]=value;
    CHECK(!rd(0x34));
}
/* Require an empty register set throughout setup, including before
 * publishing the root. A disable bit or an empty queue is insufficient.
 * These are only Q35 checks. Hardware would also need a platform lease. */
static bool cold(void) {
    const unsigned offsets[]={0x1c,0x20,0x24,0x34,0x80,0x84,0x88,0x8c,0x90,0x94,0xb8,0xbc,0x1c};
    for (unsigned i=0;i<sizeof offsets/sizeof *offsets;i++)
        if (rd(offsets[i])) return false;
    return true;
}

/* Reproduce a predecessor between the initial inventory and handoff.
 * Both cases have queue head == tail == 0 and TE, IRE and QIE clear.
 * No device can issue work. Only the fixture knows the old pages. */
static uint64_t predecessor(bool tables) {
    for (unsigned i=0;i<pci_device_count();i++) CHECK(!(pci_read_config16(pci_device_at(i),4)&4));
    uint64_t base=pmm_alloc_frames_tagged(4,PMM_FRAME_DMA_PINNED);
    CHECK(base && base+4*PAGE<0x20000000 && cold());
    volatile uint64_t *prior=pmm_phys_to_virt(base);
    CHECK(prior);
    for (unsigned i=0;i<4*PAGE/8;i++) prior[i]=0;
    if (tables) {
        wr(0x20,base);
        wr(0x18,0x40000000);
        CHECK(rd(0x1c)==0x40000000 && rd(0x20)==base);
        wr(0xb8,base+PAGE+7);
        wr(0x18,0x01000000);
    }
    /* Q35 exposes the latched queue base only after QIE. Let the
     * predecessor run a real wait, observe completion, disable QI and
     * reset its tail. No job is submitted by the incoming owner. */
    const unsigned status=3*PAGE/8;
    struct vtd_batch batch;
    CHECK(vtd_legacy_batch(&batch,NULL,base+3*PAGE,TOKEN));
    prior[2*PAGE/8]=batch.words[6];
    prior[2*PAGE/8+1]=batch.words[7];
    wr(0x90,base+2*PAGE);
    wr(0x18,0x04000000);
    CHECK(rd(0x1c)==(tables?0x45000000:0x04000000) && rd(0x90)==base+2*PAGE);
    wr(0x88,16);
    for (unsigned i=0;i<256 && rd(0x80)!=16;i++) __asm__ volatile("pause");
    CHECK(rd(0x80)==16 && rd(0x88)==16 && prior[status]==TOKEN);
    wr(0x18,0);
    CHECK(rd(0x1c)==(tables?0x41000000:0));
    wr(0x88,0);
    return base;
}

static void verify_refusal(uint64_t base,bool tables) {
    CHECK(base);
    console_printf("vtd-guest: candidate base=%x GSTS=%x RTADDR=%x IRTA=%x IQA=%x IQH=%x IQT=%x\n",
                   base,(uint64_t)rd(0x1c),(uint64_t)rd(0x20),(uint64_t)rd(0xb8),
                   (uint64_t)rd(0x90),(uint64_t)rd(0x80),(uint64_t)rd(0x88));
    for (unsigned pass=0;pass<2;pass++) {
        CHECK(!cold() && !rd(0x34) && rd(0x1c)==(tables?0x41000000:0) &&
              rd(0x20)==(tables?base:0) && !rd(0x24) && !rd(0x80) && !rd(0x84) &&
              !rd(0x88) && !rd(0x8c) && rd(0x90)==base+2*PAGE && !rd(0x94) &&
              rd(0xb8)==(tables?base+PAGE+7:0) && !rd(0xbc));
        CHECK(!active && !root && pmm_frames_have_tag(base,4,PMM_FRAME_DMA_PINNED));
        for (unsigned i=0;i<pci_device_count();i++) CHECK(!(pci_read_config16(pci_device_at(i),4)&4));
        for (unsigned i=0;i<2;i++) CHECK(pci_read_config32(edu[i],0x40)==0x800005);
    }
    console_write(tables ? "vtd-guest: loaded root and IRTA refused, equal queue positions and all masters off\n"
                         : "vtd-guest: inactive IQA refused with zero status and all masters off\n");
    finish(true);
}
static bool equal(const uint64_t *image) {
    for (unsigned i=0;i<WORDS;i++) if (image[i]!=actual[i]) return false;
    return true;
}
#include "vtd_q35_handoff.inc"
#include "vtd_q35_exclusive.inc"

static bool observed_fault;
static uint32_t edu_page(bool output) {
    /* Exercise both upper bits of the 32-bit IOVA in the read case. */
    return (read_cutoff?0xc1019000u:INPUT)+(output?PAGE:0);
}
static bool expected_fault(void) {
    struct vtd_fault_page fault;
    return vtd_fault_sample(rd,VTD_Q35_CAP,&fault) && fault.source==targets[0].source &&
           fault.reason==2 && fault.read==read_cutoff && fault.page==edu_page(!read_cutoff);
}
static struct vtd_job stop_job(void) {
    return (struct vtd_job){targets[0],root,root+PAGE,root+2*PAGE,root+3*PAGE+64,deadline,TOKEN,64};
}
static bool stable(void) {
    if (exclusive && !claims_held()) return false;
    if (paired && (owner.state!=PUBLISHED || !old_pages())) return false;
    return rd(0x1c)==0xc7000000 && (observed_fault?expected_fault():!rd(0x34)) && rd(0x20)==root && !rd(0x24) &&
        rd(0xb8)==root+PAGE+7 && !rd(0xbc) && rd(0x90)==root+2*PAGE && !rd(0x94);
}
static void make_image(uint64_t *image,bool remove) {
    struct vtd_layout l={image,root,PAGES,48,targets,storage?4:2,ranges,storage?6:4};
    CHECK((remove && !cutoff ? vtd_legacy_revoked(&l,targets[0].source) : vtd_legacy_build(&l))==(storage?21:13));
    for (unsigned i=0;i<2;i++) {
        struct vtd_batch b;
        if (cutoff && i) {
            struct vtd_job j=stop_job();
            if (j.target.vector) CHECK(vtd_legacy_batch(&b,&j.target,j.completion,j.token));
            else CHECK(vtd_block_batch(&b,&j));
            if (remove) {
                image[4*PAGE/8+2*0x30]&=~1ull;
                if (j.target.vector) image[PAGE/8+2*j.target.interrupt_index]&=~1ull;
            }
        } else CHECK(vtd_legacy_batch(&b,i ? targets : NULL,root+3*PAGE+i*64,i ? TOKEN : 0x5149444e));
        for (unsigned j=0;j<8;j++) image[2*PAGE/8+i*8+j]=b.words[j];
    }
}
static void quarantine_transfer(void);
static void install(void) {
    root=pmm_alloc_frames_tagged(PAGES,PMM_FRAME_DMA_PINNED);
    CHECK(root && root+PAGES*PAGE<0x20000000 && pmm_frames_have_tag(root,PAGES,PMM_FRAME_DMA_PINNED));
    actual=pmm_phys_to_virt(root);
    CHECK(actual);
    if (read_cutoff || scenario("srvros.vtd-test=cutoff-vtd"))
        console_printf("vtd-guest: arena=%x input0=%x output0=%x input1=%x output1=%x\n",
                       root,ranges[0].mapping.physical,ranges[1].mapping.physical,
                       ranges[2].mapping.physical,ranges[3].mapping.physical);
    if (exclusive) {
        console_printf("vtd-guest: arena=%x input0=%x output0=%x input1=%x output1=%x sata=%x usb=%x\n",
                       root,ranges[0].mapping.physical,ranges[1].mapping.physical,
                       ranges[2].mapping.physical,ranges[3].mapping.physical,
                       ranges[4].mapping.physical,ranges[5].mapping.physical);
    }
    make_image(before,false);
    make_image(after,true);
    for (unsigned i=0;i<WORDS;i++) actual[i]=before[i];
    CHECK(equal(before));
    for (unsigned i=0;i<pci_device_count();i++) CHECK(!(pci_read_config16(pci_device_at(i),4)&4));
    if (owner.state==TAKEN) {
        /* A second writer changes only the IRTA size after release.
         * Status, bases, queue and both old pages still match. */
        bool drift=scenario("srvros.vtd-test=storage-drift");
        if (drift) wr(0xb8,owner.base+6);
        if (!replace_tables()) {
            CHECK((drift || scenario("srvros.vtd-test=storage-interrupted")) && owner.state==LOST);
            quarantine_transfer();
            CHECK(!take_tables() && !replace_tables() &&
                  inactive_tables(drift ? owner.base+PAGE : root,owner.base+(drift ? 6 : 7)));
            CHECK(equal(before) && pmm_frames_have_tag(root,PAGES,PMM_FRAME_DMA_PINNED));
            for (unsigned i=0;i<6;i++)
                CHECK(pmm_frames_have_tag(ranges[i].mapping.physical,ranges[i].mapping.bytes/PAGE,
                                           PMM_FRAME_DMA_PINNED));
            console_write(drift ? "vtd-guest: changed IRTA size refused before root change, all four claims quarantined\n"
                                : "vtd-guest: interrupted root change, both images pinned, no retry or DMA\n");
            finish(true);
        }
    } else {
        CHECK(owner.state==ABSENT && cold());
        wr(0x20,root);
        wr(0x18,0x40000000);
        CHECK(rd(0x1c)==0x40000000 && rd(0x20)==root);
        wr(0xb8,root+PAGE+7);
        wr(0x18,0x01000000);
    }
    CHECK(rd(0x1c)==0x41000000 && rd(0xb8)==root+PAGE+7);
    if (exclusive) CHECK(claims_held() && drain_confirmed() && sources_off());
    wr(0x90,root+2*PAGE);
    wr(0x18,0x04000000);
    CHECK(rd(0x1c)==0x45000000 && rd(0x90)==root+2*PAGE);
    CHECK(!rd(0x80) && !rd(0x88) && equal(before));
    wr(0x88,64);
    for (unsigned i=0;i<256 && rd(0x80)!=64;i++) __asm__ volatile("pause");
    before[3*PAGE/8]=after[3*PAGE/8]=0x5149444e;
    CHECK(rd(0x80)==64 && rd(0x88)==64 && equal(before));
    wr(0x18,0x06000000);
    CHECK(rd(0x1c)==0x47000000);
    if (exclusive) CHECK(claims_held() && sources_off());
    wr(0x18,0x86000000);
    CHECK(stable() && equal(before));
    active=true;
    console_write("vtd-guest: four-level translation, queued invalidation and interrupt remapping active\n");
}

static bool polled(struct endpoint *p) { return !targets[p->n].vector; }
static bool owner_lost;
static bool idle(struct endpoint *p) {
    return !p->bar[0x24/4] && !(p->bar[0x98/4]&1);
}
static bool grant_ok(void *ctx,uint16_t id) {
    struct endpoint *p=ctx;
    CHECK(p!=dev || !owner_lost);
    const struct pci_device *d=p->device;
    uint16_t cmd=pci_read_config16(d,4);
    return targets[p->n].source==id && timer_monotonic_us()<deadline &&
        pci_read_config32(d,0)==0x11e81234 && pci_read_config32(d,0x10)==d->bar[0] &&
        (cmd==0x402 || cmd==0x406) && (p->switching || !!(cmd&4)==p->master) &&
        pci_read_config32(d,0x44)==0xfee00010+32*p->n && !pci_read_config32(d,0x48) &&
        !pci_read_config16(d,0x4c) && pci_read_config16(d,0x42)==(0x80u+p->enabled) &&
        (active ? stable() : preparation_valid());
}
static bool attach(void *ctx,uint16_t id) { return !active && grant_ok(ctx,id) && idle(ctx); }
static bool map(void *ctx,const struct dma_mapping *m) {
    struct endpoint *p=ctx;
    if (active || p->maps>=2 || m->bytes!=PAGE || m->physical>=0x20000000 ||
        m->iova!=edu_page(p->maps!=0) || m->direction!=(p->maps ? DMA_FROM_DEVICE : DMA_TO_DEVICE))
        return false;
    ranges[2*p->n+p->maps++]=(struct vtd_range){targets[p->n].source,*m};
    return true;
}
static bool sync(void *ctx,const struct dma_mapping *m,bool device) {
    (void)m;
    __asm__ volatile("mfence":::"memory");
    return idle(ctx) && (device || active);
}
static bool change_master(struct endpoint *p,bool enable) {
    p->switching=true;
    bool ok=dma_provider_master(&p->domain,p->device,enable);
    p->switching=false;
    if (ok) p->master=enable;
    return ok;
}
static bool start(void *ctx) {
    struct endpoint *p=ctx;
    if (!active || p->maps!=2 || !equal(before) || !idle(p) ||
        (!polled(p) && !msi_switch(&p->route,p->device,true))) return false;
    p->enabled=!polled(p);
    return change_master(p,true);
}
static bool stopped(void *ctx) {
    struct endpoint *p=ctx;
    return !p->master && !p->enabled && idle(p) && grant_ok(p,targets[p->n].source);
}
static void wait_complete(struct endpoint *p,unsigned count);

/* Submission is now closed in the broker. Keep the original mapping,
 * handler and master enabled while the last accepted write completes.
 * With IF clear, observe the pending MSI before allowing its one EOI. */
static bool finish_outstanding(struct endpoint *p) {
    unsigned pending;
    if (dma_domain_state(&p->domain)!=DMA_BUSY || !(p->bar[0x98/4]&1) ||
        !dma_domain_pending(&p->domain,&pending) || pending!=1 || !p->in_flight ||
        !msi_live(&p->route) || !equal(before) || !stable() ||
        dma_domain_drain(&p->domain) || dma_unmap_buffer(&p->domain,&p->output)) return false;
    if (scenario("srvros.vtd-test=storage-halt-work")) {
        CHECK(p->bar[0x98/4]&1);
        console_write("vtd-guest: closing submission, final write busy, one storage flush complete\n");
        for (;;) __asm__ volatile("cli; hlt":::"memory");
    }
    uint64_t limit=timer_monotonic_us()+2000000;
    for (unsigned i=0;i<5000000;i++) {
        if (timer_monotonic_us()>=limit || p->served!=1) return false;
        if (!(p->bar[0x98/4]&1)) {
            struct lapic_vector_state irq;
            if (!lapic_vector_snapshot(targets[0].vector,&irq) || (irq.bits&~2u)) return false;
            if (irq.bits==2) {
                if (p->bar[0x24/4]!=0x100 || !stable() || !equal(before)) return false;
                wait_complete(p,2);
                return lapic_vector_snapshot(targets[0].vector,&irq) && !irq.bits &&
                       dma_domain_state(&p->domain)==DMA_BUSY && equal(before);
            }
        }
        __asm__ volatile("pause");
    }
    return false;
}
static bool drain(void *ctx) {
    struct endpoint *p=ctx;
#ifdef SRVROS_VTD_WATCH
    if (polled(p)) return !p->in_flight && idle(p) && change_master(p,false) && stopped(p);
#endif
    if (p->n || p->served!=1 || (exclusive && !finish_outstanding(p)) ||
        !idle(p) || !change_master(p,false) ||
        !msi_switch(&p->route,p->device,false)) return false;
    p->enabled=false;
    return !p->in_flight && msi_quiesce(&p->route);
}
static bool unmap(void *ctx,const struct dma_mapping *m) {
    struct endpoint *p=ctx;
    return !p->n && retired && m->bytes==PAGE && stopped(p) && equal(after);
}
static bool detach(void *ctx) { return retired && stopped(ctx) && equal(after); }

static bool serve(void *ctx) {
    struct endpoint *p=ctx;
    CHECK(p!=dev || !owner_lost);
    if (!p->master || !p->interrupt_completion || !p->in_flight ||
        p->bar[0x24/4]!=0x100 || (p->bar[0x98/4]&1)) return false;
    p->bar[0x64/4]=0x100;
    if (!idle(p)) return false;
    /* Lose only the driver's completion receipt, after servicing the MSI. */
    if ((p!=dev || !scenario("srvros.vtd-test=missing-receipt")) &&
        !dma_complete(&p->domain,p->in_flight)) return false;
    p->in_flight=0;
    p->served=p->served+1;
    return true;
}
static void setup_endpoint(unsigned n) {
    struct endpoint *p=&dev[n];
    const struct pci_device *d=edu[n];
    p->device=d;
    p->n=n;
    const uint64_t va=0xffffc00522100000ull+n*PAGE;
    uint64_t frame;
    CHECK((d->bar[0]&0xffefffff)==(level_test?0x81200000:0x81000000) && edu[0]->bar[0]!=edu[1]->bar[0]);
    CHECK(!vmm_virt_to_phys(va,&frame) && vmm_map_page(va,d->bar[0],
          VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_NO_EXECUTE));
    p->bar=(volatile uint32_t *)va;
    CHECK(p->bar[0]==0x010000ed && idle(p));
    if (!exclusive) {
        program_msi(n);
        CHECK(pci_claim_open(&p->claim,&d,1));
    }
    const struct dma_provider io={p,grant_ok,attach,map,sync,start,drain,unmap,detach,0};
    CHECK(dma_domain_open(&p->domain,&p->claim,&io,32));
    struct msi_request r={&p->claim,targets[n],&p->ticket,p,serve,stopped};
    if (!polled(p)) CHECK(msi_reserve(&p->route,&r));
    CHECK(dma_alloc_buffer(&p->domain,&p->input,edu_page(false),PAGE,DMA_TO_DEVICE));
    CHECK(dma_alloc_buffer(&p->domain,&p->output,edu_page(true),PAGE,DMA_FROM_DEVICE));
    uint64_t *src=dma_cpu_address(&p->domain,&p->input);
    CHECK(src);
    src[0]=0x636f707900ull+n;
    src[1]=0x7361666500ull+n;
    CHECK(dma_sync_for_device(&p->domain,&p->input) && dma_sync_for_device(&p->domain,&p->output));
}

#ifdef SRVROS_VTD_WATCH
static bool watched_write(volatile uint64_t *);
#endif
static bool ring_doorbell(void *ctx,const struct dma_request *request) {
    struct endpoint *p=ctx;
    bool write=request->direction==DMA_FROM_DEVICE;
    unsigned pending;
    if (!idle(p) || (!polled(p) && !msi_live(&p->route)) || p->in_flight ||
        !dma_domain_pending(&p->domain,&pending) || pending!=1) return false;
    p->in_flight=request->ticket;
    p->interrupt_completion=write && !polled(p);
    volatile uint64_t *r=(volatile uint64_t *)p->bar;
    r[0x80/8]=write ? DATA : request->iova;
    r[0x88/8]=write ? request->iova : DATA;
    r[0x90/8]=request->bytes;
#ifdef SRVROS_VTD_WATCH
    if (write && p==dev && request->iova==OUTPUT+8) return watched_write(r);
#endif
    if (write && p==dev && request->iova==OUTPUT+8 && (scenario("srvros.vtd-test=storage-halt-silent") ||
            scenario("srvros.vtd-test=storage-tco-silent") || scenario("srvros.vtd-test=storage-smc-silent"))) {
        /* Last accepted request. Stop before even reading the reply or
         * reporting the pending transfer to the outside observer. */
        __asm__ volatile("cli; mfence":::"memory");
        r[0x98/8]=7;
        for (;;) __asm__ volatile("hlt":::"memory");
    }
    r[0x98/8]=write ? (polled(p)?3:7) : 1;
    return r[0x98/8]&1;
}
static void issue(struct endpoint *p,unsigned offset,bool write) {
    CHECK(dma_submit(&p->domain,write ? &p->output : &p->input,offset,8,
                     write ? DMA_FROM_DEVICE : DMA_TO_DEVICE,ring_doorbell,p));
}
static void wait_complete(struct endpoint *p,unsigned count) {
    uint64_t limit=timer_monotonic_us()+2000000;
    for (unsigned i=0;i<5000000;i++) {
        if (!(p->bar[0x98/4]&1) && p->served==count) {
            CHECK(stable() && idle(p) && (polled(p) || msi_live(&p->route)));
            if (!p->interrupt_completion) {
                CHECK(dma_complete(&p->domain,p->in_flight));
                p->in_flight=0;
            }
            unsigned pending;
            bool lost=p==dev && p->interrupt_completion && scenario("srvros.vtd-test=missing-receipt");
            CHECK(!p->in_flight && dma_domain_pending(&p->domain,&pending) && pending==(unsigned)lost);
            return;
        }
        CHECK(timer_monotonic_us()<limit);
        __asm__ volatile("sti; nop; nop; cli":::"memory");
    }
    CHECK(false);
}
static void verify_copy(struct endpoint *p,unsigned count) {
    CHECK(dma_sync_for_cpu(&p->domain,&p->output));
    const uint64_t *dst=dma_cpu_address(&p->domain,&p->output);
    CHECK(dst && dst[0]==0x636f707900ull+p->n);
    for (unsigned i=1;i<PAGE/8;i++)
        CHECK(dst[i]==(i==1 && count==2 ? 0x7361666500ull+p->n : 0));
    if (dma_domain_state(&p->domain)==DMA_RUNNING)
        CHECK(dma_sync_for_device(&p->domain,&p->output));
}
#include "vtd_q35_storage.inc"

static void quarantine_transfer(void) {
    for (unsigned i=0;i<4;i++) {
        struct dma_domain *domain=i<2 ? &dev[i].domain : &disks[i-2].domain;
        struct pci_claim *claim=i<2 ? &dev[i].claim : &disks[i-2].claim;
        CHECK(dma_domain_quarantine(domain) && dma_domain_state(domain)==DMA_QUARANTINED &&
              pci_claim_state(claim)==PCI_QUARANTINED && !dma_domain_start(domain) &&
              !dma_domain_close(domain) && !pci_claim_release(claim));
    }
    CHECK(sources_off());
}

#include "vtd_q35_cutoff.inc"
#ifdef SRVROS_VTD_WATCH
#include "vtd_q35_watch.inc"
#endif
#include "vtd_q35_tco.inc"
#include "vtd_q35_smc.inc"

static void run_domains(void) {
    CHECK(timer_reference_ready());
    deadline=timer_monotonic_us()+15000000;
    for (unsigned i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        uint16_t cmd=d==edu[0] || d==edu[1] || (storage && (d==controller[0] || d==controller[1])) ? 0x402 : 0x403;
        if (level_test && (d==level_pci[0] || d==level_pci[1])) cmd=0x402;
        pci_write_config16(d,4,cmd);
        CHECK(pci_read_config16(d,4)==cmd);
    }
    if (tco) arm_timer();
    if (smc_model) model_prepare();
    bool tables=scenario("srvros.vtd-test=loaded");
    uint64_t prior=(tables || scenario("srvros.vtd-test=inactive-queue")) ? predecessor(tables) : 0;
    if (exclusive) exclusive_handoff();
    else if (paired) seed_tables(!scenario("srvros.vtd-test=storage-refused"));
    if (paired) test_source_change();
    if (paired && !exclusive && !take_tables()) {
        CHECK(scenario("srvros.vtd-test=storage-refused") && !root && owner.state==PRIVATE);
        CHECK(!take_tables() && !replace_tables() && inactive_tables(owner.base+PAGE,owner.base+7));
        console_write("vtd-guest: absent release refused, no root change or DMA\n");
        finish(true);
    }
    if (!paired && !cold()) {
        verify_refusal(prior,tables);
        return;
    }
    CHECK(!prior && preparation_valid());
    setup_endpoint(0);
    setup_endpoint(1);
    if (storage) bind_storage();
    install();
    if (tco) check_timer_live();
    if (smc_model) model_check(4);
    if (storage) start_storage();
    bool local_cutoff=cutoff || lost_barriers;
#ifdef SRVROS_VTD_WATCH
    prepare_watch();
    local_cutoff=false;
#endif
    if (local_cutoff) {
        struct dma_cutoff_ops io={&stop_key,block_dma,config_owned};
        CHECK(dma_cutoff_arm(&dev[0].domain,&stop_key,edu[0],&io));
    }
    CHECK(dma_domain_start(&dev[0].domain));
    CHECK(dma_domain_start(&dev[1].domain));
    for (unsigned i=0;i<2;i++) issue(&dev[i],0,false);
    for (unsigned i=0;i<2;i++) wait_complete(&dev[i],0);
    for (unsigned i=0;i<2;i++) issue(&dev[i],0,true);
    for (unsigned i=0;i<2;i++) wait_complete(&dev[i],polled(&dev[i])?0:1);
#ifdef SRVROS_VTD_WATCH
    test_watch();
#endif
    if (cutoff) test_cutoff();
    if (scenario("srvros.vtd-test=missing-receipt")) {
        struct endpoint *p=dev;
        struct lapic_vector_state irq;
        CHECK(idle(p) && p->served==1 && lapic_vector_snapshot(targets[0].vector,&irq) && !irq.bits);
        CHECK(dma_domain_seal(&p->domain) && !dma_sync_for_cpu(&p->domain,&p->output));
        CHECK(!dma_domain_drain(&p->domain) && stopped(p) && !msi_live(&p->route));
        CHECK(dma_domain_state(&p->domain)==DMA_QUARANTINED &&
              pci_claim_state(&p->claim)==PCI_QUARANTINED && !pci_claim_release(&p->claim));
        CHECK(!dma_domain_drain(&p->domain) && !dma_unmap_buffer(&p->domain,&p->output));
        for (unsigned i=0;i<2;i++)
            CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,PMM_FRAME_DMA_PINNED));
        CHECK(equal(before));
        verify_copy(dev+1,1);
        issue(dev+1,8,false);
        wait_complete(dev+1,1);
        issue(dev+1,8,true);
        wait_complete(dev+1,2);
        verify_copy(dev+1,2);
        CHECK(equal(before) && stopped(p));
        console_write("vtd-guest: idle source missing receipt, fenced and pinned, peer DMA and MSI live\n");
        finish(true);
    }
    for (unsigned i=0;i<2;i++) verify_copy(&dev[i],1);
    CHECK(equal(before));
    console_write("vtd-guest: distinct DMA payloads at identical IOVAs and two MSI handlers verified\n");
}

static bool dropped,hidden;
static uint64_t lease(void *ctx) {
    struct endpoint *p=ctx;
    if ((storage && !storage_live()) || !stopped(p) || !dev[1].master || !grant_ok(&dev[1],targets[1].source) ||
        !msi_live(&dev[1].route) || !pmm_frames_have_tag(root,PAGES,PMM_FRAME_DMA_PINNED))
        return 0;
    return timer_monotonic_us();
}
static bool read32(void *ctx,uint32_t reg,uint32_t *value) {
    if (ctx!=dev || reg>0xbc || (reg&3)) return false;
    *value=rd(reg);
    return true;
}
static bool verify(void *ctx,const struct vtd_job *job,const struct vtd_batch *batch,bool done) {
    if (ctx!=dev || job->root!=root || job->queue!=root+2*PAGE || job->completion!=root+3*PAGE+64 ||
        job->interrupts!=root+PAGE || job->tail!=64 || job->token!=TOKEN) return false;
    for (unsigned i=0;i<8;i++) if (batch->words[i]!=after[2*PAGE/8+8+i]) return false;
    return after[3*PAGE/8+8]==(done?TOKEN:0) && equal(after);
}
static bool publish(void *ctx,uint32_t tail) {
    if (ctx!=dev || tail!=128 || rd(0x88)!=64 || !equal(after)) return false;
    if (scenario("srvros.vtd-test=storage-halt-tail")) {
        CHECK(dev[1].bar[0x98/4]&1);
        stall(0x88,tail,"vtd-guest: submitting tail, peer busy, two storage flushes complete\n");
    }
    wr(0x88,tail);
    after[3*PAGE/8+8]=TOKEN;
    return !dropped;
}
static bool sample(void *ctx,uint64_t address,uint32_t *value) {
    if (ctx!=dev || address!=root+3*PAGE+64) return false;
    __asm__ volatile("mfence":::"memory");
    *value=actual[3*PAGE/8+8];
    return true;
}
static void retire_first(void) {
    struct endpoint *p=dev;
    if (exclusive) {
        if (tco) check_timer_live();
        if (smc_model) model_check(3);
        issue(p,8,false);
        wait_complete(p,1);
        issue(p,8,true);
        if (lost_barriers) {
            CHECK(p->in_flight && (p->bar[0x98/4]&1));
            owner_lost=true;
            CHECK(!dma_cutoff_trip(&stop_key) && stop_key.attempted &&
                  !stop_key.blocked && !stop_key.fenced && blocks==1 && permits==1 &&
                  dma_domain_state(&p->domain)==DMA_QUARANTINED &&
                  pci_claim_state(&p->claim)==PCI_QUARANTINED && !dma_cutoff_trip(&stop_key));
            console_write("vtd-guest: both DMA barriers unavailable, claim and ticket retained\n");
            for (;;) __asm__ volatile("cli; pause":::"memory");
        }
    }
    unsigned completions=exclusive ? 2 : 1;
    CHECK(dma_domain_seal(&p->domain) && dma_domain_state(&p->domain)==DMA_SEALED);
    CHECK(!dma_submit(&p->domain,&p->input,0,8,DMA_TO_DEVICE,ring_doorbell,p));
    CHECK(dma_domain_drain(&p->domain) && stopped(p));
    console_write("vtd-guest: DMA admission sealed, late request refused, no pending tickets\n");
    verify_copy(p,completions);
    if (exclusive)
        console_write("vtd-guest: accepted write retired, pending MSI served, final payload verified\n");
    CHECK(dma_sync_for_cpu(&p->domain,&p->input));
    CHECK(!dma_unmap_buffer(&p->domain,&p->output) && dma_domain_state(&p->domain)==DMA_DRAINED);
    CHECK(equal(before));
    /* Queue a second transfer on the peer. Start the write leg before
     * touching the retiring context and leave the interrupt enabled. */
    issue(dev+1,8,false);
    wait_complete(dev+1,1);
    issue(dev+1,8,true);
    CHECK(lease(p));
    unsigned clears=0;
    for (unsigned i=0;i<WORDS;i++) {
        if (before[i]==after[i]) continue;
        CHECK(!after[i] && actual[i]==before[i] && lease(p));
        if (!hidden || clears) actual[i]=0;
        clears++;
    }
    __asm__ volatile("mfence":::"memory");
    CHECK(clears==9 && !!(dev[1].bar[0x98/4]&1));
    /* The retiring requester is stopped. Keep the peer transfer in
     * flight and service both disks between clear and invalidation.
     * Do not issue I/O if any other part of the image changed. */
    if (storage) {
        CHECK(lease(p) && equal(after));
        check_storage(1);
        CHECK(lease(p) && equal(after) && (dev[1].bar[0x98/4]&1));
    }
    const struct vtd_job job={targets[0],root,root+PAGE,root+2*PAGE,root+3*PAGE+64,
                              deadline,TOKEN,64};
    const struct vtd_queue_io io={p,lease,read32,verify,publish,sample};
    bool ok=vtd_queue_submit(&p->ticket,&job,&io);
    CHECK(!vtd_queue_submit(&p->ticket,&job,&io));
    CHECK(p->ticket.attempts==!hidden && ok==(!dropped && !hidden));
    if (!ok) {
        CHECK(p->ticket.state==VTD_RETAINED && !msi_retire(&p->route));
        CHECK(dma_domain_state(&p->domain)==DMA_QUARANTINED);
        CHECK(!dma_unmap_buffer(&p->domain,&p->input) && !pci_claim_release(&p->claim));
        if (dropped) CHECK(rd(0x80)==128 && rd(0x88)==128 && equal(after));
        if (hidden) CHECK(rd(0x80)==64 && rd(0x88)==64 && !equal(after));
        for (unsigned i=0;i<2;i++)
            CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,PMM_FRAME_DMA_PINNED));
        console_write("vtd-guest: uncertain invalidation, claim quarantined and both frames retained\n");
    } else {
        CHECK(msi_retire(&p->route) && p->ticket.state==VTD_CONFIRMED);
        retired=true;
        CHECK(dma_unmap_buffer(&p->domain,&p->input) && dma_unmap_buffer(&p->domain,&p->output));
        CHECK(dma_domain_close(&p->domain));
        if (exclusive) CHECK(pci_claim_quarantine(&p->claim) && !pci_claim_release(&p->claim));
        else CHECK(pci_claim_release(&p->claim));
        for (unsigned i=0;i<2;i++) CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,PMM_FRAME_FREE));
        console_write("vtd-guest: selective invalidation confirmed, handler retired and both frames released\n");
    }
    CHECK(dev[1].bar[0x98/4]&1);
    wait_complete(dev+1,2);
    verify_copy(dev+1,2);
    CHECK(p->served==completions && stopped(p) && stable());
    struct lapic_vector_state irq;
    CHECK(lapic_vector_snapshot(targets[0].vector,&irq) && !irq.bits);
    CHECK(lapic_vector_snapshot(targets[1].vector,&irq) && !irq.bits);
    for (unsigned i=2;i<4;i++)
        CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,PMM_FRAME_DMA_PINNED));
    console_write("vtd-guest: peer DMA spanned retirement, second MSI handled and both vectors idle\n");
}

static void check_exclusion(void) {
    CHECK(stable() && storage_live() && equal(after) && stopped(dev));
    CHECK(pci_claim_state(&dev[0].claim)==PCI_QUARANTINED && !msi_live(&dev[0].route));
    competing_client();
    CHECK(!pci_claim_release(&dev[0].claim) && !msi_switch(&dev[0].route,edu[0],true));
    CHECK(stopped(dev) && msi_live(&dev[1].route) && dev[1].served==2 && equal(after));
    console_write("vtd-guest: retired source still fenced, peer MSI and storage preserved\n");
}
