#ifndef SRVROS_INTEL_DISPLAY_CAPTURE_H
#define SRVROS_INTEL_DISPLAY_CAPTURE_H
#include <stdbool.h>
#include <stdint.h>

/* Broadwell observation, not a display owner. No write callback exists. */
#define INTEL_CAPTURE_PAGES 9u
#define INTEL_CAPTURE_PIPES 3u
#define INTEL_CAPTURE_TRANS 4u
#define INTEL_CAPTURE_PIPE_WORDS 9u
#define INTEL_CAPTURE_TRANS_WORDS 5u
enum intel_capture_status {
    INTEL_CAPTURE_INVALID, INTEL_CAPTURE_OBSERVED, INTEL_CAPTURE_IDENTITY,
    INTEL_CAPTURE_ACCESS, INTEL_CAPTURE_FRAMEBUFFER, INTEL_CAPTURE_MAP,
    INTEL_CAPTURE_WELL_OFF, INTEL_CAPTURE_REGISTER, INTEL_CAPTURE_UNSTABLE,
    INTEL_CAPTURE_CLOCK, INTEL_CAPTURE_RETAINED_MAPPING
};
struct intel_capture_identity {
    uint32_t id, class_rev, subsystem, pch, command, pm, power_valid;
    uint32_t bar[4], firmware_match, mmio_safe;
};
struct intel_capture_fb {
    uint64_t physical, width, height, pitch;
    uint32_t bpp, model, red_size, red_shift, green_size, green_shift, blue_size, blue_shift;
};
struct intel_capture_sample {
    uint64_t begin_us, end_us;
    uint32_t well_before[4], well_after[4];
    uint32_t source[INTEL_CAPTURE_PIPES];
    uint32_t pipe[INTEL_CAPTURE_PIPES][INTEL_CAPTURE_PIPE_WORDS];
    uint32_t trans[INTEL_CAPTURE_TRANS][INTEL_CAPTURE_TRANS_WORDS];
    uint32_t reads;
};
enum intel_air71_recipe {
    AIR71_NONE, AIR71_DISPLAY, AIR71_BACKING, AIR71_SHADOW, AIR71_DMA, AIR71_WINDOW, AIR71_HANDOFF, AIR71_GT_PREFLIGHT, AIR71_FIRMWARE, AIR71_WAKE, AIR71_ENGINES, AIR71_BLITTER, AIR71_HDA, AIR71_HDA_OWNER, AIR71_HDA_LEASE, AIR71_READERS, AIR71_COMPLETION, AIR71_RESET_READY, AIR71_SHUTDOWN, AIR71_BCS_RESET, AIR71_TAKEOVER, AIR71_PREPARE, AIR71_REQUESTER, AIR71_HELD, AIR71_RING_ENTRY, AIR71_HELD_RESET, AIR71_INTERVAL, AIR71_REHOLD, AIR71_JOINT, AIR71_GPU_HOLD, AIR71_EFI, AIR71_EFI_WAKE, AIR71_EFI_RING, AIR71_EFI_SCANOUT, AIR71_HPD
};
struct intel_capture_result {
    enum intel_capture_status status;
    struct intel_capture_identity before, after;
    struct intel_capture_fb fb;
    struct intel_capture_sample sample[2];
    uint64_t mmio_base;
    uint32_t active_planes, linear_relation, mapped, retained;
    enum intel_air71_recipe air71_recipe;
};
/* A firmware-programmed Broadwell route, not a cable-presence signal. */
struct intel_display_route {
    unsigned port, pipe, source_width, source_height;
    const char *link;
};
bool intel_display_route(const struct intel_capture_result *, unsigned transcoder,
                         struct intel_display_route *);
struct intel_capture_io {
    void *ctx;
    bool (*identity)(void *, struct intel_capture_identity *);
    bool (*map)(void *, unsigned page, uint64_t physical);
    bool (*unmap)(void *, unsigned page);
    bool (*read)(void *, uint32_t offset, uint32_t *);
    uint64_t (*now)(void *);
};
extern const uint32_t intel_capture_pages[INTEL_CAPTURE_PAGES];
extern const uint32_t intel_capture_pipe_offsets[INTEL_CAPTURE_PIPE_WORDS];
extern const uint32_t intel_capture_trans_offsets[INTEL_CAPTURE_TRANS_WORDS];
bool intel_capture_offset_allowed(uint32_t offset);
/* Isolated Lynx/Wildcat Point south-display live status observation.
 * Slot zero is reused only after the ordinary capture mappings retire. */
