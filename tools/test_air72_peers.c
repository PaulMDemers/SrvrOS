#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include "../kernel/src/arch/x86_64/air72_peers.inc"
#include <srvros/xhci.h>
#include "../kernel/src/arch/x86_64/air72_pci_wake.inc"

static struct pci_device dev[26];
static uint32_t cfg[26][64];
static unsigned count, writes, log_bus[8], drop, pending, delay, bad_read;
static bool clock_failed,home_test;
static unsigned switch_ready_at;
static unsigned root_reads,root_writes,root_fences,decode_writes;
static bool withdrawal_model;
static unsigned withdrawal_drop,withdrawal_drift;
static unsigned usb_fault, usb_commands, assignments, probes, revocations, upper_writes;
static bool expect_retained_wake,expect_rollback;
static struct xhci_air72_reset_report reset_sample;
static enum xhci_air72_reset_result retained_result;
enum xhci_air72_reset_result xhci_air72_reset(const struct pci_device *p,bool retained_wake,
                                              struct xhci_air72_reset_report *report) {
    assert(p==dev+3 && (cfg[3][1]&0xfbff)==2 && cfg[3][4]==AIR_USB_BAR && !cfg[3][5]);
    assert(!probes++);
    assert(retained_wake==expect_retained_wake);
    assert((report==NULL)==expect_rollback);
    if (report) {
        assert(report!=&air_reset_report && !report->waits && !report->power && !report->reader && !report->stable);
        *report=reset_sample;
    }
    if (retained_wake) {
        assert(report);
        if (retained_result==XHCI_AIR_RESET_OK) report->waits=101;
        return retained_result;
    }
    if (usb_fault==28) cfg[3][1]|=4;
    if (usb_fault==11 || usb_fault==37 || usb_fault==12 || usb_fault==36) return XHCI_AIR_RESET_REFUSED;
    if (usb_fault>=78 && usb_fault<86) return (enum xhci_air72_reset_result)(usb_fault-78);
    if (usb_fault==86) cfg[8][7]^=1u<<31;
    if (usb_fault==87) { cfg[8][8]=0xc150c140; cfg[1][4]=0xd0000004; }
    if (usb_fault==88) cfg[8][8]=0xc160c160;
    if (usb_fault==89) cfg[9][6]^=256;
    if (usb_fault==90) cfg[8][7]^=1;
    return XHCI_AIR_RESET_OK;
}
static unsigned command_test,command_calls;
static bool air_dma_ready(void) { return command_test!=5; }
static bool scheduler_s3_parked(void) { return command_test!=6; }
static bool lapic_periodic_timer_paused(void) { return command_test!=7; }
enum xhci_air72_command_result xhci_air72_command(const struct pci_device *p,bool (*guard)(void)) {
    assert(p==dev+3 && guard() && probes==1 && !command_calls++ && (cfg[3][1]&7)==2);
    if (command_test==9) cfg[1][4]^=0x1000000;
    if (command_test==4 || command_test==9) cfg[3][1]|=4;
    if (command_test>=10) return (enum xhci_air72_command_result)(command_test-5);
    return command_test<=4 ? (enum xhci_air72_command_result)command_test : XHCI_AIR_DONE;
}
static unsigned halt_test;
enum xhci_air72_result xhci_air72_wake(const struct pci_device *p) {
    assert(p==dev+3 && (cfg[3][1]&0xffff)==2 && air_dma_ready());
    if (halt_test==1) cfg[3][1]|=4;
    return halt_test==2 ? XHCI_AIR_STATUS : XHCI_AIR_MATCH;
}
#include "../kernel/src/arch/x86_64/air72_command_probe.inc"
static bool air_online=true;
static bool scheduler_home_held(void) { return home_test; }
static bool console_framebuffer_muted(void) { return home_test; }
static bool workspace_active(void) { return home_test; }
#define console_printf(...) ((void)0)
#include "../kernel/src/arch/x86_64/air72_devices.inc"
#undef console_printf
#include "../kernel/src/arch/x86_64/air72_dma.h"

static bool dma_read_test(void *arg,uint32_t offset,uint32_t *value) {
    unsigned *count=arg;
    static const uint32_t registers[32]={[0]=16,[2]=0x20660462,[3]=0xd2008c,[4]=0xf010da,[7]=0x41000000};
    assert(offset<=0x7c && !(offset&3));
    if (++*count==command_test) return false;
    *value=registers[offset/4];
    if (command_test==100 && offset==28) *value|=1u<<31;
    if (command_test==101 && offset==0x64) *value=1;
    if (command_test==102 && offset==8) *value^=1;
    if (command_test==103 && offset==32 && *count>24) *value=4096;
    if (command_test==104 && offset==28 && *count>24) *value=0;
    return true;
}
static void test_air_dma(void) {
    unsigned count=0;
    struct intel_dma_io io={.ctx=&count,.read=dma_read_test};
    command_test=0;
    assert(air_dma_untranslated(&io) && count==48);
    for (command_test=1;command_test<=104;command_test++) {
        if (command_test>48 && command_test<100) continue;
        count=0;
        assert(!air_dma_untranslated(&io));
    }
    puts("air72-dma: PASS translation, protected memory, unstable root, identity and 48 read faults");
}

static void root_write(const struct pci_device *p,uint8_t off,uint32_t value,bool half) {
    unsigned i=p-dev;
    assert(i<AIR_ROOT_COUNT && i!=3 && probes==1 && !(cfg[i][1]&7) && (cfg[3][1]&7)==2);
    assert(half==(air_root_bridge(i) && off==0x1c));
    if (withdrawal_model) {
        assert(!(cfg[6][1]&7) && !(cfg[14][1]&7));
        assert((i==6 || i==14) && off==16 && value==dev[i].bar[0]);
    }
    assert(air_root_bridge(i) ? (off>=0x18 && off<=0x30) : (off==16 || (off==20 && i==2 && usb_fault==59 && !value) || off==24 || off==32));
    assert(!(off&3));
    if (off==0x18 && air_root_bridge(i)) {
        assert(!((cfg[i][6]^value)&0xff000000u));
        uint32_t live[AIR_ROOT_BRIDGES];
        for (unsigned n=0;n<AIR_ROOT_BRIDGES;n++) live[n]=cfg[AIR_FIRST_BRIDGE+n][6];
        live[i-AIR_FIRST_BRIDGE]=value;
        assert(air_bus_ranges(live,false));
    }
    if (air_root_bridge(i)) {
        if (off==0x28 || off==0x2c) assert((cfg[i][9]&0x000f000f)==0x10001);
        if (off==0x30) assert((cfg[i][7]&0x0f0f)==0x0101);
        if (usb_fault>=144 && usb_fault<=147) {
            static const unsigned order[]={0x2c,0x28,0x24};
            assert(root_writes<3 && off==order[root_writes]);
        }
    }
    ++root_writes;
    if (usb_fault>=145 && usb_fault<=147 && root_writes==usb_fault-144) return;
    if (usb_fault==148 && off==0x24) return;
    if (usb_fault==168 && off==0x28) return;
    if (usb_fault==149 && off==0x28) cfg[8][1]|=2;
    if (usb_fault>=119 && usb_fault<=122 && root_writes==usb_fault-118) return;
    if (usb_fault==94 || (usb_fault==105 && root_writes==2)) return;
    if (half) value|=cfg[i][off/4]&0xffff0000;
    cfg[i][off/4]=value;
    if (usb_fault==95) cfg[i][1]|=4;
    if (usb_fault==100) cfg[9][6]=0;
    if (usb_fault==106) cfg[1][4]^=0x1000000;
}
void pci_write_config32(const struct pci_device *p, uint8_t off, uint32_t value) {
    if (home_test) {
        assert(p==dev+17 && (off==16 || off==24) && cfg[17][1]==0x100400);
        cfg[17][off/4]=value;
        return;
    }
    if (p!=dev+3) { root_write(p,off,value,false); return; }
    assert(p==dev+3 && !(cfg[3][1]&7) && !probes && !usb_commands);
    if (off==20) {
        assert(cfg[3][5] && !value && !upper_writes++ && !assignments);
        if (usb_fault!=42) cfg[3][5]=0;
        if (usb_fault==43) cfg[3][1]|=4;
        if (usb_fault==44) cfg[3][4]^=0x10000;
        return;
    }
    assert(off==16 && value==AIR_USB_BAR && cfg[3][4]!=value && !cfg[3][5] && !assignments++);
    if (usb_fault!=7 && usb_fault!=45) cfg[3][4]=value;
    if (usb_fault==46) cfg[8][8]=0xc160c160;
    if (usb_fault==47) cfg[3][1]|=2;
}

