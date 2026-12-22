/* Private STA only. Vary one driver-facing R11 reply stream without
 * modifying the owner's fixture or accepting a different board. */
uint16_t osl_readw(volatile uint16_t *p) {
    uint16_t original=checked_readw(p);
    struct board_trial *t=board_test;
    uintptr_t off=(uintptr_t)p-(uintptr_t)regs;
    if(!t || off<SHADOW || off>=SHADOW+sizeof t->image)return original;
    assert(scripted() && result->step==2 && !result->refusals && !t->pci_reads);
    assert(t->words<WORDS && off==SHADOW+2*t->words && shadow_reads==t->words+1);
    if(!t->words) {
        memcpy(t->image,regs+SHADOW,sizeof t->image);
        assert(r11_image(t->image,WORDS)==R11_VALID);
        t->image[2]=t->product;
        t->image[3]=t->vendor;
        t->image[65]=t->revision;
        uint8_t *bytes=(uint8_t *)t->image;
        unsigned last=sizeof t->image-1;
        bytes[last]=shadow_crc(bytes,last)^0xff;
        assert(shadow_crc(bytes,sizeof t->image)==0x9f);
        bool same=!memcmp(t->image,regs+SHADOW,sizeof t->image);
        assert(r11_image(t->image,WORDS)==(same?R11_VALID:R11_IDENTITY));
    }
    if(t->words!=2 && t->words!=3 && t->words!=65 && t->words!=WORDS-1)
        assert(original==t->image[t->words]);
    return t->image[t->words++];
}

static void board_case(unsigned sprom,unsigned d4,uint32_t pci,uint16_t product,
                       uint16_t vendor,uint16_t revision,uint16_t expected) {
    struct board_trial t={.subsystem=pci,.product=product,.vendor=vendor,.revision=revision};
    assert(!board_test);
    board_test=&t;
    access_pair(sprom,d4,EQUAL_VALUE,false);
    board_test=NULL;
    assert(t.words==WORDS && t.pci_reads==1);
    assert(report.rev.vendor==0x14e4 && report.rev.device==0x43a0 && report.rev.bus==PCI);
    assert(report.rev.chip==0x4360 && report.rev.chiprev==3);
    assert(report.rev.board_vendor==(pci&0xffff) && report.rev.board==expected);
    assert(report.rev.boardrev==revision && report.rev.core==42 && report.rev.phyrev==1);
    assert(retirement.observed && retirement.quarantined && !model_revision(&report.rev));
    assert(!memcmp(cfg,baseline,sizeof cfg));
}

static void board_cases(const char *path) {
    unsigned sprom,d4;
    read_ubuntu_pair(path,&sprom,&d4);
    /* Reference, then isolated changes to PCI product, PCI vendor, R11
     * product, R11 vendor and R11 revision. Zero tests the fallback. */
    board_case(sprom,d4,0x0134106b,0x112,0x106b,0x2420,0x134);
    assert(retirement.source==PRO112_PCI_ID);
    board_case(sprom,d4,0x0132106b,0x112,0x106b,0x2420,0x132);
    board_case(sprom,d4,0x0134106a,0x112,0x106b,0x2420,0x112);
    board_case(sprom,d4,0x0134106b,0x113,0x106b,0x2420,0x113);
    board_case(sprom,d4,0x0134106b,0x112,0x106a,0x2420,0x134);
    board_case(sprom,d4,0x0134106b,0x112,0x106b,0x2421,0x134);
    board_case(sprom,d4,0x0134106b,0,0x106b,0x2420,0x134);
    /* Swap the products. Classification describes the resulting number,
     * not its provenance. Here the PCI input yields the known shadow ID. */
    board_case(sprom,d4,0x0112106b,0x134,0x106b,0x2420,0x112);
    assert(retirement.source==PRO112_SHADOW_ID);

    /* Bracket the five Apple exceptions in the pinned amd64 object.
     * Two PCI products distinguish selection even when one equals the
     * shadow product. The control vendor must always keep the shadow. */
    for(unsigned id=0x110;id<=0x136;id++) {
        bool override=id==0x111 || id==0x112 || id==0x129 || id==0x134 || id==0x135;
        for(unsigned pci=0x132;pci<=0x134;pci+=2) {
            board_case(sprom,d4,(pci<<16)|0x106b,id,0x106b,0x2420,override?pci:id);
            board_case(sprom,d4,(pci<<16)|0x106a,id,0x106b,0x2420,id);
        }
    }
    puts("PASS hosted board selection: 8 controls and 156 sweep cases, five Apple overrides");
    puts("PASS 234 R11 words before PCI +2c, GET_REVINFO 106b:0134 rev 2420 on Pro inputs, no approval");
}