#define INTEL_HPD_SDEISR 0xc4000u
#define INTEL_HPD_SAMPLES 101u
struct intel_hpd_watch {
    enum intel_capture_status status;
    uint32_t count, retained;
    uint8_t levels[INTEL_HPD_SAMPLES]; /* B, C, D in bits 0, 1, 2 */
    uint32_t elapsed_us[INTEL_HPD_SAMPLES];
};
/* Revalidate a retired Air7,1 observation. This supplies no ownership. */
bool intel_hpd_capture_matches(const struct intel_capture_result *,
                               const struct intel_capture_identity *);
void intel_hpd_observe(struct intel_hpd_watch *, const struct intel_capture_result *,
                       const struct intel_capture_io *);

bool intel_display_capture(struct intel_capture_result *, const struct intel_capture_fb *,
                           const struct intel_capture_io *);
/* Only the exact read-only v1 profiles may observe Air7,1. */
bool intel_display_capture_boot(struct intel_capture_result *, const struct intel_capture_fb *,
                                const struct intel_capture_io *, const char *cmdline);
/* Optional read-only measurement while the original capture pages are held. */
#define INTEL_AIR71_EDGES 5u
struct intel_air71_timing {
    uint64_t timestamp[INTEL_AIR71_EDGES];
    uint32_t frame[INTEL_AIR71_EDGES], line[INTEL_AIR71_EDGES];
    unsigned edges, polls;
};
bool intel_display_capture_timed(struct intel_capture_result *, const struct intel_capture_fb *,
                                 const struct intel_capture_io *, const char *, struct intel_air71_timing *);
const char *intel_capture_status_name(enum intel_capture_status);
struct limine_framebuffer;
void intel_display_probe_boot(struct limine_framebuffer *);
void intel_display_probe_cmdline(struct limine_framebuffer *, const char *cmdline);
bool intel_display_probe_report(void);
#ifdef SRVROS_INTEL_PEER_DMA
/* Positive completion, zero safe refusal, or negative retained owner. */
enum intel_peer_dma_boot_mode {
    INTEL_PEER_BOOT_HOLD,
    INTEL_PEER_BOOT_PREFLIGHT,
    INTEL_PEER_BOOT_IDENTITY,
    INTEL_PEER_BOOT_SCANOUT,
    INTEL_PEER_BOOT_GRAPHICS_DRAIN,
    INTEL_PEER_BOOT_RC6,
    INTEL_PEER_BOOT_DISPLAY_BARS,
    INTEL_PEER_BOOT_BARS_DRAIN,
    INTEL_PEER_BOOT_IO_DECODE,
    INTEL_PEER_BOOT_FRESH_RANGE,
    INTEL_PEER_BOOT_UPPER_DRAIN,
    INTEL_PEER_BOOT_FRAME,
    INTEL_PEER_BOOT_FENCED_DRAIN,
    INTEL_PEER_BOOT_SURFACE,
    INTEL_PEER_BOOT_PROXY,
    INTEL_PEER_BOOT_MAILBOX,
    INTEL_PEER_BOOT_SPLIT,
    INTEL_PEER_BOOT_ISOLATE,
    INTEL_PEER_BOOT_RETIRE,
    INTEL_PEER_BOOT_ROUTE,
    INTEL_PEER_BOOT_SHADOW,
    INTEL_PEER_BOOT_PLAN,
    INTEL_PEER_BOOT_BAR,
    INTEL_PEER_BOOT_OWNER,
    INTEL_PEER_BOOT_WATCH,
    INTEL_PEER_BOOT_TRACE,
    INTEL_PEER_BOOT_SIGNALS,
    INTEL_PEER_BOOT_MASK,
    INTEL_PEER_BOOT_ORDER,
    INTEL_PEER_BOOT_COLOR,
    INTEL_PEER_BOOT_RCS,
};
bool intel_peer_color_probe(bool *retained);
int intel_peer_dma_probe_boot(enum intel_peer_dma_boot_mode);
#endif
#endif
