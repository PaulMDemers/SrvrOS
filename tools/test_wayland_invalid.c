/* Check the private launch and output versions before submitting a short stride. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <wayland-client.h>
#include "../userspace/wayland/runtime.h"

static struct wl_shm *shm;

/* Bind the same global at both ends of the supported version range. */
struct report {
    struct wl_output *output;
    int geometry, mode, scale, name, description, done;
};
static struct report legacy, current;

static void geometry(void *data, struct wl_output *o, int32_t x, int32_t y, int32_t mmw, int32_t mmh,
                     int32_t subpixel, const char *make, const char *model, int32_t transform) {
    struct report *r = data;
    if (x || y || mmw || mmh || subpixel != WL_OUTPUT_SUBPIXEL_UNKNOWN ||
        strcmp(make, "SrvrOS") || strcmp(model, "Desktop") || transform != WL_OUTPUT_TRANSFORM_NORMAL)
        exit(1);
    r->geometry++;
}

static void mode(void *data, struct wl_output *o, uint32_t flags, int32_t width, int32_t height, int32_t refresh) {
    struct report *r = data;
    if (flags != (WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED) ||
        width != 1280 || height != 800 || refresh) exit(1);
    r->mode++;
}

static void scale(void *data, struct wl_output *o, int32_t factor) {
    if (data != &current || factor != 1) exit(1);
    current.scale++;
}

static void name_event(void *data, struct wl_output *o, const char *name) {
    if (data != &current || strcmp(name, "SRV-1")) exit(1);
    current.name++;
}

static void description(void *data, struct wl_output *o, const char *text) {
    if (data != &current || strcmp(text, "SrvrOS desktop")) exit(1);
    current.description++;
}

static void done(void *data, struct wl_output *o) {
    if (data != &current || current.geometry != 1 || current.mode != 1 ||
        current.name != 1 || current.description != 1 || current.scale != 1) exit(1);
    current.done++;
}

static void bind_output(struct wl_registry *registry, uint32_t id, uint32_t version, struct report *r) {
    static const struct wl_output_listener events = {
        .geometry = geometry, .mode = mode, .scale = scale,
        .name = name_event, .description = description, .done = done
    };
    if (r->output) exit(1);
    r->output = wl_registry_bind(registry, id, &wl_output_interface, version);
    if (!r->output || wl_output_add_listener(r->output, &events, r)) exit(1);
}

static void global(void *data, struct wl_registry *registry, uint32_t id,
                   const char *name, uint32_t version) {
    if (!strcmp(name, "wl_shm"))
        shm = wl_registry_bind(registry, id, &wl_shm_interface, 1);
    if (!strcmp(name, "wl_output")) {
        if (version != 4) exit(1);
        bind_output(registry, id, 1, &legacy);
        bind_output(registry, id, 4, &current);
    }
}

int main(void) {
    static const struct wl_registry_listener events = {.global = global};
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) return 1;
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &events, NULL);
    if (wl_display_roundtrip(display) < 0 || !shm) return 1;
    if (wl_display_roundtrip(display) < 0 || legacy.geometry != 1 || legacy.mode != 1 ||
        current.done != 1) return 1;
    wl_output_release(current.output);
    wl_output_destroy(legacy.output);
    fprintf(stderr, "wlcheck: output v1 and v4 SRV-1 1280x800 scale 1\n");
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    const char *tmp = getenv("TMPDIR");
    struct stat st;
    char path[256];
    if (!runtime || !tmp || strcmp(tmp, runtime) || strncmp(runtime, "/fat/tmp/wl-run-", sizeof("/fat/tmp/wl-run-") - 1) ||
        lstat(runtime, &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 07777) != 0700) return 1;
    fprintf(stderr, "wlcheck: owner-only runtime verified\n");
    int n = snprintf(path, sizeof(path), "%s/reject-XXXXXX", runtime);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    int fd = mkstemp(path);
    if (fd < 0 || unlink(path) || ftruncate(fd, 4096)) return 1;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 4096);
    close(fd);
    if (!pool || !wl_shm_pool_create_buffer(pool, 0, 64, 16, 64, WL_SHM_FORMAT_XRGB8888))
        return 1;
    const struct wl_interface *interface = NULL;
    if (wl_display_roundtrip(display) >= 0 ||
        wl_display_get_protocol_error(display, &interface, NULL) != WL_SHM_ERROR_INVALID_STRIDE ||
        interface != &wl_shm_pool_interface) return 1;
    wl_display_disconnect(display);
    /* Leave a second lease behind on process exit. The next bridge must
     * collect it, while this launch's own directory is still in use. */
    struct runtime interrupted;
    if (runtime_create(&interrupted) || runtime_record(&interrupted, getpid()) ||
        lstat(runtime, &st)) return 1;
    fprintf(stderr, "wlcheck: left interrupted runtime for next bridge\n");
    fprintf(stderr, "wlcheck: rejected short stride\n");
    return 0;
}
