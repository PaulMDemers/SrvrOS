/* In-memory provider for the Pro owner. No configuration or BAR access
 * outside the hosted fixture. Test each control bracket and both images. */
static const struct pro112_inventory observed={
    .board_match=1,.port_bdf=0xe2,.endpoint_bdf=0x200,.ports=1,.endpoints=1,
    .port_id=0x8c148086,.port_class=0x060400d5,.buses=0x20200,.memory=0xa060a040,
    .port_command=0x100007,.port_cap=0x01428010,.port_device=0x11000e,.port_link=0x70110043,
    .regs_bytes=sizeof regs,.ram_bytes=sizeof ram,.chip_id=ID,.erom=ROM,
    .d11_rev=42,.gen2_rev=1,.gen2_index=3,
    .aer={0x13c10001,0x8000,0,0x62030,0x2000,0x2000,0xaf}
};
static struct pro112_inventory inventory;
static unsigned initial_status;
static bool authorized;
static bool model_authorized(const struct sta_bus *candidate) {
    bool grant=authorized && candidate==&ops;
    authorized=false;
    return grant;
}
static bool pci_profile(void) {
    return !missing && ops.regs==regs && ops.ram==ram && ops.base==0xa0600000 &&
        ops.ram_base==0xa0400000 && !memcmp(regs+0x3000,&inventory.chip_id,4) &&
        !memcmp(regs+0x30fc,&inventory.erom,4) && !ops.master && ops.read==read_cfg && ops.write==write_cfg &&
        pro112_inventory_matches(&inventory,cfg,64,initial_status);
}

static bool profile_control(void *ctx,uint32_t *value) {
    (void)ctx;
    if(!pci_profile() || memcmp(values,measured,sizeof values))return false;
    *value=values[4];
    return true;
}
static bool profile_word(void *ctx,unsigned off,uint16_t *value) {
    (void)ctx;
    if(!pci_profile() || off<SHADOW || off>=SHADOW+2*WORDS || (off&1))return false;
    memcpy(value,regs+off,sizeof *value);
    return true;
}
static bool board_admitted(void) {
    struct r11_scratch scratch;
    struct r11_source source={NULL,profile_control,profile_word};
    struct r11_result r=r11_validate(&source,&scratch);
    for(size_t i=0;i<sizeof scratch;i++)assert(!((volatile uint8_t *)&scratch)[i]);
    return pro112_shadow_matches(&r);
}

#ifndef PRO112_PRIVATE
static void admission_tests(void) {
    unsigned rejected=0;
    for(unsigned status=0x10000e;status<=0x11000e;status+=0x10000) {
        struct pro112_inventory p=observed;
        p.port_device=status;
        assert(pro112_inventory_matches(&p,baseline,64,status));
        assert(!pro112_inventory_matches(&p,baseline,63,status));
        for(size_t i=0;i<sizeof p;i++)for(unsigned bit=0;bit<8;bit++) {
            struct pro112_inventory bad=p;
            ((unsigned char *)&bad)[i]^=1u<<bit;
            assert(!pro112_inventory_matches(&bad,baseline,64,status));
            rejected++;
        }
        for(size_t i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++)
            for(unsigned bit=0;bit<32;bit++) {
                unsigned changed[64];
                memcpy(changed,baseline,sizeof changed);
                changed[pro112_endpoint[i].offset/4]^=UINT32_C(1)<<bit;
                assert(!pro112_inventory_matches(&p,changed,64,status));
                rejected++;
            }
    }
    struct sta_revision r={.vendor=0x14e4,.device=0x43a0,.bus=PCI,.chip=0x4360,
        .chiprev=3,.core=42,.board_vendor=0x106b,.board=0x112,.boardrev=0x2420};
    assert(pro112_classify_revision(&r)==PRO112_SHADOW_ID && !model_revision(&r));
    r.board=0x134;
    assert(pro112_classify_revision(&r)==PRO112_PCI_ID && !model_revision(&r));
    r.board=0x117;
    r.boardrev=0x2205;
    r.phy=11;r.phyrev=1;r.radio=0x42069000;
    assert(pro112_classify_revision(&r)==PRO112_UNKNOWN && !model_revision(&r));
    printf("PASS both Pro RP03 profiles, %u identity bit faults, separate PCI/shadow/STA IDs\n",rejected);
}
#endif
