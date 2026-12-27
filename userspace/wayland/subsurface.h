#ifndef SRVROS_WAYLAND_SUBSURFACE_H
#define SRVROS_WAYLAND_SUBSURFACE_H

/* Descendants share their native root's frame. Each parent's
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

/* A single z-order traversal supplies drawing and hit testing. Offsets
 * are local to the immediate parent. Only the native canvas clips a
 * descendant, but an unmapped ancestor hides its entire subtree. */
static void collect_layers(struct view *v, struct view **layers, int *count, int visible) {
    visible = visible && v->image && !v->dismissed;
    if (v->sub_parent) {
        v->x = v->sub_parent->x + v->local_x;
        v->y = v->sub_parent->y + v->local_y;
        outputs_map(&host.outputs, v - host.views, visible ? v->surface : NULL,
                    visible ? &v->root->output : NULL);
        if (!visible && host.hover == v) pointer_leave();
    }
    if (!v->count && visible) layers[(*count)++] = v;
    for (int i = 0; i < v->count; i++) {
        struct view *child = v->stack[i];
        if (child != v) collect_layers(child, layers, count, visible);
        else if (visible) layers[(*count)++] = v;
    }
}

static int surface_layers(struct view *v, struct view **layers) {
    int count = 0;
    for (; v && !v->dismissed; v = v->child)
        collect_layers(v, layers, &count, 1);
    return count;
}

static int synchronized(struct view *v) {
    for (; v->sub_parent; v = v->sub_parent) if (!v->desync) return 1;
    return 0;
}

static void sub_detach(struct view *v) {
    FOR_VIEWS(child) if (child->sub_parent == v) sub_detach(child);
    struct view *parent = v->sub_parent;
    if (parent) {
        stack_remove(parent->stack, &parent->count, v);
        stack_remove(parent->pending_stack, &parent->pending_count, v);
        stack_remove(parent->latched_stack, &parent->latched_count, v);
        /* Once the stack contains only the parent, let subsequent
         * single-layer commits use the damage fast path again. */
        if (parent->pending_count == 1)
            parent->count = parent->pending_count = parent->latched_count = 0;
        repaint_all(parent);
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
    v->cached = v->cached_input = v->cached_mapping = 0;
    v->x = v->y = v->local_x = v->local_y = 0;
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
        v->raw_width = v->cache_w;
        v->raw_height = v->cache_h;
        v->alpha = v->cache_alpha;
    }
    if (v->cached_mapping) {
        v->cached_mapping = 0;
        v->current = v->cache_state;
        if (v->image) buffer_size(v->current, v->raw_width, v->raw_height, &v->width, &v->height);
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
    repaint_all(v);
}

/* Child positions and sibling order belong to the parent commit. A
 * synchronized parent must not pick up later requests while it waits
 * for the ancestor which will actually publish that commit. */
static void latch_layout(struct view *v) {
    v->latched_count = v->pending_count;
    for (int i = 0; i < v->pending_count; i++) {
        struct view *child = v->latched_stack[i] = v->pending_stack[i];
        if (child == v) continue;
        child->latched_x = child->next_x;
        child->latched_y = child->next_y;
    }
}

static void apply_tree(struct view *v) {
    if (v->sub_parent) sub_apply(v);
    if (v->latched_count) {
        v->count = v->latched_count;
        memcpy(v->stack, v->latched_stack, v->count * sizeof(*v->stack));
        v->latched_count = 0;
        for (int i = 0; i < v->count; i++) {
            struct view *child = v->stack[i];
            if (child == v) continue;
            child->local_x = child->latched_x;
            child->local_y = child->latched_y;
        }
        repaint_all(v);
    }
    for (int i = 0; i < v->count; i++) {
        struct view *child = v->stack[i];
        if (child != v && synchronized(child)) apply_tree(child);
    }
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
        if (!w || !h || w > DESK_MAX_WIDTH || h > DESK_MAX_HEIGHT || stride < (int)w * 4) {
            wl_resource_post_error(v->surface, WL_SURFACE_ERROR_INVALID_SIZE, "invalid subsurface");
            return;
        }
        uint32_t *pixels = realloc(v->cache, w * h * 4);
        if (!pixels) { wl_client_post_no_memory(c); return; }
        v->cache = pixels;
        v->cache_w = w;
        v->cache_h = h;
        v->cache_alpha = wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_ARGB8888;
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
    if (v->cached ? v->cache != NULL : v->image != NULL) {
        uint32_t w = v->cached ? v->cache_w : v->raw_width;
        uint32_t h = v->cached ? v->cache_h : v->raw_height;
        uint32_t width, height;
        if (buffer_size(v->pending, w, h, &width, &height)) {
            wl_resource_post_error(v->surface, WL_SURFACE_ERROR_INVALID_SIZE, "invalid subsurface mapping");
            return;
        }
    }
    v->cached_mapping = 1;
    v->cache_state = v->pending;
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
    latch_layout(v);
    if (!synchronized(v)) apply_tree(v);
}

static void sub_parent_commit(struct view *v) {
    if (!v->pending_count) return;
    latch_layout(v);
    apply_tree(v);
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
    if (v->desync || !v->sub_parent) return;
    v->desync = 1;
    if (!synchronized(v)) {
        /* Descendants that were synchronized only by this ancestor
         * must flush their own cached commits on the same transition. */
        apply_tree(v);
        FOR_VIEWS(child) {
            if (!child->sub_parent || synchronized(child)) continue;
            for (struct view *p = child->sub_parent; p; p = p->sub_parent)
                if (p == v) { apply_tree(child); break; }
        }
    }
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
        (!p->top && !p->popup && !p->sub_parent) || p->pending_count >= MAX_SURFACES) {
        wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "expected a free surface and mapped role parent");
        return;
    }
    if (!create(c, id, &wl_subsurface_interface, &impl, &v->sub)) return;
    /* A new desynchronized child can paint before the first parent
     * commit. Only explicit position and stacking changes wait for it. */
    if (!p->count) p->stack[p->count++] = p;
    p->stack[p->count++] = v;
    if (!p->pending_count) p->pending_stack[p->pending_count++] = p;
    p->pending_stack[p->pending_count++] = v;
    if (p->latched_count) {
        p->latched_stack[p->latched_count++] = v;
        v->latched_x = v->latched_y = 0;
    }
    v->sub_parent = p;
    v->root = p->root;
    v->desync = v->next_x = v->next_y = 0;
}
#endif
