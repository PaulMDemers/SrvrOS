/* BCM4360 rev 3 D11 rev 42. The boardid fence verifies Gen2 WIN2
 * 0x70 = 0x18101000 on every controls() call. No window programming.
 * BCMA agent registers in the second 4 KiB slice, never D11 core space. */
enum { RESET_BEFORE, RESET_CTL, IO_STATUS,
#ifdef SRVROS_PRO112_D11CLOCK
       IO_CONTROL,
#endif
       RESET_AFTER, D11_FIELDS };
static struct {
    uint32_t sample[2][D11_FIELDS];
    unsigned loads;
    const char *stage;
} d11;

static bool d11_guard(uint64_t link) {
    d11.stage="controls";
    if (!controls()) return false;
    d11.stage="parents";
    if (!parents(link)) return false;
    d11.stage="leaves";
    return exact();
}

static bool sample_d11(uint64_t link) {
    static const unsigned offsets[D11_FIELDS]={
        [RESET_BEFORE]=0x1804, [RESET_CTL]=0x1800, [IO_STATUS]=0x1500,
#ifdef SRVROS_PRO112_D11CLOCK
        [IO_CONTROL]=0x1408,
#endif
        [RESET_AFTER]=0x1804
    };
    d11.stage="profile";
    if (!board_profile() || d11.loads) return false;
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned i=0;i<D11_FIELDS;i++) {
            if (!d11_guard(link)) return false;
            uint32_t v=fixed_read(SLOT_BASE+offsets[i]);
            d11.sample[pass][i]=v;
            d11.loads++;
            d11.stage="value";
            /* Stop on a busy transition, reserved bits, dead bus or drift.
             * An asserted reset is evidence only. Never change it. */
#ifdef SRVROS_PRO112_D11CLOCK
            /* Require the measured reset and IOST before reading IOCTL.
             * Zero is a valid control word. Never request a clock change. */
            if (i==RESET_CTL) {
                if (v!=1) return false;
            } else if (i==IO_STATUS) {
                if (v!=0x1008) return false;
            } else if (i==IO_CONTROL) {
                if (v>=0xffff || v==0xdead) return false;
            } else if (v) return false;
#else
            if (i==IO_STATUS) {
                if (v>=0xffff || v==0xdead) return false;
            } else if (i==RESET_CTL ? v>1 : v!=0) return false;
#endif
            d11.stage="drift";
            if (pass && v!=d11.sample[0][i]) return false;
        }
    }
    if (!d11_guard(link)) return false;
    d11.stage="retirement";
    return true;
}
