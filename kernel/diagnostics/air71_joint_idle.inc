#include "air71_private_timer.inc"
static uint64_t quiet_line[8] __attribute__((aligned(64)));

static bool joint_wait(void) {
    uint64_t start=timer_monotonic_us(),seq=coord_rounds+1;
    if(!ap_c3_prepare(1,seq,start))return false;
    if(!jt_arm())return coord_fail(10);
    uint64_t t=read64(0x10),c=read64(0x3fc),p=read64(0x3f8);
    __asm__ volatile("monitor"::"a"(quiet_line),"c"(0),"d"(0):"memory");
    __asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
    uint64_t dp=read64(0x3f8)-p,dc=read64(0x3fc)-c,dt=read64(0x10)-t;
    bool ok=ap_c3_finish(seq,start,dt,dc,dp,true);
    uint64_t us=timer_monotonic_us()-start;
    return jt_drain() && ok && us>=9000 && us<=15000;
}

bool air_joint_start(const char *line) {
    return ap_probe_run(line) && jt_prove() && joint_wait() && joint_wait();
}
bool air_joint_window(unsigned phase,uint64_t *v) {
    if(phase>=3 || coord_rounds!=2+10*phase)return false;
    v[0]=timer_monotonic_us();
    uint64_t t=read64(0x10),c=read64(0x3fc),p2=read64(0x60d),p3=read64(0x3f8);
    for(unsigned n=0;n<10;n++) {
        if(!joint_wait())return false;
        const struct coord_row *r=&coord_rows[coord_rounds-1];
        for(unsigned j=0;j<count;j++)if(info[j]->lapic_id==2) {
            v[6]+=r->peer_tsc[j];v[7]+=r->peer_core[j];
        }
    }
    v[4]=read64(0x3f8)-p3;v[3]=read64(0x60d)-p2;
    v[5]=read64(0x3fc)-c;v[2]=read64(0x10)-t;
    v[1]=timer_monotonic_us();
    return v[1]-v[0]>=90000 && v[1]-v[0]<=130000 && v[2] && v[3]<=v[2] &&
           v[4]<=v[2]-v[3] && v[5]<=v[2] && v[6] && v[7]<=v[6] && read64(0xe2)==coord_config;
}
bool air_joint_stop(uint64_t *stats) {
    bool ok=jt_restore();
    if(owner_pending) {
        for(unsigned i=0;i<count;i++)put(&slots[i].command,AP_PROBE_STOP);
        for(unsigned i=0;i<count;i++)
            if(wait_value(&slots[i],true,2,&retire[i],NULL,true) &&
               get(&slots[i].ack)==AP_PROBE_STOP && !get(&slots[i].fault))jt.retired++;
        ok=ok && jt.retired==count;
    }
    stats[0]=coord_rounds;stats[1]=jt.retired;stats[2]=joint_irqs;
    stats[3]=jt.period;stats[4]=coord_fault;
    return ok;
}
