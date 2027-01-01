/* The inherited framebuffer is preserved for console recovery. A backend may
 * use a separately allocated staging image for all desktop writes. */
#include <srvros/display_present.h>
#include <srvros/display_access.h>
#include <srvros/console.h>
#include <srvros/service_window.h>
#include <srvros/vmm.h>
#include <srvros/pmm.h>
#include <limine.h>

static struct limine_framebuffer *staging, *inherited;
static const struct display_present_backend *backend;
static struct display_access_token inherited_exclusion;
static struct display_access_token *session_token;
static uint64_t session_owner;
static struct limine_framebuffer switched;
static uint64_t switched_physical, switched_frames;
static const uint32_t presets[][2] = {{1024,768},{1280,800},{1440,900},
    {1920,1080},{2560,1440},{2880,1800}};

static void restore_staging(void) {
    if (!inherited_exclusion.epoch) console_set_graphics_framebuffer(NULL);
    staging = inherited;
    if (switched_physical) pmm_free_frame_range(switched_physical, switched_frames);
    switched_physical = switched_frames = 0;
}
uint64_t display_mode_count(void) {
    if (!inherited) return 1;
    uint64_t count = 1;
    if (display_mode_switch_available()) for (unsigned i=0;i<sizeof(presets)/sizeof(presets[0]);++i)
        if (presets[i][0] != inherited->width || presets[i][1] != inherited->height) ++count;
    return count;
}
bool display_mode_get(uint64_t index, uint64_t *width, uint64_t *height) {
    if (!width || !height || !inherited) return false;
    if (!index) { *width=inherited->width; *height=inherited->height; return true; }
    if (!display_mode_switch_available()) return false;
    for (unsigned i=0;i<sizeof(presets)/sizeof(presets[0]);++i) {
        if (presets[i][0] == inherited->width && presets[i][1] == inherited->height) continue;
        if (!--index) { *width=presets[i][0]; *height=presets[i][1]; return true; }
    }
    return false;
}
static uint64_t owner;
static bool busy, poisoned;

static bool display_present_prepare_inner(struct limine_framebuffer *fb,
    const struct display_present_backend *candidate) {
    uint64_t physical;
    if (!candidate || backend || !candidate->prepare || !candidate->available ||
        !candidate->active || !candidate->begin || !candidate->frame || !candidate->end ||
        !fb || fb->bpp != 32 || fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->red_mask_size != 8 || fb->red_mask_shift != 16 ||
        fb->green_mask_size != 8 || fb->green_mask_shift != 8 ||
        fb->blue_mask_size != 8 || fb->blue_mask_shift != 0 ||
        !fb->width || fb->width > 4096 || !fb->height || fb->height > 4096 ||
        fb->pitch < fb->width * 4 || fb->pitch > 65536 ||
        !vmm_virt_to_phys((uint64_t)fb->address, &physical) ||
        !candidate->prepare(physical, (uint32_t)fb->width, (uint32_t)fb->height)) return false;
    staging = inherited = fb;
    backend = candidate;
    return true;
}

bool display_present_prepare(struct limine_framebuffer *fb,
    const struct display_present_backend *candidate) {
    if (!display_access_enter()) return false;
    bool ok=display_present_prepare_inner(fb, candidate);
    display_access_leave();return ok;
}
bool display_present_prepare_session(struct limine_framebuffer *fb,
    const struct display_present_backend *candidate, uint64_t who, struct display_access_token *token) {
    if (!who || !token || !candidate || candidate->configure || candidate->use_inherited_staging ||
        !display_present_prepare(fb, candidate)) return false;
    *token = (struct display_access_token){0};
    session_token = token;
    session_owner = who;
    return true;
}

bool display_present_prepare_owned(struct limine_framebuffer *fb,
    const struct display_present_backend *candidate, const struct display_access_token *display) {
    if (backend || !candidate || candidate->use_inherited_staging || candidate->configure ||
        !display_access_pinned(display)) return false;
    struct display_access_token token = *display;
    if (!display_access_pin(&token)) return false;
    if (!display_present_prepare_inner(fb, candidate)) {
        (void)display_access_unpin(&token);
        return false;
    }
    inherited_exclusion = token;
    if (display_access_pinned(&token)) return true;
    poisoned = true;
    return false;
}

