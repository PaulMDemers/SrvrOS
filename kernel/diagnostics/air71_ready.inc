/* v11 only. Record in memory, never print or retry inside the lease.
 * Calls are ordered by the single-pass BCS, VCS1 and wait paths.
 * Keep the short circuit order, including the rtc_enabled and jt_quiet
 * checks. Do not read hardware after the first failed predicate. */
static struct ready_point {
    const char *failed;
    uint64_t age, value;
    bool timed;
} ready_points[3];
static unsigned ready_count;

bool air_vcs1_ready(void) {
    if(ready_count>=3)return false;
    struct ready_point *p=&ready_points[ready_count++];
#define REQUIRE_READY(label,expr,expected) do { \
    uint64_t observed=(expr); \
    if(observed!=(uint64_t)(expected)){p->failed=(label);p->value=observed;return false;} \
} while(0)
    REQUIRE_READY("counter",rtc_delivered!=NULL,1);
    REQUIRE_READY("delivered",*rtc_delivered,33);
    REQUIRE_READY("attempted",attempted,0);
    REQUIRE_READY("borrowed",rc6_page!=0,0);
    REQUIRE_READY("owned",backstop.owned,1);
    REQUIRE_READY("rtc_irqs",allidle_rtc_irqs,2);
    REQUIRE_READY("timer_irqs",joint_irqs,33);
    p->age=timer_monotonic_us()-backstop.last;
    p->timed=true;
    if(p->age>=400000){p->failed="age_us";p->value=p->age;return false;}
    REQUIRE_READY("route",rtc_route(241),1);
    REQUIRE_READY("rtc_b",rtc_read_reg(0xb),backstop.saved|0x10);
    REQUIRE_READY("pic",irq_legacy_pic_mask()&256,256);
    REQUIRE_READY("svr",JR(0xf0),0x1ff);
    REQUIRE_READY("lint0",JR(0x350)&JT_MASK,JT_MASK);
    REQUIRE_READY("irr",JR(0x270)&0xffff0000u,0);
    REQUIRE_READY("isr",JR(0x170)&0xffff0000u,0);
    REQUIRE_READY("tpr",JR(0x80),0xe0);
    REQUIRE_READY("ppr",JR(0xa0),0xe0);
#undef REQUIRE_READY
    return true;
}

static void ready_report(void) {
    static const char *const stage[]={"blitter","vcs1","wait"};
    for(unsigned i=0;i<ready_count;i++){
        const struct ready_point *p=&ready_points[i];
        console_printf("ap-ready: v=1 stage=%s timed=%u age_us=%u failed=%s value=%u\n",
            stage[i],(uint64_t)p->timed,p->age,p->failed?p->failed:"none",p->value);
    }
}
