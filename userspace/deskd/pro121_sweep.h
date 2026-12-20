/* Four drag conditions on the phase image. Changes wait for outstanding
 * retries so the originating batch and its outcome stay together. */
static unsigned sweep_phase(uint64_t us) {
    return us<4000000?0:us<8000000?1:us<24000000?2:us<29000000?3:us<45000000?4:5;
}
static unsigned sweep_slot(unsigned phase,uint64_t us) {
    if(phase==2)return us<16000000?1:2;
    if(phase==4)return us<37000000?3:4;
    return 0;
}
static const char *sweep_prompt(unsigned phase,unsigned slot) {
    static const char *const prompts[]={
        "Drag Help horizontally by its title bar. Follow the banner. Avoid screen edges.",
        "1/4   Large   Drag SLOWLY left and right. Keep holding the title bar.",
        "2/4   Large   Drag QUICKLY left and right. Release when prompted.",
        "3/4   Small   Drag SLOWLY left and right. Keep holding the title bar.",
        "4/4   Small   Drag QUICKLY left and right. Release when prompted."
    };
    if(phase==1)return "Place the pointer over the Help title bar. Wait for 1/4.";
    if(phase==3)return "RELEASE now. Help will shrink. Move to its title bar and wait for 3/4.";
    if(phase==5)return "Release now. Returning to Ubuntu.";
    return prompts[slot];
}
static struct {
    unsigned slot, resized, bad, width, height;
    struct sweep_row {
        unsigned width,height,begin,end,batches,dx,dy;
        uint64_t first,last;
        unsigned extra,fit,merged,gap_max,complete_max;
        uint64_t gap_sum,complete_sum;
    } rows[5];
} sweep;

static void sweep_transition(unsigned slot) {
    if(sweep.slot)sweep.rows[sweep.slot].end=retry_log.count;
    sweep.slot=slot;
    if(slot) {
        sweep.rows[slot].begin=retry_log.count;
        desk_log("pro121-sweep-start: %u\n",slot);
    }
}
static void sweep_move(unsigned dx,unsigned dy,uint64_t stamp) {
    struct sweep_row *r=&sweep.rows[sweep.slot];
    if(!r->batches) {
        r->width=sweep.width;r->height=sweep.height;r->first=stamp;
    } else {
        if(r->width!=sweep.width || r->height!=sweep.height || stamp<=r->last)sweep.bad++;
        /* The first batch has no preceding sample inside this condition. */
        r->dx+=dx;r->dy+=dy;
    }
    r->batches++;
    r->last=stamp;
}
/* Limit the saved log, never the number of presentation attempts. */
static void sweep_retry(unsigned phase,unsigned kind,unsigned origin,uint64_t deferred_at,
        const struct desk_damage *damage,struct pro121_sample sample,bool deferred,bool fit,long end) {
    struct sweep_row *r=&sweep.rows[sweep.slot];
    if(retry_log.count-r->begin<24) {
        retry_record(phase,kind,damage,sample,deferred,fit,end);
    } else if(deferred_at && origin==2) {
        unsigned gap=sample.sampled_us-deferred_at,complete=(uint64_t)end-deferred_at;
        r->extra++;r->fit+=fit;r->merged+=!!kind;
        r->gap_sum+=gap;r->complete_sum+=complete;
        if(gap>r->gap_max)r->gap_max=gap;
        if(complete>r->complete_max)r->complete_max=complete;
    }
}
static void sweep_report(void) {
    for(unsigned i=1;i<=4;i++) {
        const struct sweep_row *r=&sweep.rows[i];
        desk_log("pro121-sweep-extra: %u %u %u %u %llu %u %llu %u\n",
            i,r->extra,r->fit,r->merged,(unsigned long long)r->gap_sum,r->gap_max,
            (unsigned long long)r->complete_sum,r->complete_max);
        desk_log("pro121-sweep: %u %u %u %u %u %u %u %u %llu %llu\n",
            i,r->width,r->height,r->begin,r->end,r->batches,r->dx,r->dy,
            (unsigned long long)r->first,(unsigned long long)r->last);
    }
    desk_log("pro121-sweep-end: resized=%u bad=%u\n",sweep.resized,sweep.bad);
}
