#ifndef SRVROS_WAYLAND_SUBSURFACE_H
#define SRVROS_WAYLAND_SUBSURFACE_H

/* Direct children of a native toplevel share its frame. The parent's
 * pending stack includes the parent itself so place_below works too. */
static int stack_index(struct view **stack, int count, struct view *layer) {
    for (int i = 0; i < count; i++) if (stack[i] == layer) return i;
    return -1;
}

static void stack_remove(struct view **stack, int *count, struct view *layer) {
    int i = stack_index(stack, *count, layer);
    if (i < 0) return;
    --*count;
    memmove(stack + i, stack + i + 1, (*count - i) * sizeof(*stack));
}

static void sub_detach(struct view *v) {
    struct view *parent = v->sub_parent;
    if (parent) {
        stack_remove(parent->stack, &parent->count, v);
        stack_remove(parent->pending_stack, &parent->pending_count, v);
        parent->app.dirty = 1;
        v->sub_parent = NULL;
    }
    if (host.hover == v) pointer_leave();
    drag_forget(v->surface);
    outputs_map(&host.outputs, v - host.views, NULL, NULL);
    if (v->cached_frame) wl_resource_destroy(v->cached_frame);
    if (v->submitted) wl_resource_destroy(v->submitted);
    free(v->cache);
    free(v->image);
    v->image = v->cache = NULL;
    v->cached = v->cached_input = 0;
    v->x = v->y = 0;
    v->root = v;
}

/* Copy at child commit, not at parent commit. The client can reuse its
 * shared buffer as soon as we send release. */
static void sub_apply(struct view *v) {
    if (!v->sub_parent) return;
    if (v->cached) {
        free(v->image);
        v->image = v->cache;
        v->cache = NULL;
        v->cached = 0;
        v->current = v->cache_state;
        v->raw_width = v->cache_w;
        v->raw_height = v->cache_h;
        v->alpha = v->cache_alpha;
        if (v->image) buffer_size(v->current, v->raw_width, v->raw_height, &v->width, &v->height);
        outputs_map(&host.outputs, v - host.views, v->image ? v->surface : NULL,
                    v->image ? &v->root->output : NULL);
    }
    if (v->cached_input) {
        v->input = v->cache_input;
        v->cached_input = 0;
    }
    if (v->cached_frame) {
        v->submitted = v->cached_frame;
        v->cached_frame = NULL;
        wl_resource_set_user_data(v->submitted, &v->submitted);
    }
    v->root->app.dirty = 1;
}

static void sub_commit(Client *c, struct view *v) {
    if (!v->sub_parent) return;
    if (v->frame && (v->submitted || v->cached_frame)) {
        wl_client_post_implementation_error(c, "subsurface frame still pending");
        return;
    }
    if (v->attachment) {
        struct wl_shm_buffer *b = wl_shm_buffer_get(v->attachment);
        uint32_t w = wl_shm_buffer_get_width(b), h = wl_shm_buffer_get_height(b);
        int stride = wl_shm_buffer_get_stride(b);
        uint32_t width, height;
        if (!w || !h || w > DESK_MAX_WIDTH || h > DESK_MAX_HEIGHT || stride < (int)w * 4 ||
            buffer_size(v->pending, w, h, &width, &height)) {
            wl_resource_post_error(v->surface, WL_SURFACE_ERROR_INVALID_SIZE, "invalid subsurface");
            return;
        }
        uint32_t *pixels = realloc(v->cache, w * h * 4);
        if (!pixels) { wl_client_post_no_memory(c); return; }
        v->cache = pixels;
        v->cache_w = w;
        v->cache_h = h;
        v->cache_alpha = wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_ARGB8888;
        v->cache_state = v->pending;
        v->cached = 1;
        wl_shm_buffer_begin_access(b);
        const uint8_t *data = wl_shm_buffer_get_data(b);
        for (uint32_t y = 0; y < h; y++)
            memcpy(pixels + y * w, data + (size_t)y * stride, w * 4);
        wl_shm_buffer_end_access(b);
        wl_buffer_send_release(v->attachment);
        detach(&v->destroyed, NULL);
    } else if (v->unmap) {
        free(v->cache);
        v->cache = NULL;
        v->cached = 1;
        v->unmap = 0;
    }
    if (v->input_changed) {
        v->cache_input = v->next_input;
        v->input_changed = 0;
        v->cached_input = 1;
    }
    if (v->frame) {
        v->cached_frame = v->frame;
        v->frame = NULL;
        wl_resource_set_user_data(v->cached_frame, &v->cached_frame);
    }
    if (v->desync) sub_apply(v);
}

