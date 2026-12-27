/* One private Wayland seat. Forward the receiver's descriptor directly to
 * the source. No payload is buffered here or written to the clipboard. */
#include "drag.h"
#include <string.h>
#include <unistd.h>

typedef struct wl_resource Resource;
typedef struct wl_client Client;
#define COPY WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY
#define ACTIONS (COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE | WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)

static struct {
    Resource *origin;
    uint32_t serial, time;
    int moved;
    wl_fixed_t x, y;
} grab;

static struct {
    Resource *device, *source, *target, *offer;
    uint32_t serial, action;
    int accepted, dropped;
} drag;

static int modern(Resource *r) { return r && wl_resource_get_version(r) >= 3; }
int drag_active(void) { return drag.device && !drag.dropped; }

static void leave(void) {
    if (drag.target && !drag.dropped) {
        wl_data_device_send_leave(drag.device);
        if (drag.source && drag.accepted) wl_data_source_send_target(drag.source, NULL);
        if (modern(drag.source) && drag.action) wl_data_source_send_action(drag.source, 0);
    }
    drag.target = drag.offer = NULL;
    drag.accepted = drag.action = 0;
}

static void end(int success) {
    leave();
    if (drag.source) {
        if (!success) wl_data_source_send_cancelled(drag.source);
        else if (modern(drag.source)) wl_data_source_send_dnd_finished(drag.source);
    }
    memset(&drag, 0, sizeof(drag));
}

void drag_cancel(void) {
    grab.origin = NULL;
    if (drag_active()) end(0);
}

void drag_forget(Resource *r) {
    if (!r) return;
    if (grab.origin == r) grab.origin = NULL;
    if (drag.source == r) {
        drag.source = NULL;
        end(0);
    } else if (drag.device == r) {
        drag.target = NULL;
        end(0);
    } else if (drag.target == r) {
        end(0);
    }
}

static int offered(const char *type) {
    if (!type || !drag.source) return 0;
    const struct source *s = wl_resource_get_user_data(drag.source);
    for (unsigned i = 0; i < s->count; ++i)
        if (!strcmp(type, s->mime[i])) return 1;
    return 0;
}

static void accept(Client *c, Resource *r, uint32_t serial, const char *type) {
    if (r != drag.offer || !drag_active() || serial != drag.serial) return;
    drag.accepted = offered(type);
    wl_data_source_send_target(drag.source, drag.accepted ? type : NULL);
}

static void receive(Client *c, Resource *r, const char *type, int fd) {
    if (r == drag.offer && offered(type)) wl_data_source_send_send(drag.source, type, fd);
    close(fd);
}

static void finish(Client *c, Resource *r) {
    if (r != drag.offer || !drag.dropped || !drag.accepted || !drag.action) {
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_FINISH, "no accepted drop");
        return;
    }
    end(1);
}

static uint32_t source_actions(void) {
    const struct source *s = wl_resource_get_user_data(drag.source);
    return modern(drag.source) ? s->actions : COPY;
}

static void negotiate(uint32_t mask) {
    /* Copy is the only non-destructive operation supported by the bridge. */
    uint32_t action = source_actions() & mask & COPY;
    if (drag.action == action) return;
    drag.action = action;
    if (modern(drag.source)) wl_data_source_send_action(drag.source, action);
    if (modern(drag.offer)) wl_data_offer_send_action(drag.offer, action);
}

static void actions(Client *c, Resource *r, uint32_t mask, uint32_t preferred) {
    if (r != drag.offer || drag.dropped) return;
    if (mask & ~ACTIONS)
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION_MASK, "unknown actions");
    else if ((preferred & ~mask) || (preferred & (preferred - 1)))
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION, "invalid preference");
    else negotiate(mask);
}

void drag_source_actions(Client *c, Resource *r, uint32_t mask) {
    struct source *s = wl_resource_get_user_data(r);
    if (mask & ~ACTIONS)
        wl_resource_post_error(r, WL_DATA_SOURCE_ERROR_INVALID_ACTION_MASK, "unknown actions");
    else if (s->has_actions || s->used)
        wl_resource_post_error(r, WL_DATA_SOURCE_ERROR_INVALID_SOURCE, "actions already set");
    else {
        s->actions = mask;
        s->has_actions = 1;
    }
}

