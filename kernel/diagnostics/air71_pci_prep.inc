/* Run only the PCI inventory in the last 100 ms before the expected
 * second update. Do not consume or reschedule an interrupt here. */
extern bool air71_prepare_pci(void);
static struct {
    uint64_t begin,end;
    bool complete;
} pci_prep;

static bool pci_prep_quiet(void) {
    return backstop.owned && allidle_rtc_irqs==1 && joint_irqs==33 &&
           rtc_enabled() && jt_quiet();
}

static bool pci_prep_run(uint64_t age) {
    if(pci_prep.begin || age<900000 || age>=920000)return false;
    pci_prep.begin=age;
    if(!pci_prep_quiet() || !air71_prepare_pci())return false;
    pci_prep.end=timer_monotonic_us()-backstop.last;
    pci_prep.complete=pci_prep.end>age && pci_prep.end<980000 && pci_prep_quiet();
    return pci_prep.complete;
}
