/* Run the native calibration loop with a padded display and a fake CRC tap. */
#include <srvros/intel_bdw_existing_flip.h>
#include <srvros/intel_display_capture.h>
#include <assert.h>
#include <string.h>

#define EDP_LEASE 7
#define PEER_IDENTITY_COMPLETE 13

static struct { bool selected; unsigned rounds; } peer_order = {true, 2};
static struct { bool released, retained; unsigned stage; } peer_trial = {true, false, 13};
static struct intel_capture_result result;
static struct { uint64_t pte[1]; } backing = {{0x8c001001}};
static uint32_t pixels[900][1536], peer_frame_stage[1440*900];
static struct framebuffer {void *address;} frame = {pixels};
struct backing_adapter { struct framebuffer *fb; };
static struct edp_adapter {
    struct backing_adapter backing;
    struct display_access_token lease;
    struct bdw_edp_baseline_report *crc;
    unsigned smi;
    bool pinned, map_fault;
} edp_session;
static bool trial_mapping_fault;
static unsigned captures;
static const char *mode;
static bool console_sync(void) { return true; }
static void console_printf(const char *fmt, ...) { (void)fmt; }
static bool trial_adapter(struct backing_adapter *a) { a->fb = &frame; return true; }
static bool edp_smi_supported(void) { return true; }
static unsigned edp_smi(void) { return 1; }
static bool edp_held(struct edp_adapter *a) { return display_access_pinned(&a->lease); }
static bool edp_map_all(struct edp_adapter *a) { return edp_held(a); }
static bool edp_unmap_all(struct edp_adapter *a) { return edp_held(a); }
static bool edp_check_backing(struct edp_adapter *a, uint64_t *hash)
{
    *hash = 1;
    return edp_held(a);
}
static bool edp_expect(struct edp_adapter *a, uint32_t reg, uint32_t mask, uint32_t value)
{
    (void)mask;
    (void)value;
    return edp_held(a) && !(reg == 0x701ac && !strcmp(mode, "foreign"));
}
static void check_pixels(bool blue)
{
    for (unsigned y = 0; y < 900; ++y)
        for (unsigned x = 0; x < 1536; ++x)
            assert(pixels[y][x] == (blue && x < 1440 ? 0x306090u : y * 1536 + x));
}
static bool edp_capture_crc(struct edp_adapter *a, bool *retained)
{
    const unsigned n = captures++;
    assert(n < 5 && edp_held(a));
    check_pixels(n & 1);
    if (n == 1 && !strcmp(mode, "refused")) return false;
    if (n == 1 && !strcmp(mode, "retained")) { *retained = true; return false; }
    struct bdw_edp_baseline_report *r = a->crc;
    r->status = BDW_EDP_BASELINE_OK;
    r->restored = true;
    r->frame[0] = n && !strcmp(mode, "stale") ? 3 : 10 * n;
    r->frame[3] = 10 * n + 3;
    r->crc[3] = 1 + (n & 1);
    if (n == 3 && !strcmp(mode, "drift")) ++r->crc[3];
    if (n == 4 && !strcmp(mode, "restore")) ++r->crc[3];
    return true;
}
#include "../kernel/src/drivers/intel_peer_color.inc"

int main(int argc, char **argv)
{
    assert(argc == 2);
    mode = argv[1];
    result.fb = (struct intel_capture_fb){0xb0000000, 1440, 900, 6144, 32, 1, 8, 16, 8, 8, 8, 0};
    if (!strcmp(mode, "pitch")) result.fb.pitch = 5760;
    for (unsigned y = 0; y < 900; ++y)
        for (unsigned x = 0; x < 1536; ++x) pixels[y][x] = y * 1536 + x;
    bool retained = false;
    assert(intel_peer_color_probe(&retained) == !strcmp(mode, "ok"));
    assert(!intel_peer_color_probe(&retained));
    assert(retained == !strcmp(mode, "retained") && display_access_allowed() == !retained);
    check_pixels(retained);
    if (!strcmp(mode, "pitch") || !strcmp(mode, "foreign")) assert(!captures);
    if (!strcmp(mode, "ok")) assert(captures == 5);
    return 0;
}
