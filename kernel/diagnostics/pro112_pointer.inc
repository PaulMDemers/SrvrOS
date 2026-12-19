#include "pro112_pointer.h"

/* Private desktop only. Count from the first accepted frame, fold any
 * time past an hour into the last bin and print only after handback. */
struct ptr112_minute {
    uint64_t frames,gap_us,present_us,reports,inline_reports,scans,queue_us,axis,large;
};
static struct ptr112_minute ptr112_bins[61];
static uint64_t ptr112_start,ptr112_last,ptr112_frames,ptr112_errors,ptr112_profile;
static unsigned ptr112_end;
static bool ptr112_active;

void ptr112_record(unsigned kind,uint64_t now,uint64_t a,uint64_t b,uint64_t c,unsigned flags) {
    if (!ptr112_active) return;
    if (!ptr112_frames) {
        if (kind!=3) return;
        ptr112_start=ptr112_last=now;
    }
    if (now<ptr112_last) { ptr112_errors++; return; }
    uint64_t minute=(now-ptr112_start)/60000000;
    unsigned i=minute<60?(unsigned)minute:60;
    if (i>ptr112_end) ptr112_end=i;
    struct ptr112_minute *m=&ptr112_bins[i];
    if (kind==3) {
        if (flags!=PTR112_SERVICE || c!=ptr112_frames || a>b || b>now) ptr112_errors++;
        if (now-ptr112_last>m->gap_us) m->gap_us=now-ptr112_last;
        if (a<=now && now-a>m->present_us) m->present_us=now-a;
        ptr112_last=now;
        ptr112_frames++;
        m->frames++;
    } else if (kind==1) {
        m->reports++;
        m->inline_reports+=(flags>>21)&1u;
        ptr112_profile+=flags>>31;
    } else if (kind==2) {
        m->scans++;
        if (a && a<=now && now-a>m->queue_us) m->queue_us=now-a;
        int64_t x=(int32_t)(c>>32),y=(int32_t)c;
        uint64_t dx=x<0?-x:x,dy=y<0?-y:y;
        uint64_t peak=dx>dy?dx:dy;
        if (peak>m->axis) m->axis=peak;
        if (peak>100) m->large++;
    } else ptr112_errors++;
}

static void ptr112_dump(void) {
    ptr112_ring_dump();
    console_write("pro112-gain: v=2 service=continuous speed=3 acceleration=1\n");
    console_printf("pro112-daily: v=2 bins=%u span_us=%u errors=%u off_profile_reports=%u\n",
                   (uint64_t)ptr112_end+1,ptr112_last-ptr112_start,ptr112_errors,ptr112_profile);
    for (unsigned i=0;i<=ptr112_end;i++) {
        const struct ptr112_minute *m=&ptr112_bins[i];
        console_printf("pro112-minute: i=%u frames=%u gap_us=%u present_us=%u reports=%u inline=%u scans=%u queue_us=%u axis=%u large=%u\n",
                       (uint64_t)i,m->frames,m->gap_us,m->present_us,m->reports,m->inline_reports,
                       m->scans,m->queue_us,m->axis,m->large);
    }
    console_write("pro112-daily: end\n");
}