bool display_present_unprepare_owned(const struct display_access_token *display) {
    if (session_token || !display || !inherited_exclusion.epoch || display->epoch != inherited_exclusion.epoch ||
        display->owner != inherited_exclusion.owner || owner || busy || poisoned ||
        !display_access_pinned(&inherited_exclusion) || backend->active() ||
        !display_access_unpin(&inherited_exclusion)) return false;
    inherited_exclusion = (struct display_access_token){0};
    backend = NULL;
    staging = inherited = NULL;
    return true;
}

static bool owned_backend_held(void) {
    return inherited_exclusion.epoch && display_access_pinned(&inherited_exclusion);
}
static bool backend_scope_live(void) {
    return !inherited_exclusion.epoch || owned_backend_held();
}
bool display_present_available(void) {
    return backend && !poisoned && backend_scope_live() && backend->available();
}
bool display_present_viewports(struct srv_display_layout *out) {
    if (!out || !display_present_info_available() || !display_present_available() ||
        !backend->viewports) return false;
    if (display_present_active()) backend->viewports(out);
    return true;
}
bool display_present_pro112_desktop(void) {
    return display_present_available() && backend->pro112_desktop && owned_backend_held();
}
bool display_mode_switch_available(void) { return display_present_available() && backend->configure; }
bool display_present_info_available(void) { return !busy && !poisoned; }
bool display_present_active(void) { return owner && !busy && display_present_available() && backend->active(); }
bool display_present_can_mute(uint64_t pid) {
    return !busy && !poisoned && (!owner || pid == owner) &&
        (inherited_exclusion.epoch ? owned_backend_held() : display_access_allowed());
}
struct limine_framebuffer *display_present_owned_staging(uint64_t pid) {
    if (!pid || pid != owner || !switched_physical || !owned_backend_held() || busy || poisoned)
        return NULL;
    return &switched;
}
bool display_present_can_write(uint64_t pid) {
    if (inherited_exclusion.epoch) return display_present_owned_staging(pid) != NULL;
    return display_present_can_mute(pid);
}

/* The scheduler I/O gate prevents owner cancellation during backend work. Every
 * checkpoint restores the scheduler-recorded CR3; reentrant display operations
 * and all staging writes are refused while the transaction is in progress. */
struct present_service { struct service_window window; uint64_t previous, kernel; };
static void checkpoint(void *opaque) {
    struct present_service *service = opaque;
    if (service->previous != service->kernel) vmm_switch_address_space(service->previous);
    service_window_checkpoint(&service->window);
    if (service->previous != service->kernel) vmm_switch_address_space(service->kernel);
}
static bool allocate_staging(struct present_service *service,
    struct limine_framebuffer *next, uint64_t *physical, uint64_t *frames,
    uint64_t width, uint64_t height) {
    *frames = (width * height * 4 + 4095) / 4096;
    *physical = pmm_alloc_frames_tagged(*frames, PMM_FRAME_GENERAL);
    if (!*physical) return false;
    uint8_t *pixels = pmm_phys_to_virt(*physical);
    for (uint64_t offset = 0; offset < *frames * 4096;) {
        uint64_t bytes = *frames * 4096 - offset;
        if (bytes > 65536) bytes = 65536;
        for (uint64_t i = 0; i < bytes; ++i) pixels[offset + i] = 0;
        offset += bytes;
        checkpoint(service);
    }
    next->address = pixels;
    next->width = width;
    next->height = height;
    next->pitch = width * 4;
    return true;
}
static void install_staging(const struct limine_framebuffer *next,
    uint64_t physical, uint64_t frames) {
    switched = *next;
    switched_physical = physical;
    switched_frames = frames;
    staging = &switched;
    if (!inherited_exclusion.epoch) console_set_graphics_framebuffer(staging);
}
enum present_operation {
    PRESENT_BEGIN, PRESENT_FRAME, PRESENT_END, PRESENT_IDLE, PRESENT_MINIMUM, PRESENT_DIM, PRESENT_RESTORE, PRESENT_BRIGHTNESS,
    PRESENT_BLANK, PRESENT_UNBLANK
};

