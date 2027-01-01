#include <stdio.h>
#include <stdlib.h>
#include <wayland-server.h>
#include <srvros/gfx.h>
#include <srvros/sys.h>
#include "outputs.h"

/* Project the same half-open edges as deskd, including fractional desktop
 * scales. Keep connector identities stable when intermediate slots disappear. */
int framebuffer_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                        const struct desk_output_view *view) {
    struct gfx_info info = {0};
    if (gfx_info(&info) || !info.width || !info.height ||
        info.width > INT32_MAX || info.height > INT32_MAX) return -1;
    if (!scale)
        scale = info.scale_num == 2 && info.scale_den == 1 &&
                info.width >= 1280 && info.height >= 960 ? 2 : 1;
    int known = view->canvas_width > 0 && view->canvas_height > 0;
    int width = known ? view->canvas_width : 1 + (info.width - 1) / scale;
    int height = known ? view->canvas_height : 1 + (info.height - 1) / scale;
    if (!(info.flags & GFX_FLAG_LIVE_OUTPUTS) || !info.layout.outputs[0].width) {
        layout[0] = (struct monitor){.id=1, .intersects=1, .width=width, .height=height};
        return 1;
    }
    int count = 0;
    for (unsigned slot = 0; slot < MAX_OUTPUTS; slot++) {
        const struct srv_display_rect *r = &info.layout.outputs[slot];
        if (!r->width && !r->height) continue;
        if (!r->width || !r->height || r->x >= info.width || r->y >= info.height ||
            r->width > info.width - r->x || r->height > info.height - r->y) return -1;
        int x = (uint64_t)r->x * width / info.width;
        int y = (uint64_t)r->y * height / info.height;
        int right = (uint64_t)(r->x + r->width) * width / info.width;
        int bottom = (uint64_t)(r->y + r->height) * height / info.height;
        if (right <= x || bottom <= y) return -1;
        int intersects = known && view->width > 0 && view->height > 0 &&
            view->x < right && view->y < bottom &&
            (int64_t)view->x + view->width > x && (int64_t)view->y + view->height > y;
        layout[count++] = (struct monitor){slot + 1, x, y, right - x, bottom - y, intersects};
    }
    return count;
}

#ifdef __SRVROS__
int desktop_outputs(struct monitor layout[MAX_OUTPUTS], uint32_t scale,
                    const struct desk_output_view *view) {
    return framebuffer_outputs(layout, scale, view);
}
#endif

struct output {
    struct monitor info;
    struct wl_list link, bindings;
    struct wl_global *global;
    struct outputs *owner;
    int64_t removed_until;
    int member[MAX_SURFACES];
};

static void membership(struct output *output, int slot, int mapped) {
    struct wl_resource *surface = output->owner->mapped[slot];
    const struct desk_output_view *view = output->owner->windows[slot];
    const struct monitor *m = &output->info;
    int intersects = m->intersects;
    if (view && view->width > 0 && view->height > 0)
        intersects = view->x < m->x + m->width && view->y < m->y + m->height &&
            (int64_t)view->x + view->width > m->x && (int64_t)view->y + view->height > m->y;
    int enter = mapped && surface && intersects && !output->removed_until;
    if (output->member[slot] == enter) return;
    output->member[slot] = enter;
    struct wl_resource *r;
    wl_resource_for_each(r, &output->bindings) {
        if (enter) wl_surface_send_enter(surface, r);
        else wl_surface_send_leave(surface, r);
    }
}

static void update_membership(struct output *output, int mapped) {
    for (int i = 0; i < MAX_SURFACES; i++) membership(output, i, mapped);
}

void outputs_map(struct outputs *outputs, int slot, struct wl_resource *surface,
                 const struct desk_output_view *view) {
    if (outputs->mapped[slot] == surface) return;
    struct output *output;
    wl_list_for_each(output, &outputs->monitors, link) membership(output, slot, 0);
    outputs->mapped[slot] = surface;
    outputs->windows[slot] = view;
    wl_list_for_each(output, &outputs->monitors, link) membership(output, slot, 1);
}

