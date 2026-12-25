/* Disposable Q35 only. The ICH9 timer runs on the machine clock even
 * with the only CPU halted. No GCS, SMI, status or timer policy writes.
 * The two four-tick intervals cover the entire exercise without petting. */
enum { PM=0x600, TCO=PM+0x60 };
static const volatile uint32_t *gcs;

static void check_timer_profile(void) {
    const struct pci_device *l=pci_device_at(6);
    CHECK(l && !l->bus && l->device==31 && !l->function &&
          pci_read_config32(l,0)==0x29188086 && pci_read_config16(l,4)==0x403 &&
          pci_read_config32(l,0x40)==(PM|1) && pci_read_config32(l,0x44)==0x80 &&
          pci_read_config32(l,0xf0)==0xfed1c001);
    CHECK(!inl(PM+0x30) && !inw(TCO+8) && !inw(TCO+4) && !inw(TCO+6) && inw(TCO+0x12)==4);
}

static void arm_timer(void) {
    const uint64_t page=0xffffc00522001000ull;
    uint64_t frame;
    CHECK(!gcs && sources_off() && cold() && !vmm_virt_to_phys(page,&frame) &&
          vmm_map_page(page,0xfed1f000,VMM_PAGE_PRESENT|VMM_PAGE_CACHE_DISABLE|
                       VMM_PAGE_WRITE_THROUGH|VMM_PAGE_NO_EXECUTE));
    gcs=(const volatile uint32_t *)(page+0x410);
    check_timer_profile();
    uint32_t policy=*gcs;
    CHECK(!inw(TCO) && *gcs==policy);
    if (policy) {
        CHECK(policy==0x20 && scenario("srvros.vtd-test=storage-tco-inhibited"));
        console_write("vtd-guest: TCO reboot inhibited, no arm or DMA grant\n");
        finish(true);
    }
    CHECK(!scenario("srvros.vtd-test=storage-tco-inhibited"));
    outw(TCO,4);
    CHECK(inw(TCO)==3 && !*gcs);
    check_timer_profile();
    console_write("vtd-guest: ICH9 TCO armed before handoff, no refresh\n");
}

static void check_timer_live(void) {
    check_timer_profile();
    unsigned count=inw(TCO);
    /* One whole tick before the first expiration still leaves the
     * entire second interval. No SMI is enabled at the first. */
    CHECK(!*gcs && count>=1 && count<=3);
}