static bool operation_inner(uint64_t pid, enum present_operation op, bool terminal, int *level) {
    struct present_service service = {.window=service_window_begin()};
    bool ok = false;
    if (terminal && (op != PRESENT_END || (service.window.flags & (1u<<9)))) goto done;
    if (!pid || !staging || busy || poisoned || (op == PRESENT_BEGIN ? owner != 0 : owner != pid)) goto done;
    service.previous = vmm_current_address_space();
    service.kernel = vmm_kernel_address_space();
    if (!service.kernel) goto done;
    if (session_token && op == PRESENT_BEGIN) {
        if (inherited_exclusion.epoch || !display_access_acquire(session_owner, session_token)) goto done;
        inherited_exclusion = *session_token;
        if (!display_access_pin(session_token)) { poisoned = true; goto done; }
    }
    busy = true;
    if (service.previous != service.kernel) vmm_switch_address_space(service.kernel);
    /* A normal checkpoint may enable interrupts and run USB services.
     * Terminal handback must leave any quarantined controller alone. */
    if (backend->set_checkpoint) {
        if (terminal) backend->set_checkpoint(NULL, NULL);
        else backend->set_checkpoint(checkpoint, &service);
    }
    if (op == PRESENT_BEGIN) {
        struct limine_framebuffer next = *inherited;
        uint64_t physical = 0, frames = 0;
        if (backend->use_inherited_staging || allocate_staging(&service, &next,
                &physical, &frames, inherited->width, inherited->height)) {
            if (backend_scope_live()) ok = backend->begin();
            if (ok) {
                if (physical) install_staging(&next, physical, frames);
                owner = pid;
            } else {
                if (physical) pmm_free_frame_range(physical, frames);
                if (!backend_scope_live() || !backend->available()) poisoned = true;
            }
        }
    } else if (op == PRESENT_FRAME) {
        if (backend->use_inherited_staging || staging != inherited) {
            ok = backend->frame(staging->address, staging->pitch);
            if (!ok) {
                if (!backend_scope_live() || !backend->available()) poisoned = true;
                else restore_staging();
            }
        }
    } else if (op == PRESENT_BRIGHTNESS) {
        if (level && backend->brightness && backend->active() && backend_scope_live()) {
            *level = backend->brightness((unsigned)*level);
            ok = *level >= 5 && *level <= 100;
        }
    } else if (op == PRESENT_MINIMUM) {
        ok = backend->idle_minimum && backend->idle_dim && backend->active() &&
             backend_scope_live() && backend->idle_minimum();
    } else if (op == PRESENT_BLANK || op == PRESENT_UNBLANK) {
        ok = backend->blank && backend->active() && backend_scope_live() &&
             backend->blank(op == PRESENT_BLANK);
    } else if (op == PRESENT_IDLE) {
        ok = backend->idle_begin && backend->idle_dim && backend->active() &&
             backend_scope_live() && backend->idle_begin();
    } else if (op == PRESENT_DIM || op == PRESENT_RESTORE) {
        ok = backend->idle_dim && backend->active() && backend_scope_live() &&
             backend->idle_dim(op == PRESENT_DIM);
    } else {
        ok = backend->end();
        if (ok && backend_scope_live()) { restore_staging(); owner = 0;
            if (backend->configure)
                (void)backend->configure((uint32_t)inherited->width, (uint32_t)inherited->height);
        } else poisoned = true;
    }
    if (!backend_scope_live()) { poisoned = true; ok = false; }
    if (backend->set_checkpoint) backend->set_checkpoint(NULL, NULL);
    if (service.previous != service.kernel) vmm_switch_address_space(service.previous);
    /* Allocation failure can return the unopened lease. Hardware failure
     * with uncertain scanout keeps the console excluded until reset. */
    if (session_token && !owner && !poisoned) {
        if (display_access_unpin(session_token) && display_access_release(session_token, true)) {
            inherited_exclusion = *session_token = (struct display_access_token){0};
        } else { poisoned = true; ok = false; }
    }
    busy = false;
done:
    service_window_end(service.window);
    return ok;
}
/* Allocate the candidate before retiring the active backend and its staging.
 * Keep the active staging if the backend cannot confirm retirement. */