uint64_t pci_device_count(void) { return count; }
const struct pci_device *pci_device_at(uint64_t n) { return n < count ? dev + n : NULL; }
uint32_t pci_read_config32(const struct pci_device *p, uint8_t off) {
    assert(!(off & 3));
    if (p==dev+2 && off==16 && usb_fault==77 && ++root_reads==2)
        return cfg[2][4]^0x4000;
    return cfg[p - dev][off / 4];
}
uint8_t pci_read_config8(const struct pci_device *p, uint8_t off) {
    return pci_read_config32(p, off & ~3) >> (8 * (off % 4));
}
uint16_t pci_read_config16(const struct pci_device *p, uint8_t off) {
    assert(!(off & 1));
    if (off == 4 && bad_read && writes == bad_read) {
        bad_read = 0;
        return UINT16_MAX;
    }
    if (off == 0x9a && writes == 2 && p->bus == 3 && pending) {
        pending--;
        return 0x20;
    }
    return pci_read_config32(p, off & ~3) >> (8 * (off % 4));
}
void pci_write_config16(const struct pci_device *p, uint8_t off, uint16_t value) {
    if (home_test) {
        assert(off==4 && (p==dev+1 || p==dev+7 || p==dev+10 || p==dev+17));
        assert(p==dev+10 || !(value&4));
        cfg[p-dev][1]=(cfg[p-dev][1]&0xffff0000u)|value;
        return;
    }
    if (p!=dev+3 && off!=4) { root_write(p,off,value,true); return; }
    if (p==dev+3) {
        uint16_t before=cfg[3][1];
        assert(off==4 && !(value&~0x402u) && (before&0x400)==(value&0x400));
        bool moved=cfg[3][4]!=AIR_USB_BAR || cfg[3][5];
        if ((before&4) || (moved && (before&2))) {
            assert((before&~(moved?6u:4u))==value && !revocations++);
            assert(!assignments && !upper_writes && !probes && !usb_commands);
            if (usb_fault!=25 && usb_fault!=48) cfg[3][1]=0x100000|value;
            if (usb_fault==26) cfg[3][4]^=0x10000;
            return;
        }
        assert(before==(value^2u));
        assert(cfg[3][4]==AIR_USB_BAR && !cfg[3][5] && ++usb_commands<=2);
        if (usb_fault!=10 && !(usb_fault==17 && !value)) cfg[3][1]=0x100000|value;
        return;
    }
    if (!p->bus) {
        unsigned i=p-dev;
        uint16_t before=cfg[i][1];
        assert(off==4 && probes==1 && !root_writes && i<AIR_ROOT_COUNT && i!=3);
        if (withdrawal_model) {
            assert((i==6 && ((before==6 && value==2) || (before==2 && !value))) ||
                   (i==14 && before==1 && !value));
            if (i==14) assert(!(cfg[6][1]&7));
        } else assert(i==1 || i==2 || i==8);
        if (before&4) assert(!decode_writes && value==(before&~4u));
        else {
            assert((before&3) && value==(before&~3u));
            ++decode_writes;
        }
        ++root_fences;
        if (withdrawal_drop==root_fences) return;
        if (withdrawal_drift==root_fences) cfg[14][8]^=0x20;
        if (usb_fault>=130 && usb_fault<=133 && root_fences==usb_fault-129) return;
        cfg[i][1]=(cfg[i][1]&0xffff0000u)|value;
        if (usb_fault==134) cfg[8][8]^=0x100000;
        if (usb_fault==135) cfg[3][1]|=4;
        if (usb_fault==143) cfg[1][0x60/4]=3u<<16;
        return;
    }
    assert(off == 4 && (p->bus == 2 || p->bus == 3 || p->bus == 7));
    assert(writes < 8 && (pci_read_config16(p, 4) ^ value) == 4);
    log_bus[writes++] = p->bus;
    if (drop != writes) cfg[p - dev][1] = 0x100000 | value;
}
bool timer_delay_us(uint64_t us) {
    assert(us == 10 || us == 1000);
    delay++;
    if (us==1000 && switch_ready_at==delay) cfg[19][1]=7;
    return !clock_failed;
}

static struct air_peer_hold setup(void) {
    count = 26;
    writes = drop = pending = delay = bad_read = 0;
    clock_failed = false;
    memset(cfg, 0, sizeof cfg);
    memset(dev, 0, sizeof dev);
    dev[3].device = 20;
    cfg[3][0] = 0x9cb18086;
    cfg[3][1] = 2;
    for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
        const struct air_peer_spec *s = &air_peers[i];
        struct pci_device *p = &dev[s->index];
        p->bus = s->bus;
        p->vendor_id = s->id;
        p->device_id = s->id >> 16;
        uint32_t *c = cfg[s->index];
        c[0] = s->id;
        c[1] = 0x100000 | s->original;
        c[2] = s->class_revision;
        c[4] = p->bar[0] = 0x12340000;
        c[11] = s->subsystem;
        c[13] = 0x40;
        c[0x40/4] = 0x9001;
        c[0x90/4] = 0x20010;
    }
    return (struct air_peer_hold){0};
}

static void originals(void) {
    assert(cfg[16][1] == 0x100006 && cfg[17][1] == 0x100006 &&
           cfg[18][1] == 0x100006 && cfg[25][1] == 0x100007 && cfg[3][1] == 2);
}

static void test_routes(void) {
    struct air_peer_hold hold = setup();
    for (unsigned i = 0; i < AIR_FUNCTIONS; ++i) {
        if (!cfg[i][0]) cfg[i][0] = ((i+1) << 16) | 0x8086;
        dev[i].vendor_id = cfg[i][0];
        dev[i].device_id = cfg[i][0] >> 16;
        if (i >= 4 && i < 4 + AIR_BRIDGES) {
            dev[i].class_code = 6;
            dev[i].subclass = 4;
            dev[i].header_type = 1;
            cfg[i][3] = 1 << 16;
        }
    }
    assert(air_peers_begin(&hold));
    struct air_routes state = {0};
    assert(!air_routes_check(&state, false) && air_routes_check(&state, true));
    assert(!air_routes_check(&state, true) && air_routes_check(&state, false));
    cfg[4][7] ^= 1u << 31; /* secondary status is volatile */
    assert(air_routes_check(&state, false));
    for (unsigned i = 0; i < AIR_FUNCTIONS; ++i) {
        unsigned end = dev[i].header_type ? 13 : 10;
        for (unsigned k = 0; k < end; ++k) {
            if (k == 2) continue;
            uint32_t bit = k == 3 ? (1u << 16) : 1;
            cfg[i][k] ^= bit;
            assert(!air_routes_check(&state, false) && state.command_only==(k==1));
            cfg[i][k] ^= bit;
        }
    }
    cfg[0][1]^=4;
    cfg[25][4]^=16;
    assert(!air_routes_check(&state, false) && !state.command_only);
    cfg[25][4]^=16;
    assert(!air_routes_check(&state, false) && state.command_only);
    cfg[0][1]^=4;
    --count;
    assert(!air_routes_check(&state, false) && !state.command_only);
    ++count;
    assert(air_routes_check(&state, false) && writes == 3);
    assert(air_peers_restore(&hold));
    assert(!air_routes_check(&state, false));
    puts("air72-resources: PASS commands, endpoints, bridge windows and status isolation");
}

