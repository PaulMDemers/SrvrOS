#ifndef SRVROS_DISPLAY_PRESENT_H
#define SRVROS_DISPLAY_PRESENT_H
#include <stdbool.h>
#include <stdint.h>
struct limine_framebuffer;
struct display_access_token;
struct srv_display_layout;

/* One boot-selected backend with static lifetime. prepare() admits the
 * inherited framebuffer before desktop clients start. begin() preserves
 * inherited scanout until the first frame. frame() copies from CPU staging
 * during the call and never lends staging to scanout or DMA. A failed
 * begin/frame leaves available() true only after restoring safe inherited
 * scanout. end() confirms restoration and retirement of the device's buffers,
 * including after an already recovered frame failure. The display lease
 * serializes state-changing operations. available() and active() only query
 * cached state. set_checkpoint() must forget the callback when cleared. */
struct display_present_backend {
    bool use_inherited_staging;
    bool (*prepare)(uint64_t physical, uint32_t width, uint32_t height);
    bool (*available)(void);
    bool (*active)(void);
    bool (*begin)(void);
    bool (*frame)(const void *pixels, uint64_t pitch);
    bool (*end)(void);
    bool (*configure)(uint32_t width, uint32_t height); /* Optional mode switching. */
    void (*damage)(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
    void (*set_checkpoint)(void (*checkpoint)(void *), void *arg);
    void (*report_end)(bool restored);
    void (*viewports)(struct srv_display_layout *); /* Cached, no device access. */
    bool pro112_desktop; /* Single guarded Retina desktop lease. */
    bool (*blank)(bool blank);
    bool (*idle_begin)(void); /* Optional pre-dim stage, undone by idle_dim(false). */
    bool (*idle_dim)(bool dim);
    int (*brightness)(unsigned percent); /* Zero queries the undimmed setting. */
    bool (*idle_minimum)(void); /* Optional second dim, also undone by idle_dim(false). */
};

bool display_present_prepare(struct limine_framebuffer *framebuffer,
    const struct display_present_backend *backend);
/* Fixed-mode private surfaces with console access between leases. The
 * token storage belongs to the backend and must have static lifetime. */
bool display_present_prepare_session(struct limine_framebuffer *fb,
    const struct display_present_backend *backend, uint64_t who, struct display_access_token *token);
/* Register an already pinned device owner's fixed-mode backend. This takes
 * a separate pin until clean unprepare and never opens the inherited gate. */
bool display_present_prepare_owned(struct limine_framebuffer *framebuffer,
    const struct display_present_backend *backend, const struct display_access_token *display);
bool display_present_unprepare_owned(const struct display_access_token *display);
/* Borrow only for the owner's immediate CPU write with IRQs excluded. */
struct limine_framebuffer *display_present_owned_staging(uint64_t pid);
/* Console mute bookkeeping can proceed with the inherited gate closed. */
bool display_present_can_mute(uint64_t pid);
/* Check after acquiring the boot exclusion lease; never cancel an owner. */
bool display_present_handoff_idle(void);
bool display_present_available(void);
bool display_present_pro112_desktop(void);
bool display_present_viewports(struct srv_display_layout *out);
bool display_present_info_available(void);
bool display_present_active(void);
bool display_mode_switch_available(void);
uint64_t display_mode_count(void);
bool display_mode_get(uint64_t index, uint64_t *width, uint64_t *height);
bool display_mode_set(uint64_t pid, uint64_t index);
bool display_present_can_write(uint64_t pid);
bool display_present_begin(uint64_t pid);
bool display_present_frame(uint64_t pid);
bool display_present_blank(uint64_t pid, bool blank);
bool display_present_idle_begin(uint64_t pid);
bool display_present_idle_minimum(uint64_t pid);
bool display_present_idle_dim(uint64_t pid, bool dim);
int display_present_brightness(uint64_t pid, unsigned percent);
bool display_present_end(uint64_t pid);
/* Terminal fault with IRQs disabled. End the named native session without
 * servicing other I/O. The caller must still relinquish the display token. */
bool display_present_end_terminal(uint64_t pid);
void display_present_release(uint64_t pid);
/* Successful staging writes, physical pixels; caller holds IRQ exclusion. */
void display_present_damage(uint64_t x, uint64_t y, uint64_t width, uint64_t height);
#endif
