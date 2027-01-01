#ifndef SRVROS_WAYLAND_POINTER_IMAGE_H
#define SRVROS_WAYLAND_POINTER_IMAGE_H

static int image_offset(int64_t value) {
    return value < -DESK_BITMAP_LIMIT ? -DESK_BITMAP_LIMIT :
           value > DESK_BITMAP_LIMIT ? DESK_BITMAP_LIMIT : (int)value;
}

/* Cursor and icon surfaces do not own windows. Snapshot logical pixels
 * before release, including when the client commits before assigning a role. */
static void image_commit(Client *c, struct view *v) {
    if (v->unmap) {
        free(v->bitmap);
        v->bitmap = NULL;
        v->unmap = 0;
        v->revision = ++host.image_serial;
    }
    if (!v->attachment) return;
    struct wl_shm_buffer *b = wl_shm_buffer_get(v->attachment);
    uint32_t w = wl_shm_buffer_get_width(b), h = wl_shm_buffer_get_height(b);
    int stride = wl_shm_buffer_get_stride(b);
    uint32_t width, height;
    free(v->bitmap);
    v->bitmap = NULL;
    if (w && h && w <= DESK_MAX_WIDTH && h <= DESK_MAX_HEIGHT && stride >= (int)w * 4 &&
        !buffer_size(v->pending, w, h, &width, &height) &&
        width <= DESK_BITMAP_LIMIT && height <= DESK_BITMAP_LIMIT) {
        v->bitmap = malloc(width * height * sizeof(*v->bitmap));
        if (!v->bitmap) { wl_client_post_no_memory(c); return; }
        v->bitmap_w = width;
        v->bitmap_h = height;
        uint32_t opaque = wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_XRGB8888 ? 0xff000000u : 0;
        wl_shm_buffer_begin_access(b);
        const uint8_t *base = wl_shm_buffer_get_data(b);
        for (unsigned y = 0; y < height; y++) for (unsigned x = 0; x < width; x++) {
            unsigned off = buffer_offset(v->pending, w, h, x, y);
            uint32_t pixel;
            memcpy(&pixel, base + (size_t)(off / w) * stride + (off % w) * 4, 4);
            v->bitmap[y * width + x] = pixel | opaque;
        }
        wl_shm_buffer_end_access(b);
    }
    v->offset_x = image_offset((int64_t)v->offset_x + v->attach_x);
    v->offset_y = image_offset((int64_t)v->offset_y + v->attach_y);
    v->revision = ++host.image_serial;
    wl_buffer_send_release(v->attachment);
    detach(&v->destroyed, NULL);
}

/* Keep one upload in flight per window. Superseding it starts at pixel
 * zero with a fresh serial, so deskd never mixes different commits. */
static void send_cursor(struct view *v) {
    if (!v->app.generation || v->app.closing) return;
    int active = host.hover && host.hover->root == v;
    int dragging = active && host.pressed && drag_active();
    struct view *image = dragging ? host.icon : active ? host.cursor : NULL;
    if (image && !image->bitmap) image = NULL;
    unsigned shape = dragging ? DESK_SHAPE_DRAG : image ? DESK_SHAPE_BITMAP : v->pointer_shape;
    uint64_t revision = image ? image->revision : 0;
    if (shape == v->sent_shape && revision == v->sent_revision &&
        (!shape || v->shape_generation == v->app.generation) && !v->upload_serial) return;
    struct desk_packet p = desk_packet_new(DESK_WINDOW_REQUEST);
    p.window = v->app.window;
    p.generation = v->app.generation;
    p.value = shape;
    if (!image) {
        p.width = DESK_WINDOW_CURSOR;
        if (desk_send(v->app.server, &p)) return;
    } else {
        if (!v->upload_serial || v->upload_revision != revision ||
            v->upload_generation != p.generation) {
            v->upload_serial = ++host.image_serial;
            v->upload_revision = revision;
            v->upload_generation = p.generation;
            v->upload_offset = 0;
        }
        p.width = DESK_WINDOW_BITMAP;
        p.serial = v->upload_serial;
        p.x = image->offset_x;
        p.y = image->offset_y;
        unsigned length = image->bitmap_w * image->bitmap_h;
        for (int budget = 12; v->upload_offset < length; budget--) {
            if (!budget) return;
            struct desk_pointer_chunk chunk = {.width = image->bitmap_w, .height = image->bitmap_h};
            unsigned count = length - v->upload_offset;
            if (count > DESK_BITMAP_CHUNK) count = DESK_BITMAP_CHUNK;
            memcpy(chunk.pixels, image->bitmap + v->upload_offset, count * sizeof(uint32_t));
            memcpy(p.text, &chunk, sizeof(chunk));
            p.height = v->upload_offset;
            if (desk_send(v->app.server, &p)) return;
            v->upload_offset += count;
        }
    }
    v->upload_serial = 0;
    v->sent_shape = shape;
    v->sent_revision = revision;
    v->shape_generation = p.generation;
}
#endif
