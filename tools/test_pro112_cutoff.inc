/* A supervisor outside STA, with its own table image and PCI lease.
 * Only the registers, cache publication and completion are synthetic. */
static struct pro112_supervisor supervisor;
static uint64_t expected[PAGES*512],clock_tick;
static unsigned head,tail,publications,bells,leases;
enum { CONTEXT=4*512, WAIT=3*512+8, TOKEN=0x71776966 };

static bool permission(void *ctx,uint16_t id) {
    assert(ctx==&leases && id==0x200);
    if (!supervisor.key.attempted) {
        assert(read_card(4)==0x08100402 && !bells && !publications);
        return !CASE("no-pci-start");
    }
    assert(pci_claim_state(&claim)==PCI_QUARANTINED);
    ++leases;
    if (CASE("stale-claim")) ++claim.generation;
    return !CASE("live-watch-nopci") && !CASE("both-lost") && !CASE("vtd-only") && !CASE("no-reply") &&
           !CASE("lost-confirm") && !(CASE("lost-lease") && leases==2);
}
static uint64_t independent(void *ctx) {
    assert(ctx==&supervisor);
    if (supervisor.watch) return ++clock_tick;
    if (!supervisor.key.attempted) {
        assert(read_card(4)==0x08100402 && !bells && !publications);
        return CASE("no-unit-start") ? 0 : ++clock_tick;
    }
    assert(pci_claim_state(&claim)==PCI_QUARANTINED);
    assert(!dma_cutoff_trip(&supervisor.key));
    return !starts || unmaps || CASE("both-lost") || CASE("pci-only") ? 0 : ++clock_tick;
}
static bool read_unit(void *ctx,uint32_t reg,uint32_t *value) {
    assert(ctx==&supervisor);
    switch(reg) {
    case 0x1c: *value=0xc7000000;break;
    case 0x20: *value=TABLE;break;
    case 0xb8: *value=TABLE+4096+7;break;
    case 0x90: *value=TABLE+8192;break;
    case 0x80: *value=head;break;
    case 0x88: *value=tail;break;
    default: *value=0;break;
    }
    return true;
}
static bool verify_image(void *ctx,const struct vtd_job *job,const struct vtd_batch *batch,bool done) {
    assert(ctx==&supervisor && job->target.source==0x200 && job->target.domain==1);
    return !memcmp(batch->words,expected+2*512+8,64) && !memcmp(arena,expected,sizeof arena) &&
        expected[WAIT]==(done?TOKEN:0);
}
static bool publish_context(void *ctx,uint64_t addr) {
    assert(ctx==&supervisor && addr==TABLE+4*4096 && !publications++);
    expected[CONTEXT]&=~1ull;
    assert(!memcmp(arena,expected,sizeof arena));
    return !CASE("lost-publish");
}
static bool submit_tail(void *ctx,uint32_t offset) {
    assert(ctx==&supervisor && publications==1 && !bells++ && offset==112);
    tail=head=offset;
    if (!CASE("no-reply")) arena[WAIT]=expected[WAIT]=TOKEN;
    return !CASE("lost-confirm");
}
static bool sample_status(void *ctx,uint64_t address,uint32_t *value) {
    assert(ctx==&supervisor && address==TABLE+WAIT*8);
    *value=arena[WAIT];
    return true;
}

static void setup_supervisor(void) {
    supervisor=(struct pro112_supervisor){
        .job={target,TABLE,TABLE+4096,TABLE+8192,TABLE+WAIT*8,1000000,TOKEN,64},
        .io={&supervisor,independent,read_unit,verify_image,submit_tail,sample_status},
        .block={arena,PAGES,publish_context},.config_owned=permission,.config_ctx=&leases};
}
static void prepare_queue(void) {
    struct vtd_batch b;
    assert(vtd_block_batch(&b,&supervisor.job));
    assert(b.words[0]==0x20000010031 && !b.words[1] && b.words[2]==0x100e2 && !b.words[3] &&
           b.words[4]==((uint64_t)TOKEN<<32|0x65) && b.words[5]==TABLE+WAIT*8 &&
           !b.words[6] && !b.words[7]);
    memcpy(arena+2*512+8,b.words,64);
    memcpy(expected,arena,sizeof arena);
    head=tail=64;
    if (CASE("busy-start")) head=48;
    if (CASE("token-start")) arena[WAIT]=expected[WAIT]=TOKEN;
    if (CASE("queue-drift-start")) arena[2*512+8]^=1;
    if (CASE("domain-start")) arena[CONTEXT+1]=expected[CONTEXT+1]=0x202;
}