static bool display_mode_set_inner(uint64_t pid, uint64_t index) {
    uint64_t width, height, physical = 0, frames = 0;
    struct present_service service = {.window=service_window_begin()};
    bool ok = false;
    if (!pid || pid != owner || busy || poisoned || !display_present_available() ||
        !display_mode_get(index,&width,&height)) goto done;
    if (!backend->configure) {
        ok = backend->active();
        goto done;
    }
    service.previous=vmm_current_address_space(); service.kernel=vmm_kernel_address_space();
    if (!service.kernel) goto done;
    busy=true;
    if (service.previous != service.kernel) vmm_switch_address_space(service.kernel);
    if (backend->set_checkpoint) backend->set_checkpoint(checkpoint, &service);
    struct limine_framebuffer next = *inherited;
    if ((index != 0 || !backend->use_inherited_staging) &&
        !allocate_staging(&service, &next, &physical, &frames, width, height)) goto finish;
    if (backend->active() && !backend->end()) { poisoned=true; goto finish; }
    restore_staging();
    if (!backend->configure((uint32_t)width, (uint32_t)height) || !backend->begin()) {
        if (!backend->available()) poisoned=true;
        goto finish;
    }
    if (!backend->frame(next.address, next.pitch)) {
        if (!backend->available()) poisoned=true;
        goto finish;
    }
    if (physical) {
        install_staging(&next, physical, frames);
        physical = 0;
    }
    ok=true;
finish:
    if (physical) pmm_free_frame_range(physical,frames);
    if (backend->set_checkpoint) backend->set_checkpoint(NULL, NULL);
    if (service.previous != service.kernel) vmm_switch_address_space(service.previous);
    busy=false;
done:
    service_window_end(service.window);
    return ok;
}
static bool operation(uint64_t pid, enum present_operation op, int *level) {
    if (session_token && op == PRESENT_BEGIN) return operation_inner(pid, op, false,level);
    if (inherited_exclusion.epoch) return owned_backend_held() && operation_inner(pid, op, false,level);
    if (!display_access_enter()) return false;
    bool ok=operation_inner(pid,op,false,level);
    display_access_leave();
    return ok;
}
bool display_mode_set(uint64_t pid,uint64_t index) {
    if (inherited_exclusion.epoch)
        return owned_backend_held() && display_mode_set_inner(pid, index);
    if (!display_access_enter()) return false;
    bool ok=display_mode_set_inner(pid,index);
    display_access_leave();
    return ok;
}
bool display_present_handoff_idle(void) {return !inherited_exclusion.epoch && !owner && !busy && !poisoned;}
bool display_present_begin(uint64_t pid) { return operation(pid, PRESENT_BEGIN, NULL); }
bool display_present_frame(uint64_t pid) { return operation(pid, PRESENT_FRAME, NULL); }
bool display_present_blank(uint64_t pid, bool blank) {
    return operation(pid, blank ? PRESENT_BLANK : PRESENT_UNBLANK, NULL);
}
bool display_present_idle_begin(uint64_t pid) { return operation(pid, PRESENT_IDLE, NULL); }
bool display_present_idle_minimum(uint64_t pid) { return operation(pid, PRESENT_MINIMUM, NULL); }
bool display_present_idle_dim(uint64_t pid, bool dim) { return operation(pid, dim ? PRESENT_DIM : PRESENT_RESTORE, NULL); }
int display_present_brightness(uint64_t pid, unsigned percent) {
    if (percent && (percent < 5 || percent > 100)) return -1;
    int level = (int)percent;
    return operation(pid, PRESENT_BRIGHTNESS, &level) ? level : -1;
}
bool display_present_end(uint64_t pid) {
    if (!pid || owner != pid || busy) return false;
    bool ok = operation(pid, PRESENT_END, NULL);
    if (backend->report_end) backend->report_end(ok);
    return ok;
}
bool display_present_end_terminal(uint64_t pid) {
    if (!pid || busy || poisoned || !owned_backend_held()) return false;
    if (!owner) return !backend->active();
    return operation_inner(pid,PRESENT_END,true,NULL);
}
void display_present_release(uint64_t pid) { if (pid && owner == pid) (void)display_present_end(pid); }

void display_present_damage(uint64_t x, uint64_t y, uint64_t width, uint64_t height) {
    if (!owner || !display_present_can_write(owner) || !backend->damage || !width || !height ||
        x >= staging->width || y >= staging->height) return;
    if (width > staging->width - x) width = staging->width - x;
    if (height > staging->height - y) height = staging->height - y;
    backend->damage((uint32_t)x, (uint32_t)y, (uint32_t)width, (uint32_t)height);
}
