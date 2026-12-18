#ifndef SRVROS_DESKTOP_SESSION_H
#define SRVROS_DESKTOP_SESSION_H
#include <stdbool.h>
struct limine_memmap_response;
struct desktop_display {
    bool (*open)(void);
    bool (*close)(void);
    bool (*recent_frame)(void);
};
void desktop_session_set_display(const struct desktop_display *display, bool battery_home);
bool desktop_home_session_run(void);
bool desktop_home_run_logged(bool bounded);
/* Run a supervised desktop under the same display lifetime, with periodic
 * workspace writes parked while the USB network owner is active. */
bool desktop_home_session_managed(bool (*run)(void *),void *context);
/* Explicit opt-in, mounted Home required. Returns only after the inherited app
 * lifetime, battery owner and logger retire. Home stays mounted for reuse. */
bool desktop_battery_session_run(void);
bool desktop_battery_power_session_run(void);
bool battery_home_desktop_power_session_run(void *,struct limine_memmap_response *);
bool desktop_battery_lifecycle_session_run(void);
bool desktop_battery_navigation_session_run(void);
bool battery_home_desktop_navigation_session_run(void *,struct limine_memmap_response *);
bool battery_home_desktop_lifecycle_session_run(void *,struct limine_memmap_response *);
bool desktop_battery_audio_io_session_run(bool smoke);
bool desktop_battery_audio_io_attended_run(bool smoke);
bool battery_home_desktop_audio_io_attended_run(void *,struct limine_memmap_response *);
bool battery_home_desktop_audio_io_attended_smoke_run(void *,struct limine_memmap_response *);
bool battery_home_desktop_audio_io_session_run(void *,struct limine_memmap_response *);
bool battery_home_desktop_audio_io_smoke_run(void *,struct limine_memmap_response *);
bool desktop_battery_capacity_session_run(void);
bool battery_home_desktop_capacity_session_run(void *,struct limine_memmap_response *);
bool desktop_battery_reopen_session_run(void);
bool battery_home_desktop_reopen_session_run(void *,struct limine_memmap_response *);
/* The caller owns an active logger across service startup and display handback. */
bool battery_home_desktop_logged_session_run(void *,struct limine_memmap_response *);
bool battery_home_desktop_session_run(void *,struct limine_memmap_response *);
#endif
