/* Single boot CPU, one IRQ writer. Publish only after deskd exits. */
static struct {
    uint64_t us[6000], first_tick;
    unsigned count, active, invalid;
} phase_log;

void pro121_phase_open(void) {
    phase_log.count=phase_log.invalid=0;
    __atomic_store_n(&phase_log.active,1,__ATOMIC_RELEASE);
}

static void pro121_phase_record(uint64_t stamp) {
    if(!__atomic_load_n(&phase_log.active,__ATOMIC_ACQUIRE))return;
    unsigned i=phase_log.count;
    if(!i)phase_log.first_tick=timer_irq_ticks;
    if(i>=sizeof phase_log.us/sizeof phase_log.us[0] ||
       timer_irq_ticks!=phase_log.first_tick+i || (i && stamp<=phase_log.us[i-1])) {
        phase_log.invalid=1;
        return;
    }
    phase_log.us[i]=stamp;
    phase_log.count=i+1;
}

void pro121_phase_close(void) {
    __atomic_exchange_n(&phase_log.active,0,__ATOMIC_ACQ_REL);
    /* Absolute anchor, then up to 39 four-digit hex deltas. Restart on
     * long gaps rather than saturating the interval. */
    for(unsigned i=0;i<phase_log.count;) {
        unsigned start=i++, n=0;
        char encoded[157];
        while(i<phase_log.count && i-start<40) {
            uint64_t delta=phase_log.us[i]-phase_log.us[i-1];
            if(delta>65535)break;
            for(int shift=12;shift>=0;shift-=4)
                encoded[n++]="0123456789abcdef"[(delta>>shift)&15];
            i++;
        }
        encoded[n]=0;
        console_printf("pro121-phase: %u %u +%s\n",phase_log.first_tick+start,
                       phase_log.us[start],encoded);
    }
    console_printf("pro121-phase-end: v=1 count=%u invalid=%u\n",
                   (uint64_t)phase_log.count,(uint64_t)phase_log.invalid);
}
