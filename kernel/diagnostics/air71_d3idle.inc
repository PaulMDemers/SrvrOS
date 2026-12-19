/* Isolated v18 only. The original 32 rounds and timer lease have
 * completed. Keep APs in their fixed command loops until common STOP.
 * Never restart a retired AP or reuse a mailbox sequence number. */
static struct {
    bool started,ready,safe,complete;
    unsigned delivered,n;
    struct idle_sample row[3];
} audio_idle;

static bool audio_peers(unsigned seq) {
    if(admission.vm || !owner_pending || package_requested || !admission.monitor ||
       count!=3 || rtc_peer>=count || info[rtc_peer]->lapic_id!=2 ||
       coord_epoch!=1 || coord_fault || coord_rounds!=seq || !air_mwait_caps() ||
       read64(0xe2)!=coord_config)return false;
    for(unsigned i=0;i<count;i++){
        struct slot *s=&slots[i];
        if(get(&s->state)!=1 || get(&s->fault) || get(&s->early) ||
           get(&s->apic)!=info[i]->lapic_id || !get(&s->c3_cap) ||
           get(&s->c3_mode)!=1 || get(&s->armed)!=seq || get(&s->done)!=seq ||
           get(&s->command)!=512+seq || get(&s->ack)!=512+seq ||
           get(&s->deep_count)!=seq || get(&s->config_after)!=coord_config)return false;
    }
    return true;
}

/* Called after route and restart checks, with no HDA page mapped.
 * The first timer results have already been emitted. Reprove both
 * sources from their restored state before asserting reset. */
bool air71_d3_idle_begin(void) {
    if(!audio_idle.started || second_timer || !timer_clean || !timer_pass ||
       !backstop.clean || allidle_rtc_irqs!=3 || joint_irqs!=65 || deliveries!=65 ||
       !pci_prep.complete || !audio_peers(32) || read64(0x1b)!=0xfee00900)return false;
    second_timer=true;
    jt.saved=false;
    backstop.owned=backstop.clean=false;
    backstop.last=backstop.gap=backstop.post=0;
    allidle_rtc_irqs=joint_irqs=0;
    if(!jt_prove())return false;
    audio_idle.delivered=1;
    while(audio_idle.delivered<33){
        if(!jt_poll())return false;
        audio_idle.delivered++;
    }
    audio_idle.ready=joint_irqs==33 && rtc_begin() && audio_peers(32) &&
                     timer_monotonic_us()-backstop.last<400000;
    return audio_idle.ready;
}

bool air71_d3_idle_ready(unsigned i) {
    return i<=3 && audio_idle.ready && audio_idle.n==i && audio_peers(32+i) &&
           backstop.owned && allidle_rtc_irqs==2 && rtc_enabled() && jt_quiet() &&
           audio_idle.delivered==33+i && joint_irqs==33+i &&
           timer_monotonic_us()-backstop.last<400000;
}

__attribute__((noinline)) bool air71_d3_idle_wait(unsigned i) {
    if(i>=3 || !air71_d3_idle_ready(i))return false;
    audio_idle.n++;
    coord_mode=1;
    bool ok=allidle_sample(33+i,rtc_peer,&audio_idle.delivered,&audio_idle.row[i],33+i);
    coord_mode=0;
    if(!ok || !air71_d3_idle_ready(i+1)){
        audio_idle.ready=false;
        return false;
    }
    return true;
}

static void audio_idle_report(void) {
    console_printf("air71-coord: v=1 n=%u period=%u delivered=%u irqs=%u edges=%u gap=%u post=%u clean=%u pass=%u\n",
        (uint64_t)audio_idle.n,(uint64_t)jt.period,(uint64_t)audio_idle.delivered,joint_irqs,
        allidle_rtc_irqs,backstop.gap,backstop.post,(uint64_t)timer_clean,(uint64_t)audio_idle.complete);
    for(unsigned i=0;i<audio_idle.n;i++){
        const struct idle_sample *v=&audio_idle.row[i];
        console_printf("air71-coord-row: seq=%u hint=50 age=%u us=%u tick=%u backup=%u peers=%u pass=%u tsc=%u tsc2=%u c7a=%u c7b=%u p2=%u p3=%u p6=%u p7=%u\n",
            (uint64_t)i+33,v->age,v->us,(uint64_t)v->pending,(uint64_t)v->backup,
            (uint64_t)v->peers,(uint64_t)v->pass,v->tsc,v->tsc2,v->c7_0,v->c7_2,
            v->p2,v->p3,v->p6,v->p7);
    }
}

static void audio_idle_run(void) {
    extern bool air71_audio_begin(void),air71_audio_step(const char *);
    extern bool air71_audio_audit(void),air71_codec_query(void);
    extern void air71_audio_halt(void);
    audio_idle.started=true;
    bool safe=audio_peers(32) && air71_audio_begin() && air71_audio_audit() &&
        air71_audio_step("Audio 81  Checking codec, routes and controller restart\n") &&
        audio_peers(32) && air71_codec_query();
    if(second_timer){
        bool proof=safe && air71_d3_idle_ready(3) && rtc_edge(&backstop.post) &&
                   allidle_rtc_irqs==3 && audio_peers(35);
        backstop.clean=rtc_release();
        timer_clean=jt_restore() && backstop.clean;
        audio_idle.complete=timer_clean && proof;
    }
    audio_idle.safe=safe && timer_clean;
    if(!audio_idle.safe)air71_audio_halt();
    audio_idle_report();
    if(!audio_idle.safe)
        console_write("ap-step: 85 HALTED audio or timer handback. Restart into Ubuntu.\n");
    else if(audio_idle.complete)
        air71_audio_step("Audio 89  Diagnostic returned. Preparing USB logs.\n");
}
