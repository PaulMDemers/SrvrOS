#ifndef SRVROS_PRO81_DISPLAY_PROBE_H
#define SRVROS_PRO81_DISPLAY_PROBE_H
#include <stdbool.h>
#include <stdint.h>
struct limine_framebuffer;
struct limine_memmap_response;

/* Boot CPU only. A sample never grants scanout or memory ownership. */
enum pro81_display_result { PRO81_REFUSED, PRO81_CAPTURED, PRO81_MAPPING_FAULT };
enum pro81_display_result pro81_display_probe(const struct limine_framebuffer *fb,
                                             const struct limine_memmap_response *map);
/* Ordinary desktop. Register once on the boot CPU before user roots exist. */
enum pro81_display_result pro81_display_init(struct limine_framebuffer *,
                                             const struct limine_memmap_response *);
void pro81_display_request_pwm(uint64_t base);
bool pro81_display_session_restored(unsigned count);
/* Only with the scheduler parked, IRQs off and the kernel root current.
 * Keep the same owner's staging and display pin across the LVDS handoff. */
bool pro81_display_suspend(uint64_t pid);
bool pro81_display_resume(uint64_t pid, bool woke);
#ifdef SRVROS_PRO81_PRIVATE
#if SRVROS_PRO81_PRIVATE == 7
/* Called with IRQs masked. Return to the kernel root with IRQs masked. */
bool pro81_desktop_client(unsigned pass);
#endif
/* Dedicated kernel only. Recheck the observed route and memory on each boot. */
enum pro81_display_result pro81_private_trial(struct limine_framebuffer *,
                                             const struct limine_memmap_response *);
#endif
#endif
