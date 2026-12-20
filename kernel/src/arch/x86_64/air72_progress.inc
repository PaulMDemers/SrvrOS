/* One opt-in Air rehearsal. Record the original inactive alarm in the
 * durable startup snapshot before borrowing its seconds byte. No changes
 * to clock time, alarm enables, minutes, hours or status-C (read clears).
 * Unlike an RTC stage, a console stage is also available without a reboot. */
static struct {
    uint8_t second, minute, hour, base, expected;
    unsigned stage;
    bool planned, failed;
} air_trace;

static bool air_trace_idle(void) {
    return !(inw(0x1802) & (1u << 10)) && rtc_alarm_inactive() &&
        rtc_alarm_read(3) == air_trace.minute && rtc_alarm_read(5) == air_trace.hour;
}

static bool air_trace_plan(void) {
    if (air_trace.planned || air_trace.failed || air_trace.stage || !rtc_alarm_inactive()) return false;
    air_trace.second = air_trace.expected = rtc_alarm_read(1);
    air_trace.minute = rtc_alarm_read(3);
    air_trace.hour = rtc_alarm_read(5);
    if (!rtc_bcd(air_trace.second, 0x59) || !rtc_bcd(air_trace.minute, 0x59) ||
        !rtc_bcd(air_trace.hour, 0x23) || !air_trace_idle() ||
        rtc_alarm_read(1) != air_trace.second) return false;
    air_trace.base = rtc_next_base(air_trace.second & 0xf0);
    air_trace.planned = true;
    console_printf("air72-trace: original=%x base=%x inactive=1\n",
        (uint64_t)air_trace.hour << 16 | (uint64_t)air_trace.minute << 8 | air_trace.second,
        (uint64_t)air_trace.base);
    return true;
}

static bool air_trace_store(uint8_t next) {
    if (!air_trace_idle() || rtc_alarm_read(1) != air_trace.expected) return false;
    rtc_alarm_write_second(next);
    air_trace.expected = next;
    return rtc_alarm_read(1) == next && air_trace_idle();
}

/* All updates run with CPU interrupts masked. None while a vector is
 * published. Never overwrite a changed alarm, even on the cleanup path. */
void s3_air72_progress(unsigned stage) {
    static const char *const steps[] = {NULL, "Stopping USB", "Checking memory and PCI",
        "Preparing wake sources", "Parking the timer", "Checking the wake vector",
        "Restoring wake sources", "Restarting the timer", "Rebuilding USB", "Reopening workspace"};
    if (!air_trace.planned || air_trace.failed) return;
    if (stage <= air_trace.stage || stage >= sizeof steps / sizeof steps[0]) {
        air_trace.failed = true;
        return;
    }
    console_printf("air72-step: %u %s\n", (uint64_t)stage, steps[stage]);
    console_sync();
    if (!air_trace_store(air_trace.base | stage)) {
        console_write("air72-trace: ownership or readback failed\n");
        air_trace.failed = true;
        return;
    }
    air_trace.stage = stage;
}

bool s3_air72_complete(void) {
    if (!air_trace.planned) return true;
    bool restored = air_trace_idle() && (rtc_alarm_read(1) == air_trace.second ||
        air_trace_store(air_trace.second));
    console_printf("air72-trace: stage=%u failed=%u restored=%u\n",
        (uint64_t)air_trace.stage, (uint64_t)air_trace.failed, (uint64_t)restored);
    air_trace.planned = false;
    return restored;
}