static void sub_parent_commit(struct view *v) {
    if (!v->pending_count) return;
    v->count = v->pending_count;
    memcpy(v->stack, v->pending_stack, v->count * sizeof(*v->stack));
    for (int i = 0; i < v->count; i++) {
        struct view *child = v->stack[i];
        if (child == v) continue;
        child->x = child->next_x;
        child->y = child->next_y;
        sub_apply(child);
    }
}

static void sub_position(Client *c, Resource *r, int32_t x, int32_t y) {
    struct view *v = lookup(r);
    /* Positions farther away are already completely outside this canvas. */
    v->next_x = x < -DESK_MAX_WIDTH ? -DESK_MAX_WIDTH : x > DESK_MAX_WIDTH ? DESK_MAX_WIDTH : x;
    v->next_y = y < -DESK_MAX_HEIGHT ? -DESK_MAX_HEIGHT : y > DESK_MAX_HEIGHT ? DESK_MAX_HEIGHT : y;
}

static void sub_order(Resource *r, Resource *sibling, int above) {
    struct view *v = lookup(r), *other = lookup(sibling), *p = v->sub_parent;
    if (!p) return;
    if (!other || other == v || (other != p && other->sub_parent != p)) {
        wl_resource_post_error(r, WL_SUBSURFACE_ERROR_BAD_SURFACE, "invalid sibling");
        return;
    }
    stack_remove(p->pending_stack, &p->pending_count, v);
    int pos = stack_index(p->pending_stack, p->pending_count, other) + above;
    memmove(p->pending_stack + pos + 1, p->pending_stack + pos,
            (p->pending_count - pos) * sizeof(*p->pending_stack));
    p->pending_stack[pos] = v;
    ++p->pending_count;
}

static void sub_above(Client *c, Resource *r, Resource *other) { sub_order(r, other, 1); }
static void sub_below(Client *c, Resource *r, Resource *other) { sub_order(r, other, 0); }
static void sub_sync(Client *c, Resource *r) { lookup(r)->desync = 0; }
static void sub_desync(Client *c, Resource *r) {
    struct view *v = lookup(r);
    v->desync = 1;
    sub_apply(v);
}

static void sub_destroy(Client *c, Resource *r) {
    sub_detach(lookup(r));
    wl_resource_destroy(r);
}

static void get_subsurface(Client *c, Resource *r, uint32_t id, Resource *surface, Resource *parent) {
    static const struct wl_subsurface_interface impl = {
        .destroy = sub_destroy, .set_position = sub_position, .place_above = sub_above,
        .place_below = sub_below, .set_sync = sub_sync, .set_desync = sub_desync
    };
    struct view *v = lookup(surface), *p = lookup(parent);
    if (!v || !p || v == p || v->sub || v->xdg || v->drag_icon || v->cursor ||
        !p->top || p->pending_count >= MAX_SURFACES) {
        wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "expected a free surface and toplevel parent");
        return;
    }
    if (!create(c, id, &wl_subsurface_interface, &impl, &v->sub)) return;
    /* A new desynchronized child can paint before the first parent
     * commit. Only explicit position and stacking changes wait for it. */
    if (!p->count) p->stack[p->count++] = p;
    p->stack[p->count++] = v;
    if (!p->pending_count) p->pending_stack[p->pending_count++] = p;
    p->pending_stack[p->pending_count++] = v;
    v->sub_parent = v->root = p;
    v->desync = v->next_x = v->next_y = 0;
}
#endif
