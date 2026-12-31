#ifndef SRVROS_BACKLIGHT_H
#define SRVROS_BACKLIGHT_H
#include <stdbool.h>
#include <stdint.h>
/* Caller supplies validated, mapped target registers. IRQ exclusion serializes
 * query/set. There are no waits, allocations, ACPI accesses or mode changes. */
struct backlight_io {
    void *context;
    uint32_t (*read)(void *context,unsigned reg); /* CPU control, PCH control, PCH period/duty, CPU duty */
    void (*write_duty)(void *context,uint32_t value);
};
enum backlight_profile { BACKLIGHT_AIR7_2, BACKLIGHT_PRO11_2, BACKLIGHT_AIR6_1, BACKLIGHT_PRO8_1, BACKLIGHT_PRO12_1, BACKLIGHT_AIR6_2 };

bool backlight_bind_profile(struct backlight_io io,enum backlight_profile profile);
/* Only the presenter that owns the mapped PWM pages may delegate
 * brightness access while its display token excludes the console. */
bool backlight_bind_pro81_session(struct backlight_io io, bool (*owns_pwm)(void));
bool backlight_bind(struct backlight_io io);
/* 0 queries; 5..100 sets. Returns read-back percentage, or -1 unavailable/error.
 * Values outside that range are rejected without touching hardware. */
int backlight_percent(unsigned value);
struct display_access_token;
/* Scoped PWM access under the exact Air6,1 desktop exclusion. */
bool backlight_air61_open(const struct display_access_token *);
struct air61_pwm_result {
    uint32_t initial, selected, lower, dims, restores, errors;
    bool restored;
};
bool backlight_air61_idle(bool dim);
struct air61_pwm_result backlight_air61_close(void);
struct backlight_trial {
    uint32_t initial_duty, final_duty, writes;
    bool low, high, restored;
};
/* Restore the exact captured duty and retire the attended Pro8,1 provider. */
struct backlight_trial backlight_pro81_finish(void);
struct backlight_trial backlight_air62_finish(void);
struct backlight_trial backlight_pro121_finish(void);
int backlight_air62_percent(const struct display_access_token *,unsigned);
int backlight_pro112_percent(const struct display_access_token *,unsigned);
bool backlight_pro112_idle(const struct display_access_token *,bool dim);
bool backlight_pro112_minimum(const struct display_access_token *);
bool backlight_pro112_sleep(const struct display_access_token *,bool dark);
int backlight_pro121_percent(const struct display_access_token *,unsigned);
struct backlight_trial backlight_pro112_finish(void);
#endif
