/* Power worker only, IRQs masked. Keep the normal periodic clock through
 * both stages. The first three seconds qualify the independent RTC. */
static struct {
    struct scheduler_mwait_test shallow, deep;
    uint64_t stage, fault, edges;
    bool active;
} air71_idle;

static bool air71_idle_start(bool deep) {
    if (!deep || air71_idle.stage || !air71_inventory.valid ||
        air71_inventory.enabled!=15 || air71_inventory.disabled!=4 ||
        idle_topology[0][1]!=2 || idle_topology[1][1]!=4 ||
        idle_topology[0][3] || idle_topology[1][3] ||
        idle_config_start!=0x408 || idle_leaf5[3]!=0x11142120 ||
        !air71_backup_start()) return false;
    air71_idle.stage=1;
    air71_idle.active=true;
    return true;
}

static bool air71_wait_ok(const struct scheduler_mwait_test *t,uint64_t hint) {
    return t->epoch && t->hint==hint && !t->fault && t->attempts==SCHEDULER_MWAIT_ATTEMPTS &&
        t->returns==t->attempts && t->hlt==t->attempts && t->max_us &&
        t->max_us<=SCHEDULER_MWAIT_LIMIT_US && t->tick_end>t->tick_begin &&
        (!hint || t->tsc_ticks);
}

static void air71_idle_end(void) {
    if (!air71_idle.active) return;
    if (air71_idle.stage==2) scheduler_mwait_test_stop(&air71_idle.shallow);
    if (air71_idle.stage==3) scheduler_mwait_test_stop(&air71_idle.deep);
    air71_idle.edges=air71_backup_stop();
    air71_idle.active=false;
    if (air71_idle.stage!=4 && !air71_idle.fault) air71_idle.fault=5;
}

static void air71_idle_sample(uint64_t age) {
    if (!air71_idle.active || age<1000000*(1+2*air71_idle.stage)) return;
    if (age>10000000 || !air71_backup_ready() ||
        read_msr(0xe2)!=idle_config_start || read_msr(0x1b)!=idle_apic_start ||
        read_msr(0x1a0)!=idle_misc_start) air71_idle.fault=1;
    else if (air71_idle.stage==1) {
        if (scheduler_mwait_test_start(0)) { air71_idle.stage=2;return; }
        air71_idle.fault=2;
    } else if (air71_idle.stage==2) {
        scheduler_mwait_test_stop(&air71_idle.shallow);
        air71_idle.stage=1;
        if (air71_wait_ok(&air71_idle.shallow,0) && scheduler_mwait_test_start(0x10)) {
            air71_idle.stage=3;return;
        }
        air71_idle.fault=3;
    } else {
        scheduler_mwait_test_stop(&air71_idle.deep);
        air71_idle.stage=4;
        if (!air71_wait_ok(&air71_idle.deep,0x10) ||
            air71_idle.deep.epoch!=air71_idle.shallow.epoch ||
            air71_idle.deep.tick_begin<=air71_idle.shallow.tick_end) air71_idle.fault=4;
    }
    air71_idle_end();
}

static void air71_idle_report(void) {
    const struct scheduler_mwait_test *t=&air71_idle.shallow;
    console_printf("cpu-air71-mwait: v=1 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        air71_idle.stage,air71_idle.fault,air71_idle.edges,t->epoch,t->attempts,t->returns,
        t->hlt,t->max_us,t->tick_begin,t->tick_end,t->fault);
}
