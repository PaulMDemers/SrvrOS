/* Reject a row that fits in the mapping but is too short for XRGB8888. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

static struct wl_shm *shm;

static void global(void *data, struct wl_registry *registry, uint32_t id,
                   const char *name, uint32_t version) {
    if (!strcmp(name, "wl_shm"))
        shm = wl_registry_bind(registry, id, &wl_shm_interface, 1);
}

int main(void) {
    static const struct wl_registry_listener events = {.global = global};
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) return 1;
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &events, NULL);
    if (wl_display_roundtrip(display) < 0 || !shm) return 1;
    char path[] = "/fat/tmp/reject-XXXXXX";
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
    fprintf(stderr, "wlcheck: rejected short stride\n");
    return 0;
}
