#ifndef SRVROS_WAYLAND_POSITIONER_H
#define SRVROS_WAYLAND_POSITIONER_H

/* xdg-shell v1 positioners are copied at get_popup time. Bound the result
 * to the native canvas, including for submenus anchored to another popup. */
struct positioner {
    int32_t w, h, x, y, width, height, dx, dy;
    uint32_t anchor, gravity, constraints;
};

static void invalid_position(Resource *r) {
    wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid popup positioner");
}

static void position_size(Client *c, Resource *r, int32_t w, int32_t h) {
    struct positioner *p = wl_resource_get_user_data(r);
    if (w <= 0 || h <= 0 || w > DESK_MAX_WIDTH || h > DESK_MAX_HEIGHT)
        return invalid_position(r);
    p->w = w;
    p->h = h;
}

static void position_rect(Client *c, Resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    struct positioner *p = wl_resource_get_user_data(r);
    if (w <= 0 || h <= 0) return invalid_position(r);
    p->x = x;
    p->y = y;
    p->width = w;
    p->height = h;
}

static void position_offset(Client *c, Resource *r, int32_t x, int32_t y) {
    struct positioner *p = wl_resource_get_user_data(r);
    p->dx = x;
    p->dy = y;
}

static void position_anchor(Client *c, Resource *r, uint32_t anchor) {
    struct positioner *p = wl_resource_get_user_data(r);
    if (anchor > XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT) return invalid_position(r);
    p->anchor = anchor;
}

static void position_gravity(Client *c, Resource *r, uint32_t gravity) {
    struct positioner *p = wl_resource_get_user_data(r);
    if (gravity > XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT) return invalid_position(r);
    p->gravity = gravity;
}

static void position_constraints(Client *c, Resource *r, uint32_t mask) {
    struct positioner *p = wl_resource_get_user_data(r);
    if (mask & ~63u) return invalid_position(r);
    p->constraints = mask;
}

static void position_free(Resource *r) { free(wl_resource_get_user_data(r)); }

static void positioner(Client *c, Resource *r, uint32_t id) {
    static const struct xdg_positioner_interface impl = {
        .destroy = destroy, .set_size = position_size, .set_anchor_rect = position_rect,
        .set_offset = position_offset, .set_anchor = position_anchor, .set_gravity = position_gravity,
        .set_constraint_adjustment = position_constraints
    };
    struct positioner *p = calloc(1, sizeof(*p));
    Resource *pos = p ? wl_resource_create(c, &xdg_positioner_interface, 1, id) : NULL;
    if (!pos) { free(p); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(pos, &impl, p, position_free);
}

static int place_axis(const struct positioner *p, int vertical, int origin, int extent, uint32_t *configured) {
    /* Anchor and gravity share the same enumeration. */
    static const int direction[2][9] = {
        {0, 0, 0, -1, 1, -1, -1, 1, 1},
        {0, -1, 1, 0, 0, -1, 1, -1, 1}
    };
    int anchor = direction[vertical][p->anchor], gravity = direction[vertical][p->gravity];
    int64_t start = (int64_t)origin + (vertical ? p->y : p->x);
    int64_t offset = vertical ? p->dy : p->dx;
    int64_t length = vertical ? p->height : p->width, size = vertical ? p->h : p->w;
    int64_t at = start + length * (anchor + 1) / 2 + offset - size * (1 - gravity) / 2;
    if ((at < 0 || at + size > extent) &&
        (p->constraints & (XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X << vertical))) {
        int64_t flip = start + length * (1 - anchor) / 2 - offset - size * (1 + gravity) / 2;
        if (flip >= 0 && flip + size <= extent) at = flip;
    }
    /* Prefer a complete flip, then sliding, then resizing. Constrain the
     * remaining result to the native canvas even for extreme offsets. */
    if (p->constraints & (XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X << vertical)) {
        if (at + size > extent) at = extent - size;
        if (at < 0) at = 0;
    }
    if (extent > 0 && (p->constraints & (XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_X << vertical))) {
        if (at < 0 && at + size > 0) { size += at; at = 0; }
        if (at >= 0 && at < extent && at + size > extent) size = extent - at;
        if (size > extent) size = extent;
    }
    *configured = (uint32_t)size;
    if (at + size > extent) at = extent - size;
    return at < 0 ? 0 : (int)at;
}

#endif
