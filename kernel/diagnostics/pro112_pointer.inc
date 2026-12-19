#include "pro112_pointer.h"

struct ptr112_row {
    uint64_t now,a,b,c;
    unsigned kind,flags;
};
static struct ptr112_row ptr112_rows[6144];
static unsigned ptr112_used;
static bool ptr112_active,ptr112_full;

void ptr112_record(unsigned kind,uint64_t now,uint64_t a,uint64_t b,uint64_t c,unsigned flags) {
    if (!ptr112_active || (!ptr112_used && (kind!=1 || !(flags&255)))) return;
    if (ptr112_used==sizeof ptr112_rows/sizeof *ptr112_rows) {
        ptr112_full=true;
        return;
    }
    ptr112_rows[ptr112_used++]=(struct ptr112_row){now,a,b,c,kind,flags};
}

/* Log only after display handback. No contact or motion data from other
 * desktops, no report payloads, no key events. All clocks are monotonic us. */
static void ptr112_dump(void) {
    ptr112_ring_dump();
    console_write("pro112-gain: v=1 service=continuous speed=3 acceleration=0\n");
    console_printf("pro112-pointer: v=1 rows=%u full=%u\n",(uint64_t)ptr112_used,(uint64_t)ptr112_full);
    bool muted=console_framebuffer_muted();
    if (!muted) console_set_framebuffer_muted(true);
    for (unsigned i=0;i<ptr112_used;i++) {
        const struct ptr112_row *r=ptr112_rows+i;
        console_printf("p112 %u %u %u %u %u %u\n",(uint64_t)r->kind,r->now,r->a,r->b,r->c,(uint64_t)r->flags);
    }
    if (!muted) console_set_framebuffer_muted(false);
    console_write("pro112-pointer: end\n");
}
