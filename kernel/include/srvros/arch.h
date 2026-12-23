#ifndef SRVROS_ARCH_H
#define SRVROS_ARCH_H

#include <stdbool.h>
#include <stdint.h>

struct limine_memmap_response;

bool arch_reboot(void);
bool arch_poweroff_available(void);
void arch_poweroff(void);
/* Unattended recovery: ACPI reset, then architectural triple-fault fallback.
 * No filesystem cleanup; caller must checkpoint before hazardous work. */
void arch_reboot_unattended(void) __attribute__((noreturn));
void arch_init(void);
void arch_enable_interrupts(void);
void arch_test_breakpoint(void);
bool s3_q35_ready(void);
bool s3_q35_fixture(void *rsdp, const struct limine_memmap_response *map);
enum air72_s3_check { AIR72_INVENTORY, AIR72_REHEARSE, AIR72_EVENTS, AIR72_ARM, AIR72_IRQ, AIR72_CONNECT, AIR72_LID, AIR72_ROUTE, AIR72_WAKE, AIR72_PEERS, AIR72_CONTROLLER, AIR72_RETURN, AIR72_ENTRY };
bool s3_air72_prepare(void *rsdp, struct limine_memmap_response *map, bool entry);
void s3_air72_progress(unsigned stage);
void s3_air72_complete(void);
uint64_t s3_air72_resume_ticket(void);
bool s3_air72_home_devices(void);
bool s3_air72_hold_display(uint64_t pid);
_Noreturn void s3_air72_finish_session(void);
void s3_air72_preflight(const struct limine_memmap_response *map, enum air72_s3_check check);
bool s3_pro81_preflight(const struct limine_memmap_response *map);
bool s3_pro81_mode_roundtrip(void);
bool s3_pro81_lid_sleep(void *rsdp, const struct limine_memmap_response *map, const char *release,
    bool (*checkpoint_and_retire)(void *), void *context, bool *usb_safe, bool *woke,
    void (*pci_trace)(const char *phase));
void s3_pro81_lid_rtc_usb_ready(void);
void s3_pro81_lid_rtc_finish(void);
int s3_desktop_lid_poll(void);
bool s3_desktop_sleep(uint64_t owner, bool request);
int pro81_desktop_lid_state(void);

#endif