/* Populate the 16 board functions before capturing the held routes.
 * Keep the USB fixture and the downstream devices independent. */
static void setup_root(void) {
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        if (i==AIR_USB_INDEX) continue;
        const struct air_root_resource *r=&air_root[i];
        struct pci_device *p=dev+i;
        p->device=r->devfn>>3;
        p->function=r->devfn&7;
        uint32_t *c=cfg[i];
        c[0]=((uint32_t)r->id<<16)|0x8086;
        c[2]=r->class_rev;
        if (i>=8 && i<=12) {
            unsigned bus=i==11?5:i==12?4:i-7;
            c[6]=(bus<<8)|((bus==5?155:bus)<<16);
            c[7]=0xf0; c[8]=0xfff0; c[9]=0x1fff1;
        } else {
            c[1]=2;
            c[4]=p->bar[0]=r->flags;
        }
    }
    cfg[1][4]=dev[1].bar[0]=0xc0000004;
    cfg[1][6]=dev[1].bar[2]=0xb000000c;
    cfg[1][8]=dev[1].bar[4]=0x3001;
    cfg[1][0x60/4]=1u<<16;
    cfg[14][8]=dev[14].bar[4]=0xefa1;
    cfg[2][4]=dev[2].bar[0]=0xc1610004;
}

static void setup_air_root(void) {
    setup();
    root_fences=decode_writes=0;
    root_writes=usb_commands=assignments=probes=revocations=upper_writes=0;
    cfg[3][1]=0x100002; cfg[3][2]=0x0c033003; cfg[3][4]=dev[3].bar[0]=AIR_USB_BAR;
    setup_root();
    cfg[3][11]=0x72708086; cfg[3][13]=0x70; cfg[3][0x70/4]=0x30001;
    for (unsigned i=0;i<AIR_FUNCTIONS;i++) {
        if (!cfg[i][0]) cfg[i][0]=((i+1)<<16)|0x8086;
        dev[i].vendor_id=cfg[i][0];
        dev[i].device_id=cfg[i][0]>>16;
        if (i>=16 && !dev[i].bus) dev[i].bus=6;
        if ((i>=8 && i<=12) || (i>=19 && i<=24)) {
            dev[i].class_code=6; dev[i].subclass=4; dev[i].header_type=1;
            cfg[i][3]=1<<16; cfg[i][1]=7;
        }
    }
}

static void setup_retained_root(void) {
    setup_air_root();
    dev[19].bus=5;
    cfg[19][0]=0x156b8086;
    dev[19].device_id=0x156b;
    cfg[9][1]=cfg[11][1]=cfg[12][1]=cfg[19][1]=0;
    cfg[16][1]=cfg[18][1]=0x100000;
    cfg[16][4]=cfg[18][4]=0;
    cfg[17][1]=0x100402;
    for (unsigned i=20;i<26;i++) cfg[i][0]=UINT32_MAX;
}

/* After a first wake, a parked function may have lost its original
 * decode or bus master permission. A displaced BAR alone is repairable.
 * New access at the same time must still stop the plan before writes. */
static void test_retained_repair(void) {
    static const struct {
        enum xhci_air72_reset_result result;
        unsigned signal;
        uint32_t power_delta,reader_delta;
        bool first_stable,second_stable;
    } failures[]={
        {XHCI_AIR_TIMEOUT,2141,0,0,true,true},
        {XHCI_AIR_TIMEOUT,2141,0,0xfe0000,true,true}, /* change flags alone */
        {XHCI_AIR_TIMEOUT,2161,1,0,true,true},
        {XHCI_AIR_TIMEOUT,2161,2,0,true,true},
        {XHCI_AIR_TIMEOUT,2161,0x1f,0x140,true,true}, /* precedence over both */
        {XHCI_AIR_TIMEOUT,2162,4,0,true,true},
        {XHCI_AIR_TIMEOUT,2162,8,0,true,true},
        {XHCI_AIR_TIMEOUT,2162,16,0x140,true,true},
        {XHCI_AIR_TIMEOUT,2163,0,1,true,true},
        {XHCI_AIR_TIMEOUT,2163,0,2,true,true},
        {XHCI_AIR_TIMEOUT,2163,0,0x140,true,true},
        {XHCI_AIR_TIMEOUT,2163,0,0x200,true,true},
        {XHCI_AIR_TIMEOUT,2163,0,0x1000,true,true},
        {XHCI_AIR_TIMEOUT,2164,0x1f,0x140,false,true},
        {XHCI_AIR_TIMEOUT,2164,0x1f,0x140,true,false},
        {XHCI_AIR_TIMEOUT,2164,0,0,false,false},
        {XHCI_AIR_QUIET_DELAY,2151,0x1f,0x140,true,true},
        {XHCI_AIR_POLL_DELAY,2152,0x1f,0x140,true,true},
        {XHCI_AIR_CMD_ABSENT,2153,0,0,true,false},
        {XHCI_AIR_CMD_CHANGED,2154,0,0,false,false},
    };
    for (unsigned i=0;i<sizeof failures/sizeof *failures;i++) {
        /* Use a real first PCI recovery for every comparison. Even an
         * unstable sample must replace any previous successful sample. */
        setup_air_root();
        struct air_routes first={0};
        assert(air_routes_check(&first,true));
        reset_sample=(struct xhci_air72_reset_report){
            .power=0x15,.reader=0x201203,.stable=failures[i].first_stable};
        assert(air_wake_pci(&first)==AIR_ROOT_SAME && probes==1);
        assert(air_reset_report.stable==failures[i].first_stable && !air_reset_report.waits &&
               air_reset_report.power==0x15 && air_reset_report.reader==0x201203);

        setup_retained_root();
        struct air_routes routes={.retained=true};
        assert(air_routes_check(&routes,true) && air_routes_check(&routes,false));
        cfg[3][1]&=~2u; /* Temporary decode must be withdrawn on every failure. */
        cfg[2][4]=4;
        expect_retained_wake=true;
        reset_sample.power^=failures[i].power_delta;
        reset_sample.reader^=failures[i].reader_delta;
        reset_sample.stable=failures[i].second_stable;
        retained_result=failures[i].result;
        assert(air_wake_pci(&routes)==failures[i].signal);
        assert(probes==1 && !root_fences && !root_writes && usb_commands==2 && !(cfg[3][1]&7));
        assert(air_reset_report.stable==failures[i].first_stable && !air_reset_report.waits &&
               air_reset_report.power==0x15 && air_reset_report.reader==0x201203);
        expect_retained_wake=false;
    }
    expect_retained_wake=true;
    retained_result=XHCI_AIR_RESET_OK;
    reset_sample=(struct xhci_air72_reset_report){.power=7,.reader=0x201343,.stable=true};
    air_first_root.ready=false; /* Keep a generic refusal if no comparison exists. */
    for (unsigned access=0;access<=7;access++) {
        setup_retained_root();
        cfg[2][1]=0;
        struct air_routes routes={.retained=true};
        assert(air_routes_check(&routes,true) && air_routes_check(&routes,false));
        assert(!routes.command[2]);
        cfg[2][4]=4;
        cfg[2][1]=access;
        assert(air_wake_pci(&routes)==(access ? 2144 : AIR_ENDPOINT_RESTORED));
        assert(probes==1 && air_reset_report.waits==101 && !root_fences && root_writes==!access);
        assert(air_reset_report.stable && air_reset_report.power==7 && air_reset_report.reader==0x201343);
        assert(cfg[2][4]==(access ? 4 : dev[2].bar[0]) && cfg[2][1]==access);
    }
    expect_retained_wake=false;
    reset_sample=(struct xhci_air72_reset_report){0};
    puts("air72-retained: PASS reset waits and failures, displaced BAR, newly enabled decode or bus master, no unsafe repair");
}

