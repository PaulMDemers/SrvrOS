/* Dedicated Pro11,2 RAM image. Only the EROM build reads BAR0. The ROM address
 * is the value observed via fixed ChipCommon, never caller supplied. */
static struct {
    uint32_t saved, selected, restored, delayed;
    unsigned stores;
    bool target_ok, restore_ok, ok;
} sw;

static bool window_set(uint32_t primary) {
    return pci_read_config32(card,PRIMARY)==primary &&
        pci_read_config32(card,0x70)==0x18101000 &&
        pci_read_config32(card,0x74)==0 && pci_read_config32(card,0x78)==0 &&
        pci_read_config32(card,0x84)==0 && pci_read_config32(card,PRIMARY)==primary;
}

/* Even on a failed readback or changed error status, restore our selection
 * if the same device still owns it and the command fence is intact.
 * Never overwrite a foreign selection or retry a failed restore. */
static bool can_restore(void) {
    return pci_read_config32(port,0)==0x8c148086 &&
        pci_read_config32(port,0x18)==0x20200 &&
        pci_read_config32(card,0)==0x43a014e4 &&
        pci_read_config32(card,8)==0x02800003 &&
        pci_read_config32(card,0x2c)==0x0134106b &&
        pci_read_config32(card,0x68)==0x44ac09 &&
        pci_read_config16(card,4)==FENCED &&
        pci_read_config32(card,PRIMARY)==ROM_PAGE;
}

#ifdef SRVROS_PRO112_EROM
#include "pro112_erom.inc"
#endif

static void switch_and_restore(void) {
    if (!passed || writes!=1 || sw.stores || !remapper() ||
        !check(4,FENCED) || !window_set(D11_PAGE)) return;
    sw.saved=pci_read_config32(card,PRIMARY);
    if (sw.saved!=D11_PAGE || pci_read_config16(card,0xb6)!=0x12 ||
        pci_read_config16(card,4)!=FENCED) return;
    sw.stores++;
    pci_write_config32(card,PRIMARY,ROM_PAGE);
    sw.selected=pci_read_config32(card,PRIMARY);
    sw.target_ok=sw.selected==ROM_PAGE && check(4,FENCED) && window_set(ROM_PAGE);
#ifdef SRVROS_PRO112_EROM
    if (sw.target_ok) rom.match=capture_rom();
#endif
    /* No console, delay or early return between selection and rollback. */
    if (can_restore()) {
        sw.stores++;
        pci_write_config32(card,PRIMARY,sw.saved);
    }
    sw.restored=pci_read_config32(card,PRIMARY);
    sw.restore_ok=sw.restored==sw.saved && check(4,FENCED) && window_set(sw.saved);
}

#ifdef SRVROS_PRO112_EROM
/* Called only by the verified mapping owner under IRQ exclusion. */
bool pro112_erom_switch(void) {
    if (sw.stores) return false;
    switch_and_restore();
    return sw.restore_ok && sw.target_ok && sw.stores==2 && rom.match;
}

/* Delay and log only after the mapping has been retired. */
void pro112_erom_finish(void) {
    report_rom();
#else
static void rehearse(void) {
#ifndef PRO112_SWITCH_HOST_TEST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    switch_and_restore();
#ifndef PRO112_SWITCH_HOST_TEST
    if (flags&512) __asm__ volatile("sti":::"memory");
#endif
#endif
    if (sw.restore_ok && timer_delay_us(20000)) {
        sw.delayed=pci_read_config32(card,PRIMARY);
        sw.ok=sw.delayed==sw.saved && check(4,FENCED) && window_set(sw.saved) &&
              sw.target_ok && sw.stores==2;
    }
    console_printf("pro112-switch: saved=%x selected=%x restored=%x delayed=%x writes=%u target_ok=%u restore_ok=%u ok=%u loads=%u attach=0\n",
        (uint64_t)sw.saved,(uint64_t)sw.selected,(uint64_t)sw.restored,(uint64_t)sw.delayed,
        (uint64_t)sw.stores,(uint64_t)sw.target_ok,(uint64_t)sw.restore_ok,(uint64_t)sw.ok,
#ifdef SRVROS_PRO112_EROM
        (uint64_t)rom.loads
#else
        (uint64_t)0
#endif
    );
}
