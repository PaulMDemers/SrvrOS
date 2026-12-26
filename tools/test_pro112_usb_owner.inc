/* Mock only the 64 KiB controller aperture. The driver performs its
 * normal handoff, halt, reset, ring programming and startup. */
enum { LEGACY_CAP=0x800, OP=0x20, INTR=0x1020 };
static uint32_t regs[XHCI_MMIO_MAP_SIZE/4];
static unsigned reads,writes,fail_read,flip_read;

static uint32_t xhci_test_read32(uint64_t at) {
    assert(!(at&3) && at<sizeof regs);
#ifdef SRVROS_PRO112_TIMER_LINK
    if (at==INTR-XHCI_INTR0) regs[at/4]+=80;
#endif
    if (++reads==fail_read) return UINT32_MAX;
    return regs[at/4] ^ (reads==flip_read);
}

#ifdef SRVROS_PRO112_USBSTOP
static void stop_store(uint64_t at,uint32_t value);
static bool inject(const char *name);
#endif
static void xhci_test_write32(uint64_t at,uint32_t value) {
#ifdef SRVROS_PRO112_USBSTOP
    if (terminal.attempted) { stop_store(at,value); return; }
#endif
    assert(!(at&3) && at<sizeof regs);
    if (at==4*PRO112_LOGGER) {
#ifdef SRVROS_PRO112_TIMER_LINK
        assert(value==4 || value==3);
#else
        assert(value==2 || value==3);
#endif
        bell_writes++;
        return;
    }
    writes++;
    if (at==LEGACY_CAP) value&=~XHCI_LEGACY_BIOS_OWNED;
    if (at==LEGACY_CAP+4) value&=~XHCI_LEGACY_EVENTS;
    if (at==OP+XHCI_OP_USBCMD) {
        value&=~XHCI_USBCMD_HCRST;
        regs[(OP+XHCI_OP_USBSTS)/4]=(value&XHCI_USBCMD_RUN) ? 0 : XHCI_USBSTS_HCH;
    }
    if (at==OP+XHCI_OP_USBSTS) return;
    if (at==INTR+XHCI_INTR_ERDP) value&=~8u;
    regs[at/4]=value;
}

static void owner_fixture_boot(void) {
    xhci.operational=xhci.controller_owned=false;
    xhci.mmio_phys=0xa0a00000;
    xhci.mmio_virt=(uintptr_t)regs;
    xhci.hci_version=0x100;
    xhci.port_count=21;
    xhci.max_slots=32;
    xhci.op_base=xhci.cap_length=OP;
    xhci.rt_base=xhci.rts_off=INTR-XHCI_INTR0;
    xhci.hcc_params1=(LEGACY_CAP/4)<<16;
    regs[LEGACY_CAP/4]=XHCI_EXT_CAP_LEGACY|XHCI_LEGACY_BIOS_OWNED;
    regs[LEGACY_CAP/4+1]=0xe011;
    regs[OP/4]=XHCI_USBCMD_RUN|XHCI_USBCMD_INTE;
    clock_us=500000;
    assert(claim_firmware_ownership() && usb_owner.offset==LEGACY_CAP);
    xhci.controller_owned=true;
    if (!strcmp(scenario,"early")) regs[LEGACY_CAP/4+1]|=1;
    assert(reset_controller());
    if (!strcmp(scenario,"early")) assert(usb_owner.fault==4 && !usb_owner.next);
    else assert(usb_owner.next==2 && !usb_owner.fault);
    assert(writes==4);
    if (!strcmp(scenario,"normal")) {
        /* Replay both halted checks on the mock only. The same register
         * values are valid at each end of the reset. */
        __typeof__(usb_owner) saved=usb_owner;
        for (unsigned stage=0;stage<2;stage++) {
            for (unsigned i=1;i<=8;i++) {
                usb_owner=saved;
                usb_owner.next=stage;
                reads=0;
                fail_read=i;
                assert(!owner_check(stage) && reads==i && usb_owner.fault);
                assert(!owner_check(stage) && reads==i && writes==4);
            }
        }
        usb_owner=saved;
        fail_read=0;
    }
    clock_us=2000000;
}

static void owner_fixture_start(void) {
    program_rings();
    assert(start_controller());
#ifdef SRVROS_PRO112_USBSTOP
    regs[OP/4+1]=24;
#endif
    xhci.operational=true;
}

static void owner_fixture_faults(void) {
    if (!strcmp(scenario,"early")) return;
    __typeof__(usb_owner) saved=usb_owner;
    unsigned stores=writes;
    assert(owner_check(2));
    usb_owner=saved;
    /* Every DWORD, including both high halves and second-pass reads. */
    for (unsigned i=1;i<=30;i++) {
        reads=0;
        fail_read=i;
        assert(!owner_check(2) && usb_owner.fault && reads==i);
        assert(!owner_check(2) && reads==i && writes==stores);
        usb_owner=saved;
    }
    fail_read=0;
    /* Both IP values are individually permissible. Drift between the
     * two halves of a pair must still fail. */
    reads=0;
    flip_read=20;
    assert(!owner_check(2) && usb_owner.fault==13 && writes==stores);
    flip_read=0;
    usb_owner=saved;
    static const struct {unsigned at,mask;} change[]={
        {LEGACY_CAP,1u<<16},{LEGACY_CAP,1u<<24},{LEGACY_CAP,1},
        {LEGACY_CAP+4,1},{LEGACY_CAP+4,16},{LEGACY_CAP+4,1u<<13},
        {OP,1},{OP,2},{OP,4},{OP+4,1},{OP+4,1u<<11},{OP+4,4},{OP+4,1u<<12},
        {INTR,2},{INTR+XHCI_INTR_ERSTSZ,2},{OP+XHCI_OP_DCBAAP,4096},
        {INTR+XHCI_INTR_ERSTBA,4096},{INTR+XHCI_INTR_ERDP,16}
    };
    for (unsigned i=0;i<sizeof change/sizeof *change;i++) {
        regs[change[i].at/4]^=change[i].mask;
        assert(!owner_check(2) && usb_owner.fault);
        regs[change[i].at/4]^=change[i].mask;
        usb_owner=saved;
    }
    reads=0;
    xhci.rt_base+=32;
    assert(!owner_check(2) && !reads);
    xhci.rt_base-=32;
    usb_owner=saved;
    assert(!owner_check(3) && !reads && writes==stores);
    usb_owner=saved;
}
