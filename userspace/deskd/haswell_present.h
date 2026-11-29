#ifndef DESKD_HASWELL_PRESENT_H
#define DESKD_HASWELL_PRESENT_H

#include <stdbool.h>
#include <srvros/desk_render.h>
#include <srvros/haswell_present.h>
#include <srvros/key_event.h>

static inline bool hsw_present_visibility_key(uint64_t ready_us, const struct srv_key_event *key) {
    return ready_us && key->time_us > ready_us && key->flags == SRV_KEY_DOWN_EVENT &&
           !(key->modifiers & (SRV_KEY_CTRL | SRV_KEY_ALT | SRV_KEY_META)) &&
           (key->codepoint == 'v' || key->codepoint == 'V');
}

struct hsw_present_queue {
    uint8_t dirty[HSW_PRESENT_HEIGHT], priority[HSW_PRESENT_HEIGHT];
    unsigned pending, next, priority_pending, priority_next;
};

/* The caller passes the compositor's already clipped damage rectangles. */
static inline void hsw_present_mark(struct hsw_present_queue *q, struct desk_rect r, bool priority) {
    if (r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        r.x >= (int)HSW_PRESENT_WIDTH || r.y >= (int)HSW_PRESENT_HEIGHT ||
        r.w > (int)HSW_PRESENT_WIDTH - r.x || r.h > (int)HSW_PRESENT_HEIGHT - r.y)
        return;
    unsigned first = (unsigned)r.x / HSW_PRESENT_SPAN_WORDS;
    unsigned last = (unsigned)(r.x + r.w - 1) / HSW_PRESENT_SPAN_WORDS;
    unsigned mask = ((2u << last) - 1) & ~((1u << first) - 1);
    for (int y = r.y; y < r.y + r.h; y++) {
        for(unsigned col=first;col<=last;col++) {
            unsigned bit=1u<<col;
            if(!(q->dirty[y]&bit)) q->pending++;
            if(priority && !(q->priority[y]&bit)) q->priority_pending++;
        }
        q->dirty[y] |= mask;
        if (priority) q->priority[y] |= mask;
    }
}

static inline void hsw_present_damage(struct hsw_present_queue *q, struct desk_rect r) {
    hsw_present_mark(q,r,false);
}

static inline unsigned hsw_present_select(const struct hsw_present_queue *q,
                                           uint16_t spans[HSW_PRESENT_BATCH]) {
    unsigned count = 0;
    for (unsigned pass = 0; pass < 2 && count < HSW_PRESENT_BATCH; pass++) {
        unsigned id = pass ? q->next : q->priority_next;
        unsigned total = pass ? q->pending : q->priority_pending;
        for (unsigned scanned = 0; scanned < HSW_PRESENT_SPAN_COUNT && count < HSW_PRESENT_BATCH && count < total;
             scanned++, id = (id + 1) % HSW_PRESENT_SPAN_COUNT) {
            unsigned y = hsw_present_y(id), mask = 1u << (id % HSW_PRESENT_COLUMNS);
            unsigned candidates = pass ? q->dirty[y] & ~q->priority[y] : q->priority[y];
            if (candidates & mask) spans[count++] = (uint16_t)id;
        }
    }
    return count;
}

static inline uint64_t hsw_present_commit(struct hsw_present_queue *q, const uint16_t *spans, unsigned count) {
    uint64_t bytes = 0;
    for (unsigned i = 0; i < count; i++) {
        unsigned id = spans[i];
        unsigned y = hsw_present_y(id), mask = 1u << (id % HSW_PRESENT_COLUMNS);
        q->dirty[y] &= ~mask;
        q->pending--;
        bytes += hsw_present_words(id) * sizeof(uint32_t);
        unsigned next = (id + 1) % HSW_PRESENT_SPAN_COUNT;
        if (q->priority[y] & mask) {
            q->priority[y] &= ~mask;
            q->priority_pending--;
            q->priority_next = next;
        } else q->next = next;
    }
    return bytes;
}

struct hsw_present_visual {
    struct desk_rect preview;
    int x,y,shape;
};

static inline bool hsw_preview_changed(struct desk_rect old, struct desk_rect next) {
    return old.w != next.w || old.h != next.h || (old.w && (old.x != next.x || old.y != next.y));
}

static inline void hsw_preview_marks(struct desk_rect r, struct desk_rect marks[4]) {
    /* Both old and new markers plus two cursor footprints fit 192 spans. */
    const int width=12, height=5;
    marks[0]=(struct desk_rect){r.x,r.y,width,height};
    marks[1]=(struct desk_rect){r.x+r.w-width,r.y,width,height};
    marks[2]=(struct desk_rect){r.x,r.y+r.h-height,width,height};
    marks[3]=(struct desk_rect){r.x+r.w-width,r.y+r.h-height,width,height};
}

static inline unsigned hsw_present_visual_damage(struct hsw_present_visual old, struct hsw_present_visual next,
                                                struct desk_rect damage[10]) {
    unsigned count=0;
    if(hsw_preview_changed(old.preview,next.preview)) {
        if(old.preview.w) {hsw_preview_marks(old.preview,damage+count);count+=4;}
        if(next.preview.w) {hsw_preview_marks(next.preview,damage+count);count+=4;}
    }
    if(old.x!=next.x || old.y!=next.y || old.shape!=next.shape) {
        damage[count++]=(struct desk_rect){old.x-8,old.y-8,25,25};
        damage[count++]=(struct desk_rect){next.x-8,next.y-8,25,25};
    }
    return count;
}

static inline bool hsw_preview_finish(struct desk_rect *preview, struct desk_rect *window, bool commit) {
    struct desk_rect target=*preview;
    *preview=(struct desk_rect){0};
    if(!commit || !target.w || (target.x==window->x && target.y==window->y)) return false;
    window->x=target.x;window->y=target.y;
    return true;
}

static inline struct desk_rect hsw_preview_target(struct desk_rect window,int x,int y,int width,int height) {
    int right=width-window.w-6,bottom=height-window.h-36;
    if(right<0) right=0;
    if(bottom<44) bottom=44;
    window.x=x<0?0:x>right?right:x;
    window.y=y<44?44:y>bottom?bottom:y;
    return window;
}

#endif