static void report(struct wl_resource *r, const struct monitor *m, const struct monitor *previous) {
    int version = wl_resource_get_version(r);
    int moved = !previous || previous->x != m->x || previous->y != m->y;
    int resized = !previous || previous->width != m->width || previous->height != m->height;
    if (!moved && !resized) return;
    if (moved)
        wl_output_send_geometry(r, m->x, m->y, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN,
                                "SrvrOS", "Desktop", WL_OUTPUT_TRANSFORM_NORMAL);
    if (!previous) {
        if (version >= WL_OUTPUT_NAME_SINCE_VERSION) {
            char name[24];
            snprintf(name, sizeof(name), "SRV-%u", m->id);
            wl_output_send_name(r, name);
        }
        if (version >= WL_OUTPUT_DESCRIPTION_SINCE_VERSION)
            wl_output_send_description(r, "SrvrOS desktop");
        if (version >= WL_OUTPUT_SCALE_SINCE_VERSION) wl_output_send_scale(r, 1);
    }
    if (resized)
        wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                            m->width, m->height, 0);
    if (version >= WL_OUTPUT_DONE_SINCE_VERSION) wl_output_send_done(r);
}

static void unbind(struct wl_resource *r) {
    wl_list_remove(wl_resource_get_link(r));
}

static void release(struct wl_client *client, struct wl_resource *r) {
    wl_resource_destroy(r);
}

static void bind_output(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    static const struct wl_output_interface impl = {.release = release};
    struct output *output = data;
    struct wl_resource *r = wl_resource_create(client, &wl_output_interface, version, id);
    if (!r) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(r, &impl, NULL, unbind);
    wl_list_insert(&output->bindings, wl_resource_get_link(r));
    if (output->removed_until) return;
    report(r, &output->info, NULL);
    for (int i = 0; i < MAX_SURFACES; i++)
        if (output->member[i]) wl_surface_send_enter(output->owner->mapped[i], r);
}

static void dispose(struct output *output) {
    /* An old binding may outlive the global. Leave it inert and releasable. */
    struct wl_resource *r, *next;
    wl_resource_for_each_safe(r, next, &output->bindings) {
        wl_list_remove(wl_resource_get_link(r));
        wl_list_init(wl_resource_get_link(r));
    }
    wl_global_destroy(output->global);
    wl_list_remove(&output->link);
    free(output);
}

void outputs_finish(struct outputs *outputs) {
    struct output *output, *next;
    wl_list_for_each_safe(output, next, &outputs->monitors, link) dispose(output);
}

static int valid(const struct monitor *layout, int count) {
    if (count < 0 || count > (int)MAX_OUTPUTS) return 0;
    for (int i = 0; i < count; i++) {
        const struct monitor *m = &layout[i];
        if (!m->id || (m->intersects != 0 && m->intersects != 1) ||
            m->width <= 0 || m->height <= 0 ||
            m->x > INT32_MAX - m->width || m->y > INT32_MAX - m->height) return 0;
        for (int j = 0; j < i; j++)
            if (layout[j].id == m->id) return 0;
    }
    return 1;
}

int outputs_refresh(struct outputs *outputs, struct wl_display *display, uint32_t scale, int force) {
    int64_t now = srv_monotonic_us();
    if (!force && now < outputs->next_poll) return 0;
    struct output *output, *next;
    wl_list_for_each_safe(output, next, &outputs->monitors, link)
        if (output->removed_until && now >= output->removed_until) dispose(output);

    struct monitor layout[MAX_OUTPUTS] = {0};
    int count = desktop_outputs(layout, scale, &outputs->view);
    /* Keep the last complete snapshot on transient failures. */
    int initial = !outputs->next_poll;
    outputs->next_poll = now + 100000;
    if (!valid(layout, count)) return initial ? -1 : 0;
    int present[MAX_OUTPUTS] = {0};
    wl_list_for_each(output, &outputs->monitors, link) {
        if (output->removed_until) continue;
        int i = 0;
        while (i < count && layout[i].id != output->info.id) i++;
        if (i == count) {
            update_membership(output, 0);
            wl_global_remove(output->global);
            /* Allow registry binds already in flight to complete. */
            output->removed_until = now + 5000000;
            continue;
        }
        present[i] = 1;
        struct wl_resource *r;
        wl_resource_for_each(r, &output->bindings) report(r, &layout[i], &output->info);
        output->info = layout[i];
        update_membership(output, 1);
    }
    for (int i = 0; i < count; i++) {
        if (present[i]) continue;
        output = calloc(1, sizeof(*output));
        if (!output) return -1;
        output->owner = outputs;
        output->info = layout[i];
        wl_list_init(&output->bindings);
        update_membership(output, 1);
        output->global = wl_global_create(display, &wl_output_interface, 4, output, bind_output);
        if (!output->global) {
            free(output);
            return -1;
        }
        wl_list_insert(&outputs->monitors, &output->link);
    }
    return 0;
}