static void test_retained_access(void) {
    /* First wake legitimately fences a displaced, active endpoint. The
     * saved sample must precede both command withdrawal and BAR repair. */
    setup_air_root();
    cfg[2][1]=7;
    struct air_routes first={0};
    assert(air_routes_check(&first,true));
    cfg[2][4]=4;
    assert(air_wake_pci(&first)==AIR_ENDPOINT_RESTORED && air_first_root.ready);
    assert(air_first_root.parked[2]==7 && air_first_root.image[2].command==7 &&
           air_first_root.image[2].word[0]==4 && root_fences==2 && root_writes==1);
    assert(!cfg[2][1] && cfg[2][4]==dev[2].bar[0]);
    expect_retained_wake=true;
    retained_result=XHCI_AIR_RESET_OK;
    for (unsigned added=1;added<=7;added++) {
        setup_retained_root();
        cfg[2][1]=7^added;
        struct air_routes routes={.retained=true};
        assert(air_routes_check(&routes,true));
        cfg[2][1]=7;
        cfg[2][4]=4;
        /* Same as wake one never grants rights on wake two. */
        unsigned signal=air_wake_pci(&routes);
        assert(signal/1000==5 && probes==1 && !root_writes && !root_fences);
        assert(cfg[2][1]==7 && cfg[2][4]==4 && air_first_root.image[2].word[0]==4);
        unsigned n=25*(signal/100%10-1)+5*(signal/10%10-1)+signal%10-1;
        assert(n/7==2 && n%7+1==added);
    }
    unsigned count=0;
    for (unsigned i=0;i<AIR_ROOT_COUNT;i++) {
        assert(air_root_target_index(i)==(i!=0 && i!=3 && i!=13));
        if (!air_root_target_index(i)) continue;
        for (unsigned gain=1;gain<=7;gain++) {
            setup_retained_root();
            bool bridge=air_root_bridge(i);
            if (!bridge && !(dev[i].bar[0]&~15u))
                cfg[i][4]=dev[i].bar[0]=0xc1800000|air_root[i].flags;
            cfg[i][1]=0;
            struct air_routes routes={.retained=true};
            assert(air_routes_check(&routes,true));
            cfg[3][1]&=~2u;
            cfg[i][1]=gain;
            cfg[i][bridge?8:4]=bridge ? 0xc150c140 : 0xc2000000|air_root[i].flags;
            struct air_root_image *ref=&air_first_root.image[i];
            ref->command=gain;
            for (unsigned k=0;k<(bridge?9u:6u);k++) ref->word[k]=cfg[i][k+4];
            for (unsigned change=0;change<=(bridge?10u:7u);change++) {
                if (change==1) ref->command^=0x400;
                if (change>=2) ref->word[change-2]^=1;
                probes=usb_commands=0;
                unsigned code=air_wake_pci(&routes);
                assert(probes==1 && !root_fences && !root_writes && usb_commands==2 &&
                       !(cfg[3][1]&7) && cfg[i][1]==gain && code/1000==(change?6u:5u));
                unsigned n=0;
                for (unsigned div=100;div;div/=10) {
                    unsigned digit=code/div%10;
                    assert(digit>=1 && digit<=5);
                    n=5*n+digit-1;
                }
                assert(n/7==i && n%7+1==gain);
                if (change==1) ref->command^=0x400;
                if (change>=2) ref->word[change-2]^=1;
                if (change<=1) count++;
            }
        }
    }
    assert(count==182);
    expect_retained_wake=false;
    setup_air_root();
    first=(struct air_routes){0};
    assert(air_routes_check(&first,true));
    cfg[2][4]=4;
    cfg[2][1]=6;
    assert(air_wake_pci(&first)==AIR_ROOT_NEW_ACCESS && !air_first_root.ready);
    assert(!root_fences && !root_writes);
    puts("air72-access: PASS 182 retained signals, pre-fence capture, per-word and command changes, zero root writes");
}

/* Model the captured first wake and the same firmware on a second
 * transition. Only the MEI grant has been observed on wake two. */
static struct air_routes withdrawal_setup(bool repeat) {
    if (repeat) setup_retained_root();
    else setup_air_root();
    expect_retained_wake=repeat;
    retained_result=XHCI_AIR_RESET_OK;
    dev[6].header_type=0x80;
    cfg[6][3]=0x800000;
    cfg[6][4]=dev[6].bar[0]=0xc161b104;
    cfg[14][4]=dev[14].bar[0]=0xc161b004;
    cfg[6][1]=0x100000|(repeat?0:6);
    cfg[14][1]=0x2800000|(repeat?0:3);
    struct air_routes routes={.retained=repeat};
    assert(air_routes_check(&routes,true) && air_routes_check(&routes,false));
    cfg[6][1]=0x100006;
    cfg[14][1]=0x2800001;
    cfg[6][4]=0xfed1b004;
    cfg[14][4]=4;
    return routes;
}

static void test_retained_withdrawal(void) {
    withdrawal_model=true;
    for (unsigned fault=0;fault<=23;fault++) {
        struct air_routes first=withdrawal_setup(false);
        if (fault==1) cfg[6][1]&=~4u;
        if (fault==2) cfg[14][1]&=~1u;
        if (fault==3) first.command[6]=7;
        if (fault==4) first.command[14]=1;
        if (fault==5) first.command[6]=2;
        if (fault==6) withdrawal_drop=3;
        unsigned initial=air_wake_pci(&first);
        withdrawal_drop=0;
        if (fault==5 || fault==6) {
            assert(initial==(fault==5 ? AIR_ROOT_NEW_ACCESS : AIR_ROOT_FENCE));
            assert(!air_verified_withdrawals && !root_writes);
        } else {
            assert(initial==AIR_ENDPOINT_RESTORED && root_writes==2);
            assert(cfg[6][1]==0x100000 && cfg[14][1]==0x2800000);
            assert(air_verified_withdrawals==((fault==1 || fault==3)?0x4000u:
                                               (fault==2 || fault==4)?0x40u:0x4040u));
        }
        struct air_routes repeat=withdrawal_setup(true);
        switch (fault) {
        case 7: repeat.command[6]=2; break;
        case 8: repeat.command[14]=2; break;
        case 9: cfg[6][1]|=1; break;
        case 10: cfg[14][1]|=4; break;
        case 11: cfg[6][4]^=0x1000; break;
        case 12: cfg[14][8]^=0x20; break;
        case 13: dev[6].bar[0]^=0x1000; break;
        case 14: dev[14].bar[0]^=0x1000; break;
        case 15: cfg[6][4]=dev[6].bar[0]; break;
        case 16: cfg[14][4]=dev[14].bar[0]; break;
        case 17: case 18: case 19: withdrawal_drop=fault-16; break;
        case 20: withdrawal_drift=1; break;
        case 21: cfg[14][1]&=~1u; break;
        case 22: cfg[6][1]&=~6u; break;
        case 23: cfg[6][3]=dev[6].header_type=0; break;
        }
        unsigned result=air_wake_pci(&repeat);
        withdrawal_drop=withdrawal_drift=0;
        assert(probes==1);
        if (!fault || fault==21 || fault==22) {
            assert(result==AIR_ENDPOINT_RESTORED && root_writes==2);
            assert(root_fences==(!fault ? 3u : fault==21 ? 2u : 1u));
            assert(air_repeated_withdrawals==(!fault ? 0x4040u : fault==21 ? 0x40u : 0x4000u));
            assert(cfg[6][1]==0x100000 && cfg[14][1]==0x2800000);
            assert(cfg[6][4]==0xc161b104 && cfg[14][4]==0xc161b004);
        } else {
            assert(!air_repeated_withdrawals && !root_writes);
            if (fault>=17 && fault<=20) assert(result==AIR_ROOT_FENCE);
            else {
                assert(!root_fences && (result==AIR_ROOT_NEW_ACCESS || result/1000==5 || result/1000==6));
                if (fault==3 || fault==13) assert(result==5253);
                if (fault==4 || fault==14) assert(result==5454);
            }
        }
    }
    expect_retained_wake=withdrawal_model=false;
    puts("air72-withdraw: PASS exact MEI and SMBus withdrawals, first evidence, gains, BARs, status, ordering and failed writes");
}

