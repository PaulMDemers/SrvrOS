#ifndef SRVROS_S3_ALARM_H
#define SRVROS_S3_ALARM_H

static bool rtc_alarm_inactive(void) {
    return (rtc_alarm_read(0x0b) & 0xa6) == 0x02;
}

static bool rtc_bcd(uint8_t value, uint8_t maximum) {
    return value <= maximum && (value & 15u) <= 9;
}

static uint8_t rtc_next_base(uint8_t base) {
    return base == 0x50 ? 0x10 : base + 0x10;
}

#endif
