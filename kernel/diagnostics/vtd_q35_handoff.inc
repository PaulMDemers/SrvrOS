/* Single-CPU Q35 only. The fixture created both predecessor pages after
 * all masters were stopped. It never ran TE, IRE or QI, published a
 * descriptor or enabled an interrupt. The exclusive cases seed
 * completed legacy commands while all sources are off. Only this producer can relinquish
 * these particular pages. A register match alone is never a release. */
static struct predecessor_owner {
    enum { ABSENT, PRIVATE, RELEASED, TAKEN, PUBLISHED, LOST } state;
    uint64_t base;
    const volatile uint64_t *cpu;
    const volatile uint32_t *unit;
} owner;

static bool sources_off(void) {
    if (timer_monotonic_us()>=deadline) return false;
    for (unsigned i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        bool used=d==edu[0] || d==edu[1] || (storage && (d==controller[0] || d==controller[1]));
        if (pci_read_config16(d,4)!=(used?0x402:0x403)) return false;
    }
    for (unsigned i=0;i<2;i++)
        if (pci_read_config32(edu[i],0x40)!=0x800005) return false;
    return true;
}

static bool old_pages(void) {
    if (owner.unit!=unit || !owner.base ||
        !pmm_frames_have_tag(owner.base,2,PMM_FRAME_DMA_PINNED) ||
        owner.cpu!=pmm_phys_to_virt(owner.base)) return false;
    /* Compare the fixture's own allocation. Never follow a register. */
    for (unsigned i=0;i<2*PAGE/8;i++) if (owner.cpu[i]) return false;
    return true;
}

static bool inactive_tables(uint64_t rt,uint64_t ir) {
    bool ok=sources_off() && old_pages() && rd(0x1c)==0x41000000 &&
        !rd(0x34) && !rd(0x24) && rd(0x20)==rt && !rd(0x24) &&
        !rd(0x80) && !rd(0x84) && !rd(0x88) && !rd(0x8c) &&
        !rd(0x90) && !rd(0x94) && !rd(0xbc) && rd(0xb8)==ir && !rd(0xbc) &&
        !rd(0x34) && rd(0x1c)==0x41000000 && sources_off();
    /* A later matching read cannot repair an observed breach of the
     * release. A failure during replacement already has state LOST. */
    if (!ok && (owner.state==RELEASED || owner.state==TAKEN)) owner.state=LOST;
    return ok;
}

static void seed_tables(bool release) {
    CHECK(owner.state==ABSENT && cold() && sources_off());
    uint64_t base=pmm_alloc_frames_tagged(2,PMM_FRAME_DMA_PINNED);
    CHECK(base && base+2*PAGE<0x20000000);
    volatile uint64_t *cpu=pmm_phys_to_virt(base);
    CHECK(cpu);
    for (unsigned i=0;i<2*PAGE/8;i++) cpu[i]=0;
    owner=(struct predecessor_owner){PRIVATE,base,cpu,unit};
    wr(0x20,base+PAGE);
    wr(0x18,0x40000000);
    CHECK(rd(0x1c)==0x40000000 && rd(0x20)==base+PAGE);
    wr(0xb8,base+7);
    wr(0x18,0x01000000);
    CHECK(inactive_tables(base+PAGE,base+7));
    if (release) owner.state=RELEASED;
    console_write("vtd-guest: adjacent root and IRTA, status 41000000, queue and faults zero\n");
}

static bool take_tables(void) {
    if (owner.state!=RELEASED) return false;
    owner.state=LOST;
    for (unsigned i=0;i<2;i++)
        if (!inactive_tables(owner.base+PAGE,owner.base+7)) return false;
    owner.state=TAKEN;
    return true;
}

static bool preparation_valid(void) {
    if (owner.state==ABSENT) return cold();
    return owner.state==TAKEN && inactive_tables(owner.base+PAGE,owner.base+7);
}

static bool drain_confirmed(void);
static bool replace_tables(void) {
    if ((exclusive && !drain_confirmed()) || owner.state!=TAKEN || !root || !equal(before) ||
        !pmm_frames_have_tag(root,PAGES,PMM_FRAME_DMA_PINNED) ||
        (root<owner.base+2*PAGE && owner.base<root+PAGES*PAGE)) return false;
    /* Consume the transfer before the first possible store. A lost
     * acknowledgement must leave both images pinned with no retry. */
    owner.state=LOST;
    if (!inactive_tables(owner.base+PAGE,owner.base+7)) return false;
    wr(0x20,root);
    if (!inactive_tables(root,owner.base+7)) return false;
    wr(0x18,0x40000000);
    if (scenario("srvros.vtd-test=storage-interrupted")) return false;
    if (!inactive_tables(root,owner.base+7) || !equal(before)) return false;
    wr(0xb8,root+PAGE+7);
    if (!inactive_tables(root,root+PAGE+7)) return false;
    wr(0x18,0x01000000);
    if (!inactive_tables(root,root+PAGE+7) || !equal(before)) return false;
    owner.state=PUBLISHED;
    console_write("vtd-guest: released predecessor replaced once, old pages pinned\n");
    return true;
}

/* An idle EDU is the only changed source. The simulated predecessor
 * restores its own word. The consumer must still refuse both handoffs.
 * No DMA request, interrupt or storage command is issued in this path. */
static void test_source_change(void) {
    bool master=scenario("srvros.vtd-test=storage-master");
    bool legacy=scenario("srvros.vtd-test=storage-intx");
    bool msi=scenario("srvros.vtd-test=storage-msi");
    if (!master && !legacy && !msi) return;
    CHECK(owner.state==RELEASED && !root && sources_off());
    const struct pci_device *d=edu[1];
    uint8_t offset=msi ? 0x42 : 4;
    uint16_t before_word=msi ? 0x80 : 0x402;
    uint16_t changed=before_word ^ (master ? 4 : legacy ? 0x400 : 1);
    CHECK(pci_read_config16(d,offset)==before_word);
    pci_write_config16(d,offset,changed);
    CHECK(pci_read_config16(d,offset)==changed && !sources_off());
    CHECK(!inactive_tables(owner.base+PAGE,owner.base+7) && owner.state==LOST);
    pci_write_config16(d,offset,before_word);
    CHECK(pci_read_config16(d,offset)==before_word && inactive_tables(owner.base+PAGE,owner.base+7));
    CHECK(!take_tables() && !preparation_valid() && !replace_tables() && owner.state==LOST &&
          !root && !active && old_pages());
    console_write(master ? "vtd-guest: master change invalidated release after restoration\n" :
                  legacy ? "vtd-guest: INTx change invalidated release after restoration\n" :
                           "vtd-guest: MSI change invalidated release after restoration\n");
    finish(true);
}
