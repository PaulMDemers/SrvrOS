/* Private PMM build. Each transition uses its own boot CPU IRQ guard.
 * Normal allocation continues between checks. CPU access only through the direct map. */
#include "pro112_layout.h"
enum { DISPLAY_FRAMES=RAM112_PAGES };
struct display_ticket { uint64_t base, generation; };
static struct display_ticket display_hold;
static uint64_t display_generation;

static bool display_overlap(uint64_t first,uint64_t count) {
    uint64_t start=display_hold.base/PMM_FRAME_SIZE;
    return display_hold.base && first<start+DISPLAY_FRAMES && start<first+count;
}
static bool display_span(uint64_t base,enum pmm_frame_tag tag) {
    uint64_t first=base/PMM_FRAME_SIZE;
    if (!bitmap || !frame_tags || !base || (base&0x1fffff) ||
        base>0x7b800000ull-DISPLAY_FRAMES*PMM_FRAME_SIZE ||
        first>=frame_count || DISPLAY_FRAMES>frame_count-first ||
        boot_dma_intersects(first,DISPLAY_FRAMES)) return false;
    for (unsigned i=0;i<DISPLAY_FRAMES;i++)
        if (bitmap_get(first+i)!=(tag!=PMM_FRAME_FREE) || frame_tags[first+i]!=tag) return false;
    return true;
}
static bool display_claim(uint64_t base,struct display_ticket *ticket) {
    if (display_hold.base || display_generation==UINT64_MAX ||
        free_count<DISPLAY_FRAMES || tag_counts[PMM_FRAME_FREE]!=free_count ||
        !display_span(base,PMM_FRAME_FREE)) return false;
    for (unsigned i=0;i<DISPLAY_FRAMES;i++) {
        uint64_t frame=base/PMM_FRAME_SIZE+i;
        bitmap_set(frame,true);
        set_frame_tag(frame,PMM_FRAME_RESERVED);
    }
    *ticket=display_hold=(struct display_ticket){base,++display_generation};
    return true;
}
static bool display_release(struct display_ticket ticket) {
    if (!ticket.base || ticket.base!=display_hold.base ||
        ticket.generation!=display_hold.generation ||
        tag_counts[PMM_FRAME_RESERVED]<DISPLAY_FRAMES ||
        tag_counts[PMM_FRAME_FREE]!=free_count ||
        !display_span(ticket.base,PMM_FRAME_RESERVED)) return false;
    for (unsigned i=0;i<DISPLAY_FRAMES;i++) {
        uint64_t frame=ticket.base/PMM_FRAME_SIZE+i;
        bitmap_set(frame,false);
        set_frame_tag(frame,PMM_FRAME_FREE);
    }
    /* No payload was published. Invalidate any search cursor
     * that could have skipped this range, including runs crossing its edge. */
    for (unsigned i=0;i<PMM_SEARCH_HINTS;i++) {
        search_hints[i].valid=false;
        run_hints[i].valid=false;
    }
    display_hold=(struct display_ticket){0};
    return true;
}

static struct display_ticket desktop_ticket;
static uint64_t samples, enabled_samples;
static bool failed_sample;

static bool display_intact(void) {
    return desktop_ticket.base && display_hold.base==desktop_ticket.base &&
        display_hold.generation==desktop_ticket.generation &&
        tag_counts[PMM_FRAME_FREE]==free_count &&
        tag_counts[PMM_FRAME_RESERVED]>=DISPLAY_FRAMES &&
        display_span(desktop_ticket.base,PMM_FRAME_RESERVED);
}

#include "pro112_pattern.inc"

/* A refusal leaves the ordinary desktop available. Cleanup failure is fatal. */
bool pro112_reservation_trial(uint64_t base) {
    uint64_t flags=irq_save();
    uint64_t before=free_count, reserved=tag_counts[PMM_FRAME_RESERVED];
    bool claimed=display_claim(base,&desktop_ticket);
    uint64_t during=free_count;
    bool held=claimed && during+DISPLAY_FRAMES==before &&
        tag_counts[PMM_FRAME_RESERVED]==reserved+DISPLAY_FRAMES && display_intact();
    if (claimed) {
        samples=enabled_samples=0;
        failed_sample=false;
    }
    if (claimed && !held && display_release(desktop_ticket))
        desktop_ticket=(struct display_ticket){0};
    bool clean=held || (!display_hold.base && !desktop_ticket.base &&
        free_count==before && tag_counts[PMM_FRAME_RESERVED]==reserved);
    irq_restore(flags);
    console_printf("pro112-hold: v=2 status=%s base=%x pages=%u before=%u during=%u gpu_writes=0\n",
        !clean ? "cleanup" : held ? "held" : claimed ? "verification" : "refused",
        base,(uint64_t)DISPLAY_FRAMES,before,during);
#ifdef SRVROS_PRO112_BIND
    extern bool pro112_bind_begin(uint64_t,uint64_t);
    if (held && !pro112_bind_begin(base,desktop_ticket.generation)) return false;
#endif
    if (held) pattern_start(base);
    return clean;
}