static void forget_offer(Resource *r) {
    if (r != drag.offer) return;
    if (drag.dropped) end(!modern(r));
    else {
        drag.offer = NULL;
        drag.accepted = 0;
    }
}

static void destroy(Client *c, Resource *r) { wl_resource_destroy(r); }

void drag_motion(Resource *target, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    static const struct wl_data_offer_interface impl = {
        .accept = accept, .receive = receive, .destroy = destroy,
        .finish = finish, .set_actions = actions
    };
    if (!drag_active()) {
        if (grab.origin) {
            grab.x = x;
            grab.y = y;
            grab.time = time;
            grab.moved = 1;
        }
        return;
    }
    if (target == drag.target) {
        if (target) wl_data_device_send_motion(drag.device, time, x, y);
        return;
    }
    leave();
    if (!target) return;
    Client *client = wl_resource_get_client(drag.device);
    if (wl_resource_get_client(target) != client) return;
    if (drag.source) {
        const struct source *s = wl_resource_get_user_data(drag.source);
        Resource *offer = wl_resource_create(client, &wl_data_offer_interface,
                                             wl_resource_get_version(drag.device), 0);
        if (!offer) { wl_client_post_no_memory(client); end(0); return; }
        drag.offer = offer;
        wl_resource_set_implementation(offer, &impl, NULL, forget_offer);
        wl_data_device_send_data_offer(drag.device, offer);
        for (unsigned i = 0; i < s->count; ++i) wl_data_offer_send_offer(offer, s->mime[i]);
        if (modern(offer)) wl_data_offer_send_source_actions(offer, source_actions());
        else negotiate(COPY);
    }
    drag.target = target;
    drag.serial = wl_display_next_serial(wl_client_get_display(client));
    wl_data_device_send_enter(drag.device, drag.serial, target, x, y, drag.offer);
}

void drag_grab(Resource *origin, uint32_t serial, wl_fixed_t x, wl_fixed_t y) {
    drag_cancel();
    grab.origin = origin;
    grab.serial = serial;
    grab.moved = 0;
    grab.x = x;
    grab.y = y;
}

void drag_start(Client *c, Resource *device, Resource *source, Resource *origin,
                Resource *icon, uint32_t serial) {
    struct source *s = source ? wl_resource_get_user_data(source) : NULL;
    if (s && s->used) {
        wl_resource_post_error(device, WL_DATA_DEVICE_ERROR_USED_SOURCE, "source already in use");
        return;
    }
    if (s) s->used = 1;
    if (!serial || !grab.origin || origin != grab.origin || serial != grab.serial || drag_active()) {
        if (source) wl_data_source_send_cancelled(source);
        return;
    }
    if (icon && !drag_claim_icon(icon)) {
        wl_resource_post_error(device, WL_DATA_DEVICE_ERROR_ROLE, "drag icon already has a role");
        return;
    }
    if (drag.dropped) end(0);
    drag.device = device;
    drag.source = source;
    grab.serial = 0;
    drag_motion(origin, 0, grab.x, grab.y);
    /* A toolkit may start the drag asynchronously after crossing its
     * threshold. Replay the latest motion so it can negotiate a drop
     * even if the pointer has already come to rest. */
    if (drag_active() && grab.moved)
        drag_motion(origin, grab.time, grab.x, grab.y);
}

void drag_release(void) {
    grab.origin = NULL;
    if (!drag_active()) return;
    if (!drag.target || (drag.source && (!drag.offer || !drag.action ||
        (modern(drag.offer) && !drag.accepted)))) {
        end(0);
        return;
    }
    wl_data_device_send_drop(drag.device);
    drag.dropped = 1;
    if (modern(drag.source)) wl_data_source_send_dnd_drop_performed(drag.source);
    if (!drag.source) end(1);
    /* Keep the offer alive for receive requests sent after the drop. */
}
