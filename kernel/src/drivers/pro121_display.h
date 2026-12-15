#ifndef PRO121_DISPLAY_H
#define PRO121_DISPLAY_H
#include <srvros/intel_display_capture.h>

/* Independent observation only. Never populate Air handoff state. */
bool pro121_display_capture(struct intel_capture_result *, const struct intel_capture_fb *,
                             const struct intel_capture_io *);
void pro121_display_observe(struct limine_framebuffer *, bool (*verify)(void),
                            bool (*backing_fenced)(void),bool fences,bool private_ram);
#endif
