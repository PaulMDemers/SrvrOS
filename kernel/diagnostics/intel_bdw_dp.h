#ifndef INTEL_BDW_DP_H
#define INTEL_BDW_DP_H

#include <srvros/intel_gt_access.h>

/* External SST diagnostic only. DDI A belongs to the internal panel. */
enum bdw_dp_port { BDW_DP_B = 1, BDW_DP_C = 2 };
enum bdw_dp_step {
    DP_PREPARE, DP_TPS1, DP_TPS2, DP_IDLE, DP_NORMAL, DP_ENABLE, DP_RESTORE
};
enum bdw_dp_state { DP_NEW, DP_DISCOVERED, DP_ACTIVE, DP_RETIRED, DP_RETAINED };
enum bdw_dp_error {
    DP_OK, DP_INVALID, DP_OWNERSHIP, DP_DISCONNECTED, DP_CLOCK, DP_AUX,
    DP_EDID, DP_CHANGED, DP_CAPS, DP_BANDWIDTH, DP_TRAINING, DP_SOURCE, DP_SCANOUT
};

struct bdw_dp_mode {
    uint32_t clock_khz;
    uint16_t width, hsync_start, hsync_end, htotal;
    uint16_t height, vsync_start, vsync_end, vtotal;
    bool hpositive, vpositive;
};
struct bdw_dp_plan {
    struct bdw_dp_mode mode;
    uint8_t rate, lanes, enhanced;
    uint32_t data_m, data_n, link_m, link_n;
};

/* Fresh readback of the reserved external pipe. A provider must also
 * check the original panel route/backing and any FIFO underrun latch. */
struct bdw_dp_live {
    enum bdw_dp_port port;
    struct bdw_dp_mode mode;
    uint32_t frame;
    bool enabled, panel_ok, underrun;
};

/* The owner pins a single unused output, its AUX engine and its scanout
 * backing for the session. held() covers the source even after unplug.
 * connected() must reject unplug/replug using the original sink epoch.
 * aux() exchanges one bounded raw request with a maximum 20-byte reply.
 * False means completion is uncertain. Each source stage requires checked
 * readback. PREPARE saves the source while dark, ENABLE arms the prepared
 * image, RESTORE returns to the original inactive route. live() samples
 * the actual pipe independently of the programming path.
 * No production hardware provider is registered by this diagnostic. */
struct bdw_dp_io {
    void *ctx;
    enum bdw_dp_port port;
    uint64_t epoch;
    unsigned max_lanes;
    bool (*held)(void *, enum bdw_dp_port);
    bool (*connected)(void *, uint64_t);
    uint64_t (*now)(void *);
    void (*delay)(void *, unsigned us);
    bool (*aux)(void *, const uint8_t *, unsigned, uint8_t *, unsigned *);
    enum intel_gt_write (*source)(void *, enum bdw_dp_step, const struct bdw_dp_plan *, uint8_t);
    bool (*live)(void *, struct bdw_dp_live *);
};

struct bdw_dp_sink {
    uint8_t caps[16], edid[256];
    unsigned size;
};
struct bdw_dp_session {
    struct bdw_dp_io io;
    struct bdw_dp_sink sink;
    struct bdw_dp_plan plan;
    enum bdw_dp_state state;
    enum bdw_dp_error error;
    uint64_t start, last;
    unsigned transactions, recovery, equalization;
    uint8_t drive, status[6];
    bool source_touched, training, uncertain;
};

/* Zero-initialize for one connection. Keep the grant and backing pinned
 * on DP_RETAINED. Only DP_ACTIVE qualifies as an enabled output. */
bool bdw_dp_decode(const uint8_t *edid, unsigned size, struct bdw_dp_mode *mode);
bool bdw_dp_discover(struct bdw_dp_session *, const struct bdw_dp_io *);
bool bdw_dp_activate(struct bdw_dp_session *);
bool bdw_dp_disable(struct bdw_dp_session *);

#endif
