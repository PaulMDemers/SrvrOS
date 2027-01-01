/* Air console and in-memory log only. The disk is parked and the alarm
 * belongs to the platform. Never let diagnostics prevent a USB rollback. */
static struct {
    unsigned stage;
    bool planned, failed;
} air_trace;

static bool air_trace_plan(bool same_osys, uint16_t fixed) {
    if (air_trace.planned || air_trace.stage || air_trace.failed) return false;
    console_printf("air72-trace: console=1 osys_same=%u fixed=%x\n",
        (uint64_t)same_osys, (uint64_t)fixed);
    if (!same_osys || fixed) return false;
    air_trace.planned = true;
    return true;
}

/* Report later cleanup steps even if a hardware check skipped a step.
 * An incomplete sequence cannot qualify as a successful rehearsal. */
void s3_air72_progress(unsigned stage) {
    static const char *const steps[] = {NULL, "Stopping USB", "Checking memory and PCI",
        "Preparing wake sources", "Parking the timer", "Checking the wake vector",
        "Restoring wake sources", "Restarting the timer", "Rebuilding USB", "Reopening workspace"};
    if (!air_trace.planned) return;
    if (stage != air_trace.stage + 1) air_trace.failed = true;
    if (stage <= air_trace.stage || stage >= sizeof steps / sizeof steps[0]) return;
    air_trace.stage = stage;
    console_printf("air72-step: %u %s\n", (uint64_t)stage, steps[stage]);
    if (!scheduler_home_held() && !console_sync()) air_trace.failed = true;
}

void s3_air72_complete(void) {
    if (!air_trace.planned) return;
    console_printf("air72-trace: stage=%u complete=%u\n", (uint64_t)air_trace.stage,
        (uint64_t)(air_trace.stage == 9 && !air_trace.failed));
    air_trace.planned = false;
}