static void test_retained_paths(void) {
    setup_retained_root();
    struct air_peer_hold h={.wlan_parked=true,.retained=true};
    struct air_routes routes={.retained=true};
    cfg[3][1]=0x100006;
    struct air_peer_hold live=h;
    assert(air_peer_devices(&live,true) && air_peer_devices(&live,false));
    assert(!air_peers_begin(&h) && !h.checked && !writes);
    cfg[3][1]=0x100002;
    assert(air_peers_begin(&h) && h.checked==2 && !h.attempted && !writes);
    assert(air_routes_check(&routes,true) && air_routes_check(&routes,false));
    assert(!air_routes_check(&(struct air_routes){0},true));
    const unsigned faults[][2]={{16,1},{18,1},{19,6},{11,1},{17,4},{20,0},{25,0}};
    for (unsigned j=0;j<sizeof faults/sizeof faults[0];j++) {
        uint32_t *word=&cfg[faults[j][0]][faults[j][1]];
        *word^=0x400;
        assert(!air_peers_check(&h,false) && !air_routes_check(&routes,false));
        *word^=0x400;
    }
    cfg[18][4]=4096;
    assert(!air_routes_check(&routes,false));
    cfg[18][4]=0;
    assert(air_routes_check(&routes,false) && air_peers_restore(&h) && !writes);
    assert(air_abort_fenced(dev+3));
    halt_test=2;
    assert(!air_abort_fenced(dev+3));
    halt_test=1;
    assert(!air_abort_fenced(dev+3) && !air_abort_fenced(dev+3));
    halt_test=0;
    cfg[3][1]&=~4u;
    expect_rollback=true;
    probes=command_calls=0;
    for (command_test=5;command_test<=7;command_test++)
        assert(!air_abort_rebuild(&routes,&h) && !probes && !command_calls);
    command_test=4;
    cfg[17][1]|=4;
    assert(!air_abort_rebuild(&routes,&h) && !probes);
    cfg[17][1]&=~4u;
    usb_fault=11;
    assert(!air_abort_rebuild(&routes,&h) && probes==1 && !command_calls);
    probes=usb_fault=0;
    assert(air_abort_rebuild(&routes,&h) && probes==1 && command_calls==1);
    assert(!air_abort_rebuild(&routes,&h) && probes==1 && command_calls==1);
    command_test=command_calls=probes=0;
    expect_rollback=false;
}

static void test_home_devices(void) {
    struct air_peer_hold h=setup();
    h.wlan_parked=true;
    assert(!air_peers_begin(&h) && !writes);
    cfg[17][1]=0x100402;
    assert(air_peers_begin(&h) && writes==2 && h.attempted==9);
    assert(air_peers_restore(&h) && cfg[17][1]==0x100402);
    home_test=true;
    for (unsigned fault=0;fault<13;fault++) {
        usb_fault=0;
        command_test=0;
        setup_air_root();
        cfg[1][1]=7;
        cfg[7][1]=fault==12?6:0x402;
        cfg[7][11]=0x72708086;
        cfg[7][4]=dev[7].bar[0]=0xc1614004;
        cfg[10][8]=0xc120c100;
        cfg[17][1]=0x100402;
        cfg[17][4]=dev[17].bar[0]=0xc1200004;
        cfg[17][6]=dev[17].bar[2]=0xc1000004;
        cfg[17][0x40/4]=0x39001;
        air_home_routes=(struct air_routes){0};
        assert(air_routes_check(&air_home_routes,true));
        cfg[3][1]=0x100006;
        cfg[10][1]=cfg[1][1]=cfg[7][1]=0;
        cfg[17][1]=0x100000;
        if (!fault) cfg[17][4]=cfg[17][6]=4;
        if (fault==2) cfg[17][6]^=4096;
        if (fault==3) cfg[17][11]^=1;
        if (fault==4) cfg[7][11]^=1;
        if (fault==5) cfg[1][4]^=1<<24;
        if (fault==6) cfg[10][8]^=1<<20;
        if (fault==7) cfg[17][0x44/4]=3;
        if (fault==8) cfg[17][0x98/4]=0x200000;
        if (fault==9) command_test=5;
        if (fault==10) cfg[3][1]^=4;
        if (fault==11) cfg[17][0]=~0u;
        bool ok=s3_air72_home_devices();
        assert(ok==(fault<2));
        assert(!(cfg[17][1]&4) && !(cfg[7][1]&4) && !(cfg[1][1]&4));
        if (ok) {
            assert(cfg[17][1]==0x100402 && cfg[7][1]==0x402 && cfg[1][1]==2);
            assert(cfg[17][4]==0xc1200004 && cfg[17][6]==0xc1000004 && cfg[10][1]==7);
            assert(!s3_air72_home_devices());
            struct air_route_delta delta=air_compare_routes(&air_home_routes);
            assert(!delta.missing && !delta.bars && !delta.windows && (delta.commands&2));
            cfg[16][4]^=4096;
            cfg[19][8]^=4096;
            cfg[25][0]=UINT32_MAX;
            delta=air_compare_routes(&air_home_routes);
            assert(delta.missing==(1u<<25) && delta.bars==(1u<<16) && delta.windows==(1u<<19));
        }
    }
    home_test=false;
    command_test=0;
    puts("air72-devices: PASS parked radio, lost BARs, admission, identity, DMA and single use");
}

