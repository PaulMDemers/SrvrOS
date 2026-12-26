/* Controllable external oracle. All numbers except the paired endpoint
 * values are synthetic. The EFI observer cannot supply these callbacks. */
enum post_fault {
    POST_OK, OBSERVATION, NOT_EXITED, WRONG_BOOT, OLD_ENTRY, PRE_EXIT, OLD_GROUP,
    OLD_OWNER, NO_WRITER, NO_ROUTE, SHORT_ARENA, OLD_SAMPLE, FOREIGN_SAMPLE,
    LATE_WAKE, BAD_COMMAND, ONE_PASS, GENERATION_DRIFT, NO_DRAIN, OLD_DRAIN,
    WRONG_DRAIN, SHORT_DRAIN, OLD_GPU, OTHER_GPU, NO_GLOBAL, NO_BANK, NO_ENGINE,
    OLD_RETIREMENT, NO_SECOND, CHANGED_TABLE, CHANGED_DISPLAY, CHANGED_RING,
    LOST_DURING_DRAIN, LOST_DURING_GPU, POST_END
};
static enum post_fault problem;
static unsigned missing, route, observations;
static struct kernel_start entry;
static uint64_t sequence;
static uint64_t sequence_now(void) {return sequence;}
static bool baseline_sample(struct post_sample *s) {
    struct post_lease *a=&boot.source->post.lease;
    *s=(struct post_sample){.id=a->id,.when=++sequence,.display=1,.table=2,.ring=3,
                             .command=7,.request=0x10000,.passes=2};
    memcpy(s->generation,a->generation,sizeof s->generation);
    if(!observations++) {
        switch(problem) {
        case OLD_SAMPLE:--s->when;break;
        case FOREIGN_SAMPLE:--s->id.boot_id;break;
        case LATE_WAKE:s->request|=1;break;
        case BAD_COMMAND:s->command^=4;break;
        case ONE_PASS:--s->passes;break;
        case GENERATION_DRIFT:++a->generation[PLATFORM_WAKE];break;
        default:break;
        }
    } else {
        assert(observations==2 && sim.release==1 && !sim.closed);
        switch(problem) {
        case NO_SECOND:return false;
        case CHANGED_TABLE:++s->table;break;
        case CHANGED_DISPLAY:++s->display;break;
        case CHANGED_RING:++s->ring;break;
        default:break;
        }
    }
    return true;
}
static bool receipt(uint64_t ticket,bool gpu,struct post_receipt *r) {
    struct post_lease *a=&boot.source->post.lease;
    assert(sim.closed && sim.ticket==ticket && sim.peer);
    *r=(struct post_receipt){.id=a->id,.ticket=ticket,.sequence=++sequence};
    memcpy(r->generation,a->generation,sizeof r->generation);
    for(unsigned i=0;i<DESTINATIONS;i++)r->drained[i]=ALL_ROUTES;
    if(boot.post.single) {
        r->drained[PRIVATE_B]=0;
        if(!ssd_receipt(a,ticket,gpu))
            for(unsigned i=0;i<DESTINATIONS;i++)r->drained[i]&=~SSD_BIT;
    }
    if(!gpu) {
        assert(!sim.writes && !sim.samples);
        switch(problem) {
        case NO_DRAIN:return false;
        case OLD_DRAIN:--r->sequence;break;
        case WRONG_DRAIN:++r->ticket;break;
        case SHORT_DRAIN:r->drained[missing]^=1u<<route;break;
        case LOST_DURING_DRAIN:++a->generation[ROUTE_CONFIG];break;
        default:break;
        }
    } else {
        assert(sim.ready && sim.writes==6 && !sim.release);
        r->retired=13;
        r->banks=sim.bank_mask;
        r->invalidated=P121_ALL;
        r->global_complete=true;
        switch(problem) {
        case OLD_GPU:--r->sequence;break;
        case OTHER_GPU:--r->id.epoch;break;
        case NO_GLOBAL:r->global_complete=false;break;
        case NO_BANK:r->banks^=1u<<missing;break;
        case NO_ENGINE:r->invalidated^=1u<<missing;break;
        case OLD_RETIREMENT:--r->retired;break;
        case LOST_DURING_GPU:++a->generation[SUBMISSION];break;
        default:break;
        }
    }
    return true;
}
static void provide_post(struct post_provider *p,uint64_t epoch,const uint64_t *groups) {
    observations=0;
    sequence=100;
    *p=(struct post_provider){
        .sequence=sequence_now,.baseline=baseline_sample,.completion=receipt};
    if(problem==OBSERVATION)return; /* Even with all older synthetic grants. */
    struct post_lease *a=&p->lease;
    a->id=(struct post_identity){.boot_id=entry.boot_id,.kernel_entry=entry.kernel_entry,.epoch=epoch};
    memcpy(a->id.claims,groups,sizeof a->id.claims);
    a->since=sequence;
    for(unsigned i=0;i<WRITERS;i++)a->generation[i]=i+1;
    for(unsigned i=0;i<DESTINATIONS;i++)a->denied[i]=ALL_ROUTES;
    for(unsigned i=0;i<2;i++) {
        a->start[i]=0x100000000ull+i*0x1800000ull;
        a->end[i]=a->start[i]+0x1800000ull;
    }
    if(boot.post.single) {
        a->denied[PRIVATE_B]=0;
        a->start[1]=a->end[1]=0;
        p->storage_held=ssd_held;
        ssd_open(a);
    }
    switch(problem) {
    case WRONG_BOOT:++a->id.boot_id;break;
    case OLD_ENTRY:--a->id.kernel_entry;break;
    case PRE_EXIT:a->since=entry.kernel_entry;break;
    case OLD_GROUP:--a->id.claims[missing];break;
    case OLD_OWNER:--a->id.epoch;break;
    case NO_WRITER:a->generation[missing]=0;break;
    case NO_ROUTE:a->denied[missing]^=1u<<route;break;
    case SHORT_ARENA:--a->end[missing];break;
    default:break;
    }
}
