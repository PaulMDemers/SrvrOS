#include <srvros/filesystem.h>
#include <limine.h>
#include <srvros/desktop_session.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include <srvros/scheduler.h>
#include <srvros/workspace.h>
#include <srvros/workspace_log.h>
#include <srvros/process.h>
extern volatile struct limine_rsdp_request rsdp_request;
extern volatile struct limine_memmap_request memmap_request;

__attribute__((weak)) bool battery_home_desktop_session_run(void *rsdp,struct limine_memmap_response *map) {
    (void)rsdp;(void)map;
    console_write("desktop-session: REFUSED battery runtime kernel required\n");
    return false;
}
__attribute__((weak)) bool battery_home_desktop_reopen_session_run(void *rsdp,struct limine_memmap_response *map) {
    (void)rsdp;(void)map;return false;
}
__attribute__((weak)) bool battery_home_desktop_capacity_session_run(void *rsdp,struct limine_memmap_response *map) {
    (void)rsdp;(void)map;return false;
}
__attribute__((weak)) bool battery_home_desktop_lifecycle_session_run(void *rsdp,struct limine_memmap_response *map) {
    (void)rsdp;(void)map;return false;
}
__attribute__((weak)) bool battery_home_desktop_audio_io_session_run(void *r,struct limine_memmap_response *m) {(void)r;(void)m;return false;}
__attribute__((weak)) bool battery_home_desktop_audio_io_smoke_run(void *r,struct limine_memmap_response *m) {(void)r;(void)m;return false;}
__attribute__((weak)) bool battery_home_desktop_audio_io_attended_run(void *r,struct limine_memmap_response *m) {(void)r;(void)m;return false;}
__attribute__((weak)) bool battery_home_desktop_audio_io_attended_smoke_run(void *r,struct limine_memmap_response *m) {(void)r;(void)m;return false;}
__attribute__((weak)) bool battery_home_desktop_navigation_session_run(void *r,struct limine_memmap_response *m) {(void)r;(void)m;return false;}
__attribute__((weak)) bool battery_home_desktop_power_session_run(void *r,struct limine_memmap_response *m) {(void)r;(void)m;return false;}
/* Boot installs the platform backend once. The session owns preparation
 * and teardown, deskd owns the shorter presentation lease. */
static const struct desktop_display *provider;
static bool home_battery;
void desktop_session_set_display(const struct desktop_display *display,bool battery_home) {
    home_battery=display && battery_home;
    provider=display;
}

static bool ready(void) {
    if(!workspace_active() || !fs_is_writable("/work")) {
        console_write("desktop-session: REFUSED mount a writable Home workspace first\n");
        return false;
    }
    uint64_t flags;__asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    bool can_wait=(flags&(1ull<<9)) && scheduler_current_thread_id() && timer_reference_ready();
    if(!can_wait) {
        console_write("desktop-session: REFUSED blocking context/reference clock unavailable\n");
        return false;
    }
    return true;
}

bool desktop_home_session_run(void) {
    if(home_battery)return desktop_battery_session_run();
    return desktop_home_session_managed(NULL,NULL);
}

/* The Air capture already owns the display and the log. Share the Home
 * launch path without starting another logger or acquiring a second lease. */
bool desktop_home_run_logged(bool bounded) {
    if(bounded && (!ready() || !workspace_log_active()))return false;
    unsigned status=1;
    return process_run_elf_args_status("/fat/bin/deskd",bounded?"--home-apps --air61-limit":"--home-apps",&status) && !status;
}

bool desktop_home_session_managed(bool (*run)(void *),void *context) {
    if (!ready()) return false;
    bool logging=run ? workspace_log_start_cal5_capture() :
        workspace_log_start_home(provider ? provider->recent_frame : NULL);
    if (run && (!logging || !workspace_log_quiesce(5000))) {
        if (logging) workspace_log_stop();
        console_write("desktop-home: network deferred, workspace log unavailable\n");
        run=NULL;
        logging=false;
    }
    console_write("desktop-home: starting deskd; Ctrl+Alt+Esc returns to monitor\n");
    bool opened=!provider || provider->open();
    bool ok=opened && (run ? run(context) : desktop_home_run_logged(false));
    if (opened && provider) ok=provider->close() && ok;
    console_printf("desktop-home: returned complete=%s; Home remains mounted\n",ok?"yes":"NO");
    if (logging && !workspace_log_stop()) console_write("desktop-home: log save failed\n");
    return ok;
}

__attribute__((weak)) bool battery_home_display_session_run(void *rsdp,struct limine_memmap_response *map) {
    (void)rsdp;(void)map;return false;
}

/* The display brackets the entire battery lifetime. Save the final snapshot
 * only after both the controller and the panel have been handed back. */
static bool run_battery_home(void) {
    if(!workspace_log_start_home(provider->recent_frame))return false;
    bool opened=provider->open(),ok=false;
    if(opened) {
        console_write("desktop-session: requested battery=on; Ctrl+Alt+Esc returns to monitor\n");
        ok=battery_home_display_session_run(rsdp_request.response?rsdp_request.response->address:NULL,
            memmap_request.response);
        ok=provider->close() && ok;
    }
    console_printf("desktop-session: returned complete=%s; Home remains mounted\n",ok?"yes":"NO");
    return workspace_log_stop() && ok;
}

static bool run(unsigned diagnostic) {
    if (!ready()) return false;
    if(!diagnostic && home_battery)return run_battery_home();
    const struct desktop_display *display=diagnostic ? NULL : provider;
    if (display && !display->open()) return false;
    console_write("desktop-session: requested battery=on; Ctrl+Alt+Esc returns to monitor\n");
    bool ok=(diagnostic==9?battery_home_desktop_power_session_run:diagnostic==8?battery_home_desktop_audio_io_attended_smoke_run:diagnostic==7?battery_home_desktop_audio_io_attended_run:diagnostic==6?battery_home_desktop_navigation_session_run:diagnostic==5?battery_home_desktop_lifecycle_session_run:diagnostic==4?battery_home_desktop_audio_io_smoke_run:diagnostic==3?battery_home_desktop_audio_io_session_run:diagnostic==2?battery_home_desktop_capacity_session_run:diagnostic?battery_home_desktop_reopen_session_run:battery_home_desktop_session_run)(rsdp_request.response?rsdp_request.response->address:NULL,memmap_request.response);
    if (display) ok=display->close() && ok;
    console_printf("desktop-session: returned complete=%s; Home remains mounted\n",ok?"yes":"NO");
    return ok;
}

bool desktop_battery_navigation_session_run(void) {return run(6);}
bool desktop_battery_lifecycle_session_run(void) {return run(5);}
bool desktop_battery_capacity_session_run(void) {return run(2);}

bool desktop_battery_session_run(void) {return run(false);}
bool desktop_battery_reopen_session_run(void) {return run(true);}

bool desktop_battery_audio_io_session_run(bool smoke) {return run(smoke?4:3);}
bool desktop_battery_audio_io_attended_run(bool smoke) {return run(smoke?8:7);}

bool desktop_battery_power_session_run(void) {return run(9);}