void pro112_hold_check(bool periodic) {
    uint64_t flags=irq_save();
    if (!desktop_ticket.base) { irq_restore(flags);return; }
#ifdef SRVROS_PMM_HOST_TEST
    bool enabled=flags!=0;
#else
    bool enabled=(flags&(1ull<<9))!=0;
#endif
    bool ok=display_intact();
    failed_sample|=!ok;
    if (periodic) { samples++;enabled_samples+=enabled; }
    uint64_t base=desktop_ticket.base, total=free_count, n=samples;
    irq_restore(flags);
    if (ok && !pattern_check(base,periodic ? "periodic" : "launch",n)) {
        failed_sample=true;
        ok=false;
    }
    console_printf("pro112-check: phase=%s base=%x sample=%u irq=%u intact=%u free=%u\n",
        periodic ? "periodic" : "launch",base,n,(uint64_t)enabled,(uint64_t)ok,total);
}

#ifdef SRVROS_PRO112_REHEARSE
/* Posting an invalidation does not prove that stale translations have
 * retired. Once admitted, keep the entire PMM reservation until reset. */
static bool retain112,finished112;
bool pro112_pinned(uint64_t base,uint64_t generation) {
    uint64_t flags=irq_save();
    bool valid=desktop_ticket.base==base && desktop_ticket.generation==generation &&
        !shadow_mode && !failed_sample && pattern_written && display_intact();
    irq_restore(flags);
    return valid;
}
bool pro112_pin_flush(uint64_t base,uint64_t generation) {
    if (retain112 || !pro112_pinned(base,generation) || !pattern_mapping(base)) return false;
    const uint64_t *p=pmm_phys_to_virt(base);
    if (pattern_compare(p,false)!=PATTERN_WORDS) return false;
#ifndef SRVROS_PMM_HOST_TEST
    for (unsigned i=0;i<PATTERN_WORDS;i+=8)
        __asm__ volatile("clflush (%0)"::"r"(p+i):"memory");
    __asm__ volatile("mfence":::"memory");
#endif
    retain112=true;
    return pro112_pinned(base,generation);
}
#ifdef SRVROS_PRO112_LIVE
#include "pro112_live_copy.inc"
#elif defined(SRVROS_PRO112_MOTION)
#include "pro112_motion.inc"
#endif
#endif

bool pro112_hold_finish(bool returned) {
    uint64_t flags=irq_save();
#ifdef SRVROS_PRO112_REHEARSE
    if (finished112) {
        bool ok=retain112 && display_intact() && !failed_sample;
        irq_restore(flags);
        return ok;
    }
#endif
    uint64_t base=desktop_ticket.base;
    if (!base) {
        bool idle=!display_hold.base;
        irq_restore(flags);
        return idle;
    }
    bool safe=display_intact();
    irq_restore(flags);
    if (!safe || !pattern_finish(base)) return false;
#ifdef SRVROS_PRO112_BIND
    extern bool pro112_bind_end(uint64_t,uint64_t);
    if (!pro112_bind_end(base,desktop_ticket.generation)) return false;
#endif
    flags=irq_save();
    uint64_t before=free_count,reserved=tag_counts[PMM_FRAME_RESERVED];
    bool intact=display_intact() && !failed_sample;
#ifdef SRVROS_PRO112_REHEARSE
    if (retain112) {
        finished112=intact && !returned;
        irq_restore(flags);
        console_printf("pro112-retain: base=%x pages=%u intact=%u released=0 until_reset=1\n",
                       base,(uint64_t)DISPLAY_FRAMES,(uint64_t)finished112);
        return finished112;
    }
#endif
    /* Never release a changed range. Preserve it until reboot on failure. */
    bool released=display_release(desktop_ticket);
    if (released) desktop_ticket=(struct display_ticket){0};
    uint64_t after=free_count;
    bool clean=released && !display_hold.base && after==before+DISPLAY_FRAMES &&
        tag_counts[PMM_FRAME_FREE]==after && tag_counts[PMM_FRAME_RESERVED]+DISPLAY_FRAMES==reserved &&
        display_span(base,PMM_FRAME_FREE);
    uint64_t n=samples, enabled=enabled_samples;
    irq_restore(flags);
    console_printf("pro112-release: base=%x returned=%u samples=%u irq_samples=%u intact=%u before=%u after=%u released=%u clean=%u\n",
        base,(uint64_t)returned,n,enabled,(uint64_t)intact,before,after,(uint64_t)released,(uint64_t)clean);
    return clean;
}
