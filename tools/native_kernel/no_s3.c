/* No firmware sleep entry or mixed-mode wake trampoline in the Q35 build. */
#include "kcompat.h"
#include <limine.h>
#include <srvros/arch.h>
bool s3_pro81_preflight(const struct limine_memmap_response *map) { return false; }
bool s3_pro81_mode_roundtrip(void) { return false; }
bool s3_q35_ready(void) { return false; }
bool s3_q35_fixture(void *rsdp, const struct limine_memmap_response *map) { return false; }
bool s3_pro81_lid_sleep(void *rsdp, const struct limine_memmap_response *map, const char *release,
    bool (*checkpoint_and_retire)(void *), void *context, bool *usb_safe, bool *woke,
    void (*pci_trace)(const char *phase)) {
    if (woke) *woke = false;
    if (usb_safe) *usb_safe = false;
    return false;
}
void s3_pro81_lid_rtc_usb_ready(void) {}
void s3_pro81_lid_rtc_finish(void) {}
