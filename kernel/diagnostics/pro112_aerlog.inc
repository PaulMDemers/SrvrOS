/* No BAR access, status acknowledgements or retries. Match the read order
 * exercised in tools/pro112_aer_header.py. Keep fence outcome independent. */
extern bool pro112_efi_matches(uint32_t rp);

static bool log_guard(void) {
    const struct { uint8_t offset; uint32_t value; } upstream[] = {
        {0,0x8c148086},{8,0x060400d5},{0x18,0x20200},{0x40,0x01428010},
        {0x50,0x70110043},{0x48,port_device}
    }, endpoint[] = {
        {0,0x43a014e4},{4,0x08100402},{8,0x02800003},{0x2c,0x0134106b},
        {0xac,0x20010},{0xb4,0x123c10},{0xbc,0x10110143}
    };
    static const uint32_t expected[]={0x13c10001,0x8000,0,0x62030,0x2000,0x2000,0xaf};
    for (unsigned i=0;i<sizeof upstream/sizeof upstream[0];i++)
        if (pci_read_config32(port,upstream[i].offset)!=upstream[i].value) return false;
    for (unsigned i=0;i<sizeof endpoint/sizeof endpoint[0];i++)
        if (pci_read_config32(card,endpoint[i].offset)!=endpoint[i].value) return false;
    for (unsigned i=0;i<sizeof expected/sizeof expected[0];i++) {
        uint32_t v;
        if (!pci_read_extended_config32(card,0x100+4*i,&v) || v!=expected[i]) return false;
    }
    return true;
}

static void capture_header(void) {
    uint32_t words[2][4];
    unsigned reads=0, guards=0;
    if (!passed || writes!=1 || !pro112_efi_matches(port_device) ||
        !early_matches(port_device)) goto refuse;
    for (unsigned i=0;i<2;i++) {
        if (!log_guard()) goto refuse;
        guards++;
        for (unsigned j=0;j<4;j++) {
            if (!pci_read_extended_config32(card,0x11c+4*j,&words[i][j]) ||
                words[i][j]==UINT32_MAX) goto refuse;
            reads++;
        }
    }
    if (!log_guard()) goto refuse;
    guards++;
    for (unsigned j=0;j<4;j++)
        if (words[0][j]!=words[1][j]) goto refuse;
    for (unsigned i=0;i<2;i++)
        console_printf("pro112-tlp: copy=%u dw0=%x dw1=%x dw2=%x dw3=%x\n",
            (uint64_t)i,(uint64_t)words[i][0],(uint64_t)words[i][1],
            (uint64_t)words[i][2],(uint64_t)words[i][3]);
    console_printf("pro112-tlp: stable=1 guards=3 reads=8 writes=0 attach=0\n");
    return;
refuse:
    console_printf("pro112-tlp: stable=0 guards=%u reads=%u writes=0 attach=0\n",
        (uint64_t)guards,(uint64_t)reads);
}