static bool terminal_case(void) {
    return CASE("stale-claim") || CASE("supervisor") || CASE("pci-only") || CASE("vtd-only") || CASE("both-lost") ||
        CASE("no-reply") || CASE("lost-confirm") || CASE("lost-publish") || CASE("stale-line") ||
        CASE("changed-bridge") || CASE("changed-board") ||
        CASE("changed-card") || CASE("changed-command") || CASE("lost-lease") ||
        CASE("table-drift") || CASE("wrong-context") || CASE("wrong-domain") || CASE("queue-busy");
}
static void independent_stop(void) {
    struct dma_cutoff *stop=&supervisor.key,copy=*stop;
    assert(!dma_cutoff_trip(&copy) && !stop->attempted && !leases);
    if (CASE("stale-line")) arena[WAIT]=expected[WAIT]=TOKEN;
    if (CASE("table-drift")) arena[CONTEXT+2]^=1;
    if (CASE("wrong-context")) arena[4]=expected[4]=TABLE+4096+1;
    if (CASE("wrong-domain")) arena[CONTEXT+1]=expected[CONTEXT+1]=0x202;
    if (CASE("queue-busy")) head=48;
    if (CASE("changed-card")) *pci_ecam_config32(2,0,0,0)^=0x10000;
    if (CASE("changed-bridge")) *pci_ecam_config32(0,28,2,0x20)^=0x100000;
    if (CASE("changed-board")) *pci_ecam_config32(2,0,0,0x2c)^=1;
    if (CASE("changed-command")) *pci_ecam_config32(2,0,0,4)^=1;
    uint32_t cmd=read_card(4);
    bool mismatch=CASE("changed-card") || CASE("changed-bridge") || CASE("changed-board") || CASE("stale-claim");
    bool blocked=CASE("supervisor") || CASE("vtd-only") || mismatch ||
        CASE("changed-command") || CASE("lost-lease");
    bool written=!CASE("both-lost") && !CASE("vtd-only") && !mismatch &&
        !CASE("changed-command") && !CASE("no-reply") && !CASE("lost-confirm");
    bool fenced=written && !CASE("lost-lease");
    assert(dma_cutoff_trip(stop)==(blocked || fenced));
    if (CASE("stale-claim")) claim.generation=rx.claim_epoch;
    assert(stop->attempted && stop->blocked==blocked && stop->fenced==fenced);
    assert(read_card(4)==(written?(cmd&~4u):cmd) && leases==1u+written);
    assert(bells==(unsigned)(blocked || CASE("no-reply") || CASE("lost-confirm")));
    assert(publications==bells+(unsigned)CASE("lost-publish"));
    assert(supervisor.ticket.attempts==bells && supervisor.ticket.state==(blocked?VTD_CONFIRMED:VTD_RETAINED));
    assert(!dma_cutoff_trip(stop) && pci_claim_state(&claim)==PCI_QUARANTINED);
    assert(dma_domain_state(&rx.domain)==DMA_QUARANTINED && !dma_complete(&rx.domain,rx.data_ticket));
    assert(!dma_domain_drain(&rx.domain) && !dma_unmap_buffer(&rx.domain,&rx.data));
    assert(!pro112_rx_release_input(&rx) && !pci_claim_release(&claim) && !unmaps && !drains);
    assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==129 && regs[0x220/4]==0x036c0851);
    assert(!ioapic_mask_gsi(18,true));
}
