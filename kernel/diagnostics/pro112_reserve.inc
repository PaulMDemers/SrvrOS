/* Private PMM build. All operations below run under a single boot CPU
 * IRQ guard. There is no mapping, payload access or DMA handoff. */
enum { DISPLAY_FRAMES=5175 };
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
    /* No payload was published or written. Invalidate any search cursor
     * that could have skipped this range, including runs crossing its edge. */
    for (unsigned i=0;i<PMM_SEARCH_HINTS;i++) {
        search_hints[i].valid=false;
        run_hints[i].valid=false;
    }
    display_hold=(struct display_ticket){0};
    return true;
}

bool pro112_reservation_trial(uint64_t base) {
    uint64_t flags=irq_save();
    uint64_t before=free_count, reserved=tag_counts[PMM_FRAME_RESERVED];
    struct display_ticket ticket={0};
    bool claimed=display_claim(base,&ticket);
    uint64_t during=free_count;
    bool held=claimed && during+DISPLAY_FRAMES==before &&
        tag_counts[PMM_FRAME_FREE]==during &&
        tag_counts[PMM_FRAME_RESERVED]==reserved+DISPLAY_FRAMES &&
        display_span(base,PMM_FRAME_RESERVED);
    /* Always attempt cleanup even if verification fails. */
    bool released=claimed && display_release(ticket);
    uint64_t after=free_count;
    bool clean=!display_hold.base && after==before &&
        tag_counts[PMM_FRAME_FREE]==after && tag_counts[PMM_FRAME_RESERVED]==reserved &&
        (!claimed || (released && display_span(base,PMM_FRAME_FREE)));
    irq_restore(flags);
    console_printf("pro112-reserve: v=1 status=%s base=%x pages=%u before=%u during=%u after=%u claimed=%u held=%u released=%u clean=%u payload_writes=0 gpu_writes=0\n",
        !clean ? "cleanup" : !claimed ? "refused" : held ? "restored" : "verification",
        base,(uint64_t)DISPLAY_FRAMES,before,during,after,
        (uint64_t)claimed,(uint64_t)held,(uint64_t)released,(uint64_t)clean);
    return clean;
}
