#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/idle_audit.h>
#include <srvros/initramfs.h>
#include <srvros/pci.h>
#define PRO112_CPU_HOST
static unsigned package_reads,device_count,config_reads,package_lines;
static const struct initramfs_file *marker,*work_marker;
static struct thread { uint64_t identity;const char *name;void *user_context; } fake={1,"test task",NULL};
static struct thread *thread_at(unsigned i) { assert(!i);return &fake; }
static uint64_t process_pid(void *p) { assert(!p);return 0; }
const struct initramfs_file *initramfs_find(const char *path) {
    if (!strcmp(path,"/Home-idle-work")) return work_marker;
    assert(!strcmp(path,"/Home-package-idle"));
    return marker;
}
uint64_t pci_device_count(void) { return device_count; }
const struct pci_device *pci_device_at(uint64_t index) {
    static const struct pci_device dev={.bus=2,.device=1,.function=3};
    assert(index==0);
    return &dev;
}
uint32_t pci_read_config32(const struct pci_device *dev,uint8_t offset) {
    assert(dev==pci_device_at(0) && offset<=12 && !(offset&3));
    config_reads++;
    return offset ? 0 : 0x43a014e4;
}

static uint64_t now,ctl,misc,platform,delay;
static unsigned current_thread,signature,features,substates,reads,writes,hint,dispatches;
static bool timer_ok,runnable,ignore;
static bool peer_fail,restore_fail,peers_low;
bool pro112_peers_begin(bool native) { return native; }
bool pro112_peers_scale(bool lower) {
    assert(lower != peers_low);
    peers_low=lower;
    return lower ? !peer_fail : !restore_fail;
}
static uint64_t irq_save(void) { return 0; }
static void irq_restore(uint64_t flags) { assert(!flags); }
static bool timer_idle_wakeup_ready(void) { return timer_ok; }
static uint64_t timer_monotonic_us(void) { return now; }
static bool has_ready_thread_except(unsigned thread) { assert(!thread);return runnable; }
static void pc_leaf(unsigned leaf,unsigned *a,unsigned *b,unsigned *c,unsigned *d) {
    *a=*b=*c=*d=0;
    switch (leaf) {
        case 0: *a=13; *b=0x756e6547; *c=0x6c65746e; *d=0x49656e69; break;
        case 1: *a=signature; *c=features; *d=32; break;
        case 5: *a=*b=64; *c=3; *d=substates; break;
        case 6: *a=4; *c=1; break;
        case 0x80000000: *a=0x80000008; break;
        case 0x80000007: *d=256; break;
        default: assert(0);
    }
}
static uint64_t pc_read(unsigned reg) {
    reads++;
    switch (reg) {
        case 0xce: return platform;
        case 0x606: return 0xa0e03;
        case 0x1b: return 0xfee00900;
        case 0x1a0: return misc;
        case 0x199: return ctl;
        case 0x60a: case 0x60b: case 0x60c: package_reads++;return reg;
        case 0xe2: return 7;
        case 0x10: case 0xe8: case 0xe7: case 0x611:
        case 0x3fc: case 0x3fd: case 0x3fe: case 0x3f8: case 0x3f9: case 0x3fa: case 0x60d: return now;
        default: assert(0);
    }
}
#define INITIAL 0x100002500ull
#define LOW 0x100000c00ull
static void pc_ratio_write(uint64_t value) {
    assert(value==((writes & 1) || peer_fail ? INITIAL : LOW)); writes++;
    if (!ignore) ctl=value;
}
static void pc_monitor(void) { assert(ctl==LOW); }
static void pc_wait(unsigned h) { hint=h; now+=delay; }
static void pc_dispatch(void) { dispatches++; }
#define console_printf printf_ignore
static void printf_ignore(const char *s,...) {
    if (!strncmp(s,"pro112-pkg:",11) || !strncmp(s,"pro112-pci:",11)) package_lines++;
}
#include "../kernel/diagnostics/pro112_cpu.inc"
static void reset(void) {
    assert(!peers_low);
    peer_fail=restore_fail=false;
    memset(&pc112,0,sizeof pc112);
    now=100000; signature=0x40661; features=0x7ffafbff; substates=0x42120;
    timer_ok=true; runnable=ignore=false; platform=0x80838f3011900ull;
    ctl=INITIAL; misc=0x850089; delay=9000;
    hint=reads=writes=dispatches=0;
}
static void start(void) {
    reset(); pro112_cpu_arm(); pro112_cpu_dim(true);
    assert(pro112_cpu_idle_active() && pc112.count==1 && ctl==LOW && writes==1 && peers_low);
}
int main(void) {
    reset(); pro112_cpu_dim(true); assert(!pc_idle_step() && !reads && !writes);
    for (int i=0;i<7;i++) {
        reset();
        switch(i) {
            case 0: signature=0x306d4; break;
            case 1: features|=1u<<31; break;
            case 2: substates=0x22120; /* Has C6 but no C7s. */ break;
            case 3: timer_ok=false; break;
            case 4: platform=0; break;
            case 5: misc=0; break;
            case 6: ctl=0x800; break;
        }
        pro112_cpu_arm();pro112_cpu_dim(true);
        assert(pc112.fault==PC_UNSUPPORTED && !pc112.running && !writes);
        if(i<4)assert(!reads);
    }
    start();runnable=true;
    assert(pc_idle_step() && !hint && !dispatches);
    runnable=false;
    for(unsigned i=1;i<=256;i++) {
        pro112_cpu_dim(true);pro112_cpu_dim(true);
        assert(pro112_cpu_idle_active() && ctl==LOW && peers_low && pc112.cycles==i);
        now+=600000000;
        assert(pc_idle_step() && hint==0x32 && pc112.running && dispatches==i);
        pro112_cpu_dim(false);pro112_cpu_dim(false);
        assert(ctl==INITIAL && !peers_low && !pro112_cpu_idle_active() && !pc_idle_step());
        assert(pc112.restores==i && !pc112.fault && writes==2*i);
    }
    assert(pc112.count==PC_POINTS && pc112.waits==256);
    start();pro112_cpu_report();assert(!pc112.fault && ctl==INITIAL);
    start();timer_ok=false;assert(!pc_idle_step() && !pro112_cpu_idle_active() && pc112.fault==PC_WAKE && ctl==INITIAL);
    start();delay=UINT64_MAX;assert(pc_idle_step() && pc112.fault==PC_CLOCK && ctl==INITIAL);
    start();delay=20001;
    assert(pc_idle_step() && pc112.fault==PC_WAKE && ctl==INITIAL && dispatches==1);
    pro112_cpu_dim(true);assert(!pc112.running && !peers_low);
    start();ignore=true;pro112_cpu_dim(false);assert(pc112.fault==PC_RESTORE);
    reset();ignore=true;pro112_cpu_arm();pro112_cpu_dim(true);
    assert(!pc_idle_step() && pc112.fault==PC_CONTROL && ctl==INITIAL);
    reset();pro112_cpu_arm();peer_fail=true;pro112_cpu_dim(true);
    assert(!pc_idle_step() && pc112.fault==PC_CONTROL && ctl==INITIAL && !peers_low);
    start();restore_fail=true;pro112_cpu_dim(false);
    assert(pc112.fault==PC_RESTORE && ctl==INITIAL && !peers_low);
    assert(!package_reads && !config_reads && !package_lines);
    struct initramfs_file f={.size=1,.data=(const uint8_t *)"0"};
    marker=&f;
    start();pro112_cpu_report();
    f.data=(const uint8_t *)"1";
    reset();signature=0;pro112_cpu_arm();pro112_cpu_report();
    assert(!package_reads && !pc_phases && !package_lines);
    device_count=1;
    start();pro112_cpu_dim(false);pro112_cpu_dim(true);pro112_cpu_report();
    assert(pc_phases==2 && package_reads==6 && config_reads==8 && package_lines==4);
    assert(pc_package[1].devices[0].bdf==0x20b && pc_package[0].devices[0].pci.state==1);
    pc_phases=0;device_count=33;
    start();pro112_cpu_report();
    assert(config_reads==8 && !pc_package[0].count && !pc_package[1].count && package_lines==6);
    marker=NULL;
    unsigned prior_reads=reads;
    pc_work_switch();
    assert(!pc_recording && reads==prior_reads);
    work_marker=&f;
    reset();signature=0;pro112_cpu_arm();
    assert(!pc_work_enabled);
    start();
    assert(pc_recording==pc_work);
    now+=90;pc_work_switch();
    fake.identity++;now+=30;pc_work_switch();
    fake.identity--;now+=50;pro112_cpu_dim(false);
    assert(!pc_recording && pc_work[0].count==2 && !pc_work[0].invalid);
    assert(pc_work[0].rows[0].ref==140 && pc_work[0].rows[0].turns==2 &&
           pc_work[0].rows[0].peak==90 && pc_work[0].rows[1].ref==30);
    assert(!strcmp(pc_work[0].rows[0].name,"test_task"));
    pro112_cpu_dim(true);
    for(unsigned i=0;i<=PC_WORK_ROWS;i++) {
        fake.identity++;now++;pc_work_switch();
    }
    pro112_cpu_dim(false);
    assert(pc_work[1].count==PC_WORK_ROWS && pc_work[1].invalid && !pc112.fault);
    pro112_cpu_dim(true);now--;pc_work_switch();now+=2;pro112_cpu_dim(false);
    assert(pc_work[2].invalid==1);
    pro112_cpu_dim(true);now++;pro112_cpu_dim(false);
    pro112_cpu_dim(true);assert(!pc_recording);pro112_cpu_report();
    assert(!pc112.fault && pc112.restores==5 && pc112.count==8);
    puts("Pro11,2 CPU: PASS 256 repeated dim/C7s/restores, idle wake, lifecycle and rollback");
}
