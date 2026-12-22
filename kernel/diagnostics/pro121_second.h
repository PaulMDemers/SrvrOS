/* VM-only second look. Keep the original image identity and absolute
 * budget even when a separate timer generation delivers the second wake. */
struct second {
    uint64_t mode,at,alarm,token,resume;
    struct observation check;
};
static struct second second_rows[SAMPLES];

static void second_check(unsigned i,uint64_t requested,uint64_t image) {
    const struct observation *initial=&results[i];
    const struct origin *o=&origins[i/LEADS%CASES];
    if(initial->flags!=PHASE || initial->low>=1090)return;
    struct second *s=&second_rows[i];
    s->at=timer_monotonic_us();
    uint64_t age=o->entry+s->at-requested;
    if(age>=3500 || age>=o->replace) {s->mode=1;return;}
    /* Earliest whole line after the original uncertain bracket. Short
     * intervals get one cooperative yield, never a polling loop. */
    uint64_t opening=((1090-o->line)*5440+536)/537+o->bracket+1;
    if(opening>age+300) {
        s->mode=2;
        s->alarm=requested+opening-o->entry;
        s->token=arm(s->alarm);
        if(!s->token) {
            uint64_t elapsed=timer_monotonic_us()-s->at;
            print("rearm refused: index delay elapsed epoch status");field(i);
            field(s->alarm-s->at);field(elapsed);field(epoch);field(status);print("\n");
            finish("FAIL second arm",2);
        }
        REQUIRE(s->token!=image && !cancel(image));
        enable();
        REQUIRE(scheduler_wait_timeout(&queue,done,&s->token,timer_ticks()+4));
        disable();
        REQUIRE(completed==s->token && slot.irq>=s->alarm && !queue.waiters && !armed);
        completed=0;
    } else {
        s->mode=3;
        enable();
        scheduler_yield();
        disable();
    }
    s->resume=timer_monotonic_us();
    enable();
    revalidate(i,requested,image,&s->check);
    disable();
    /* Fault controls use the same bracket, including otherwise good hits. */
    struct observation r=s->check;
    REQUIRE(validate(r.begin,r.end,r.low,r.high,image,image+1,image+1)&REPLACED);
    REQUIRE(validate(r.begin,r.end,r.low,r.high,image,image,image+1)&REPLACED);
    REQUIRE(validate(r.begin,3501,r.low,r.high,image,image,image)&LATE);
}

static void print_second(unsigned i) {
    const struct second *s=&second_rows[i];
    field(s->mode);field(s->at);field(s->alarm);field(s->token);field(s->resume);
    field(s->check.begin);field(s->check.end);field(s->check.low);
    field(s->check.high);field(s->check.flags);
}