static void test_air_wake(void) {
    static const unsigned expected[]={
        41, 12, 12, 12, 41, 41, 41, 14, 13, 13,
        14, 2111, 2111, 41, 41, 42, 41, 14, 12, 12,
        13, 12, 41, 12, 41, 14, 14, 41, 14, 42,
        41, 41, 12, 12, 13, 41, 2111, 2111, 41, 12,
        12, 41, 14, 14, 14, 14, 13, 14, 14, 12,
        12, 12, 41, 41, 13, 41, 42, 42, 42, 42,
        13, 13, 13, 13, 43, 13, 13, 13, 13, 13,
        13, 13, 43, 2131, 13, 42, 13, 13, 2111, 2112,
        2113, 2114, 2141, 2142, 2143, 41, 41, 44, 2134, 2122,
        2132, 42, 43, 44, 2134, 2134, 2122, 2122, 2144, 43,
        2134, 42, 2131, 43, 2134, 2133, 2134, 43, 41, 43,
        43, 43, 2123, 2123, 2122, 2122, 2122, 41, 43, 2134,
        2134, 2134, 2134, 2123, 43, 2122, 2122, 43, 43, 44,
        2124, 2124, 2124, 2124, 2124, 14, 2123, 42, 2131, 2131,
        2131, 2123, 2123, 2134, 43, 2133, 2133, 2133, 2133, 2133,
        2133, 2133, 2132, 43, 43, 2133, 43, 2133, 2132, 2122,
        43, 41, 43, 2134, 2134, 2134, 2134, 2133, 2133, 43,
    };
    for (usb_fault=0;usb_fault<sizeof expected/sizeof *expected;usb_fault++) {
        setup_air_root();
        struct air_routes s={0};
        assert(air_routes_check(&s,true));
        cfg[3][1]=0x100000;
        cfg[3][4]=4;
        switch(usb_fault) {
        case 1: cfg[3][0]++; break;
        case 2: cfg[3][0x74/4]=3; break;
        case 3: cfg[3][1]|=1; break;
        case 4: cfg[3][4]=0xc2000004; break;
        case 5: cfg[3][5]=1; break;
        case 6: cfg[3][1]|=2; break;
        case 8: cfg[8][8]=0xc160c160; break;
        case 9: cfg[1][4]=0xc1000004; break;
        case 13: cfg[17][1]^=4; break;
        case 14: cfg[17][4]=4; break;
        case 15: cfg[2][4]=4; break;
        case 16: cfg[3][4]=AIR_USB_BAR; cfg[3][1]|=2; break;
        case 18: cfg[3][0x70/4]=0x7005; break;
        case 19: cfg[3][11]++; break;
        case 20: cfg[8][0]=UINT32_MAX; break;
        case 21: cfg[3][2]++; break;
        case 22: cfg[19][6]++; break;
        case 23: cfg[3][13]=0xff; break;
        case 24: cfg[3][1]|=4; break; /* lost BAR, DMA on */
        case 25: case 26: cfg[3][1]|=4; break; /* dropped write or moved BAR */
        case 27: cfg[3][1]|=0x406; cfg[3][4]=AIR_USB_BAR; break;
        case 28: cfg[3][1]|=6; cfg[3][4]=AIR_USB_BAR; break; /* master returns */
        case 29: cfg[3][1]|=4; cfg[2][4]=4; break;
        case 30: cfg[3][1]|=4; cfg[17][4]=4; break;
        case 31: cfg[3][1]|=6; cfg[3][4]=AIR_USB_BAR; break;
        case 32: cfg[3][1]|=5; break;
        case 33: cfg[3][1]|=0x8004; break;
        case 34: cfg[3][1]|=4; cfg[8][8]=0xc160c160; break;
        case 35: cfg[3][1]|=6; break;
        case 36: case 37: cfg[3][1]|=0x404; break;
        case 38: cfg[3][1]|=4; cfg[3][4]=0xc2000004; break;
        case 39: cfg[3][1]|=4; cfg[3][0x74/4]=3; break;
        case 40: cfg[3][1]|=0xffff; break;
        case 41: case 42: case 43: case 44: case 45: case 46: case 47: case 48:
            cfg[3][1]|=0x406; cfg[3][4]=0xe8000004; cfg[3][5]=1; break;
        case 49: cfg[3][4]=0xc1601004; break;
        case 50: cfg[3][4]=0; break;
        case 51: cfg[3][5]=128; break;
        case 52: cfg[3][4]=AIR_USB_BAR; cfg[3][5]=1; cfg[3][1]|=6; break;
        case 53: cfg[3][4]=0xc2000004; cfg[3][1]|=6; break;
        case 54: cfg[3][4]=0xc2000004; cfg[3][1]|=6; cfg[12][9]=0xc161c161; break;
        case 55: cfg[3][4]=0xc2000004; cfg[3][1]|=2; break;
        case 56: cfg[1][4]=0xd0000004; break;
        case 57: cfg[1][8]=0x4001; break;
        case 58: cfg[2][4]=0xc15fc004; break; /* last 16 KiB before USB */
        case 59: cfg[2][4]=AIR_USB_BAR; cfg[2][5]=1; break;
        case 60: cfg[2][5]=128; break;
        case 61: cfg[14][8]=0x8000; break;
        case 62: cfg[2][4]=0xc160c004; break;
        case 63: cfg[1][6]=0xc000000c; break;
        case 64: cfg[8][8]=0xc150c140; break;
        case 65: cfg[1][12]=1; break;
        case 66: cfg[1][0x60/4]=3u<<16; break; /* incompatible aperture alignment */
        case 67: cfg[2][4]^=0x1000; break;
        case 68: cfg[7][2]++; break;
        case 69: cfg[7][9]=4; break;
        case 70: cfg[8][9]=0xc161c150; break; /* mixed range widths */
        case 71: cfg[8][9]=0xc151c141; cfg[8][11]=1; break;
        case 72: cfg[8][9]=0xc161c161; cfg[8][10]=cfg[8][11]=1; break;
        case 73: cfg[2][1]=0; cfg[2][4]=AIR_USB_BAR; break;
        case 74: cfg[4][4]=0xc160f000; break;
        case 75: cfg[2][4]=0xc1614004; break;
        case 76: cfg[6][5]=UINT32_MAX; break;
        case 77: root_reads=0; break; /* torn pair */
        case 91: case 94: case 95: case 100: case 106:
            cfg[2][1]=0x400; cfg[2][4]=4; break;
        case 92: case 93: case 105:
            if (usb_fault==105) cfg[8][10]=1;
            if (usb_fault==93) { cfg[2][1]=0; cfg[2][4]=4; }
            cfg[8][1]=0; cfg[8][6]=0; cfg[8][7]=0xdead0000; cfg[8][8]=0; cfg[8][9]=0x10001;
            break;
        case 96: cfg[8][1]=0; cfg[8][6]=cfg[9][6]; break;
        case 97: cfg[9][6]=s.window[1][0]=cfg[8][6]; break;
        case 98: cfg[2][1]=4; cfg[2][4]=4; break;
        case 99: cfg[8][1]=0; cfg[8][9]=0; break;
        case 101: cfg[1][1]=0; cfg[1][4]=4; cfg[1][6]=12; cfg[1][8]=1; break;
        case 102: cfg[1][1]=0; cfg[1][4]=0; break;
        case 103: cfg[8][1]=0; cfg[8][6]=0; cfg[8][9]=0; break;
        case 104: cfg[2][1]=0; cfg[2][4]=UINT32_MAX; break;
        case 107: cfg[12][1]=0; cfg[12][6]=0; break;
        case 108: cfg[8][6]|=0x80000000u; break; /* latency only */
        case 109: cfg[8][1]=0x540; cfg[8][6]=0x66000000; break;
        case 110: case 119: case 120: case 121: case 122:
            cfg[8][1]=0; cfg[9][1]=0x400;
            cfg[8][6]=0x11020200; cfg[9][6]=0x22010100; break;
        case 111: cfg[11][1]=0; cfg[11][6]=0x70000u|(5u<<8); break;
        case 112: cfg[8][6]=0xa0a000; break;
        case 113: cfg[8][6]=0; break;
        case 114: cfg[8][1]=0; cfg[8][6]=0x10000; break;
        case 115: cfg[8][1]=0; cfg[8][6]=0x10101; break;
        case 116: cfg[9][6]=s.window[1][0]=0; break; /* loses bus 2 */
        case 117: cfg[8][6]=s.window[0][0]=0; break; /* unused port */
        case 118: cfg[8][1]=0; cfg[8][6]=0x10100; s.window[0][0]=0; break;
        case 123: cfg[8][1]=0x80; cfg[8][6]=0; break;
        case 124: cfg[8][1]=0; cfg[8][6]=0; s.window[0][0]|=0x44000000; break;
        case 125: cfg[8][1]=0; cfg[8][4]=4; cfg[8][6]=0; break;
        case 126: cfg[8][1]=0; cfg[8][6]=0; cfg[9][6]=0x40200; break;
        case 127: cfg[8][1]=0; cfg[8][6]=0x12a0a000; break;
        case 128: cfg[8][1]=0; cfg[8][6]=0x12a0a000; cfg[8][8]=0; break;
        case 129: case 130: case 131: case 132: case 133: case 134: case 135:
            s.command[1]=7; cfg[1][1]=0x12000547; cfg[1][4]=0xd0000004;
            cfg[8][1]=0x100007; cfg[8][8]=0xc150c140; break;
        case 136: cfg[2][1]=0x82; cfg[2][4]=4; break;
        case 137: cfg[2][1]=0x400; cfg[2][4]=0xc1500004; break;
        case 138: cfg[2][1]=0; cfg[2][4]=0xc1500000; break;
        case 139: cfg[1][1]=0; cfg[1][4]=4; cfg[1][0x60/4]=3u<<16; break;
        case 140: cfg[1][1]=0; cfg[1][4]=0xc1500004; cfg[8][1]=0; cfg[8][9]=0; break;
        case 141: cfg[8][1]=0x87; cfg[8][8]=0xc150c140; break;
        case 142: cfg[1][4]=0xd0000004; cfg[8][8]=0xc150c140; cfg[8][1]=0x87; break;
        case 143: cfg[1][4]=0xd0000004; break;
        case 144: case 145: case 146: case 147: case 149:
            cfg[8][1]=0; cfg[8][9]=0xc161c161; cfg[8][10]=3; cfg[8][11]=4;
            s.window[0][4]=1; s.window[0][5]=2; break;
        case 148: cfg[8][1]=0; cfg[8][9]=0; break;
        case 150: cfg[8][1]=0; cfg[8][9]=0x10000; break;
        case 151: cfg[8][1]=0; cfg[8][9]=0; cfg[8][11]=1; break;
        case 152: cfg[8][1]=0; cfg[8][12]=1; break;
        case 153: cfg[8][1]=0; cfg[8][7]=0xbeef0101; cfg[8][12]=0xabcd0123;
            s.window[0][1]=0x01f1; s.window[0][6]=0x43210123; break;
        case 154: cfg[8][1]=0; cfg[8][8]=0x10; cfg[8][9]=s.window[0][3]=0xfff0; break;
        case 155: cfg[8][1]=0; cfg[8][8]=0x10; s.window[0][3]=0xc161c161; break;
        case 156: cfg[8][1]=0; cfg[8][9]=0xfff0; break;
        case 157: cfg[8][1]=0; cfg[8][9]=0x01000000; break;
        case 158: cfg[8][1]=0; cfg[8][9]=0; cfg[8][8]=0x01; break;
        case 159: cfg[8][1]=0; cfg[8][4]=0x1000; break;
        case 160: case 168:
            cfg[8][1]=0; cfg[8][9]=0x10001; s.window[0][4]=UINT32_MAX; break;
        case 161: cfg[8][10]=s.window[0][4]=UINT32_MAX; break;
        case 162:
            cfg[8][1]=0; cfg[8][10]=UINT32_MAX; s.window[0][3]=0xc151c141;
            s.window[0][4]=1; s.window[0][5]=2; break;
        case 163: cfg[8][1]=0; cfg[8][10]=UINT32_MAX; cfg[8][11]=1; break;
        case 164: cfg[8][1]=0; cfg[8][10]=UINT32_MAX; cfg[8][9]=0xfff0; break;
        case 165: cfg[8][1]=0; cfg[8][11]=UINT32_MAX; break;
        case 166: cfg[8][1]=0; cfg[8][12]=UINT32_MAX; break;
        case 167: cfg[8][1]=0; s.window[0][4]=UINT32_MAX; s.window[0][3]=0x10001; break;
        case 169: cfg[8][1]=0; cfg[8][9]=0; s.window[0][4]=UINT32_MAX; break;
        }
        unsigned signal=air_wake_pci(&s);
        if (signal!=expected[usb_fault]) fprintf(stderr,"case %u got %u expected %u\n",usb_fault,signal,expected[usb_fault]);
        assert(signal==expected[usb_fault]);
        static const unsigned write_count[]={
            1, 6, 7, 1, 1, 0, 0, 0, 4, 1, 3, 0, 5, 0, 2,
            1, 1, 0, 1, 4, 2, 0, 0, 0, 0, 0, 0, 1, 1, 2,
            3, 4, 0, 1, 0, 0, 2, 6, 5, 0, 0, 0, 0, 0, 0,
            0, 1, 0, 0, 4, 0, 0, 0, 3, 1, 2, 3, 1, 2, 0,
            0, 0, 5, 2, 0, 4, 0, 0, 0,
            4, 0, 4, 0, 0, 0, 0, 0, 3, 4,
        };
        _Static_assert(sizeof write_count/sizeof *write_count+91==sizeof expected/sizeof *expected,"missing count");
        if (usb_fault==110) assert(cfg[8][6]==0x11010100 && cfg[9][6]==0x22020200);
        if (usb_fault==109) assert(cfg[8][6]==0x66010100 && cfg[8][1]==0x540);
        if (usb_fault==103) assert(cfg[8][6]==0x10100 && cfg[8][9]==0x1fff1);
        if (usb_fault==160 || usb_fault==161 || usb_fault==169)
            assert(cfg[8][9]==0x1fff1 && cfg[8][10]==UINT32_MAX && !cfg[8][11]);
        if (usb_fault==144) assert(cfg[8][10]==1 && cfg[8][11]==2 && cfg[8][9]==0x1fff1);
        if (usb_fault==153) assert(cfg[8][7]==0xbeef01f1 && cfg[8][12]==0x43210123);
        bool bar=usb_fault==15 || usb_fault==29 || (usb_fault>=56 && usb_fault<=59) || usb_fault==75;
        bool window=usb_fault==64 || usb_fault==72;
        unsigned early=bar ? (usb_fault==59 ? 2 : 1) : window ? (usb_fault==64 ? 4 : 3) : usb_fault==87 ? 5 : 0;
        unsigned planned=usb_fault<91?early:write_count[usb_fault-91];
        if (root_writes!=planned) fprintf(stderr,"case %u writes %u expected %u\n",usb_fault,root_writes,planned);
        assert(root_writes==planned);
        if (usb_fault==129) {
            assert(root_fences==4 && decode_writes==2 && cfg[1][1]==0x12000540 && cfg[8][1]==0x100000);
            assert(cfg[1][4]==dev[1].bar[0] && cfg[8][8]==s.window[0][2]);
        } else if (usb_fault>=130 && usb_fault<=133) assert(root_fences==usb_fault-129);
        else if (usb_fault==134 || usb_fault==135 || usb_fault==143) assert(root_fences==1);
        else if (usb_fault==87) assert(root_fences==3);
        else assert(root_fences==(window?2:bar));
        if (usb_fault==92 || usb_fault==93) {
            assert(!cfg[8][1] && cfg[8][6]==0x10100 && cfg[8][7]==0xdead00f0);
            assert(cfg[8][8]==0xfff0 && cfg[8][9]==0x1fff1);
        }
        if (usb_fault==91 || usb_fault==93) assert(cfg[2][4]==0xc1610004 && !(cfg[2][1]&7));
        assert(!writes);
        bool high=usb_fault==5 || (usb_fault>=41 && usb_fault<=47) || usb_fault==52;
        assert(upper_writes==high);
        bool fence=usb_fault==6 || (usb_fault>=24 && usb_fault<=31) ||
            (usb_fault>=35 && usb_fault<=38) || (usb_fault>=41 && usb_fault<=48) ||
            usb_fault==52 || usb_fault==53 || usb_fault==55;
        assert(revocations==fence);
        bool checked=usb_fault==135 || expected[usb_fault]>=21 || usb_fault==17 || usb_fault==28;
        bool original=usb_fault==16 || usb_fault==27 || usb_fault==28 || usb_fault==31;
        bool temporary=checked && !original;
        assert(probes==checked);
        assert(assignments==((temporary && usb_fault!=52) || usb_fault==7 || usb_fault==10 ||
            (usb_fault>=45 && usb_fault<=47)));
        assert(usb_commands==(usb_fault==135?1u:temporary?2u:(usb_fault==10)));
        if (checked && usb_fault!=28 && usb_fault!=135) {
            assert((cfg[3][1]&7)==(original || usb_fault==17 ? 2 : 0));
            assert(cfg[3][4]==AIR_USB_BAR && !cfg[3][5]);
        }
        if (usb_fault==36 || usb_fault==37 || usb_fault==41)
            assert((uint16_t)cfg[3][1]==0x400);
        if (!usb_fault) {
            const unsigned signals[]={31,31,32,24,0,23,23,23,23,24,33,33,41,42,42,24,43,34};
            _Static_assert(sizeof signals/sizeof *signals==XHCI_AIR_RECEIPT+6,"cover all command outcomes");
            for (command_test=0;command_test<sizeof signals/sizeof *signals;command_test++) {
                usb_commands=command_calls=0;
                uint32_t saved=cfg[1][4];
                if (command_test==8) cfg[1][4]^=0x1000000;
                assert(air_command_probe(&s)==signals[command_test]);
                assert(command_calls==(command_test<=4 || command_test>=9));
                if (command_test==4 || command_test==9) {
                    assert((cfg[3][1]&7)==6 && usb_commands==1);
                    cfg[3][1]&=~6u;
                } else assert(!(cfg[3][1]&7) && usb_commands==command_calls*2);
                cfg[1][4]=saved;
            }
            puts("air72-command: PASS halted decode loan, timer guards, DMA refusal, root drift and rollback");
        }
    }
    uint32_t disabled[]={0x10100,0xf0,0xfff0,0x1fff1,UINT32_MAX,0,0};
    assert(!air_window_error(disabled));
    for (unsigned k=0;k<7;k++) {
        if (k==4) continue;
        uint32_t original=disabled[k];
        disabled[k]=k==1?UINT16_MAX:UINT32_MAX;
        assert(air_window_error(disabled));
        disabled[k]=original;
    }
    puts("air72-disabled: PASS all-ones upper base, entry and exit order, missing functions and dropped write");
    puts("air72-window: PASS forced Intel prefetch triplet, upper I/O, status preservation and interrupted replay");
    puts("air72-fence: PASS command withdrawal order, policy and status preservation, relocation, dropped writes and drift");
    puts("air72-bus: PASS latency, empty port, two-phase swap, active refusal and dropped route writes");
    puts("air72-root: PASS reset BARs, windows, bus collisions, halfword I/O, dropped writes and late drift");
    puts("air72-pci-wake: PASS integrated xHCI master withdrawal, 64-bit BAR recovery, active root conflicts, dropped writes and isolated downstream drift");
}

