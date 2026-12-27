/* The supervisor owns the remapper separately from the EDU client. Q35
 * models each lost authority by refusing access to that control path. */
static struct dma_cutoff stop_key;
static struct vtd_ticket denial;
static unsigned blocks,permits;

static uint64_t independent(void *ctx) {
    if (ctx!=&stop_key || !owner_lost || !active || !stable() ||
        !pmm_frames_have_tag(root,PAGES,PMM_FRAME_DMA_PINNED) ||
        pci_claim_state(&dev[0].claim)!=PCI_QUARANTINED ||
        !msi_live(&dev[1].route)) return 0;
    return timer_monotonic_us();
}
static bool inspect(void *ctx,uint32_t reg,uint32_t *value) {
    if (ctx!=&stop_key || reg>0xbc || (reg&3)) return false;
    *value=rd(reg);
    return true;
}
static bool image_ok(void *ctx,const struct vtd_job *j,const struct vtd_batch *b,bool done) {
    if (ctx!=&stop_key || j->target.source!=0x30 || j->target.domain!=1 ||
        j->root!=root || j->tail!=64 || j->token!=TOKEN) return false;
    for (unsigned i=0;i<8;i++) if (b->words[i]!=before[2*PAGE/8+8+i]) return false;
    return after[3*PAGE/8+8]==(done?TOKEN:0) &&
        equal((denial.state==VTD_UNUSED || denial.state==VTD_CHECKING) ? before : after);
}
static bool visible(void *ctx,uint64_t address) {
    __asm__ volatile("mfence":::"memory");
    return ctx==&stop_key && address==root+4*PAGE+0x30*16 && equal(after);
}
static bool submit_stop(void *ctx,uint32_t tail) {
    if (ctx!=&stop_key || tail!=112 || rd(0x88)!=64 || !equal(after)) return false;
    wr(0x88,tail);
    after[3*PAGE/8+8]=TOKEN;
    return true;
}
static bool reply(void *ctx,uint64_t address,uint32_t *value) {
    if (ctx!=&stop_key || address!=root+3*PAGE+64) return false;
    __asm__ volatile("mfence":::"memory");
    *value=actual[3*PAGE/8+8];
    return true;
}
static bool block_dma(void *ctx,uint16_t id) {
    CHECK(ctx==&stop_key && id==0x30 && !blocks++ && !dma_cutoff_trip(&stop_key));
    if (pci_only || lost_barriers) return false;
    struct vtd_job job=stop_job();
    struct vtd_queue_io io={ctx,independent,inspect,image_ok,submit_stop,reply};
    struct vtd_block block={actual,PAGES,visible};
    bool ok=vtd_queue_block(&denial,&job,&io,&block);
    CHECK(!vtd_queue_block(&denial,&job,&io,&block));
    return ok;
}
static bool config_owned(void *ctx,uint16_t id) {
    CHECK(ctx==&stop_key && id==0x30 && owner_lost && blocks==1);
    ++permits;
    return pci_only && stable() && equal(before) && timer_monotonic_us()<deadline;
}

static void test_cutoff(void) {
    struct endpoint *p=dev;
    /* Previously successful read and write populated the translation
     * cache. Repeat on the same pages with a different payload. */
    verify_copy(p,1);
    verify_copy(dev+1,1);
    if (!read_cutoff) {
        issue(p,8,false);
        wait_complete(p,0);
    }
    CHECK(vtd_fault_sample(rd,VTD_Q35_CAP,NULL));
    issue(p,8,!read_cutoff);
    CHECK((p->bar[0x98/4]&1) && p->in_flight);
    owner_lost=true;
    CHECK(dma_cutoff_trip(&stop_key) && stop_key.attempted &&
          stop_key.blocked==!pci_only && stop_key.fenced==pci_only);
    CHECK(blocks==1 && permits==(pci_only?2u:1u) && !dma_cutoff_trip(&stop_key));
    CHECK(dma_domain_state(&p->domain)==DMA_QUARANTINED && !dma_domain_drain(&p->domain) &&
          !dma_complete(&p->domain,p->in_flight) && !dma_unmap_buffer(&p->domain,&p->output) &&
          !pci_claim_release(&p->claim));
    /* Test oracle only. No production recovery depends on this device
     * answering. Ensure the request had not fired before the cutoff. */
    CHECK(p->bar[0x98/4]&1);
    CHECK(pci_read_config16(edu[0],4)==(pci_only?0x402:0x406));
    for (unsigned i=0;i<5000000 && (p->bar[0x98/4]&1);i++) __asm__ volatile("pause");
    CHECK(!(p->bar[0x98/4]&1));
    if (pci_only) {
        CHECK(!rd(0x34) && rd(0x88)==64 && equal(before));
        console_write("vtd-guest: independent PCI cutoff blocked active write, queue untouched\n");
    } else {
        CHECK(denial.state==VTD_CONFIRMED && denial.attempts==1 && rd(0x88)==112);
        CHECK(expected_fault() && equal(after));
        observed_fault=true;
        struct vtd_fault_page fault;
        CHECK(vtd_fault_sample(rd,VTD_Q35_CAP,&fault));
        console_printf("vtd-guest: primary fault source=%x read=%u page=%x reason=%u\n",
                       (uint64_t)fault.source,(uint64_t)fault.read,fault.page,(uint64_t)fault.reason);
        console_write(read_cutoff ? "vtd-guest: independent VT-d cutoff faulted active read, master still on\n" :
                                    "vtd-guest: independent VT-d cutoff faulted active write, master still on\n");
    }
    issue(dev+1,8,false);
    wait_complete(dev+1,1);
    issue(dev+1,8,true);
    wait_complete(dev+1,2);
    verify_copy(dev+1,2);
    for (unsigned i=0;i<2;i++)
        CHECK(pmm_frame_has_tag(ranges[i].mapping.physical,PMM_FRAME_DMA_PINNED));
    const volatile uint64_t *dst=pmm_phys_to_virt(ranges[1].mapping.physical);
    CHECK(dst[0]==0x636f707900ull);
    for (unsigned i=1;i<PAGE/8;i++) CHECK(!dst[i]);
    CHECK(stable() && equal(pci_only?before:after));
    console_write("vtd-guest: protected payload unchanged, both pages pinned, peer DMA and MSI verified\n");
    finish(true);
}