static void test_nhi_ready(void) {
    for (unsigned mode=0;mode<8;mode++) {
        setup();
        struct air_nhi_sample sample;
        dev[19]=(struct pci_device){.bus=5,.vendor_id=0x8086,.device_id=0x156b};
        cfg[19][0]=0x156b8086;
        cfg[19][1]=mode<3 ? 0 : 7;
        switch_ready_at=mode==1 ? 250 : 0;
        clock_failed=mode==2;
        if (mode==3) cfg[25][0]=UINT32_MAX;
        if (mode==4) cfg[25][0]^=1;
        if (mode==5) cfg[25][1]=3;
        if (mode==6) cfg[25][4]^=0x1000;
        assert(air_nhi_ready(&sample)==(mode==1 || mode==7));
        assert(!writes && delay==(mode==2?1:mode<=3?250:0));
        assert(sample.polls==(mode==2?1:delay+1));
    }
    puts("air72-nhi: PASS slow switch, timeout, missing NHI, changed BAR and command, no writes");
}

int main(void) {
    test_air_dma();
    test_retained_paths();
    test_retained_repair();
    test_retained_access();
    test_retained_withdrawal();
    test_home_devices();
    test_nhi_ready();
    test_air_wake();
    test_routes();
    struct air_peer_hold hold = setup();
    pending = 3;
    assert(air_peers_begin(&hold) && writes == 3 && hold.checked == 2 && delay == 3);
    assert(hold.attempted == 11 && hold.verified == 11 && !air_peers_begin(&hold));
    assert(cfg[16][1] == 0x100002 && cfg[17][1] == 0x100002 && cfg[25][1] == 0x100003);
    /* Before publication, while live, and after timer delivery. */
    for (unsigned check = 3; check <= 5; check++)
        assert(air_peers_check(&hold, false) && hold.checked == check && writes == 3);
    assert(air_peers_restore(&hold));
    const unsigned order[] = {2,3,7,7,3,2};
    assert(writes == 6 && !memcmp(log_bus, order, sizeof order));
    originals();
    /* A pending transaction at any of the three checkpoints must fail
     * immediately without polling or making another command change. */
    for (unsigned phase = 3; phase <= 5; phase++) {
        for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
            hold = setup();
            assert(air_peers_begin(&hold));
            for (unsigned j = 3; j < phase; j++) assert(air_peers_check(&hold, false));
            cfg[air_peers[i].index][0x98/4] = 0x200000;
            assert(!air_peers_check(&hold, false) && hold.checked == phase - 1);
            assert(hold.failed_bus == air_peers[i].bus && !delay && writes == 3);
            assert(air_peers_restore(&hold) && writes == 6 && !memcmp(log_bus, order, sizeof order));
            originals();
        }
    }
    for (unsigned fault = 0; fault < 21; fault++) {
        hold = setup();
        uint32_t *c = cfg[25];
        switch (fault) {
        case 0: count--; break;
        case 1: cfg[3][1] |= 4; break;
        case 2: cfg[3][0]++; break;
        case 3: dev[16].bus++; break;
        case 4: c[0]++; break;
        case 5: c[1]++; break;
        case 6: c[2]++; break;
        case 7: c[3] |= 0x10000; break;
        case 8: c[4]++; break;
        case 9: c[11]++; break;
        case 10: c[13] = 0x41; break;
        case 11: c[13] = 0x20; break;
        case 12: c[0x40/4] = 0x4001; break;
        case 13: c[0x40/4] = 0x29010; break;
        case 14: c[13] = 0xfc; c[63] = 0x20010; break;
        case 15: c[0x90/4] = 0x420010; break;
        case 16: c[0x90/4] = UINT32_MAX; break;
        case 17: c[0x98/4] = 0x200000; break;
        case 18: cfg[18][0x98/4] = 0x40000; break;
        case 19: c[1] = 7; break;
        case 20: c[0x90/4] = 0x10; break;
        }
        assert(!air_peers_begin(&hold) && !writes && air_peers_restore(&hold));
    }
    for (unsigned i = 1; i <= 3; i++) {
        hold = setup();
        drop = i;
        assert(!air_peers_begin(&hold) && air_peers_restore(&hold));
        originals();
        hold = setup();
        bad_read = i;
        assert(!air_peers_begin(&hold) && air_peers_restore(&hold));
        originals();
        hold = setup();
        drop = i + 3;
        assert(air_peers_begin(&hold) && !air_peers_restore(&hold) && writes == 6);
    }
    for (unsigned i = 0; i < 2; i++) {
        hold = setup();
        pending = 1001;
        clock_failed = i;
        assert(!air_peers_begin(&hold) && delay == (i ? 1 : 1000) && air_peers_restore(&hold));
        originals();
    }
    for (unsigned i = 0; i < 4; i++) {
        hold = setup();
        assert(air_peers_begin(&hold));
        cfg[17][(unsigned[]){0,1,4,13}[i]] ^= 1;
        assert(!air_peers_check(&hold, false) && !air_peers_restore(&hold));
        assert(writes == 5 && log_bus[3] == 7 && log_bus[4] == 2);
    }
    hold = setup();
    assert(air_peers_begin(&hold));
    cfg[18][0x98/4] = 0x200000;
    assert(!air_peers_check(&hold, false) && air_peers_restore(&hold));
    originals();
    puts("air72-peers: PASS camera, WLAN, NHI, observed SSD, bounded pending, drift and reverse rollback");
    return 0;
}
