/* Host-only model. The hardware client runs once per kernel boot. */
#include <assert.h>
#include <pthread.h>
#include "../userspace/init/http_trial.h"
#include <setjmp.h>
#include <stdlib.h>
#include <srvros/scheduler.h>
#include "fixtures/air-bcm4360-dhcp.h"
#include <stdio.h>
#include <string.h>
#include "fixtures/wpa2-handshake-synthetic.h"
#include "fixtures/wpa2-ccmp-synthetic.h"
#ifdef TEST_PRO112_WIFI
#define SRVROS_PRO112_WIFI
#define SRVROS_AIR61_REGISTER_SAMPLE
#define SRVROS_PRO112_ALIAS
#include "../kernel/diagnostics/pro112_wifi_display.h"
#endif
#include "../kernel/diagnostics/bcm4360_sta.c"
#define SRVROS_BCM4360_MODEL
#ifdef TEST_AIR62_WIFI
#define SRVROS_AIR62_WIFI
#endif
#include "../kernel/diagnostics/air_bcm4360.c"
#ifdef TEST_PRO112_WIFI
#undef SRVROS_PRO112_WIFI
#endif
#ifdef TEST_AIR62_WIFI
#undef SRVROS_AIR62_WIFI
#endif

static _Alignas(4096) uint8_t memory[ARENA*4096],bars[PAGES*4096];
#define PA_BASE 0x1000000u
static unsigned allocations;
static bool manual_reconnect,manual_disconnect,manual_case,profile_case,beacon_loss,lease_loss,endurance,cold_join;
static unsigned extensions,group_acks,wildcards;
static bool home_sleep;
static bool empty_confirm,absent_confirm;
static bool retry_focus,miss_twice;
static unsigned startup_filters;
static uint8_t profile_media[PROFILE_BYTES];
static bool profile_written,profile_write_failure;
static int profile_disk_read(uint8_t *out) {
    if(!profile_written)return 0;
    memcpy(out,profile_media,PROFILE_BYTES);
    return 1;
}
static bool profile_disk_write(void) {
    if(profile_write_failure)return false;
    memcpy(profile_media,profiles.output,PROFILE_BYTES);
    profile_written=true;
    return true;
}
#define WIRE(name) (epoch>1?lease_again_##name:lease_##name)
enum { REG=0xc1200000u, RAM=0xc1000000u };
static struct pci_device dev={.bus=3,.vendor_id=0x14e4,.device_id=0x43a0,.revision=3,
    .class_code=2,.subclass=0x80,.bar={REG|4,0,RAM|4,0}};
static uint32_t cfg[64];
static uint32_t rom[]={
    0x4bf80001,0x2a004211,3,0x18000005,0x181000c5,
    0x4bf81201,0x2a004211,0x103,0x18001005,0x181010c5,
    0x4bf83c01,0x01084411,0x203,0x18002005,0x08000135,0x08000000,
    0x13d,0x80000000,8,0x80000000,0x181020c5,15
};
static unsigned maps, frees, calls, detaches, writes, delays;
static const char *scenario;
static bool air61_rx,sticky_status,late_status,startup_status;
static unsigned status_writes;
static bool rx_mode;
static unsigned grants;
static bool user_roots,home_resume,connected_sleep,missing_checkpoint;
static unsigned sleep_cycles;
static unsigned resume_pages;
static bool resume_bad_page,resume_stuck;
static unsigned long tx_pa[5];
static void *tx_mem[5];
static unsigned tx_len[5];
#define IS(name) (!strcmp(scenario,name))
#ifdef TEST_PRO112_WIFI
bool display_profile_is_pro112_board(void) { return !IS("machine"); }
#endif
#ifdef TEST_AIR62_WIFI
bool display_profile_is_air62_wifi_board(void) { return air61_rx && !IS("air61wrong"); }
bool display_profile_is_air61_wifi_board(void) { return IS("air61both"); }
#else
bool display_profile_is_air61_wifi_board(void) { return air61_rx || !strncmp(scenario,"air61",5); }
#endif
static bool air71_rx;
bool display_profile_is_air71_board(void) { return (air71_home && manual_case) || air71_rx || !strncmp(scenario,"air71",5); }
bool display_profile_is_air72_board(void) {
#ifdef TEST_AIR62_WIFI
    return false;
#endif
    if(display_profile_is_air71_board())return IS("air71both");
    return !IS("profile") && (!display_profile_is_air61_wifi_board() || IS("air61both"));
}
uint64_t pci_device_count(void) { return 1; }
const struct pci_device *pci_device_at(uint64_t i) { assert(!i);return &dev; }
uint32_t pci_read_config32(const struct pci_device *p,uint8_t off) { assert(p==&dev);return cfg[off/4]; }
uint16_t pci_read_config16(const struct pci_device *p,uint8_t off) { return cfg[off/4]>>(8*(off&3)); }
uint8_t pci_read_config8(const struct pci_device *p,uint8_t off) { return cfg[off/4]>>(8*(off&3)); }
static unsigned control_writes;
static bool control_stuck;
void pci_write_config16(const struct pci_device *p,uint8_t off,uint16_t v) {
    if(off==0xb4) {
        assert(p==&dev && home_resume && grants==(connected_sleep?2*epoch:0u) && (cfg[1]&0xffff)==0x402);
        assert(v==0x3c10 && resume_pages==PAGES && dma_owner.passes==(connected_sleep?2u:0u));
        control_writes++;
        if(!control_stuck)cfg[off/4]=(cfg[off/4]&0xffff0000u)|v;
        return;
    }
    if(off==0xb6) {
        assert(p==&dev && air61_rx && !preparing && !maps && !calls && !status_writes);
        assert(v==2 && (cfg[1]&0xffff)==0x402 && !grants);
        status_writes++;
        if(!sticky_status)cfg[0xb4/4]&=~(2u<<16);
        return;
    }
    assert(p==&dev && off==4);
    if(v&MASTER) {
        assert(rx_mode && grants==epoch-1+rejoin.surveyed+rejoin.retries && v==0x406 && maps==PAGES && radio_result.verified==256);
        assert(radio_result.ring_valid && radio_result.tx_idle==15 && !radio_result.other_rx);
        assert(radio_result.mac_listen==(radio_result.mac_before|BEACON_FILTER));
        if(user_roots)assert(dma_owner.passes==2 && dma_owner.bar_pages==PAGES);
        grants++;
        if(IS("rxdenied"))return;
    }
    cfg[1]=(cfg[1]&0xffff0000)|v;writes++;
}
void pci_write_config32(const struct pci_device *p,uint8_t off,uint32_t v) {
    assert(p==&dev && (off==WINDOW || off==0x70) && !(cfg[1]&MASTER));
    if(home_resume && cfg[WINDOW/4]==0x18003000) {
        assert(off==WINDOW && v==0x18001000);
        if(resume_stuck)return;
    }
    if(off==WINDOW) {
        uint32_t *cc=(void *)(bars+(REG-RAM));
        if(v==0x1810a000)memcpy(cc,rom,sizeof rom);
        else { cc[0]=IS("silicon")?0x4331:0x15034360;cc[0xfc/4]=0x1810a000; }
    }
    if(IS("restore") && calls && v==COMMON+4096)return;
    cfg[off/4]=v;writes++;
}
static bool proof_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproof";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
#define PROOF(x) IS("rxscanfocustxprobelinkvendorwideparkproof" x)
static bool bad_sync(void) {
    return PROOF("pairbarleaseclientsyncbad") || PROOF("pairbarleaseclientchainbad");
}
static bool pair_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproofpair";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool bar_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproofpairbar";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool lease_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproofpairbarlease";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool repeat_refill_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefill";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool waiting_dns;
static unsigned repeated_tail,repeated_at;
static bool rxba_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxba";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool wire_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwideparkproofpairbarwire";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool wide_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwide";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool parked_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendorwidepark";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool departure_case(void) {
    const char prefix[]="rxscanfocustxprobelinkleave";
    return !strncmp(scenario,prefix,sizeof prefix-1) || IS("rxscanfocustxprobelinkvendorwideparkleave");
}
static unsigned spec_reads;
static bool vendor_case(void) {
    const char prefix[]="rxscanfocustxprobelinkvendor";
    return !strncmp(scenario,prefix,sizeof prefix-1);
}
static bool link_case(void) {return !strncmp(scenario,"rxscanfocustxprobelink",22);}
static bool probe_case(void) {return !strncmp(scenario,"rxscanfocustxprobe",18);}
static bool tx_case(void) {return !strncmp(scenario,"rxscanfocustx",13);}
static bool focus_case(void) { return !strncmp(scenario,"rxscanfocus",11); }
static bool scan_case(void) { return !strncmp(scenario,"rxscan",6); }
static bool partial_case(void) {return !strncmp(scenario,"rxscanpart",10);}
static bool stalled_scan(void) { return IS("rxscanpartaway") || IS("rxscanmuteheld") || IS("rxscanheld") || IS("rxscanaway") || IS("rxscanone"); }
static bool wake_case(void) {
    return IS("rxscanwake") || IS("rxscanband") || IS("rxscanabort") || IS("rxscanheld");
}
static bool wrap_case(void) { return !strncmp(scenario,"rxwrap",6); }
static unsigned burst_size(void) {return IS("rxscansparse")?1:IS("rxwrapcross")?9:8;}
static unsigned model_slots(void) {return IS("rxwraplarge")?1024:512;}
static uint64_t simulated_us;
uint64_t timer_ticks(void) { return simulated_us/10000; }
void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *ptr) { free(ptr); }
void process_file_poll_wake(void) {}
void process_tcp_wake(uint64_t handle) { (void)handle; process_file_poll_wake(); }
bool process_should_exit_current(void) { return false; }
/* Run the actual production worker until its next sleep. A worker
 * turn cannot resume the supervisor through any radio escape. */
static bool bcm_desktop_start(void);
static bool bcm_desktop_stop(void);
static void bcm_forget(void *p,size_t size) { memset(p,0,size); }
#ifdef SRVROS_AIR71_CONNECTED
static bool connected_clean,connected_done,bcm_home_ready;
#ifdef SRVROS_AIR71_SAVED
/* The host radio model has no ACPI tables. Check the observation phase
 * against the real foreground lifetime, including a refused start. */
static void air71_battery_tables(const char *phase) {
    assert(!strcmp(phase,connected_done?"retired":"preflight"));
}
#endif
static struct { struct { void *address; } *response; } rsdp_request,memmap_request;
static bool battery_home_display_session_run(void *,void *);
bool workspace_log_active(void) { return !connected_done; }
bool process_wait_startup(uint64_t pid,uint64_t ticks) { return pid==123 && ticks==1000; }
bool process_exit_status(uint64_t pid,uint64_t *status) { assert(pid==123 && !status);return false; }
#endif
#if !defined(SRVROS_AIR71_CONNECTED) && !defined(SRVROS_AIR62_WIFI) && !defined(SRVROS_AIR61_WIFI) && !defined(TEST_PRO112_WIFI)
#define SRVROS_AIR72_S3_HOME
#include <srvros/workspace_log.h>
#define home_sleep_requested home_resume
static unsigned link_snapshots;
static void air72_home_suspend(void);
bool workspace_log_s3_checkpoint(enum workspace_s3_stage stage) {
    assert(home_resume && stage==S3_WORKSPACE_LINK && scheduler_current_thread_id()==4);
    ++link_snapshots;
    assert(!air_bcm4360_sleep_request(false));
    return connected_sleep && !missing_checkpoint;
}
#endif
#include "../kernel/src/air_bcm4360_owner.inc"
#ifdef SRVROS_AIR71_CONNECTED
int64_t __real_process_lifetime_spawn(uint64_t token,const char *path,const char *args) {
#ifdef SRVROS_AIR71_SAVEDCHECK
    assert(token && !strcmp(path,"/fat/bin/deskd") && !strcmp(args,"--home-apps --wifi-saved-check"));
#elif defined(SRVROS_AIR71_DAILY)
    assert(token && !strcmp(path,"/fat/bin/deskd") && !strcmp(args,"--home-apps --wifi-daily"));
#else
    assert(token && !strcmp(path,"/fat/bin/deskd") && !strcmp(args,"--home-apps --wifi-connected"));
#endif
    assert(bcm_state()==BCM_OPEN_HOME);
    return 123;
}
static bool battery_home_display_session_run(void *root,void *map) {
    assert(!root && !map && !connected_done);
    assert(__wrap_process_lifetime_spawn(1,"/fat/bin/deskd","--home-apps")==123);
    /* Simulated desktop exit is driven by the radio fixture. */
    bcm_wait_change(&bcm_job.foreground,BCM_RUNNING);
    return bcm_home_ready;
}
#endif

/* Exercise the controller and foreground rendezvous on separate stacks.
 * As on the Air, only the controller can drive the simulated radio. */
static pthread_t controller_thread;
static pthread_mutex_t rendezvous=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t event=PTHREAD_COND_INITIALIZER;
static _Thread_local bool on_controller;
static bool launched;
static void *run_controller(void *arg) {
    on_controller=true;
    bcm_radio_main(arg);
    return NULL;
}
static scheduler_thread_fn net_service;
static scheduler_wait_condition_fn eligible;
static jmp_buf net_sleep;
static bool running_service,user_client;
struct process *process_current(void) {
    return user_client && !running_service?(struct process *)&user_client:NULL;
}
bool process_signal_pending_current(void) { return false; }
uint64_t scheduler_current_thread_id(void) {
    if(!on_controller || PROOF("pairbarleaseownerid"))return 4;
    return running_service && !PROOF("pairbarleaseworkersame")?2:user_client?3:1;
}
bool scheduler_spawn(const char *name,scheduler_thread_fn fn,void *arg) {
    assert(!launched && !strcmp(name,"bcm4360") && fn==bcm_radio_main && arg==&bcm_job);
    if(PROOF("pairbarleaseownerspawn"))return false;
    launched=true;
    assert(!pthread_create(&controller_thread,NULL,run_controller,arg));
    return true;
}
bool scheduler_spawn_io_service(const char *name,scheduler_thread_fn fn,void *arg,scheduler_wait_condition_fn ready) {
    assert(!strcmp(name,"net-wifi") && !net_service && !arg && fn && ready && !ready(arg));
    if(PROOF("pairbarleaseworkerspawn"))return false;
    net_service=fn;
    eligible=ready;
    return true;
}
bool scheduler_wait(struct scheduler_wait_queue *q,scheduler_wait_condition_fn ready,void *arg) {
    if(q==&bcm_job.radio || q==&bcm_job.foreground) {
        assert(on_controller==(q==&bcm_job.radio));
        assert(!pthread_mutex_lock(&rendezvous));
        if(!ready(arg))assert(!pthread_cond_wait(&event,&rendezvous));
        assert(!pthread_mutex_unlock(&rendezvous));
        return true;
    }
    assert(running_service && !ready(arg));
    longjmp(net_sleep,2);
}
void scheduler_yield(void) { assert(0); }
void scheduler_wake_all(struct scheduler_wait_queue *q) {
    if(q!=&bcm_job.radio && q!=&bcm_job.foreground)return;
    assert(on_controller==(q==&bcm_job.foreground));
    assert(!pthread_mutex_lock(&rendezvous));
    assert(!pthread_cond_broadcast(&event));
    assert(!pthread_mutex_unlock(&rendezvous));
}
#ifdef SRVROS_AIR71_GATEWAY
/* Feed the post-authentication handler in the worker context. The real
 * data pump seals, maps, publishes and retires every accepted response. */
static void gateway_turn(void) {
    unsigned t=series.turns;
    if(series.window!=1 || (t!=20 && (t<10 || t>890 || (t-10)%110)))return;
    struct sta_data *a=&secret.wire.data;
    uint8_t e[60]={[12]=8,6,0,1,8,0,6,4,0,1};
    if(t==10)memset(e,255,6);
    else memcpy(e,scan.station,6);
    memcpy(e+6,route.mac,6);memcpy(e+22,route.mac,6);
    for(unsigned i=0;i<4;i++) {
        e[28+i]=route.router>>(24-i*8);e[38+i]=route.local>>(24-i*8);
    }
    assert(gateway_request(e,sizeof e) && !gateway_request(e,41) && !gateway_request(e,61));
    if(t==10) {
        assert(!lease.dispatch && !series.replies);
        gateway_reply(a,e,42);
        assert(!series.replies && !a->tx_size);
        lease.dispatch=true;
        const unsigned invalid[]={0,6,12,14,16,18,21,22,28,32,38};
        for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
            e[invalid[i]]^=1;
            assert(!gateway_request(e,42));
            gateway_reply(a,e,42);e[invalid[i]]^=1;
        }
        assert(!net_gateway_lease_current(&lease_probe,epoch+1,route.local,route.router,route.mac));
        assert(!net_gateway_lease_current(&lease_probe,epoch,route.local+1,route.router,route.mac));
        assert(!net_gateway_lease_current(&lease_probe,epoch,route.local,route.router+1,route.mac));
        lease.expired=true;gateway_reply(a,e,42);lease.expired=false;
        series.carrier_down=true;gateway_reply(a,e,42);series.carrier_down=false;
        assert(!series.replies && !a->tx_size);
    }
    lease.dispatch=true;
    unsigned before=series.replies;
    gateway_reply(a,e,sizeof e);
    lease.dispatch=false;
    if(t==20 || t==890)assert(series.replies==before && !a->tx_size);
    else assert(series.replies==before+1 && a->tx_size==78 && !memcmp(a->destination,route.mac,6));
}
#endif
static void run_service(int expected) {
    running_service=true;
    int reason=setjmp(net_sleep);
    if(!reason)net_service(NULL);
    assert(reason==expected);
#ifdef SRVROS_AIR71_GATEWAY
    if(PROOF("pairbarleasearpreply"))gateway_turn();
#endif
    running_service=false;
}
static bool watching;
static unsigned address_turns,idle_waits;
static int64_t socket_handle;
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *a,uint64_t end) {
    if(client_mode && lease.admitted && !lease.configured && !lease.worker) {
        assert(!servicing && !watching && !running_service && !lease.dispatch && end==timer_ticks()+1);
        simulated_us+=10000;
        ++address_turns;
        return true;
    }
    assert(net_service && lease.worker && !lease.stopped);
    if(running_service && end==timer_ticks()+3) {
        assert(lease_quiet() && !socket_handle && !lease.expired && !lease.dispatch);
        ++idle_waits;
    } else assert(end==timer_ticks()+1);
    if(running_service)longjmp(net_sleep,1);
    if(bad_sync() && link_result.data_fault) {
        assert(!eligible(NULL));
        simulated_us+=10000;
        return true;
    }
    assert(eligible(NULL) && !lease.dispatch);
    if(!user_client && fn!=series_interrupted)assert(!net_bounded_connection_stop_worker(&lease_probe));
    simulated_us+=10000;
    net_timer_tick();
    if(series.inject_loss) {
        assert(air71_worker && epoch==1 && series.completed==3 && !series.carrier_down);
        if(PROOF("pairbarleaselosssilent"))return true;
        if(PROOF("pairbarleaselossfault")) { link_result.data_fault=true;return true; }
    }
    if(air71_endurance && fn==series_interrupted && series.completed==1 && series.turns>=100) {
        if(PROOF("pairbarleasegapstarve"))return true;
        if(PROOF("pairbarleasegapexpired"))simulated_us+=71000000;
    }
    if(PROOF("pairbarleaseworkerstarve"))return true;
    run_service(1);
    /* Hold back the published-prefix release observation across worker
     * turns. The next real pump must restore it before another flow. */
    if(fn==series_interrupted && series.completed==1 &&
       (PROOF("pairbarleasegapstuck") ||
        (PROOF("pairbarleasegapdelay") && series.turns>=198 && series.turns<=202))) {
        assert(link_result.data_tx && link_result.data_released==link_result.data_tx);
        --link_result.data_released;
    }
    return true;
}
bool timer_reference_ready(void) { return true; }
uint64_t timer_monotonic_us(void) {
    return IS("deadline") && controller ? 3000001 : simulated_us;
}
/* Construct a separate, FCS-correct MPDU with rates and HT operation. */
static void test_advertisement(uint8_t *p,unsigned prefix,unsigned slot) {
    uint8_t *f=p+40+prefix;
    f[0]=128;memset(f+4,255,6);
    f[10]=f[16]=2;
    f[15]=f[21]=(IS("rxlist") || IS("rxchannel"))?slot%2:1;
    f[32]=100;f[34]=17;
    f[36]=0;f[37]=3;f[38]='a';f[39]=0;f[40]='b';
    if(IS("rxhidden"))memset(f+38,0,3);
    f[41]=1;f[42]=1;f[43]=12;
    f[44]=61;f[45]=22;f[46]=IS("rxchannel") && slot%2?36:161;
    assert(mt76_rsn_station_ie(f+68,22)==22);
    if(IS("rxconflict") && slot%2)f[85]=1;
    uint32_t crc=UINT32_MAX;
    for(unsigned i=0;i<90;i++) {
        crc^=f[i];
        for(unsigned j=0;j<8;j++)crc=crc&1?(crc>>1)^0xedb88320u:crc>>1;
    }
    for(unsigned i=0;i<4;i++)f[90+i]=(uint8_t)(~crc>>(8*i));
    *(uint16_t *)p=prefix+94;
}
static bool live_case(void) { return !strncmp(scenario,"rxlive",6); }
static bool discovery_case(void) {
    return IS("rxlist") || IS("rxchannel") || IS("rxconflict") || IS("rxhidden") || IS("rxunclaimed");
}
static unsigned tx_mapping;
static unsigned peer_tid(void) {
    return PROOF("pairbarleaserxba1")?1:PROOF("pairbarleaserxba4")?4:PROOF("pairbarleaserxba7")?7:0;
}
static unsigned peer_queue(void) {
    return PROOF("pairbarleaserxba1")?0:PROOF("pairbarleaserxba4")?2:PROOF("pairbarleaserxba7")?3:1;
}
static bool peer_early(void) {
    return PROOF("pairbarleaserxbaearly") || PROOF("pairbarleaserxbaburst");
}
static void model_fcs(uint8_t *f,unsigned length) {
    uint32_t crc=UINT32_MAX;
    for(unsigned i=0;i<length;i++) {
        crc^=f[i];
        for(unsigned j=0;j<8;j++)crc=crc&1?(crc>>1)^0xedb88320u:crc>>1;
    }
    for(unsigned i=0;i<4;i++)f[length+i]=(uint8_t)(~crc>>(8*i));
}
static bool long_client(void) {
    return PROOF("pairbarleaseclientretry") || PROOF("pairbarleaseclient") || PROOF("pairbarleaseclientwide") || PROOF("pairbarleaseclientnonce");
}
static bool delayed_address(void) {
    return epoch==2 && PROOF("pairbarleaseclientwide");
}
static bool missing_address(void) {
    return PROOF("pairbarleaseclientnooffer") || PROOF("pairbarleaseclientnoack");
}
static unsigned model_tx_slots(void) { return PROOF("pairbarleaseclientwide")?1024:256; }
enum { MODEL_BURST=1040 };
static void link_device(uint32_t *regs) {
    struct sta_link *l=&link_result;
    assert(!servicing && l->published>=l->finished);
    static bool delayed;
    if(l->published==l->finished) {
        if(PROOF("pairlate") && l->m2 && l->m2_polls==1 && l->proof_step==5) {
            assert(l->freed+1==l->published && !l->verified && !l->m2_released && secret.wire.size);
            regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
        if(waiting_dns) {
            assert(l->data_mode && !l->sending && l->data_released==4);
            assert(radio_result.refilled==repeated_at && regs[0x224/4]==repeated_tail);
        } else if(l->associated && IS("rxscanfocustxprobelinkleavelate") && l->listen_polls==3) {
            assert(proposal.phase==2 && !l->eapol);
        } else if(!delayed || !l->tx_only)return;
        delayed=false;
    } else {
        uint32_t *q=regs+0x200/4+16*l->queue;
        unsigned old=tx_pa[l->queue]+16*(l->done[l->queue]%model_tx_slots());
        unsigned tail=tx_pa[l->queue]+16*((l->done[l->queue]+1)%model_tx_slots());
        if(IS("rxscanfocustxprobelinkstall") || (l->data_mode && PROOF("pairbarleasestall"))) { q[1]=tail&65535;return; }
        assert(q[1]==tail && q[4]==(0x20000000|(old&65535)));
        q[1]=tail&65535;
        q[4]=0x20000000|q[1];
        if(l->sending && l->kind==0xd0) {
            assert(l->m2_check==4 && l->ba_check==4 && l->queued==l->published+1);
            return;
        }
        if(l->sending && (PROOF("timeout") || (l->installed && PROOF("pairbarfourtimeout"))))return;
        if(l->data_mode && l->kind==0x84) {
            assert((long_client() || bad_sync()) && l->sync_mapped==l->sync_sent+1 && l->sync_check==6);
            assert(l->sync_sent==l->sync_released && !l->sync_parked && !l->sync_tail);
            assert(l->freed==l->finished && held_count()==1);
            assert(l->bar_sent==1 && l->sync_lag==(l->data_tx==1030));
            regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
        if(l->kind==0x84) {
            assert(bar_case() && l->ba_reply==5 && l->bar_check==6 && l->m2 && !l->verified && !l->bar_sent);
            if(PROOF("pairbarsame")) {
                assert(secret.wire.size);
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
        }
        if(proposal.phase==3) {
            if(!IS("rxscanfocustxprobelinkleavetimeout"))regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
        if(IS("rxscanfocustxprobelinksilent"))return;
        if(vendor_case() && l->kind==0x40) {
            regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
        if(IS("rxscanfocustxprobelinksplit") && l->published==2) {
            delayed=true;
            regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
    }
    unsigned index=radio_result.refilled;
    uint8_t *data=memory+(posted_rx[index%POSTED]-PA_BASE);
    memset(data,0,2048);
    uint8_t *f=data+46;
    if(l->associated)f[0]=8;
    else if(l->kind==0xb0) {
        f[0]=0xb0;f[26]=2;
        if(IS("rxscanfocustxprobelinkdenied"))f[28]=13;
    } else {
        assert(!l->kind);
        f[0]=0x10;f[24]=17;f[28]=7;f[29]=0xc0;
        if(IS("rxscanfocustxprobelinkreject"))f[26]=17;
    }
    memcpy(f+4,scan.station,6);memcpy(f+10,live_join.peer.aa,6);memcpy(f+16,live_join.peer.aa,6);
    if(IS("rxscanfocustxprobelinkpeer"))f[16]^=1;
    unsigned length=30;
    if(waiting_dns) {
        waiting_dns=false;
        length=sizeof lease_answer;
        memcpy(f,WIRE(answer),length);
    } else if(wire_case() && l->kind==0x84) {
        unsigned h=PROOF("pairbarwireplain")?24:26;
        const uint8_t snap[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
        f[0]=h==26?0x88:8;f[1]=2;
        memcpy(f+h,snap,8);
        memcpy(f+h+8,hs_m3,sizeof hs_m3);
        length=h+8+sizeof hs_m3;
        if(PROOF("pairbarwirepeer"))f[16]^=2;
        if(PROOF("pairbarwireds"))f[1]=1;
        if(PROOF("pairbarwirefragment"))f[22]=1;
        if(PROOF("pairbarwireamsdu"))f[24]=128;
        if(PROOF("pairbarwiremic") || PROOF("pairbarwireconflict"))f[h+8+81]^=1;
        if(PROOF("pairbarwireexit")) {
            f[0]=0xc0;f[1]=0;f[24]=17;f[25]=0;length=26;
        }
    }
    if(l->data_mode && !l->sending && l->kind==0xd0) {
        assert(rxba_case() && l->rxba_check==6 && l->rxba_mapped==1 && !l->rxba_sent);
        assert(l->data_tx==(peer_early()?1u:3u) && !l->rxba_pending && l->rxba_tid==peer_tid() && l->rxba_window==32);
        assert(l->queue==peer_queue());
        if(peer_early()) {
            /* Offer and setup request in the same RX completion. Do not
             * issue a DHCP Request until STA releases the response. */
            assert(!l->protected_checked && !lease.offer && l->data_pending);
            regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
        length=sizeof lease_reply;
        memcpy(f,WIRE(reply),length);
    } else if(l->sending && l->data_mode) {
        assert(lease_case() && l->m4_released && l->active && l->data_check==5);
        unsigned attempt=l->data_tx;
        bool retry=PROOF("pairbarleaseretry") || PROOF("pairbarleasewrong") ||
            PROOF("pairbarleasemic") || PROOF("pairbarleasecrc");
        const uint8_t *tx=memory+(tx_mapping-PA_BASE)+128;
        assert(tx[0]==0x88 && tx[1]==0x41 && tx[26]+256u*tx[27]==attempt+1);
#ifdef SRVROS_AIR71_GATEWAY
        if(PROOF("pairbarleasearpreply") && series.window==1 && l->data_length==78) {
            assert(!memcmp(tx+16,route.mac,6));
            regs[MAC_IRQ]=regs[0x12c/4]=0x80;
            return;
        }
#endif
        if(endurance && attempt>=10) {
            if(!group_acks) {
                assert(l->data_length==sizeof lease_group_response && !memcmp(tx,lease_group_response,sizeof lease_group_response));
                ++group_acks;
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
            if(l->data_length==sizeof lease_discover) {
                static const uint8_t *const ack[]={lease_extend_1,lease_extend_2,lease_extend_3,lease_extend_4};
                assert(extensions<4);
                length=sizeof lease_extend_1;
                memcpy(f,ack[extensions++],length);
                goto finish_frame;
            }
            attempt-=extensions+group_acks;
        }
        if(delayed_address() || missing_address()) {
            /* Drop replies, still report TX completion. The PN check above
             * covers each retry. The AP's Offer and ACK bind the same XID. */
            static uint64_t prior;
            bool no_ack=PROOF("pairbarleaseclientnoack");
            unsigned offers=no_ack?1:delayed_address()?3:4;
            assert(l->data_length==sizeof lease_discover && attempt<offers+3);
            if(attempt && attempt!=offers) {
                unsigned retry=attempt<offers?attempt:attempt-offers;
                uint64_t gap=1000000u<<(retry-1);
                assert(simulated_us-prior>=gap && simulated_us-prior<gap+50000);
            }
            prior=simulated_us;
            if(PROOF("pairbarleaseclientnooffer") || attempt+1<offers ||
               (attempt>=offers && (no_ack || attempt<offers+2))) {
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
            attempt=attempt>=offers;
        }
        if(long_client() && epoch==1 && attempt>=40) {
            if(attempt<40+MODEL_BURST) {
                assert(l->data_length==((attempt&1)?1550:90));
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
            attempt-=MODEL_BURST;
        }
        bool routed=PROOF("pairbarleasegateway") || (client_mode && epoch==1);
        if(client_mode && attempt>=(routed?4u:5u) && !PROOF("pairbarleaseclientdns")) {
            /* The first resolver is off-link and shares the HTTP router.
             * Generation two uses a local resolver and a separate ARP. */
            attempt+=routed;
            unsigned flow=(attempt-5)/6;
            assert(flow<(epoch==1?7u:1u));
            attempt-=flow*6;
            const uint8_t *synack[]={WIRE(user_synack),
                lease_user_1_synack,lease_user_2_synack,lease_user_3_synack,
                lease_user_4_synack,lease_user_5_synack,lease_user_6_synack};
            const uint8_t *body[]={WIRE(user_body),
                lease_user_1_body,lease_user_2_body,lease_user_3_body,
                lease_user_4_body,lease_user_5_body,lease_user_6_body};
            const uint8_t *body_ack[]={WIRE(user_body_ack),
                lease_user_1_body_ack,lease_user_2_body_ack,lease_user_3_body_ack,
                lease_user_4_body_ack,lease_user_5_body_ack,lease_user_6_body_ack};
            bool empty=PROOF("pairbarleaseclientempty");
            if(attempt==5) {
                length=sizeof lease_user_synack;
                memcpy(f,synack[flow],length);
            } else if(attempt==7) {
                assert(l->data_length==146);
                length=empty?sizeof lease_user_empty:sizeof lease_user_body;
                memcpy(f,empty?lease_user_empty:body[flow],length);
            } else if(attempt==10) {
                assert(lease.fin && l->data_length==90);
                length=sizeof lease_user_body_ack;
                memcpy(f,empty?lease_user_empty_ack:body_ack[flow],length);
            } else {
                assert(attempt<10 && l->data_length==90);
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
        } else if(route.http_ip || lease.http_arp || (client_mode && !routed && attempt==4)) {
            unsigned flow=series.completed;
            bool rejected=PROOF("pairbarleasehttpbad") || (flow==1 && PROOF("pairbarleaseseriesbad"));
            assert(flow<3);
            const uint8_t *synack[]={WIRE(synack),WIRE(synack2),WIRE(synack3)};
            const uint8_t *first[]={WIRE(http_first),WIRE(http_first2),WIRE(http_first3)};
            const uint8_t *second[]={WIRE(http_second),WIRE(http_second2),WIRE(http_second3)};
            const uint8_t *bad[]={lease_http_bad,lease_http_bad2,lease_http_bad3};
            /* Check every outbound segment against the independent
             * oracle, including fresh source ports and consecutive PNs. */
            if(PROOF("pairbarlease") && attempt>=5) {
                const uint8_t *expected[]={lease_http_syn,lease_http_ack,lease_http_get,
                    lease_http_part,lease_http_last,lease_http_reset,
                    lease_http_syn2,lease_http_ack2,lease_http_get2,lease_http_part2,lease_http_last2,lease_http_reset2,
                    lease_http_syn3,lease_http_ack3,lease_http_get3,lease_http_part3,lease_http_last3,lease_http_reset3};
                unsigned slot=(attempt-5)%6;
                unsigned bytes=slot==0?94:slot==2?146:90;
                assert((attempt-5)/6==flow && l->data_length==bytes && !memcmp(tx,expected[attempt-5],bytes));
            }
            if(!route.client) {
                assert(!routed && l->data_length==sizeof lease_gateway);
                length=sizeof lease_http_router;
                memcpy(f,WIRE(http_router),length);
            } else if(!lease.acks) {
                assert(lease.syn==1 && l->data_length==94);
#ifdef SRVROS_AIR71_ENDURANCE
                if(flow==1 && PROOF("pairbarleaseidlesyn")) {
                    /* Report TX completion with no RX after the first gap. */
                    regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                    return;
                }
#endif
                length=sizeof lease_synack;
                memcpy(f,PROOF("pairbarleasehttppeer")?lease_wrong_peer:synack[flow],length);
                if(PROOF("pairbarleasehttpmic"))f[length-1]^=1;
            } else if(lease.get && !lease.reset && lease.acks==1) {
                assert(l->data_length==146);
                if(rejected) {
                    length=sizeof lease_http_bad;
                    memcpy(f,bad[flow],length);
                } else {
                    length=sizeof lease_http_first;
                    memcpy(f,first[flow],length);
                }
            } else if(lease.get && !lease.reset && lease.acks==2 && !rejected &&
                      !PROOF("pairbarleasehttpstall") && !(flow==2 && PROOF("pairbarleaseseriesstall"))) {
                length=sizeof lease_http_second;
                memcpy(f,second[flow],length);
            } else {
                assert(l->data_length==90);
                if(lease.reset && PROOF("pairbarleasehttprelease"))return;
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
        } else if(PROOF("pairbarleasemax")) {
            /* Lose the first Discover and two DNS replies. Verify every
             * retransmission against a fresh independent CCMP vector. */
            const uint8_t *wire[]={WIRE(discover),lease_discover2,lease_request3,
                lease_arp4,lease_query5,lease_query6,lease_query7};
            const uint8_t *rx[]={NULL,WIRE(offer),WIRE(ack),WIRE(reply),NULL,NULL,lease_third};
            unsigned size=attempt<3?sizeof lease_discover:attempt==3?sizeof lease_arp:sizeof lease_query;
            assert(attempt<7 && l->data_length==size && !memcmp(tx,wire[attempt],size));
            if(!rx[attempt]) {
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
            length=attempt<3?sizeof lease_offer:attempt==3?sizeof lease_reply:sizeof lease_third;
            memcpy(f,rx[attempt],length);
        } else if(attempt==2) {
            assert(l->data_length==sizeof lease_arp && !memcmp(tx,routed?lease_gateway:WIRE(arp),sizeof lease_arp));
            length=sizeof lease_reply;
            if(rxba_case() && !peer_early()) {
                length=33;f[0]=0xd0;f[24]=3;f[25]=0;f[26]=11;f[27]=2|(peer_tid()<<2);f[28]=16;
                if(PROOF("pairbarleaserxbaforeign"))f[10]^=2;
                if(PROOF("pairbarleaserxbadelayed"))f[27]=0;
            } else memcpy(f,routed?lease_router:PROOF("pairbarleasearp")?lease_mismatch:WIRE(reply),length);
        } else if(attempt>=3) {
            assert(l->data_length==sizeof lease_query);
            if(attempt==3 && !(client_mode && epoch>1))assert(!memcmp(tx,routed?lease_external:WIRE(query),sizeof lease_query));
            if(attempt==4)assert(!memcmp(tx,routed?lease_external_retry:lease_retry,sizeof lease_retry));
            if(attempt==3 && repeat_refill_case() && !PROOF("pairbarleaserefillworker")) {
                /* A TX status and RX interrupt precede the DNS frame.
                 * STA asks to refill without consuming a descriptor. */
                waiting_dns=true;
                regs[MAC_IRQ]=0xc000;
                regs[RX_IRQ]=0x10000;
                regs[0x12c/4]=0x8000;
                return;
            }
            if(attempt>3 && !PROOF("pairbarleasednsretry")) {
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
            const uint8_t *answer=routed || PROOF("pairbarleasednspeer")?lease_routed:
                PROOF("pairbarleasednsretry")?(attempt==3?lease_stale:lease_second):WIRE(answer);
            length=sizeof lease_answer;
            memcpy(f,answer,length);
            if(PROOF("pairbarleasednsmic") || PROOF("pairbarleaseclientdns"))f[length-1]^=1;
        } else {
            assert(l->data_length==sizeof lease_discover);
            if((!attempt || !retry) && !(client_mode && epoch>1))assert(!memcmp(tx,attempt?WIRE(request):WIRE(discover),sizeof lease_discover));
            if(PROOF("pairbarleasetimeout"))return;
            if((!attempt && PROOF("pairbarleaseretry")) || (attempt && retry)) {
                regs[MAC_IRQ]=regs[0x12c/4]=0x80;
                return;
            }
            const uint8_t *packet=attempt?WIRE(ack):WIRE(offer);
            if(client_mode && epoch==2)packet=attempt?lease_idle_ack:lease_idle_offer;
            if(client_mode && epoch==3)packet=attempt?lease_final_ack:lease_final_offer;
            if(!attempt && PROOF("pairbarleasegroup"))packet=lease_group;
            if(!attempt && PROOF("pairbarleasewrong"))packet=lease_wrong;
            if(attempt && routed)packet=lease_remote;
            if(attempt && PROOF("pairbarleasereplay"))packet=WIRE(offer);
            length=sizeof lease_offer;
            memcpy(f,packet,length);
            if(PROOF("pairbarleasemic"))f[length-1]^=1;
        }
    } else if(l->sending && l->installed) {
        assert(l->verified && l->m2_released && !l->active && !l->m4_released);
        if(PROOF("pairbarfourexit")) {
            f[0]=0xa0;f[24]=8;length=26;
        } else if(!PROOF("pairbarfourquiet")) {
            bool group=PROOF("pairbarfourgroup");
            length=group?sizeof ccmp_group:sizeof ccmp_rx;
            memcpy(f,group?ccmp_group:ccmp_rx,length);
            if(PROOF("pairbarfourmic"))f[length-1]^=1;
            if(PROOF("pairbarfourforeign"))f[10]^=2;
        }
    } else if(bar_case() && l->sending && l->kind==0x88) {
        length=33;
        f[0]=0xd0;f[24]=3;f[25]=1;f[26]=1;
        f[29]=2|(7<<2);f[30]=8;
        if(PROOF("pairbartoken"))f[26]++;
        if(PROOF("pairbarstatus"))f[27]=37;
        if(PROOF("pairbarpolicy"))f[29]&=~2;
        if(PROOF("pairbartid"))f[29]^=4;
        if(PROOF("pairbarwindow"))f[30]=17;
        if(PROOF("pairbarother"))f[10]^=2;
    }
    if(l->sending && l->data_mode && !l->data_tx && peer_early()) {
        /* Mirror the Air's priority zero ADDBA during the first Discover.
         * Add protected candidates with good FCS but bad MIC before the
         * real Offer, and one excess packet after a full receive queue. */
        length=33;
        memset(f,0,length);
        f[0]=0xd0;f[24]=3;f[26]=11;f[27]=2;f[28]=16;
        memcpy(f+4,hs_spa,6);memcpy(f+10,hs_aa,6);memcpy(f+16,hs_aa,6);
        unsigned count=PROOF("pairbarleaserxbaburst")?STA_DATA_RX+1:2;
        for(unsigned i=1;i<=count;i++) {
            index++;
            uint8_t *buf=memory+(posted_rx[index%POSTED]-PA_BASE);
            memset(buf,0,2048);
            memcpy(buf+46,WIRE(offer),sizeof lease_offer);
            if(i!=count-(count>STA_DATA_RX))buf[46+sizeof lease_offer-1]^=1;
            model_fcs(buf+46,sizeof lease_offer);
            *(uint16_t *)buf=sizeof lease_offer+10;
        }
    }
finish_frame:
    model_fcs(f,length);
    if(IS("rxscanfocustxprobelinkcrc") || (length==33 && PROOF("pairbarcrc")))f[length]^=1;
    if(PROOF("pairbarwirecrc") && l->kind==0x84)f[length]^=1;
    if(l->installed && PROOF("pairbarfourcrc"))f[length]^=1;
    if(l->data_mode && PROOF("pairbarleasecrc"))f[length]^=1;
    if(length==33 && l->data_mode && PROOF("pairbarleaserxbacrc"))f[length]^=1;
    *(uint16_t *)data=length+10;
    regs[0x230/4]=0x20008000+16*((index+1)%model_slots());
    regs[MAC_IRQ]=0x8000;regs[RX_IRQ]=0x10000;
}
static void probe_device(uint32_t *regs) {
    assert(!servicing && proposal.held && proposal.verified && proposal.queue==3 && proposal.phase==2);
    uint32_t *q=regs+0x2c0/4;
    unsigned tail=tx_pa[3]+16;
    if(probe_result.polls==1) {
        assert(q[1]==tail && q[4]==(0x20000000|(tx_pa[3]&65535)));
        q[1]=tail&65535;
        if(IS("rxscanfocustxprobefault"))q[5]=1u<<28;
        if(IS("rxscanfocustxprobejump"))q[1]+=16;
        if(!IS("rxscanfocustxprobestall"))q[4]=0x20000000|q[1];
    }
    if(probe_result.polls!=(PROOF("pairbarleaseclientlate")?249u:8u) || IS("rxscanfocustxprobesilent"))return;
    if(PROOF("pairbarleaseclientlost") || PROOF("pairbarleaseclientchanged") ||
       PROOF("pairbarleaseclientpool"))return;
    unsigned index=probe_result.before;
    uint8_t *data=memory+(posted_rx[index%POSTED]-PA_BASE);
    unsigned prefix=IS("rxscanfocustxprobepad")?8:6;
    uint8_t *f=data+40+prefix;
    memset(data,0,2048);
    f[0]=0x50;f[34]=17;
    if(epoch==2 && PROOF("pairbarleaseclientretry") && !rejoin.retries)f[0]=0x80;
    memcpy(f+4,scan.station,6);
    memcpy(f+10,live_join.peer.aa,6);
    memcpy(f+16,live_join.peer.aa,6);
    f[37]=AIR_HOME_SSID_SIZE;
    memcpy(f+38,AIR_HOME_SSID,AIR_HOME_SSID_SIZE);
    unsigned pos=38+AIR_HOME_SSID_SIZE;
    memcpy(f+pos,live_join.peer.rsne,live_join.peer.rsne_size);
    pos+=live_join.peer.rsne_size;
    if(IS("rxscanfocustxprobersn") || PROOF("pairbarleaseclientreject"))f[pos-1]^=1;
    if(wide_case() && !IS("rxscanfocustxprobelinkvendorwidenoreply") && !IS("rxscanfocustxprobelinkvendorwideparknoreply")) {
        f[pos]=61;f[pos+1]=22;f[pos+2]=161;f[pos+3]=3;pos+=24;
        f[pos]=192;f[pos+1]=5;f[pos+2]=1;
        f[pos+3]=IS("rxscanfocustxprobelinkvendorwideconflict")?42:155;
        pos+=7;
    }
    if(IS("rxscanfocustxprobeaddr"))f[16]^=1;
    if(IS("rxscanfocustxprobessid"))f[38]^=1;
    if(IS("rxscanfocustxprobeie"))f[37]=255;
    uint32_t crc=UINT32_MAX;
    for(unsigned i=0;i<pos;i++) {
        crc^=f[i];
        for(unsigned j=0;j<8;j++)crc=crc&1?(crc>>1)^0xedb88320u:crc>>1;
    }
    for(unsigned i=0;i<4;i++)f[pos+i]=(uint8_t)(~crc>>(8*i));
    if(IS("rxscanfocustxprobefcs"))f[pos]^=1;
    *(uint16_t *)data=prefix+pos+4;
    regs[0x230/4]=0x20008000+16*((index+1)%model_slots());
}

bool timer_delay_us(uint64_t n) {
    if(rx_mode && (cfg[1]&MASTER)) {
        uint32_t *regs=(void *)(bars+(REG-RAM));
        if(n==100 && probe_case() && probe_result.sent) {
            simulated_us+=link_result.data_mode && !lease.configured &&
                (delayed_address() || missing_address()) && lease_idle(&secret.wire.data,epoch)?10000:100;
            if(PROOF("pairbarleaserefilllow") || PROOF("pairbarleaserefillworker")) {
                assert(regs[0x224/4]==radio_result.live_tail);
                radio_result.live_tail=regs[0x224/4]&=0xffff;
            }
            if(link_result.stage)link_device(regs);
            else probe_device(regs);
            return true;
        }
        if(n==100) {
            unsigned slots=model_slots();
            unsigned tail=radio_result.initial_base+16*((256+radio_result.refilled)%slots);
            if(IS("rxwraplow") || IS("rxwraphigh")) {
                /* Model the Air's 16-bit readback between publications. */
                if(regs[0x224/4]==tail)radio_result.live_tail=regs[0x224/4]=tail&0xffff;
                tail&=0xffff;
            }
            assert(regs[0x224/4]==tail && regs[0x220/4]&1);
            if(wake_case()) {
                unsigned expected=0xc4120403;
                if(IS("rxscanwake") && radio_result.polls>384)expected=0x44120403;
                if(IS("rxscanband") && radio_result.polls>320 && radio_result.polls<=720)expected=0x44120403;
                if(IS("rxscanband") && radio_result.polls>720)expected=0xc0120403;
                assert(regs[MAC_CTL]==expected);
            } else assert(regs[MAC_CTL]==(3|BEACON_FILTER) || IS("rxmacdrift"));
            regs[TSF_LOW]+=100;
            if(scan_case()) {
                simulated_us+=IS("rxscantimeout")?100000:stalled_scan()?16000:client_mode?350:100;
                if(stalled_scan() && radio_result.polls>768)return true;
                if(radio_result.polls%(client_mode?4u:lease_case()?12u:80u))return true;
            } else if(wrap_case()) {
                simulated_us+=100;
                if(radio_result.polls%8)return true;
            } else if(IS("rxquiet") || (radio_result.rounds && !live_case()) || radio_result.rounds>=2)return true;
            if(IS("rxmacdrift"))regs[MAC_CTL]|=0x100;
            if(IS("rxrewind") && radio_result.polls>1) {
                regs[0x230/4]=0x20008000;
                return true;
            }
            regs[0x230/4]=IS("rxbadindex")?0x20008001:0x20008010;
            if(IS("rxerror"))regs[0x234/4]=0x10000000;
            uint32_t *desc=(void *)(memory+(regs[0x228/4]-PA_BASE));
            regs[MAC_IRQ]=0x8000;
            regs[RX_IRQ]=0x10000;
            unsigned count=IS("rxburst") || IS("rxlatebad") || discovery_case() || live_case() || wrap_case() || scan_case()?burst_size():1;
            unsigned begin=radio_result.refilled;
            if(scan_case() || count>1)regs[0x230/4]=0x20008000+16*((begin+count)%slots);
            if(IS("rxwraprewind") && begin==512)regs[0x230/4]=0x20009ff0;
            for(unsigned i=0;i<count;i++) {
                uint8_t *p=memory+(desc[4*((begin+i)%slots)+2]-PA_BASE);
                if(IS("rxempty") || (i==7 && IS("rxlatebad")))continue;
                unsigned prefix=(IS("rxpad") || (i&1))?8:6;
                if(discovery_case() || live_case() || wrap_case() || scan_case()){test_advertisement(p,prefix,i);continue;}
                *(uint16_t *)p=IS("rxlength")?2009:prefix+42;
                uint8_t *f=p+40+prefix;
                f[0]=128;memset(f+4,255,6);f[32]=100;f[34]=1;
                /* FCS from zlib.crc32 over the synthetic hidden-SSID beacon. */
                f[38]=0x2c;f[39]=0x5d;f[40]=0x0d;f[41]=IS("rxfcs")?3:2;
                if(IS("rxtruncated"))f[37]=1;
            }
        } else {
            assert(n==10 && !regs[0x220/4]);
            if(!IS("rxstuck"))regs[0x230/4]=0;
        }
        return true;
    }
    assert(n==10);delays++;return true;
}
uint64_t vmm_kernel_address_space(void) { return 1; }
bool vmm_diagnostic_sole_kernel_root(uint64_t root) { return root==1 && !user_roots; }
bool vmm_kernel_root_current(uint64_t root) {
    assert((user_roots || air71_worker) && root==1 && !(cfg[1]&MASTER) && maps==PAGES);
    return !PROOF("pairbarleasedmaearly") && !(dma_owner.passes && PROOF("pairbarleasedmaroot"));
}
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag) {
    assert(pa==PA_BASE && count==ARENA && tag==PMM_FRAME_DMA);
    if(epoch==2 && PROOF("pairbarleaserejointag"))return false;
    return !(dma_owner.passes && PROOF("pairbarleasedmatag"));
}
bool vmm_kernel_dma_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t pages,
                          unsigned bits,struct vmm_alias_observation *out) {
    assert((user_roots || air71_worker) && root==1 && va==(uintptr_t)memory && pa==PA_BASE && pages==ARENA && bits==39);
    *out=(struct vmm_alias_observation){.pages=ARENA,.writable=1,
        .pat_index=dma_owner.passes && PROOF("pairbarleasedmapat")};
    if(epoch==2 && PROOF("pairbarleaserejoinalias"))return false;
    return !(dma_owner.passes && PROOF("pairbarleasedmapool"));
}
bool vmm_kernel_mmio_pat3_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool writable) {
    unsigned offset=4096*(home_resume && (!home.started || sleep_link.parked) ? resume_pages++ : dma_owner.bar_pages);
    if(resume_bad_page && offset==4096*(PAGES-1))return false;
    assert(user_roots && root==1 && va==aperture+offset && pa==(dev.bar[2]&~15u)+offset && bits==39 && writable);
    assert(maps==PAGES && !(cfg[1]&MASTER));
    return !(dma_owner.passes && ((PROOF("pairbarleasedmaram") && pa==(dev.bar[0]&~15u)-4096) ||
        (PROOF("pairbarleasedmaregs") && pa==(dev.bar[0]&~15u)+7*4096)));
}
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa) { return false; }
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags) {
    assert(va==aperture+4096*maps && pa==(dev.bar[2]&~15u)+4096*maps && !(cfg[1]&MASTER));
    if(IS("partial") && maps==17)return false;
    maps++;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *pa) {
    assert(maps && va==aperture+(maps-1)*4096);
    *pa=(dev.bar[2]&~15u)+(--maps)*4096;return true;
}
uint64_t pmm_alloc_frames_tagged(uint64_t n,enum pmm_frame_tag tag) {
    assert(n==ARENA && tag==PMM_FRAME_DMA);
    assert(epoch==1);
    allocations++;
    return PA_BASE;
}
void *pmm_phys_to_virt(uint64_t pa) { return memory; }
void pmm_free_frame_range(uint64_t pa,uint64_t count) { assert(!(cfg[1]&MASTER));frees++; }
void console_printf(const char *fmt,...) {}
void console_write(const char *text) {}
void console_flush(void) {}
bool wlc_chipmatch(uint16_t vendor,uint16_t device) { return vendor==0x14e4 && device==0x43a0; }

void *wlc_attach(void *wl,uint16_t vendor,uint16_t id,unsigned u,bool pio,void *os,
                 void *regs,unsigned type,void *arg,unsigned *err) {
    calls++;
    assert(vendor==0x14e4 && id==0x43a0 && !pio && type==1 && !(cfg[1]&MASTER));
    assert(osl_pci_bus(os)==(pro_home()?2u:3u) && !osl_pci_slot(os));
    assert(regs==bars+(REG-RAM) && maps==PAGES);
    assert(osl_readl(regs)==0x15034360);
    osl_pci_write_config(os,0xac,4,0x18100000);
    assert(cfg[0x70/4]==0x18100000 && osl_pci_read_config(os,0xac,4)==(pro_home()?0x20010u:0x10u));
    if(IS("unlisted"))osl_pci_write_config(os,0xac,4,0x18103000);
    if(IS("unaligned"))osl_pci_write_config(os,0xac,4,0x18100001);
    if(IS("capability"))osl_pci_write_config(os,0xac,4,0x12340010);
    assert(cfg[0x70/4]==0x18100000 && cfg[0xac/4]==(pro_home()?0x20010u:0x10u));
    osl_pci_write_config(os,WINDOW,4,COMMON);
    assert(cfg[WINDOW/4]==COMMON);
    unsigned n;
    unsigned long pa;
    unsigned retries=IS("rxringdirect")?0:IS("rxringretry")?2:1;
    for(unsigned i=0;i<retries;i++) {
        void *dma=osl_dma_alloc_consistent(os,4096,13,&n,&pa);
        assert(dma && n==4096 && !(pa&8191));
        osl_dma_free_consistent(os,dma,n,pa);
    }
    struct packet *p=osl_pktget(os,256);
    assert(p && osl_pktpull(os,p,16) && osl_pktpush(os,p,16) && osl_pktlen(os,p)==256);
    osl_pktfree(os,p,false);
    struct sta_timer *t=wl_init_timer(wl,NULL,NULL,"model");
    wl_add_timer(wl,t,1,0);
    wl_init_timer(wl,NULL,NULL,"left for detach");
    wl_free_timer(wl,t);
    if(IS("stale"))wl_free_timer(wl,t);
    char name[12];
    assert(osl_snprintf(name,sizeof name,"pci/%d/%02x",3,1)==8 && !strcmp(name,"pci/3/01"));
    if(IS("master"))osl_pci_write_config(os,4,4,6);
    if(IS("overflow"))assert(!osl_malloc(os,UINT32_MAX));
    if(IS("leak"))assert(osl_malloc(os,19));
    if(IS("failure")) { *err=9;return NULL; }
    return wl;
}
void *wlc_wlcif_get_by_index(void *core,unsigned i) { return core; }
/* Model an off-channel scan pausing the four empty queues. Preserve
 * every configuration bit and verify that no producer moves. */
static void set_mute(uint32_t *regs,bool mute) {
    const unsigned order[]={1,3,0,2};
    for(unsigned j=0;j<4;j++) {
        unsigned i=order[j];
        uint32_t *q=regs+0x200/4+16*i;
        unsigned ptr=q[1],ctl=scan.tx_control[i];
        assert(q[0]==(ctl|(mute?0:2)));
        osl_writel(ctl|(mute?2:0),q);
        assert(q[0]==(ctl|(mute?2:0)) && q[1]==ptr);
        assert(q[4]==(0x20000000|ptr));
    }
}
static struct sta_public_prefix *model_pub;
static unsigned scans,auth_mask=0x40,wsec_mask=2,policy_writes,idle_reads;
static void test_home_results(uint32_t *data) {
    unsigned n=AIR_HOME_SSID_SIZE,stride=128+2+n+22;
    assert(n<=32 && stride<256);
    data[0]=12+stride;data[1]=109;data[2]=1;
    if(IS("rxscanfocusempty")) { data[0]=12;data[2]=0;return; }
    uint8_t *p=(uint8_t *)data+12;
    p[0]=109;p[4]=stride;p[8]=2;p[13]=9;p[16]=17;p[18]=n;
    if(wide_case()) {
        p[72]=155;p[73]=IS("rxscanfocustxprobelinkvendorwidesurvey")?0xe2:0xe3;
        if(IS("rxscanfocustxprobelinkvendorwidenoreply") || IS("rxscanfocustxprobelinkvendorwideparknosurvey")) { p[72]=161;p[73]=0xd0; }
    }
    p[88]=AIR_HOME_CHANNEL;p[96]=1;p[116]=128;p[120]=stride-128;
    if(IS("rxscanfocusstale"))p[96]|=2;
    if(IS("rxscanfocusbad"))p[7]=128;
    if(IS("rxscanfocuschannel"))p[88]=149;
    if(proof_case())memcpy(p+8,hs_aa,6);
    if(PROOF("pairbarleaseclientchanged") && rejoin.retries)p[13]^=1;
    if(IS("rxscanfocusopen"))p[16]=1;
    if(IS("rxscanfocusconflict") || IS("rxscanfocusecho"))p[13]=2;
    memcpy(p+19,AIR_HOME_SSID,n);
    if(IS("rxscanfocusname"))p[19]^=32;
    p[129]=n;memcpy(p+130,p+19,n);
    assert(mt76_rsn_station_ie(p+130+n,22)==22);
    if(proof_case())memcpy(p+130+n,hs_rsne,sizeof hs_rsne);
    if(personal.enabled && rejoin.surveying) {
        /* Place a stronger compatible network before the provisioned
         * peer. The UI must choose the exact second row on every lease. */
        memcpy(p+stride,p,stride);
        data[0]+=stride;data[2]=2;
        p[13]^=1;p[19]^=1;p[130]^=1;
        p[78]=0xe0;p[79]=0xff;
        /* During loss the first survey sees only the other network.
         * The second sees nothing. The third can find the saved peer. */
        if(beacon_loss && profiles.losses && !profiles.autojoin) {
            if(profiles.rescans==1) { data[0]=12+stride;data[2]=1; }
            if(profiles.rescans==2) { data[0]=12;data[2]=0; }
        }
    }
}
static void test_scan_results(uint32_t *data) {
    if(focus_case() && (scans==1 || IS("rxscanfocusecho"))) { test_home_results(data);return; }
    /* Two unaligned records, each with a distinct binary SSID. */
    data[0]=12+2*155;data[1]=109;data[2]=2;
    for(unsigned i=0;i<2;i++) {
        uint8_t *p=(uint8_t *)data+12+i*155;
        p[0]=109;p[4]=155;p[8]=2;p[13]=i+1;p[16]=17;p[18]=3;
        p[19]='a';p[20]=0;p[21]='b'+i;
        p[88]=i?149:6;p[96]=1;p[116]=128;p[120]=27;
        p[128]=0;p[129]=3;memcpy(p+130,p+19,3);
        assert(mt76_rsn_station_ie(p+133,22)==22);
        if(air71_rx && !IS("rxscannosignal")) {
            p[78]=(uint8_t)(-45-(int)i*20);p[79]=255;
            if(IS("rxscanopen")) { p[16]=1;p[120]=5; }
            if(IS("rxscanmixed") && i) {
                p[120]=11;p[133]=221;p[134]=4;p[135]=0;p[136]=0x50;p[137]=0xf2;p[138]=1;
            }
        }
        if(IS("rxscanlength") && i)p[7]=0x80;
        if(IS("rxscanoffset"))p[116]=127;
        if(IS("rxscanoverflow"))p[123]=255;
        if(IS("rxscanversion"))p[0]=108;
        if(IS("rxscancache"))p[96]|=2;
        if(IS("rxscanmismatch"))p[130]='z';
        if(IS("rxscaninvalid"))p[88]=44;
        if(IS("rxscanskip") && i)p[129]=255;
        if(IS("rxscandense") && !i) {
            data[0]=12+66*155;data[2]=66;
            for(unsigned j=1;j<66;j++) {
                uint8_t *entry=p+155*j;
                memcpy(entry,p,155);entry[13]=j+1;
                entry[21]=entry[132]=j;
                entry[78]=(uint8_t)(-90+(int)j);entry[79]=255;
                if(j>=48) { entry[88]=149;entry[78]=(uint8_t)-100; }
                if(j==64)entry[96]|=2;
                if(j==65)entry[88]=44;
            }
            return;
        }
    }
    if(IS("rxscancount"))data[2]=0xffffffff;
}
static int srv_wifi_snapshot(uint64_t id,struct srv_wifi_snapshot *v) {
    return wifi_service_snapshot(id,v);
}
static int srv_wifi_connect(const struct srv_wifi_select *r) {
    return wifi_service_request(SRV_WIFI_CONNECT,r);
}
static int srv_wifi_disconnect(const struct srv_wifi_select *r) {
    return wifi_service_request(SRV_WIFI_DISCONNECT,r);
}
static int64_t srv_net_status_info(struct srv_net_status_info *v) {
    return net_status_info(v);
}
bool wpa2_nonce_generate(uint8_t out[32]) {
    if(manual_case) {
        assert(!(cfg[1]&MASTER) && !bus && pool_blank() && home.rejections<=1);
        if(home_sleep && rejoin.first) {
            assert(epoch==1 || epoch==2);
            memcpy(out,epoch==1?lease_idle_sn:lease_again_sn,32);
            return true;
        }
        if(connected_sleep && epoch==2 && rejoin.scrubs==5) {
            memcpy(out,lease_again_sn,32);
            return true;
        }
        memcpy(out,((manual_reconnect || connected_sleep) && rejoin.first) || (profile_case && profiles.losses)?lease_idle_sn:hs_sn,32);
        if(!profile_case && !home.rejections)out[0]^=1;
        return true;
    }
    assert(epoch==2 && client_mode && !(cfg[1]&MASTER) && !eligible(NULL));
    assert(rejoin.scrubs==3+rejoin.retries && pool_blank() && proof_erased);
    assert(lease.stopped && lease.cleared && lease.service==rejoin.worker &&
           !lease.syn && !lease.fin && !lease.frames_tx && !lease.frames_rx && !lease.packets);
    if(delayed_address()) {
        assert(lease.discover==3 && lease.request==3 && lease.offer==1 && lease.ack==1);
        assert(lease.address_us>=6000000 && lease.address_us<6100000 && lease.bootstrap_rx==2);
        assert(link_result.data_tx==6 && link_result.data_released==6 && lease.address_reported);
    }
    if(PROOF("pairbarleaseclientnonce"))return false;
    memcpy(out,lease_again_sn,32);
    return true;
}
static long home_http_start(char *directory,unsigned cycle) {
    assert(client_mode && (cycle==1?epoch==1:cycle==2 && epoch==3) && !strcmp(directory,"/test") && home.connected);
    return PROOF("pairbarleaseclientstart")?-1:101;
}
static bool simulated_http(unsigned cycle);
static unsigned waits;
static long srv_wait(uint64_t pid,uint64_t *status,uint64_t flags) {
    assert(pid==101 && flags==SRV_WAIT_NOHANG);
    if(waits++%3==0)return SRV_ERR_INTR;
    if(waits%3==2)return 0;
    *status=simulated_http(epoch)?0:3;
    return pid;
}
static void home_http_record(unsigned cycle,uint64_t status,uint64_t elapsed) {
    assert((cycle==1?epoch==1:cycle==2 && epoch==3) && elapsed && (status==0)==long_client());
}
#include "../userspace/deskd/wifi_check.h"
static struct home_wifi_check client;
static bool model_exit;

#ifdef TEST_PRO112_WIFI
static bool battery_idle;
bool air_bcm4360_adaptive(void) { return battery_idle; }
#else
bool air_bcm4360_adaptive(void) { return !air61_rx; }
#endif

bool air_bcm4360_connected_turn(uint64_t token,uint64_t polls,uint64_t packets,uint64_t beacons) {
    assert(token==epoch && polls==lease.polls && packets==lease.delivered && beacons==link_result.peer_beacons);
#ifdef SRVROS_AIR72_S3_HOME
    air72_notify_link();
#endif
    return air_bcm4360_home_turn();
}

bool air_bcm4360_interactive(void) {
    return PROOF("pairbarleaseclientlate") || PROOF("pairbarleaseclientmanual") || PROOF("pairbarleaseclientcrash");
}

bool air_bcm4360_home_exited(void) {
    assert(bcm_is_owner() && bcm_state()==BCM_RUNNING && home.connected);
    return model_exit && !PROOF("pairbarleaseclientcrash");
}
/* Run the real handoff with the radio worker waiting, before the first
 * DMA validation. The final success continues through saved-network join. */
static void resume_radio_model(void) {
    unsigned before=writes;
    cfg[1]|=MASTER;
    assert(!air_bcm4360_resume_card());
    cfg[1]&=~MASTER;
    cfg[0x48/4+1]|=3;
    assert(!air_bcm4360_resume_card());
    cfg[0x48/4+1]&=~3u;
    assert(!resume_pages && writes==before);
    resume_bad_page=true;
    assert(!air_bcm4360_resume_card() && resume_pages==PAGES && writes==before);
    resume_bad_page=false;
    /* The observed wake value has meaning only for this selector and
     * this saved window. Check the rest before the first write. */
    const unsigned refused[]={0x18002000,0x18003001,0x18004000,UINT32_MAX};
    for(unsigned i=0;i<sizeof refused/sizeof *refused;i++) {
        cfg[WINDOW/4]=refused[i];
        resume_pages=0;
        assert(!air_bcm4360_resume_card() && writes==before);
    }
    cfg[WINDOW/4]=0x18003000;
    original[0]=COMMON;
    resume_pages=0;
    assert(!air_bcm4360_resume_card() && writes==before);
    original[0]=0x18001000;
    cfg[0x70/4]=0x18003000;
    resume_pages=0;
    assert(!air_bcm4360_resume_card() && writes==before);
    cfg[0x70/4]=0;
    resume_stuck=true;
    resume_pages=0;
    assert(!air_bcm4360_resume_card() && !grants && writes==before);
    resume_stuck=false;
    cfg[WINDOW/4]=COMMON;
    cfg[0x70/4]=0x1811f000; /* outside this ROM's wrapper set */
    resume_pages=0;
    assert(!air_bcm4360_resume_card() && resume_pages==PAGES && writes==before);
    cfg[0x70/4]=0x18100000;
    cfg[0x84/4]=COMMON;
    resume_pages=0;
    assert(!air_bcm4360_resume_card() && writes==before);
    cfg[0x84/4]=0;
    cfg[WINDOW/4]=0;
    resume_pages=0;
    rom[20]=0x181030c5; /* valid ROM with a different wrapper */
    unsigned saved=wrapper_pages;
    assert(!air_bcm4360_resume_card() && cfg[WINDOW/4]==COMMON+4096 && !cfg[0x70/4]);
    rom[20]=0x181020c5;
    assert(wrapper_pages==saved);
    assert(air72_control==0x3c10 && !control_writes);
    const unsigned invalid[]={0x103c30,0x106c10,0x107c10,0x10bc10,0x123c10,UINT32_MAX};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
        cfg[0xb4/4]=invalid[i];
        resume_pages=0;
        assert(!air_bcm4360_resume_card() && !control_writes && !grants);
    }
    cfg[0xb4/4]=0x102810;
    resume_pages=0;
    control_stuck=true;
    assert(!air_bcm4360_resume_card() && control_writes==1 && !grants);
    control_stuck=false;
    const uint32_t values[]={COMMON+4096,0,0x1810a000,COMMON,0x18003000};
    for(unsigned i=0;i<sizeof values/sizeof *values;i++) {
        cfg[WINDOW/4]=values[i];
        cfg[0x70/4]=i==3?0x18100000:0;
        resume_pages=0;
        assert(air_bcm4360_resume_card());
        assert(control_writes==2 && cfg[0xb4/4]==0x103c10 && cfg_write(0xb4,0x103c10));
        assert(resume_pages==PAGES && !dma_owner.passes && !grants);
        assert(cfg[WINDOW/4]==COMMON+4096 && !cfg[0x70/4] && !(cfg[1]&MASTER));
    }
    puts("PASS Air7,2 S3 radio admission, 0x18003000 wake, stuck selector, ROM drift and DMA denial");
}
#ifdef SRVROS_AIR72_S3_HOME
static void air72_home_suspend(void) {
    assert(connected_sleep && !on_controller && bcm_state()==BCM_SUSPENDING && link_snapshots+1==epoch);
    assert(!watching && !servicing && lease.stopped && lease.cleared && sleep_link.parked);
    assert(proof_erased && !profiles.list.count && !eligible(NULL) && !(cfg[1]&MASTER));
    assert(grants==2*epoch && rejoin.scrubs==2*epoch && pool_blank() && !dma_owner.root);
    assert(sleep_link.requested==epoch && sleep_link.restored+1==epoch);
    assert(!air_bcm4360_confirm_sleep_link(epoch) && !air_bcm4360_confirm_sleep_link(epoch+1));
    resume_pages=0;
    unsigned before=writes;
    cfg[WINDOW/4]=0x18003000;
    cfg[0xb4/4]=0x102c10;
    memory[sizeof memory-1]=1;
    assert(!air_bcm4360_resume_card() && writes==before);
    memory[sizeof memory-1]=0;
    lease.stopped=false;
    assert(!air_bcm4360_resume_card() && writes==before);
    lease.stopped=true;
    assert(air_bcm4360_resume_card() && resume_pages==PAGES && grants==2*epoch);
    assert(!air_bcm4360_resume_card() && control_writes==epoch && !(cfg[1]&MASTER));
}
#endif
static bool bcm_desktop_start(void) {
    assert(!on_controller && bcm_state()==BCM_OPEN_HOME);
    if(PROOF("pairbarleaseowneropen"))return false;
    assert(lease_case() && !(cfg[1]&MASTER) && !watching && !servicing);
    assert(!user_roots && dma_owner.root==1 && maps==PAGES);
    user_roots=true;
    if(home_resume && !connected_sleep) {
        resume_radio_model();
#ifdef SRVROS_AIR72_S3_HOME
        air72_after_sleep=true;
#endif
    }
    client.directory=client_mode?"/test":NULL;
    assert(!vmm_diagnostic_sole_kernel_root(dma_owner.root));
    if(air_bcm4360_interactive())return true;
    assert(!home_wifi_check_step(&client,simulated_us) && !client.phase);
    return true;
}
/* Feed the same RX parser used at descriptor retirement. The timer must
 * arm on this association's beacons only, then expire on actual silence. */
static void simulate_beacon_loss(void) {
    _Alignas(4) uint8_t packet[2048]={0};
    struct sta_link *l=&link_result;
    assert(bus && bus->link==l && l->active && l->data_mode && !l->peer_beacons);
    assert(((result->rx_ctl&0xfe)>>1)==40);
    test_advertisement(packet,6,0);
    uint8_t *f=packet+46;
    memcpy(f+10,bus->join+36,6);
    memcpy(f+16,bus->join+36,6);
    f[16]^=1;
    model_fcs(f,90);
    link_rx(packet);
    f[16]^=1;
    link_rx(packet); /* The FCS no longer matches. */
    assert(!l->peer_beacons && !profile_link_missing(simulated_us+9000000));
    for(unsigned i=1;i<=4;i++) {
        simulated_us+=102400;
        f[22]=i<<4;
        model_fcs(f,90);
        link_rx(packet);
        assert(l->peer_beacons==(i<3?i:3) && l->last_peer_us==simulated_us);
        assert(profile_link_missing(simulated_us+8000000)==(i>=3));
    }
    simulated_us+=7999999;
    f[10]^=1;
    model_fcs(f,90);
    link_rx(packet);
    assert(!profile_link_missing(simulated_us));
    ++simulated_us;
    assert(!l->link_departed && profile_link_missing(simulated_us));
}
bool air_bcm4360_home_turn(void) {
    assert(bcm_is_owner() && bcm_state()==BCM_RUNNING);
    assert(!air_bcm4360_packet_owner(1,4) && !air_bcm4360_packet_owner(4,2));
    assert(!servicing && !watching && !running_service);
    if(client_mode && rejoin.surveyed && home.connect && !home.connected && bus) {
        assert(!starting && !stopping && !firing && !lease.dispatch);
        if(!radio_result.mastered)assert(!(cfg[1]&MASTER));
        else assert(proposal.maps==proposal.unmaps && link_result.queued==link_result.freed);
    }
    if(client_mode && !bus && home.connect && !home.connected && probe_result.sent) {
        assert(!secret.hs.generation && !lease.admitted && !link_result.stage && !radio_result.active);
        assert(pool_blank() && !(cfg[1]&MASTER) && radio_result.fenced && proposal.cleared);
        assert(!rejoin.retries && probe_result.polls==250 && !probe_result.candidates);
        if(PROOF("pairbarleaseclientpool"))memory[0]=1;
    }
    if(!profile_case && rejoin.surveyed && epoch==1 && !home.connect && !home.rejections) {
        assert(home.owner && !home.scanning && !bus && !lease.worker && !provider_live);
        assert(!(cfg[1]&MASTER) && calls==2 && detaches==2 && rejoin.scrubs==1);
        assert(!radio_result.tx_maps && !radio_result.active && !rejoin.reuses);
        if(PROOF("pairbarleaseclientparkexit"))return false;
        if(PROOF("pairbarleaseclientparkpool"))memory[sizeof memory-1]=1;
    }
    if(rejoin.first && PROOF("pairbarleaserejoinexit"))return false;
    if(rejoin.first && epoch==1 && PROOF("pairbarleaserejoinpool")) {
        assert(!(cfg[1]&MASTER) && rejoin.scrubs==1);
        memory[sizeof memory-1]=1;
    }
    if(home.scanning) {
        assert(!home.owner && !lease.worker && radio_result.published && !(radio_result.tx_maps));
        if(PROOF("pairbarleasescanexit"))return false;
    }
    simulated_us+=10000;
    if(lease.worker && !lease.stopped && eligible(NULL)) {
        if(PROOF("pairbarleasehomeexit"))return false;
        if(PROOF("pairbarleaseseriesexpired") && series.completed==1)simulated_us+=15000000;
        if(PROOF("pairbarleaseseriesport") && series.completed==1)route.ports[0]=49153;
        net_timer_tick();
        run_service(1);
    }
    if(air_bcm4360_interactive()) {
        static unsigned idle,online;
        if(home.scanning || (home.connect && !home.connected))return true;
        struct srv_wifi_snapshot v;
        assert(srv_wifi_snapshot(0,&v)==SRV_WIFI_OK && v.owner==home.owner);
        if(profile_case) {
            struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,
                .owner=v.owner,.generation=v.generation,.index=SRV_WIFI_NONE};
            assert(v.flags&SRV_WIFI_PROFILES);
#ifdef TEST_PRO112_WIFI
            if(home_sleep && radio_wait112) {
                assert(!(v.flags&SRV_WIFI_CONNECTED) && (v.flags&SRV_WIFI_DISCONNECTED));
                assert(!bus && !(cfg[1]&MASTER) && pool_blank() && proof_erased);
                assert(lease.stopped && lease.cleared && resume112.owner==home.owner);
                assert(v.generation==epoch+1 && resume112.generation==v.generation);
                assert(pro112_wifi_waiting(true));
                simulated_us+=90000000;
                pro112_wifi_waiting(false);
                return true;
            }
#endif
            if(!home.connect) {
                assert(!(cfg[1]&MASTER) && !bus && pool_blank());
                if(!profiles.rescans) {
                    assert(!wifi_service_request(SRV_WIFI_RESCAN,&r));
                    return true;
                }
                r.index=1;
                struct srv_wifi_join j={.select=r,.length=8,.pass="testpass"};
                assert(profiles.rescans==1 && !wifi_service_join_save(&j));
                return true;
            }
            struct srv_net_status_info net;
            assert(!srv_net_status_info(&net));
            if(v.flags&SRV_WIFI_CONNECTED) {
                assert(v.generation==epoch && v.selected==1 && net.worker_started &&
                       net.dhcp_configured && net.local_ip && (net.link_flags&SRV_NET_LINK_UP));
                assert(lease.configured && lease.offer==1 && lease.ack==1);
                assert(profile_written && (v.row[1].flags&SRV_WIFI_ROW_SAVED));
#ifdef TEST_PRO112_WIFI
                if(home_sleep) {
                    assert(epoch<=3 && profiles.autojoin==epoch && !profiles.losses && !profiles.commits);
                    if(epoch<3) {
                        assert(!pro112_wifi_waiting(true));
                        return true;
                    }
                    model_exit=true;
                    return false;
                }
#endif
                if(cold_join) {
#ifdef TEST_PRO112_WIFI
                    /* Exercise the actual resident worker behind a saved join.
                     * A silent link alone cannot slow polling on AC. */
                    for(unsigned j=0;j<65;j++) {
                        simulated_us+=10000;
                        net_timer_tick();
                        run_service(1);
                    }
                    assert(!idle_waits && !lease_quiet());
                    battery_idle=true;
                    run_service(1);
                    assert(idle_waits==1 && lease_quiet());
                    battery_idle=false;
                    simulated_us+=30000;
                    net_timer_tick();
                    run_service(1);
                    assert(idle_waits==1 && !lease_quiet() && !link_result.data_fault);
                    assert(epoch==1 && profiles.autojoin==1 && !profiles.commits && !profiles.rescans);
#else
                    if(connected_sleep && epoch<=sleep_cycles) {
                        static unsigned turns;
                        if(!air_bcm4360_sleep_request(false)) {
                            assert(epoch==2 && ++turns<10000);
                            sched_yield();
                            return true;
                        }
                        if(++turns<3)return true;
                        assert(air_bcm4360_sleep_request(true));
                        assert(!air_bcm4360_sleep_request(false) && !air_bcm4360_sleep_request(true));
                        return true;
                    }
                    assert(!air_bcm4360_sleep_request(true));
                    assert(epoch==sleep_cycles+1 && profiles.autojoin==epoch &&
                           !profiles.commits && profiles.rescans==sleep_cycles);
#endif
                    assert(!profiles.losses && !profiles.error && !home.rejections);
                    model_exit=true;
                    return false;
                }
                assert(profiles.commits==1);
                if(epoch==1) {
                    assert(!profiles.losses);
                    if(endurance) {
                        /* A silent lease must actually reach the adaptive deadline
                         * and return to the fast path for the following client. */
                        for(unsigned j=0;j<60;j++) {
                            simulated_us+=idle_waits?30000:10000;
                            net_timer_tick();
                            run_service(1);
                        }
                        assert((air61_rx?!idle_waits:!!idle_waits) && !link_result.data_fault);
                        client.http_pid=101;
                        assert(simulated_http(1));
                        client.http_pid=0;
                        assert(extensions==4 && group_acks==1 && profiles.group_replies==1);
                        assert(!profiles.lease_losses && !lease.expired && !link_result.data_fault);
                        model_exit=true;
                        return false;
                    }
                    if(lease_loss) {
                        simulated_us+=3601000000ull;
                        net_timer_tick();
                        run_service(1);
                        assert(profiles.lease_losses==1 && lease.expired);
                    } else if(beacon_loss)simulate_beacon_loss();
                    else link_result.link_departed=true;
                } else {
                    assert(epoch==2 && profiles.autojoin==1 && profiles.losses==1);
                    assert(!wifi_service_request(SRV_WIFI_DISCONNECT,&r));
                }
                return true;
            }
            assert(!(cfg[1]&MASTER) && !bus && pool_blank());
            assert(!net.worker_started && !net.dhcp_configured && !net.local_ip && !net.tcp_connection_count);
            if(epoch==1) {
                assert(profiles.retry_at && !profiles.paused);
                if(beacon_loss && profiles.rescans>1) {
                    assert(profiles.rescans<=3 && profiles.losses==1 && !profiles.autojoin);
                    assert(v.count==4-profiles.rescans && profiles.delay==(profiles.rescans==2?30u:60u));
                    r.index=v.count-1;
                    assert((v.row[r.index].flags&(SRV_WIFI_ROW_OFFLINE|SRV_WIFI_ROW_SAVED))==
                           (SRV_WIFI_ROW_OFFLINE|SRV_WIFI_ROW_SAVED));
                    assert(wifi_service_request(SRV_WIFI_CONNECT,&r)==SRV_WIFI_INVALID);
                    assert(profiles.retry_at>simulated_us);
                    simulated_us=profiles.retry_at;
                } else simulated_us+=3000000;
                return true;
            }
            assert(epoch==2 && profiles.paused && !profiles.retry_at && profiles.autojoin==1);
            if(!profiles.forgets) {
                r.index=1;
                assert(!wifi_service_request(SRV_WIFI_FORGET,&r));
                return true;
            }
            assert(!profiles.list.count && !profiles.saved && profiles.rescans==(beacon_loss?5u:3u));
            model_exit=true;
            return false;
        }
        if((manual_disconnect || manual_reconnect) && rejoin.first && (v.flags&SRV_WIFI_DISCONNECTED)) {
            struct srv_net_status_info net;
            assert(!srv_net_status_info(&net));
            assert(v.generation==2u+home.rejections && (v.flags&SRV_WIFI_DISCONNECTED));
            assert(!net.worker_started && !net.dhcp_configured && !net.local_ip && !net.tcp_connection_count);
            assert(!bus && !(cfg[1]&MASTER) && pool_blank() && proof_erased && v.count==2);
            if(manual_disconnect) {
                model_exit=true;
                return false;
            }
        }
        assert(v.generation==1u+home.rejections+(manual_reconnect && rejoin.first));
        if(manual_case && (!home.connect || (manual_reconnect && (v.flags&SRV_WIFI_DISCONNECTED)))) {
            assert((v.flags&SRV_WIFI_PERSONAL) && v.count==2 && !(cfg[1]&MASTER));
            if(session_only)assert(!(v.flags&SRV_WIFI_PROFILES) && !profile_written);
            assert(!(v.row[1].flags&SRV_WIFI_ROW_PROVISIONED));
            if(home.rejections)assert(proof_erased && (v.flags&SRV_WIFI_DISCONNECTED) && pool_blank());
            struct srv_wifi_join j={.select={.version=SRV_WIFI_VERSION,.size=sizeof j.select,
                .owner=v.owner,.generation=v.generation,.index=1},.length=8,.pass="testpass"};
            assert(wifi_service_join(&j)==SRV_WIFI_OK);
            return true;
        }
        if(!home.connect) {
            assert(v.selected==SRV_WIFI_NONE && v.flags==(SRV_WIFI_READY|SRV_WIFI_CONTROL));
            if(!idle++) { simulated_us+=190000000;return true; }
            const struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,.owner=v.owner,.generation=v.generation};
            assert(srv_wifi_connect(&r)==SRV_WIFI_OK);
            return true;
        }
        assert(home.connected && lease.worker && (v.flags&SRV_WIFI_CONNECTED));
        if(!online++) { simulated_us+=130000000;return true; }
        if(manual_disconnect || (manual_reconnect && epoch==1)) {
            struct srv_wifi_select r={.version=SRV_WIFI_VERSION,.size=sizeof r,
                .owner=v.owner,.generation=v.generation,.index=SRV_WIFI_NONE};
            assert(wifi_service_request(SRV_WIFI_DISCONNECT,&r)==SRV_WIFI_OK);
            return true;
        }
        model_exit=true;
        return false;
    }
    int step=home_wifi_check_step(&client,simulated_us);
    if(step==1 && client.phase==5)model_exit=true;
    return step==0;
}
/* Bridge the actual init HTTP client to the production stack. */
static bool defer_read_ack;
long srv_monotonic_us(void) { return timer_monotonic_us(); }
long srv_sleep_ticks(uint64_t n) {
    assert(n==1 && user_client && eligible(NULL));
    if(defer_read_ack) {
        /* Wake the client before the worker drains its window update.
         * The FIN must queue behind the sealed ACK. */
        assert(secret.wire.data.tx_size && !deferred.size);
        defer_read_ack=false;
        simulated_us+=10000;
        return 0;
    }
    simulated_us+=10000;
    net_timer_tick();
    run_service(1);
    return 0;
}
long srv_net_dns(const char *name,uint32_t *ip) { return net_dns_resolve(name,ip); }
long srv_net_connect(uint32_t ip,uint16_t port,uint64_t flags) {
    assert(user_client && !socket_handle && port==80 && flags==SRV_FD_NONBLOCK);
    socket_handle=net_connect(ip,port,true);
    return socket_handle>0?7:-1;
}
long srv_net_error(int fd) { assert(fd==7);return net_error(socket_handle); }
static bool client_current(void *ctx) { return ctx==&socket_handle && user_client && socket_handle>0; }
long srv_net_respond_try(int fd,const void *bytes,size_t n) {
    const struct net_transfer transfer={.context=&socket_handle,.current=client_current};
    assert(fd==7);
    return net_respond_try_checked(socket_handle,bytes,n,&transfer);
}
long srv_socket_try_io(int fd,uint64_t op,void *bytes,size_t n,struct srv_socket_peer *peer) {
    if(fd==-1 && op==SRV_SOCKET_TCP_SEND_TRY)return SRV_SOCKET_TCP_TRY_ABI_VERSION;
    assert(fd==7 && op==SRV_SOCKET_RECV && !peer);
    long count=net_read(socket_handle,bytes,n,true);
    if(count>0 && long_client() && epoch==3)defer_read_ack=true;
    return count;
}
long srv_close(int fd) {
    assert(fd==7);
    int64_t status=net_close(socket_handle);
    socket_handle=0;
    return status;
}
static bool simulated_http(unsigned cycle) {
    assert(!running_service && lease.worker && home.connected && !lease.stopped && !watching);
    user_client=true;
    assert(cycle==epoch && client.http_pid==101);
    uint32_t ip=0;
    int status=srv_net_dns("example.com",&ip);
    if(bad_sync()) {
        assert(link_result.data_fault);
        user_client=false;
        return false;
    }
    uint64_t start=simulated_us;
    for(unsigned i=0;!status && i<(cycle==1?7u:1u);i++) {
        if(endurance && i==1) {
            _Alignas(4) uint8_t packet[2048]={0};
            memcpy(packet+46,lease_group_request,sizeof lease_group_request);
            model_fcs(packet+46,sizeof lease_group_request);
            *(uint16_t *)packet=sizeof lease_group_request+10;
            link_rx(packet);
            for(unsigned j=0;j<12;j++)srv_sleep_ticks(1);
            assert(group_acks==1 && secret.ccmp.group_id==2);
        }
        if(endurance && i>=1 && i<=4) {
            /* Advance the idle interval only. Service all DMA completions
             * on ordinary worker turns before the next socket is opened. */
            simulated_us+=1801000000ull;
            for(unsigned j=0;j<12;j++)srv_sleep_ticks(1);
            assert(extensions==i && !lease.expired && !link_result.data_fault);
        }
        while(simulated_us<start+i*5000000u)srv_sleep_ticks(1);
        if(i==6 && long_client()) {
            /* Independent of the HTTP peer, send alternating small and
             * full-MTU frames. The device reports only TX completion. */
            uint8_t f[1514]={0};
            memcpy(f,hs_aa,6);memcpy(f+6,hs_spa,6);
            f[12]=8;f[14]=0x45;f[23]=1;
            assert(link_result.data_tx==40 && lease_idle(&secret.wire.data,epoch));
            unsigned peak=used,controls=0;
            for(unsigned j=0;j<MODEL_BURST;j++) {
                unsigned n=(j&1)?1514:54;
                f[16]=(n-14)>>8;f[17]=n-14;
                assert(lease_send(&secret.wire.data,f,n));
                for(unsigned tries=0;!lease_idle(&secret.wire.data,epoch);tries++) {
                    assert(tries<8);
                    srv_sleep_ticks(1);
                }
                if(link_result.sync_sent!=controls) {
                    unsigned count=link_result.data_tx==402?3:2;
                    controls+=count;
                    assert(link_result.sync_sent==controls && link_result.sync_released==controls);
                    assert(used>=peak && used-peak<=512*count);
                    peak=used;
                }
                assert(used==peak && link_result.data_released==41+j);
            }
            assert(link_result.sync_chained==3 && link_result.sync_deferred==3);
            assert(controls==5 && link_result.sync_mapped==controls && link_result.bar_sent==1);
            assert(link_result.tx_recycled==link_result.data_tx-1);
            assert(link_result.tx_slots[3]==model_tx_slots());
            assert(link_result.tx_wraps[3]==MODEL_BURST/model_tx_slots());
        }
        status=trial_http_get(ip,NULL,NULL)!=200;
        struct srv_net_status_info info;
        for(unsigned turn=0;;turn++) {
            assert(turn<200 && !net_status_info(&info));
            if(!info.tcp_connection_count)break;
            srv_sleep_ticks(1);
        }
    }
    user_client=false;
    return !status;
}
static bool bcm_desktop_stop(void) {
    assert(!on_controller && bcm_state()==BCM_CLOSE_HOME);
    if(PROOF("pairbarleaseowneropen"))return false;
    assert(!(cfg[1]&MASTER) && !watching && !servicing);
    if(PROOF("pairbarleaserejoinexit"))return false;
    if(model_exit)return !PROOF("pairbarleaseclientcrash");
    return client.phase==4 || home_wifi_check_step(&client,simulated_us)==1;
}

static struct packet *outgoing,*ba_packet;
static unsigned ba_mapping;
static unsigned retunes;
static void model_header(uint8_t *packet,unsigned kind,unsigned n) {
    unsigned spec=0xd0a1;
    if(wide_case() && kind!=0x40) {
        spec=IS("rxscanfocustxprobelinkvendorwideforty")?0xd99f:0xe39b;
        if(IS("rxscanfocustxprobelinkvendorwideparktx") || IS("rxscanfocustxprobelinkvendorwidestaletx"))spec=0xe29b;
        if(IS("rxscanfocustxprobelinkvendorwideparkshort"))packet[6]=1;
        if(IS("rxscanfocustxprobelinkvendorwideparkampdu"))packet[6]=0x40;
        if(IS("rxscanfocustxprobelinkvendorwideparkbytes"))n++;
    }
    if(kind==0x40 && IS("rxscanfocustxprobelinkvendorwideparkprobe"))spec=0xd09d;
    if(!IS("rxscanfocustxprobelinkvendorwideparkraw"))n+=4;
    packet[10]=spec;packet[11]=spec>>8;
    packet[14]=n;packet[15]=n>>8;
}
static void propose_tx(void *core) {
    assert(!outgoing && holding() && servicing && watching && scan.live_peer);
    bool probe=IS("rxscanfocustxlate") || probe_case();
    unsigned size=96+(probe?26+AIR_HOME_SSID_SIZE:30);
    if(probe_case())size=269;
    outgoing=osl_pktget(core,size);
    uint8_t *bytes=osl_pktdata(core,outgoing),*f=bytes+(probe_case()?128:96);
    if(link_case())model_header(bytes,0x40,size-128);
    f[0]=probe?0x40:0xb0;
    memcpy(f+10,scan.station,6);
    if(probe) {
        memset(f+4,255,6);memset(f+16,255,6);
        f[25]=AIR_HOME_SSID_SIZE;memcpy(f+26,AIR_HOME_SSID,AIR_HOME_SSID_SIZE);
        if(probe_case()) {
            unsigned pos=26+AIR_HOME_SSID_SIZE;
            f[pos]=221;f[pos+1]=IS("rxscanfocustxprobebad")?255:size-128-pos-2;
        }
    } else {
        memcpy(f+4,live_join.peer.aa,6);memcpy(f+16,live_join.peer.aa,6);
        f[26]=1;
    }
    if(IS("rxscanfocustxwrong"))f[10]^=1;
    if(IS("rxscanfocustxpeer"))f[4]^=1;
    tx_mapping=osl_dma_map(core,bytes,size,1,outgoing,NULL);
    assert(tx_mapping);
    unsigned index=probe_case()?3:1;
    uint32_t *desc=tx_mem[index];
    desc[0]=IS("rxscanfocustxflags")?0x80000000:0xe0000000;
    desc[1]=size+IS("rxscanfocustxlength");
    desc[2]=tx_mapping+IS("rxscanfocustxaddr");
    desc[3]=0x80000000;
    uint32_t *q=(void *)(bars+(REG-RAM)+0x200+64*index);
    unsigned ptr=q[1];
    osl_writel(tx_pa[index]+(IS("rxscanfocustxfail")?32:16),q+1);
    if(IS("rxscanfocustxrepeat"))osl_writel(tx_pa[1]+16,q+1);
    assert(q[1]==ptr && q[4]==(0x20000000|ptr));
}
static void propose_bar(void *core);
static void released_packet(void *ctx,void *pkt,unsigned status) {
    assert(ctx==controller && (pkt==outgoing || pkt==ba_packet) && !status && servicing);
    struct sta_link *l=&link_result;
    if(!l->data_mode || epoch!=1)return;
    if((long_client() && ((l->data_tx==402 && l->sync_sent==1) ||
                          (l->data_tx==1030 && (l->sync_sent==3 || l->sync_sent==4)))) ||
       (PROOF("pairbarleaseclientchainbad") && l->sync_sent==1)) {
        /* Re-enter while the unmapped packet still belongs to STA. */
        assert(l->freed+1==l->published && proposal.unmaps==l->published);
        unsigned next=(l->done[3]+1)%model_tx_slots();
        uint32_t *sentinel=(uint32_t *)tx_mem[3]+next*4,old[4];
        memcpy(old,sentinel,sizeof old);
        outgoing=NULL;
        propose_bar(ctx);
        assert(!memcmp(sentinel,old,sizeof old));
        assert(l->sync_parked && !retire_data_prefix(l) && !resume_bar(l));
    }
}
static void propose_link(void *core,unsigned kind) {
    assert(!outgoing && servicing && watching && holding() && link_result.stage);
    unsigned n=kind==0x40?141:kind==0xb0?(vendor_case()?41:30):kind?26:28+2+AIR_HOME_SSID_SIZE+22;
    if(!kind && PROOF("pairbarrsneshort"))n-=2;
    if(!kind && PROOF("pairbarrsnelong"))n+=2;
    outgoing=osl_pktget(core,n+128);
    uint8_t *bytes=osl_pktdata(core,outgoing),*f=bytes+128;
    model_header(bytes,kind,n);
    f[0]=kind;
    memcpy(f+10,scan.station,6);memcpy(f+4,live_join.peer.aa,6);memcpy(f+16,live_join.peer.aa,6);
    if(kind==0x40) {
        memset(f+4,255,6);memset(f+16,255,6);
        f[25]=AIR_HOME_SSID_SIZE;
        memcpy(f+26,AIR_HOME_SSID,AIR_HOME_SSID_SIZE);
        unsigned pos=26+AIR_HOME_SSID_SIZE;
        f[pos]=221;f[pos+1]=n-pos-2;
    } else if(kind==0xb0) {
        f[26]=1;
        if(vendor_case()) {
            assert(firing && link_result.published==2 && link_result.tx_only==1);
            const uint8_t ie[]={221,9,0,16,24,2,0,8,1,0,0};
            memcpy(f+30,ie,sizeof ie);
            if(IS("rxscanfocustxprobelinkvendoroui"))f[34]^=1;
            if(IS("rxscanfocustxprobelinkvendorversion"))f[35]=1;
            if(IS("rxscanfocustxprobelinkvendorsize"))f[31]=10;
            if(IS("rxscanfocustxprobelinkvendorseq"))f[26]=2;
            if(IS("rxscanfocustxprobelinkvendoralg"))f[24]=1;
        }
    } else if(!kind) {
        f[24]=17;f[29]=AIR_HOME_SSID_SIZE;
        memcpy(f+30,AIR_HOME_SSID,AIR_HOME_SSID_SIZE);
        uint8_t ie[22];
        assert(mt76_rsn_station_ie(ie,22)==22);
        unsigned bytes=n-30-AIR_HOME_SSID_SIZE;
        ie[1]=bytes-2;
        if(PROOF("pairbarrsne"))ie[20]=12;
        memcpy(f+30+AIR_HOME_SSID_SIZE,ie,bytes<22?bytes:22);
        if(IS("rxscanfocustxprobelinkrsn"))f[n-3]^=1;
    } else {
        f[24]=kind==0xa0?8:3;
        if(IS("rxscanfocustxprobelinkleavereason"))f[24]=3;
        if(IS("rxscanfocustxprobelinkleavedeauthbad"))f[24]=8;
        if(IS("rxscanfocustxprobelinkleavehigh"))f[25]=1;
        if(IS("rxscanfocustxprobelinkleavepeer"))f[4]^=2;
        if(IS("rxscanfocustxprobelinkleavebssid"))f[16]^=2;
    }
    if(IS("rxscanfocustxprobelinkwrong"))f[4]^=1;
    if(IS("rxscanfocustxprobelinkdata"))f[0]=8;
    tx_mapping=osl_dma_map(core,bytes,n+128,1,outgoing,NULL);
    assert(tx_mapping);
    unsigned slot=link_result.done[3]%model_tx_slots();
    uint32_t *desc=(uint32_t *)tx_mem[3]+slot*4;
    desc[0]=0xe0000000;desc[1]=n+128;desc[2]=tx_mapping;desc[3]=0x80000000;
    uint32_t *q=(void *)(bars+(REG-RAM)+0x2c0);
    unsigned ptr=q[1];
    osl_writel(tx_pa[3]+16*((slot+1)%model_tx_slots()),q+1);
    assert(q[1]==ptr);
}
static void propose_addba(void *core) {
    assert(!ba_packet && !outgoing);
    ba_packet=osl_pktget(core,161);
    uint8_t *bytes=osl_pktdata(core,ba_packet),*f=bytes+128;
    memset(bytes,0,161);
    model_header(bytes,0xd0,33);
    f[0]=0xd0;
    memcpy(f+4,hs_aa,6);memcpy(f+10,hs_spa,6);memcpy(f+16,hs_aa,6);
    f[24]=3;f[26]=1;f[27]=2|(7<<2);f[28]=16;
    if(PROOF("pairbarwrap")) { f[31]=0xf0;f[32]=0xff; }
    if(PROOF("pairaction"))f[25]=1;
    if(PROOF("pairtoken"))f[26]=0;
    if(PROOF("pairpeer"))f[16]^=2;
    if(PROOF("pairfragment"))f[31]=1;
    if(PROOF("pairpolicy"))f[27]&=~2;
    if(PROOF("pairwindow"))f[28]=17;
    if(PROOF("pairbachannel"))bytes[11]=0xe2;
    ba_mapping=osl_dma_map(core,bytes,161,1,ba_packet,NULL);
    assert(ba_mapping);
    unsigned slot=link_result.done[3];
    uint32_t *desc=(uint32_t *)tx_mem[3]+slot*4;
    desc[0]=0xe0000000;desc[1]=161;desc[2]=ba_mapping;desc[3]=0x80000000;
    uint32_t *q=(void *)(bars+(REG-RAM)+0x2c0);
    unsigned ptr=q[1];
    osl_writel(tx_pa[3]+16*(slot+1),q+1);
    assert(q[1]==ptr);
}
static void propose_rxba(void *core) {
    assert(!outgoing && !ba_packet && servicing && !firing && watching);
    struct packet *p=osl_pktget(core,161);
    uint8_t *bytes=osl_pktdata(core,p),*f=bytes+128;
    memset(bytes,0,161);
    model_header(bytes,0xd0,33);
    f[0]=0xd0;
    memcpy(f+4,hs_aa,6);memcpy(f+10,hs_spa,6);memcpy(f+16,hs_aa,6);
    f[24]=3;f[25]=1;f[26]=11;f[29]=2|(peer_tid()<<2);f[30]=8;
    if(PROOF("pairbarleaserxbaaction"))f[25]=0;
    if(PROOF("pairbarleaserxbatoken"))f[26]++;
    if(PROOF("pairbarleaserxbatid"))f[29]|=4;
    if(PROOF("pairbarleaserxbapeer"))f[4]^=2;
    if(PROOF("pairbarleaserxbastatus"))f[27]=37;
    if(PROOF("pairbarleaserxbawindow"))f[30]=17;
    if(PROOF("pairbarleaserxbachannel"))bytes[11]=0xe2;
    tx_mapping=osl_dma_map(core,bytes,161,1,p,NULL);
    if(!tx_mapping) {
        assert(radio_result.refused==BAD_QUEUE && radio_result.detail==161);
        osl_pktfree(core,p,false);
        return;
    }
    outgoing=p;
    unsigned queue=PROOF("pairbarleaserxbaqueue")?3:peer_queue();
    unsigned slot=link_result.done[queue];
    uint32_t *desc=(uint32_t *)tx_mem[queue]+slot*4;
    desc[0]=0xe0000000;desc[1]=161;desc[2]=tx_mapping;desc[3]=0x80000000;
    uint32_t *q=(void *)(bars+(REG-RAM)+0x200+64*queue);
    unsigned ptr=q[1];
    osl_writel(tx_pa[queue]+16*(slot+1),q+1);
    assert(q[1]==ptr);
    if(PROOF("pairbarleaserxbadrift"))f[31]^=1;
}
static void propose_bar(void *core) {
    assert(!outgoing && !ba_packet && servicing && !firing && watching && link_result.ba_sent);
    outgoing=osl_pktget(core,148);
    uint8_t *bytes=osl_pktdata(core,outgoing),*f=bytes+128;
    memset(bytes,0,148);
    model_header(bytes,0x84,20);
    f[0]=0x84;
    memcpy(f+4,hs_aa,6);memcpy(f+10,hs_spa,6);
    f[16]=4;f[17]=0x70;
    if(link_result.data_mode) {
        unsigned ssn=(link_result.data_sequence+1-(link_result.data_tx==1030))&4095;
        f[18]=ssn<<4;f[19]=ssn>>4;
    }
    if(PROOF("pairbarframe"))f[0]=0x94;
    if(PROOF("pairbarpeer"))f[4]^=2;
    if(PROOF("pairbaraddr"))f[10]^=2;
    if(PROOF("pairbarcontrol") || (link_result.data_mode && bad_sync() &&
       (PROOF("pairbarleaseclientsyncbad") || link_result.sync_sent)))f[16]|=2;
    if(PROOF("pairbartraffic"))f[17]^=0x10;
    if(PROOF("pairbarfragment"))f[18]=1;
    if(PROOF("pairbaradvance"))f[19]=2;
    if(PROOF("pairbarchannel"))bytes[11]=0xe2;
    tx_mapping=osl_dma_map(core,bytes,148,1,outgoing,NULL);
    assert(tx_mapping);
    unsigned slot=link_result.done[3]%model_tx_slots();
    uint32_t *desc=(uint32_t *)tx_mem[3]+slot*4;
    desc[0]=slot+1==model_tx_slots()?0xf0000000:0xe0000000;
    desc[1]=148;desc[2]=tx_mapping;desc[3]=0x80000000;
    uint32_t *q=(void *)(bars+(REG-RAM)+0x2c0);
    unsigned ptr=q[1];
    osl_writel(tx_pa[3]+16*((slot+1)%model_tx_slots()),q+1);
    assert(q[1]==ptr);
}
static void release_addba(void *core) {
    osl_dma_unmap(core,ba_mapping,ba_packet->length,1);
    osl_pktfree(core,ba_packet,true);
    ba_packet=NULL;
}
bool wlc_sendpkt(void *core,void *packet,void *iface) {
    assert(proof_case() && core==controller && iface==core && !outgoing && servicing && firing && watching);
    struct packet *p=packet;
    uint8_t *eth=osl_pktdata(core,p);
    unsigned ie_size=PROOF("pairbarrsneshort")?20:PROOF("pairbarrsnelong")?24:22;
    bool fourth=link_result.installed;
    bool data=link_result.data_mode;
    unsigned payload=data?secret.wire.data.tx_size-26-8:fourth?99:99+ie_size;
    assert(p->length==14+payload && p->pri==7 && !memcmp(eth,hs_aa,6) && !memcmp(eth+6,hs_spa,6));
    assert(eth[12]==0x88 && eth[13]==0x8e);
    if(data) {
        assert(secret.ccmp.phase==WPA2_CCMP_ACTIVE);
        for(unsigned i=14;i<p->length;i++)assert(!eth[i]);
    } else if(fourth) {
        assert(secret.ccmp.phase==WPA2_CCMP_INSTALLED && !memcmp(eth+14,client_mode && epoch==2?lease_idle_m4:epoch>1?lease_again_m4:hs_m4,sizeof hs_m4));
        assert(!install_proof() && !activate_proof());
        if(PROOF("pairbarfournone")) {
            osl_pktfree(core,p,false);
            return false;
        }
    } else if(ie_size!=22 || PROOF("pairbarrsne")) {
        assert(eth[14+98]==ie_size && eth[14+100]==ie_size-2 && !link_result.default_ie);
        if(ie_size>=22)assert(eth[14+119]==(PROOF("pairbarrsne")?12:0));
    } else if(!PROOF("badkey") && (!manual_case || home.rejections))assert(!memcmp(eth+14,client_mode && epoch==2?lease_idle_m2:epoch>1?lease_again_m2:hs_m2,sizeof hs_m2));
    if(pair_case() && !fourth) {
        propose_addba(core);
        if(link_result.blocked_stage || PROOF("pairalone")) {
            osl_pktfree(core,p,false);
            return false;
        }
    }
    unsigned queue=(PROOF("shared") || PROOF("pairshared") || bar_case())?3:1,h=PROOF("plain")?24:26;
    uint8_t *bytes=osl_pktpush(core,p,128+h+8-14),*f=bytes+128;
    memset(bytes,0,128+h+8);
    model_header(bytes,8,h+8+payload);
    f[0]=h==24?8:0x88;f[1]=1;
    memcpy(f+4,hs_aa,6);memcpy(f+10,hs_spa,6);memcpy(f+16,hs_aa,6);
    if(h==26)f[24]=7;
    if(data && long_client() && epoch==1 && link_result.data_tx>=40 && link_result.data_tx<40+MODEL_BURST) {
        unsigned seq=(4096-402+link_result.data_tx)&4095;
        f[22]=seq<<4;f[23]=seq>>4;
    }
    const uint8_t snap[]={0xaa,0xaa,3,0,0,0,0x88,0x8e};
    memcpy(f+h,snap,8);
    if(PROOF("peer"))f[16]^=2;
    if(PROOF("data"))f[h+6]=8;
    if(PROOF("qos"))f[24]|=128;
    if(PROOF("payload"))f[h+8+81]^=1;
    if(PROOF("ds"))f[1]=2;
    if(PROOF("channel") || PROOF("pairchannel"))bytes[11]=0xe2;
    if(PROOF("pairtid"))f[24]=6;
    if(PROOF("pairpayload"))f[h+8+81]^=1;
    if(fourth) {
        if(PROOF("pairbarfourbytes"))f[h+8+81]^=1;
        if(PROOF("pairbarfourpeer"))f[16]^=2;
        if(PROOF("pairbarfourqueue"))queue=1;
        if(PROOF("pairbarfourtid"))f[24]=6;
        if(PROOF("pairbarfourchannel"))bytes[11]=0xe2;
    }
    if(data) {
        if(PROOF("pairbarleasequeue"))queue=1;
        if(PROOF("pairbarleasepeer"))f[4]^=2;
        if(PROOF("pairbarleasesdu"))f[h+10]=1;
        if(PROOF("pairbarleasetid"))f[24]=2;
        if(PROOF("pairbarleasechannel"))bytes[11]=0xe2;
    }
    outgoing=p;
    tx_mapping=osl_dma_map(core,bytes,p->length,1,p,NULL);
    assert(tx_mapping);
    unsigned slot=(link_result.done[queue]+(ba_packet && queue==3))%model_tx_slots();
    uint32_t *desc=(uint32_t *)tx_mem[queue]+slot*4;
    desc[0]=slot+1==model_tx_slots()?0xf0000000:0xe0000000;desc[1]=p->length;desc[2]=tx_mapping;desc[3]=0x80000000;
    uint32_t *q=(void *)(bars+(REG-RAM)+0x200+64*queue);
    unsigned ptr=q[1];
    osl_writel(tx_pa[queue]+16*((slot+1)%model_tx_slots()),q+1);
    if(PROOF("pairthird")) {
        struct packet *third=osl_pktget(core,283);
        assert(!osl_dma_map(core,osl_pktdata(core,third),283,1,third,NULL));
        osl_pktfree(core,third,false);
    }
    assert(q[1]==ptr);
    return false;
}

int wlc_ioctl(void *core,int cmd,void *data,int n,void *iface) {
    assert(iface==core);
    if(cmd==140) { *(unsigned *)data=2;return 0; }
    if(cmd==217 && scan_case()) {
        unsigned list[]={parked_case()?4:focus_case()?3:2,6,149,161,1};
        memcpy(data,list,sizeof list);
        return 0;
    }
    if(scan_case() && (cfg[1]&MASTER)) {
        assert(servicing && firing && scan.phase);
        unsigned *v=data;
        if(cmd==26) {
            assert(tx_case() && n==50 && !memcmp(data,live_join.request,50) &&
                   auth_mask==0x80 && wsec_mask==4 && !scan.query && idle_reads==1);
            if(link_case()) { session_os->tx_fn=released_packet;session_os->tx_ctx=core; }
            if(IS("rxscanfocustxdenied"))return -23;
            if(!IS("rxscanfocustxlate") && !IS("rxscanfocustxdrop"))propose_tx(core);
            return 0;
        }
        if(cmd==52) {
            assert(tx_case() && n==12 && *v==(link_result.associated?8u:3u) && !memcmp(v+1,live_join.peer.aa,6));
            if(link_result.blocked_stage && vendor_case() && !proof_case()) {
                assert(outgoing && !link_result.auth && proposal.phase==3);
                osl_dma_unmap(core,tx_mapping,outgoing->length,1);
                osl_pktfree(core,outgoing,true);
                outgoing=NULL;
                return 0;
            }
            if(link_case() && link_result.associated) {
                if((departure_case() || proof_case()) && !outgoing && !ba_packet) {
                    bool deauth=IS("rxscanfocustxprobelinkleavedeauth") || IS("rxscanfocustxprobelinkleavedeauthbad");
                    propose_link(core,deauth?0xc0:0xa0);
                }
                return 0;
            }
            return IS("rxscanfocustxcancel")?-1:IS("rxscanfocustxreturn")?0:-17;
        }
        if(cmd==29 && holding()) {
            assert(n==12);
            if(link_result.stage && (proposal.phase==2 || proposal.phase==3)) {
                v[0]=IS("rxscanfocustxprobelinkaway")?149:161;
                if(vendor_case() && link_result.kind==0x40)v[2]=161;
                if(wide_case() && link_result.kind!=0x40) {
                    v[0]=IS("rxscanfocustxprobelinkvendorwideforty")?159:155;
                    if(IS("rxscanfocustxprobelinkvendorwideretune") && spec_reads)v[0]=159;
                    if(IS("rxscanfocustxprobelinkvendorwidescan"))v[2]=161;
                }
                if(IS("rxscanfocustxprobelinkleaveaway") && proposal.phase==3)v[0]=149;
                if(IS("rxscanfocustxprobelinkswap"))((uint32_t *)tx_mem[3])[6]+=4;
                return 0;
            }
            if(probe_case() && proposal.phase==2) {
                if(IS("rxscanfocustxprobechanged"))((uint32_t *)tx_mem[3])[2]+=16;
                v[0]=v[2]=IS("rxscanfocustxprobechannel")?149:161;
                if(IS("rxscanfocustxprobeexcursion"))v[2]=149;
                return 0;
            }
            v[0]=IS("rxscanfocustxaway") || (IS("rxscanfocustxreturn") && !retunes)?161:radio_result.channel;
            return 0;
        }
        if(cmd==30 && holding()) {
            assert(n==4 && *v==radio_result.channel && !retunes);
            retunes++;
            return 0;
        }
        if(cmd==49) { assert(n==4 && *v==1);return IS("rxscandenied")?-1:0; }
        if(cmd==48) { assert(n==4);*v=!IS("rxscanactive");return 0; }
        if(cmd==50) {
            if(retry_focus && rejoin.surveying && !focused.complete) {
                assert(++startup_filters<=2 && !radio_result.tx_maps);
                if(startup_filters==2) {
                    assert(scan.focus_retried && scans==1 && !scan.count && !scan.polls);
                    scans=0; /* Replay the filtered pass in the two-pass fixture. */
                }
            }
            assert(scan.passive==1 && n==36 && scans<1u+focus_case());
            if(personal.enabled && scans) {
                assert((empty_confirm || absent_confirm) && !rejoin.surveying && focused.complete &&
                       !focused.count && focused.bytes==12 && !radio_result.tx_maps);
                ++wildcards;
            }
            scans++;
            if(focus_case() && scans==1 && !(personal.enabled && rejoin.surveying)) {
                assert(v[0]==AIR_HOME_SSID_SIZE && !memcmp(v+1,AIR_HOME_SSID,AIR_HOME_SSID_SIZE));
                if(manual_case) {
                    uint8_t expected[32];
                    assert(wpa2_psk_pmk((const uint8_t *)"testpass",8,target_name(),target_size(),expected));
                    assert(!memcmp(expected,secret.pmk,32));
                    /* The recorded M3 is for the synthetic fixture key. On the
                     * first attempt let it reject the unrelated derived key. */
                    if(home.rejections || profile_case)memcpy(secret.pmk,hs_pmk,32);
                }
                for(unsigned i=4+v[0];i<36;i++)assert(!((uint8_t *)data)[i]);
            } else for(unsigned i=0;i<9;i++)assert(!v[i]);
            if(scans==2 && IS("rxscanfocusabort"))return -16;
            uint32_t *regs=(void *)(bars+(REG-RAM));
            if(IS("rxscanfilter"))regs[MAC_CTL]&=~BEACON_FILTER;
            if(wake_case())regs[MAC_CTL]=0xc4020403;
            if(IS("rxscanmac"))regs[MAC_CTL]=3|MAC_WAKE|(1u<<24);
            if(IS("rxscanswap")) {
                uint32_t *desc=(void *)(memory+(regs[0x228/4]-PA_BASE));
                unsigned tmp=desc[2];desc[2]=desc[6];desc[6]=tmp;
            }
            if(IS("rxscanmuteentry"))set_mute(regs,true);
            if(IS("rxscantx"))osl_writel(1,(void *)(bars+(REG-RAM)+0x204));
            return IS("rxscanbusy")?-16:0;
        }
        if(cmd==29) {
            assert(n==12 && (scans==1 || (focus_case() && scans==2)));
            v[2]=scan.polls==2?6:scan.polls==3?149:0;
            if(focus_case() && scan.polls==3)v[2]=161;
            if(IS("rxscanbadch") || IS("rxscanabort"))v[2]=44;
            if(IS("rxscanone") && v[2])v[2]=6;
            v[0]=v[2]?v[2]:(IS("rxscanaway") || IS("rxscanpartaway"))?149:radio_result.channel;
            if(IS("rxscanpartgap") && scan.polls==5)v[0]=v[2]=149;
            if(IS("rxscanmuteread"))osl_writel(3,(void *)(bars+(REG-RAM)+0x240));
            if(IS("rxscanread")) {
                uint32_t *regs=(void *)(bars+(REG-RAM));
                regs[MAC_CTL]^=MAC_WAKE;
            }
            if(IS("rxscanparttwice") && scan.polls==5) {
                unsigned event[]={2,26,8};
                wl_event(core,NULL,event);
            }
            if(scan.polls==4 && !IS("rxscannoevent")) {
                unsigned event[]={2,26,(partial_case() || (focus_case() && scans==1))?8:IS("rxscanerror")};
                wl_event(core,NULL,event);
                if(IS("rxscanpartfail")) {
                    event[2]=4;wl_event(core,NULL,event);
                    event[2]=0;wl_event(core,NULL,event);
                }
                if(IS("rxscanpartdone")) { event[2]=0;wl_event(core,NULL,event); }
            }
            return 0;
        }
        if(cmd==19 || cmd==21 || (cmd==262 && !strcmp(data,"cur_etheraddr"))) {
            assert(focus_case() && scans==(personal.enabled && !focused.complete?1u:2u) && scan.probes==3 && scan.phase==5 && scan.query);
            if(IS("rxscanfocusunsupported"))return -23;
            if(cmd==19) { *v=1;return 0; }
            if(cmd==21) { *v=IS("rxscanfocusauth");return 0; }
            if(IS("rxscanfocusecho"))return -23;
            uint8_t addr[]={2,0,0,0,0,8};
            if(proof_case())memcpy(addr,hs_spa,6);
            if(IS("rxscanfocusmac") && policy_writes)addr[5]++;
            if(IS("rxscanfocussame"))addr[5]=9;
            if(IS("rxscanfocuszero"))addr[0]=addr[5]=0;
            memcpy(data,addr,6);return 0;
        }
        if(cmd==23 || cmd==133 || cmd==134 || cmd==262 || cmd==263) {
            assert(scan.phase==5 && scan.query);
            if(cmd==23) {
                assert(n==6 && scan.probes==3 && idle_reads<2);
                if(link_case() && holding()) {
                    assert(link_result.assoc_reply);
                    memcpy(data,live_join.peer.aa,6);
                    if(IS("rxscanfocustxprobelinkread"))((uint8_t *)data)[2]^=1;
                    return 0;
                }
                idle_reads++;
                return IS("rxscanlinked") || (IS("rxscanrelink") && idle_reads==2)?0:-17;
            }
            if(cmd==133) {
                assert(n==4);
                *v=wsec_mask;
                return 0;
            }
            if(cmd==262) {
                assert(!strcmp(data,scan.probes==2?"sup_wpa":"wpa_auth") && n==(int)strlen(data)+1);
                if(IS("rxscanquerytx"))osl_writel(3,(void *)(bars+(REG-RAM)+0x240));
                if(IS("rxscannosupp") && scan.probes==2)return -23;
                if(IS("rxscannoauth") && scan.probes==1)return -23;
                unsigned val=IS("rxscanreadback") && policy_writes==2?0:auth_mask;
                memcpy(data,&val,4);
                return 0;
            }
            assert(idle_reads==1 && scan.probes==3 && policy_writes<4);
            policy_writes++;
            if(cmd==263) {
                assert(n==13 && !strcmp(data,"wpa_auth"));
                memcpy(&auth_mask,(uint8_t *)data+9,4);
                assert(auth_mask==(policy_writes==1?0x80:0x40));
                if(IS("rxscanpolicytx"))osl_writel(3,(void *)(bars+(REG-RAM)+0x240));
                if(IS("rxscanpolicydeny") && policy_writes==1)return -23;
            } else {
                assert(n==4 && (*v==4 || *v==2));
                if(IS("rxscanrestore") && policy_writes==3)return -1;
                wsec_mask=*v;
                if(IS("rxscancipherdeny") && policy_writes==2)return -23;
            }
            return 0;
        }
        assert(cmd==51 && *v==(unsigned)n && scan.phase==5 && scan.polls>=4 && scan.query);
        assert(!scan.delta && !scan.tx_paused && !scan.scan_channel && scan.hw_channel==radio_result.channel);
        assert(!scan_failed(&scan) && scan.home_reads>=(partial_case()?2u:1u));
        assert(!v[20]);
        v[20]=55;
        if(IS("rxscanpartgrow") && n<65536)return -14;
        if(IS("rxscanshort"))return -14;
        if(IS("rxscanpartretry") && scan.fetches<3)return scan.fetches==1?-16:-25;
        if(IS("rxscanneverready"))return -25;
        if(IS("rxscanpartlate")) {
            unsigned event[]={2,26,4};
            wl_event(core,NULL,event);
        }
        if(IS("rxscanfocusdirty"))((uint32_t *)tx_mem[3])[7]=1;
        if(retry_focus && rejoin.surveying && scans==1 && (startup_filters==1 || miss_twice)) {
            v[0]=12;v[1]=109;v[2]=0;
        } else if((empty_confirm || absent_confirm) && !rejoin.surveying && epoch==1 && !home.rejections) {
            if(scans==1 || absent_confirm) {
                v[0]=12;v[1]=109;v[2]=0;
            } else test_home_results(v);
        } else test_scan_results(v);
        if(IS("rxscanpartbad"))v[0]=n+1;
        return 0;
    }
    if(cmd==217) { *(unsigned *)data=IS("air71nochannels")?0:34;((unsigned *)data)[1]=161;return 0; }
    if(cmd==30) { assert(rx_mode && *(unsigned *)data==161);return 0; }
    if(cmd==29) { assert(rx_mode);*(unsigned *)data=(IS("rxscannohome") || IS("rxwrongchannel"))?0:parked_case()?1:scan_case()?6:161;return 0; }
    if(cmd==37) { *(unsigned *)data=(IS("blocked") || IS("air71blocked"))?1:0;return 0; }
    assert(cmd==98 && n==68);
    *(struct sta_revision *)data=(struct sta_revision){.vendor=0x14e4,.device=0x43a0,
        .chip=IS("wrong")?0x4331:0x4360,.bus=1,.core=42,.chiprev=3,.phy=11,.phyrev=1,
#ifdef TEST_PRO112_WIFI
        .radio=0x42069000,.board_vendor=0x106b,.board=IS("shadow")?0x112:0x134,.boardrev=0x2420};
#else
        .radio=0x42069000,.board=0x117,.boardrev=0x2205};
#endif
    return 0;
}
unsigned wlc_detach(void *core) {
    if(model_pub) {
        osl_mfree(core,model_pub,sizeof *model_pub);
        model_pub=NULL;
    }
    detaches++;return IS("pending");
}

static struct packet *receive, *extra[255];
static unsigned extra_pa[255], extra_count;
static unsigned rx_pa,ring_length,starts,stops;
static unsigned long ring_pa;
static uint32_t *descriptors;
int wlc_set(void *core,int cmd,int value) {
    assert(core==controller && focus_case() && cmd==20 && value==1 && !(cfg[1]&MASTER));
    assert(!model_pub);
    model_pub=osl_malloc(core,sizeof *model_pub);
    assert(model_pub);
    *model_pub=(struct sta_public_prefix){.wlc=core,.corerev=42,.address={2,0,0,0,0,8}};
    if(proof_case())memcpy(model_pub->address,hs_spa,6);
    if(IS("rxscanfocussame"))model_pub->address[5]=9;
    if(IS("rxscanfocuszero"))memset(model_pub->address,0,6);
    return 0;
}
void *wlc_pub(void *core) {
    assert(core==controller && model_pub && scan.query && servicing && firing);
    return model_pub;
}
int wlc_iovar_getint(void *core,const char *name,int *value) {
    assert(core==controller && scan.query && servicing && firing);
    if(!strcmp(name,"chanspec")) {
        assert(link_case() && holding() && watching);
        if(!link_result.stage) {
            assert(proposal.phase==1 && !proposal.maps && !outgoing);
            *value=IS("rxscanfocustxprobelinkvendorwideparkstart")?0x100b:0x1000+radio_result.channel;
            return IS("rxscanfocustxprobelinkvendorwideparkerror")?-23:0;
        }
        assert(wide_case() && link_result.kind!=0x40);
        spec_reads++;
        if(link_result.kind==0x84 && PROOF("pairbarchange"))
            ((uint8_t *)osl_pktdata(core,outgoing))[128+18]^=16;
        if(link_result.sending && link_result.kind==0x88 && ba_packet) {
            if(PROOF("pairrevise"))((uint8_t *)osl_pktdata(core,ba_packet))[128+26]++;
            if(PROOF("pairdescriptor"))((uint32_t *)tx_mem[3])[4*link_result.done[3]+2]++;
        }
        if(parked_case()) {
            *value=IS("rxscanfocustxprobelinkvendorwideparkother")?0x1006:0x1001;
            if(IS("rxscanfocustxprobelinkvendorwideparkchange"))((uint8_t *)osl_pktdata(core,outgoing))[11]^=1;
            if(IS("rxscanfocustxprobelinkvendorwideparkswitch") && spec_reads>1)*value=0xe39b;
            return 0;
        }
        if(IS("rxscanfocustxprobelinkvendorwideunsupported"))return -23;
        *value=IS("rxscanfocustxprobelinkvendorwideforty")?0xd99f:0xe39b;
        if(IS("rxscanfocustxprobelinkvendorwidelow"))*value=0xe09b;
        if(IS("rxscanfocustxprobelinkvendorwidemid"))*value=0xe19b;
        if(IS("rxscanfocustxprobelinkvendorwidehigh"))*value=0xe29b;
        if(IS("rxscanfocustxprobelinkvendorwideband"))*value=0x239b;
        if(IS("rxscanfocustxprobelinkvendorwidecenter"))*value=0xd99f;
        return 0;
    }
    assert(!strcmp(name,"auth"));
    *value=0;
    return 0;
}
int wlc_iovar_setint(void *core,const char *name,int value) {
    if(!strcmp(name,"auth")) {
        assert(core==controller && model_pub && !value && !(cfg[1]&MASTER));
        return 0;
    }
    assert(!strcmp(name,"mpc") && !value);return 0;
}
bool wlc_isr(void *core,bool *deferred) {
    assert(core==controller && (cfg[1]&MASTER) && !radio_result.stopped &&
           !radio_result.filter_restored && !radio_result.fenced && servicing && !*deferred);
    *deferred=!IS("rxunclaimed");
    return *deferred;
}
bool wlc_intrsupd(void *core) { assert(servicing && core==controller);return true; }
bool wlc_dpc(void *core,bool bounded,struct sta_dpc_info *info) {
    uint32_t *regs=(void *)(bars+(REG-RAM));
    assert(servicing && bounded && core==controller && !info->processed && (cfg[1]&MASTER));
    if(IS("rxlivetimeout"))osl_delay(3000001);
    if(IS("rxlivemore") && radio_result.dpc_calls==1)return true;
    if(IS("rxliveendless"))return true;
    if(IS("rxliveforeign")) { osl_dma_unmap(core,extra_pa[8],2048,2);return false; }
    if(IS("rxlivetx")) { osl_writel(1,regs+0x204/4);assert(!regs[0x204/4]);return false; }
    if(IS("rxlivecfg")) { osl_pci_write_config(core,WINDOW,4,COMMON);return false; }
    if(IS("rxlivectl")) { osl_writel(0,regs+0x220/4);assert(regs[0x220/4]);return false; }
    unsigned old=regs[0x224/4];
    bool linking=link_case() && link_result.stage;
    if(linking && ba_packet && !PROOF("pairreverse") && !PROOF("pairlate"))release_addba(core);
    if(linking && outgoing) {
        struct packet *done=outgoing;
        osl_dma_unmap(core,tx_mapping,done->length,1);
        osl_pktfree(core,done,true);
        if(outgoing==done)outgoing=NULL;
    }
    if(linking && ba_packet && (!PROOF("pairlate") || link_result.m2_polls==2))release_addba(core);
    unsigned received=linking?radio_result.completed-radio_result.consumed:burst_size();
    for(unsigned i=0;i<received;i++) {
        unsigned slot=radio_result.consumed,owner_index=slot%256;
        struct packet **pkt=owner_index?&extra[owner_index-1]:&receive;
        unsigned *pa=owner_index?&extra_pa[owner_index-1]:&rx_pa;
        osl_dma_unmap(core,*pa,2048,2);
        assert(radio_result.consumed==slot+1);
        memset(osl_pktdata(core,*pkt),0xa5,2048);
        osl_pktfree(core,*pkt,false);
        *pkt=osl_pktget(core,2048);
        assert(*pkt && !osl_pktdata(core,*pkt)[0] && !osl_pktdata(core,*pkt)[2047]);
        *pa=osl_dma_map(core,osl_pktdata(core,*pkt),2048,2,*pkt,NULL);
        assert(*pa);
        unsigned pos=(256+slot)%model_slots();
        uint32_t *next=descriptors+pos*4;
        next[0]=pos+1==model_slots() && !IS("rxwrapnoend")?1u<<28:0;
        if(IS("rxwrapearly") && pos==431)next[0]=1u<<28;
        next[1]=2048;next[2]=*pa;next[3]=0x80000000;
        if(IS("rxlivealias") && slot==1)next[2]=rx_pa;
        if(IS("rxwrapalias") && slot==256)next[2]=extra_pa[0];
        info->processed++;
    }
    if(linking) {
        regs[MAC_IRQ]=regs[RX_IRQ]=0;
        if(proposal.phase==3) {
            assert(link_result.leave && link_result.finished==link_result.freed && !outgoing);
        } else if(vendor_case() && link_result.probes==1)propose_link(core,0x40);
        else if(!link_result.auth && !vendor_case())propose_link(core,0xb0);
        else if(link_result.auth_reply && !link_result.assoc)propose_link(core,0);
        else if(link_result.data_mode) {
            if(bad_sync() && link_result.data_tx==4 && !link_result.sync_mapped)
                propose_bar(core);
            if(long_client() && epoch==1 &&
               link_result.data_tx==402 && !outgoing &&
               (!link_result.sync_sent || link_result.sync_sent==2))propose_bar(core);
            if(rxba_case() && link_result.data_tx==(peer_early()?1u:3u) && !link_result.rxba_sent)propose_rxba(core);
            assert(link_result.active && link_result.m4_released);
        }
        else if(link_result.m4 && !PROOF("pairbarfourrepeat")) {
            assert(!link_result.active && !link_result.m4_released);
        }
        else if(bar_case() && link_result.m2 && !link_result.bar_sent && !PROOF("pairbarsame"))propose_bar(core);
        else if(PROOF("pairbarsame") && link_result.bar_sent && !received)assert(secret.wire.size && !outgoing);
        else if(PROOF("pairlate") && link_result.m2 && !received)assert(!ba_packet);
        else if(wire_case() && link_result.bar_sent && !PROOF("pairbarwireboth") && !PROOF("pairbarwireconflict")) {
            /* No Ethernet callback from STA for these RX frames. */
        }
        else if(link_result.assoc_reply && (link_result.associated || !IS("rxscanfocustxprobelinkleavelate"))) {
            bool third=proof_case() && link_result.m2;
            struct packet *pkt=osl_pktget(core,14+(third?sizeof hs_m3:99));
            uint8_t *f=osl_pktdata(core,pkt);
            memcpy(f,scan.station,6);memcpy(f+6,live_join.peer.aa,6);f[12]=0x88;f[13]=0x8e;
            uint8_t *key=f+14;
            key[0]=2;key[1]=3;key[3]=95;key[4]=2;key[6]=0x8a;key[8]=16;key[17]=1;
            if(IS("rxscanfocustxprobelinkleavemalformed"))key[3]--;
            if(proof_case()) {
                if(third) {
                    memcpy(key,client_mode && epoch==2?lease_idle_m3:
                        epoch>1 && !PROOF("pairbarleaserejoinmic")?lease_again_m3:hs_m3,sizeof hs_m3);
                    if(PROOF("mic"))key[81]^=1;
                    if(PROOF("wrongpeer"))f[6]^=1;
                    if(PROOF("replay"))key[16]=7;
                } else memcpy(key,hs_m1,sizeof hs_m1);
            }
            wl_sendup(NULL,NULL,pkt,1);
            if(third && PROOF("pairbarsame"))propose_bar(core);
            if(third && PROOF("pairbarrepeat")) {
                struct packet *extra_bar=osl_pktget(core,148);
                assert(link_result.bar_sent && !osl_dma_map(core,osl_pktdata(core,extra_bar),148,1,extra_bar,NULL));
                osl_pktfree(core,extra_bar,false);
            }
        }
    }
    if(linking && (waiting_dns || (PROOF("pairbarleaserefillworker") && lease.worker &&
                                  lease.acks==1 && !lease.get && !received))) {
        assert(!received && !outgoing && radio_result.live_tail==old);
        if(lease.worker)assert(radio_result.idle_suppressed==series.completed);
        repeated_tail=old;
        repeated_at=radio_result.refilled;
        unsigned value=radio_result.refill_target;
        if(PROOF("pairbarleaserefilladvance"))value+=16;
        if(PROOF("pairbarleaserefillstale"))value-=16;
        if(PROOF("pairbarleaserefillhigh"))value^=0x10000;
        if(PROOF("pairbarleaserefillmixed"))osl_writel(old+16,regs+0x224/4);
        osl_writel(value,regs+0x224/4);
        if(PROOF("pairbarleaserefilldesc"))descriptors[4*(repeated_at%model_slots())+2]^=16;
        if(PROOF("pairbarleaserefillreader"))regs[0x230/4]-=16;
    }
    if(received && !IS("rxlivemissing"))
        osl_writel(ring_pa+16*((256+radio_result.consumed)%model_slots())+
            IS("rxlivewrong")+(IS("rxwrapwrong") && radio_result.consumed==256?16:0),regs+0x224/4);
    if(IS("rxscanfilter"))regs[MAC_CTL]&=~BEACON_FILTER;
    if(IS("rxscanmutedpc") && radio_result.polls==321)set_mute(regs,true);
    if((IS("rxscanmutedpc") || IS("rxscanmuteentry")) && radio_result.polls==721)set_mute(regs,false);
    if(IS("rxscanband") && radio_result.polls==321)regs[MAC_CTL]=0x44020403;
    if(IS("rxscanband") && radio_result.polls==721)regs[MAC_CTL]=0xc0020403;
    assert(regs[0x224/4]==old);
    return false;
}
unsigned wlc_intrsoff(void *core) { return 0; }
void wlc_intrson(void *core) {}
void wlc_intrsrestore(void *core,unsigned mask) { assert(!mask); }
void wlc_reset(void *core) {}
bool bcm4360_watch_test(void) { return !IS("noirq"); }
void bcm4360_watch_stop(void) { watching=false; }
bool bcm4360_watch_run(int (*fn)(void *),void *ctx,int *rc,struct sta_result *r) {
    assert(!watching && (fn==bcm4360_scan_service || fn==bcm4360_timer_service || ctx==controller));
    if(fn==bcm4360_scan_service && starting) {
        assert(!servicing && !(cfg[1]&MASTER) && ((struct scan_call *)ctx)->command==STA_CONFIGURE);
    } else if(fn==bcm4360_scan_service) {
        assert(servicing && firing && (cfg[1]&MASTER));
        if(IS("rxscanwatch"))return false;
    } else if(fn==bcm4360_timer_service) {
        assert(servicing && firing && (cfg[1]&MASTER));
        if(IS("rxwrapstall"))return false;
    } else if(fn==bcm4360_rx_service) {
        assert(servicing && (cfg[1]&MASTER));
        if(IS("rxlivewatch"))return false;
    } else assert(fn==wlc_up && !(cfg[1]&MASTER));
    watching=true;
    *rc=fn(ctx);
    watching=false;
    if(IS("rxscanfocustxwatch") && proposal.held)return false;
    if(IS("spin")) {
        r->irq_ticks=300;
        return false;
    }
    return true;
}
static unsigned periodic_calls,one_shots;
static struct sta_timer *once;
static void periodic_timer(void *ctx) {
    assert(controller==ctx && firing && servicing && watching);
    periodic_calls++;
    if(holding() && IS("rxscanfocustxlate") && !outgoing)propose_tx(ctx);
    if(holding() && vendor_case() && link_result.tx_only && !link_result.auth && !outgoing)
        propose_link(ctx,0xb0);
    uint32_t *regs=(void *)(bars+(REG-RAM));
    unsigned tail=ring_pa+16*((256+radio_result.refilled)%model_slots());
    unsigned readback=regs[0x224/4],requests=radio_result.refill_requests,writes=radio_result.writes;
    if(IS("rxwrapqueue"))tail=1;
    if(IS("rxwrapadvance"))tail+=16;
    if(IS("rxwrapstale"))tail-=16;
    if(IS("rxwraphigh"))tail^=0x10000;
    if(IS("rxwraplow") && !(periodic_calls&1))tail=readback;
    if(IS("rxwraphalf"))osl_writew(tail,(void *)(regs+0x224/4));
    else osl_writel(tail,regs+0x224/4);
    if(IS("rxwrapsecond"))osl_writel(tail+16,regs+0x224/4);
    assert(regs[0x224/4]==readback && radio_result.refill_requests==requests && radio_result.writes==writes);
    if(periodic_calls==2) {
        uint32_t *q=regs+0x240/4;
        if(IS("rxscanwake") || IS("rxscanmuteheld")) {
            set_mute(regs,true);
            osl_writel(q[0],q);
        }
        if(IS("rxscanmutebusy"))q[4]=0x10000000|q[1];
        if(IS("rxscanmutealias"))q[2]+=65536;
        if(IS("rxscanmuteptr"))q[1]+=16;
        if(IS("rxscanmuteerror"))q[5]=1u<<28;
        if(IS("rxscanmutebusy") || IS("rxscanmutealias") || IS("rxscanmuteptr") ||
           IS("rxscanmuteerror") || IS("rxwrapmute"))osl_writel(3,q);
        if(IS("rxscanmutewidth"))osl_writew(3,(void *)q);
        if(IS("rxscanmuteflush"))osl_writel(q[0]|0x12,q);
        if(IS("rxscanmutedisable"))osl_writel(2,q);
        if(IS("rxscanmuteforeign"))osl_writel(3,regs+0x300/4);
        if(IS("rxscanmutepublish"))osl_writel(q[1]+16,q+1);
        if(radio_result.refused)assert(q[0]==1 && !regs[0x300/4]);
    }
    if(IS("rxscanwake") && radio_result.polls==768)set_mute(regs,false);
    if(IS("rxwrapdrift"))regs[0x224/4]+=16;
    if(IS("rxwrapdesc"))descriptors[4*(radio_result.consumed%model_slots())+2]^=16;
    if(IS("rxwrapfilter") || IS("rxwrapdesc") || IS("rxwrapadvance") ||
       (IS("rxwrapmixed") && (periodic_calls&1)))regs[MAC_CTL]&=~BEACON_FILTER;
    if(IS("rxwrapmac"))regs[MAC_CTL]=radio_result.mac_before^0x100;
    if(IS("rxscanwake") && radio_result.polls==384)regs[MAC_CTL]=0x44020403;
    if(IS("rxscanwake") && radio_result.polls==768)regs[MAC_CTL]=0xc0020403;
    if(IS("rxwrapwake"))regs[MAC_CTL]|=MAC_WAKE;
    if(IS("rxwrapinherited"))regs[MAC_CTL]&=~BEACON_FILTER;
}
static void self_free_timer(void *ctx) {
    assert(controller==ctx && firing && servicing && watching);
    one_shots++;
    wl_free_timer(ctx,once);
}
void wlc_init(void *core) {
    assert(!(cfg[1]&MASTER));
    assert(watching);
    if(pro_home()) {
        unsigned mask=osl_pci_read_config(core,0x94,4);
        assert(!(mask&0x200));
        osl_pci_write_config(core,0x94,4,mask|0x200);
        assert(!rejected && cfg[0x94/4]==mask);
    }
    osl_pci_write_config(core,WINDOW,4,0x18001000);
    uint32_t *base=(void *)(bars+(REG-RAM));
    osl_writel(0,base+0x164/4);
    osl_writel(0,base+0x200/4);
    osl_writew(0,(void *)(base+0x3fc/4));
    if(rx_mode || IS("airbase"))used=0x7000;
    descriptors=osl_dma_alloc_consistent(core,model_slots()*16,13,&ring_length,&ring_pa);
    assert(descriptors && !(ring_pa&8191));
    receive=osl_pktget(core,2048);
    assert(receive);
    rx_pa=osl_dma_map(core,osl_pktdata(core,receive),2048,2,receive,NULL);
    assert(rx_pa);
    if(IS("delay"))osl_delay(3000001);
    if(IS("deadline") || IS("poll"))
        while(true)(void)osl_readl((void *)(bars+(REG-RAM)+0x220));
    if(IS("duplicate"))assert(!osl_dma_map(core,osl_pktdata(core,receive),2048,2,receive,NULL));
    descriptors[1]=IS("length")?2049:2048;
    descriptors[2]=IS("address")?rx_pa+1:rx_pa;
    descriptors[3]=0x80000000;
    if(IS("eot"))descriptors[0]=1u<<28;
    if(IS("extension"))descriptors[1]|=1u<<16;
    if(rx_mode || IS("airbase") || IS("batch") || IS("repeat") || IS("split")) {
        extra_count=IS("repeat")?1:IS("batch") || IS("split")?63:255;
        for(unsigned i=0;i<extra_count;i++) {
            struct packet *pkt=extra[i]=osl_pktget(core,2048);
            assert(pkt);
            extra_pa[i]=osl_dma_map(core,osl_pktdata(core,pkt),2048,2,pkt,NULL);
            assert(extra_pa[i]);
            uint32_t *entry=descriptors+4*(i+1);
            memcpy(entry,descriptors,16);
            if(!IS("repeat"))entry[2]=extra_pa[i];
        }
    }
    uint32_t *regs=(void *)(bars+(REG-RAM));
    regs[0x220/4]=1;
    unsigned initial=IS("stalequeue")?16:0;
    if(rx_mode || IS("airbase")) {
        assert((ring_pa&0xffff)==0x8000);
        initial=0x8000;
        regs[0x220/4]=0x036c0851;
        regs[MAC_CTL]=IS("rxmacoff")?2:3;
        if(wake_case())regs[MAC_CTL]=0xc0020403;
        if(IS("rxpromisc"))regs[MAC_CTL]|=1u<<24;
        if(IS("rxpad") || IS("rxwrapinherited"))regs[MAC_CTL]|=BEACON_FILTER;
        if(IS("rxstale"))*(uint16_t *)(memory+(extra_pa[5]-PA_BASE))=1;
        regs[0x230/4]=IS("rxreader")?0x20008010:0x20008000;
        unsigned allocations=IS("rxscanfocustxprobelinkvendorwidesix")?4:5;
        for(unsigned i=0;i<allocations;i++) {
            tx_mem[i]=osl_dma_alloc_consistent(core,16*model_tx_slots(),12,tx_len+i,tx_pa+i);
            assert(tx_mem[i]);
            if(i>=4)continue;
            uint32_t *tx=regs+0x200/4+16*i;
            tx[0]=IS("rxscanwake")?0x036c0841:1;tx[1]=tx_pa[i]&0xffff;tx[2]=tx_pa[i];tx[3]=0x80000000;
            tx[4]=0x20000000|tx[1];tx[5]=0;
        }
        if(IS("rxbusy"))regs[0x210/4]=0x10000000;
        if(IS("rxforeign"))regs[0x208/4]+=65536;
        if(IS("rxother"))regs[0x260/4]=1;
        if(IS("rxactive"))regs[0x330/4]=0x10000000;
        if(IS("rxpartial"))regs[0x2e8/4]=UINT32_MAX;
        if(!strncmp(scenario,"rxhole",6)) {
            for(unsigned i=2;i<6;i++)memset(regs+0x220/4+16*i,255,24);
            if(IS("rxholewrite"))osl_writeb(255,(uint8_t *)regs+0x36b);
            if(IS("rxholeshort"))regs[0x374/4]=0;
            if(IS("rxholeextra"))regs[0x260/4]=1;
            if(IS("rxholepci"))cfg[0xb4/4]=8<<16;
        }
    }
    regs[0x224/4]=initial;
    regs[0x228/4]=IS("outside")?ring_pa-8192:ring_pa;
    regs[0x22c/4]=IS("high")?0:0x80000000;
    unsigned ptr=16*(1+extra_count);
    if(IS("batch") || rx_mode || IS("airbase"))ptr+=ring_pa;
    if(IS("forged"))ptr+=0x4000;
    if(IS("split"))ptr=32;
    if(IS("partialptr"))osl_writew(ptr,(void *)(regs+0x224/4));
    else if(IS("otherqueue"))osl_writel(ptr,regs+0x264/4);
    else if(IS("txqueue"))osl_writel(ptr,regs+0x204/4);
    else if(!IS("missing"))osl_writel(ptr,regs+0x224/4);
    /* A hardware-visible update before BME is the failure being modeled. */
    assert(osl_readl(regs+0x224/4)==initial && !regs[0x264/4] && regs[0x204/4]==(tx_pa[0]&0xffff));
    if(!strncmp(scenario,"rxring",6)) {
        uint32_t *head=regs+0x200/4;
        if(IS("rxringalias"))head[2]=tx_pa[1]+32;
        if(IS("rxringreceive"))head[2]=ring_pa+4096;
        if(IS("rxringshort"))head[2]=tx_pa[0]+tx_len[0]-16;
        if(IS("rxringdirty"))((uint32_t *)tx_mem[0])[7]=1;
        if(IS("rxringfreed")) {
            osl_dma_free_consistent(core,tx_mem[0],tx_len[0],tx_pa[0]);
            tx_mem[0]=NULL;
        }
        head[1]=head[2]&0xffff;
        head[4]=0x20000000|head[1];
    }
    if(startup_status)cfg[0xb4/4]=0x13u<<16;
    if(IS("rxholedrift"))regs[0x2e8/4]=0;
    if(IS("drift"))regs[0x224/4]=ptr;
    if(IS("corrupt") || IS("rxcorrupt"))descriptors[2]++;
    if(IS("moved"))regs[0x228/4]+=16;
}
int wlc_up(void *core) {
    assert(detaches==epoch+rejoin.surveyed+rejoin.retries && calls==detaches+1 && controller==core);
    starts++;
    if(epoch>1 || rejoin.surveyed) {
        assert(!servicing && (!eligible || !eligible(NULL)) && !link_result.active && !lease_current(&secret.wire.data,1));
        scans=policy_writes=idle_reads=spec_reads=retunes=periodic_calls=one_shots=0;
        if(PROOF("pairbarleaserejoinup"))return -5;
    }
    if(IS("upfail"))return -5;
    wl_init(core);
    if(wrap_case() || scan_case()) {
        once=wl_init_timer(core,self_free_timer,core,"oneshot");
        wl_add_timer(core,once,1,0);
        wl_add_timer(core,wl_init_timer(core,periodic_timer,core,"periodic"),1,1);
    }
    return 0;
}
unsigned wlc_down(void *core) {
    assert(!(cfg[1]&MASTER));
    stops++;
    if(ba_packet) {
        assert(radio_result.fenced);
        release_addba(core);
    }
    if(outgoing) {
        assert(radio_result.fenced && tx_case());
        osl_dma_unmap(core,tx_mapping,outgoing->length,1);
        osl_pktfree(core,outgoing,true);
        outgoing=NULL;
    }
    for(unsigned i=0;i<5;i++)if(tx_mem[i])osl_dma_free_consistent(core,tx_mem[i],tx_len[i],tx_pa[i]);
    if(receive) {
        for(unsigned i=0;i<extra_count;i++) {
            osl_dma_unmap(core,extra_pa[i],2048,2);
            osl_pktfree(core,extra[i],false);
        }
        if(IS("mismatch"))osl_dma_unmap(core,rx_pa,2048,1);
        osl_dma_unmap(core,rx_pa,2048,2);
        osl_pktfree(core,receive,false);
        osl_dma_free_consistent(core,descriptors,ring_length,ring_pa);
    }
    return IS("downpending");
}

static void test_rank(void) {
    uint32_t input[4096]={0};
    test_scan_results(input);
    uint8_t *first=(uint8_t *)input+12;
    for(unsigned i=0;i<6;i++) {
        uint8_t *p=first+155*i;
        p[78]=(uint8_t)(-70+(int)i);p[79]=255;
        if(i==1)p[21]=p[132]=first[21]; /* Same SSID, stronger AP. */
        if(i==3)p[79]=0; /* Invalid positive RSSI. */
        if(i==4)p[16]=1; /* No privacy. */
        if(i==5)p[13]=3; /* Conflicting SSID for AP 3. */
        assert(scan_row(p,155,6));
    }
    rank_catalog();
    assert(networks.count==5 && networks.decoded==6);
    unsigned order[]={2,4,5,1,3};
    for(unsigned i=0;i<5;i++)assert(discovery.ap[i].bssid[5]==order[i]);
    assert(discovery.rows[4].conflict && discovery.rows[4].observations==2);
    assert(discovery.ap[0].rssi==-69 && discovery.ap[1].rssi==-128);
    assert(candidate(0) && !candidate(2) && !candidate(4));
}
static void test_station_samples(void) {
    struct sta_public_prefix prefix={.wlc=&scan,.corerev=42,.address={2,1,2,3,4,5}};
    struct sta_bus ops={.pool=(uint8_t *)&prefix};
    struct sta_result r={.rev.core=42};
    bus=&ops;controller=&scan;result=&r;used=sizeof prefix;
    uint8_t out[6]={0};
    assert(!public_address(&prefix,out) && !memcmp(out,prefix.address,6));
    assert(public_address(NULL,out) && public_address((uint8_t *)&prefix+1,out));
    prefix.unit=1;assert(public_address(&prefix,out));
    prefix.unit=0;prefix.corerev=43;assert(public_address(&prefix,out));
    prefix.corerev=42;prefix.wlc=NULL;assert(public_address(&prefix,out));
    bus=NULL;controller=NULL;result=NULL;used=0;
    /* All getter combinations. The two auth paths cannot both be missing. */
    for(unsigned mask=0;mask<16;mask++) {
        static struct sta_scan sample;
        memset(&sample,0,sizeof sample);
        sample.read_infra=mask&1?0:SCAN_UNSUPPORTED;
        sample.read_auth=mask&2?0:SCAN_UNSUPPORTED;
        sample.named_auth=mask&4?0:SCAN_UNSUPPORTED;
        sample.read_addr=mask&8?0:SCAN_UNSUPPORTED;
        check_station_sample(&sample,1,1,0,0,out,out);
        assert(!!sample.station_ready==!!(mask&6));
        if(!(mask&6))continue;
        assert(sample.station_sources==mask);
        check_station_sample(&sample,2,1,0,0,out,out);
        assert(sample.station_ready==3);
        sample.read_addr=sample.read_addr?0:SCAN_UNSUPPORTED;
        check_station_sample(&sample,4,1,0,0,out,out);
        assert(sample.station_error && sample.station_ready==3);
    }
    scan.read_infra=(unsigned)-1;
    check_station_sample(&scan,1,1,0,0,out,out);
    assert(scan.station_error==(unsigned)-1 && !scan.station_ready);
    memset(&scan,0,sizeof scan);
    scan.set_auth=(unsigned)-23;
    check_station_sample(&scan,1,1,0,0,out,out);
    assert(scan.station_error==(unsigned)-23 && !scan.station_ready);
    memset(&scan,0,sizeof scan);
}

static void test_join_wire(void) {
    test_station_samples();
    uint32_t data[128]={0};
    test_home_results(data);
    assert(scan_row((uint8_t *)data+12,data[0]-12,161));
    scan.allowed[161]=true;scan.policy_verified=true;scan.policy_restored=true;
    scan.tx_empty_before=scan.tx_empty_after=15;
    scan.station_ready=7;scan.station[0]=2;scan.station[5]=8;
    struct air_join join;
    assert(build_join(0,&join,false) && wpa2_hs_peer_valid(&join.peer));
    assert(scan32(join.request)==AIR_HOME_SSID_SIZE && !memcmp(join.request+4,AIR_HOME_SSID,AIR_HOME_SSID_SIZE));
    assert(!memcmp(join.request+36,join.peer.aa,6) && join.peer.aa[5]==9 && join.peer.spa[5]==8);
    assert(scan32(join.request+44)==1 && scan16(join.request+48)==0xd0a1 && sizeof join.request==50);
    for(unsigned i=4+AIR_HOME_SSID_SIZE;i<36;i++)assert(!join.request[i]);
    assert(!join.request[42] && !join.request[43]);
    scan.policy_restored=false;assert(!build_join(0,&join,false));
    scan.policy_restored=true;scan.allowed[161]=false;assert(!build_join(0,&join,false));
    assert(!wpa2_hs_peer_valid(NULL));
}
static void sync_boundaries(void) {
    struct sta_scan s={0};
    struct sta_hold h={.phase=2};
    struct sta_link l={.data_mode=true,.stage=8,.proof_step=11,.associated=true,.active=true,
        .m4_released=true,.m4_kind=0x88,.ba_sent=1,.ba_tid=7,.m2_tid=7,.ba_reply=5,
        .ba_accepted=32,.ba_window=64,.bar_sent=1,.bar_released=true,.data_tx=400,
        .queue=3,.sync_fifo=3,.sync_seq=411,.sync_mapped=1,.sync_kind=0x84,
        .published=410,.finished=410,.data_sequence=4095};
    uint8_t peer[42]={0},f[20]={[0]=0x84,[16]=4,[17]=0x70};
    struct sta_bus ops={.scan=&s,.hold=&h,.join=peer,.proof=&secret.wire,.link=&l};
    bus=&ops;servicing=true;
    assert(data_bar(f,411) && !l.sync_lag);
    servicing=false;
    assert(data_bar(f,411));
    f[18]=0xf0;f[19]=255;
    assert(!data_bar(f,411)); /* changed after callback */
    servicing=true;
    for(unsigned lag=0;lag<4096;lag++) {
        unsigned seq=(4096-lag)&4095;
        f[18]=seq<<4;f[19]=seq>>4;l.sync_check=0;
        assert(data_bar(f,411)==(lag<=32));
    }
    f[18]=f[19]=0;
    unsigned offsets[]={0,1,4,10,16,17,18};
    for(unsigned i=0;i<sizeof offsets/sizeof offsets[0];i++) {
        f[offsets[i]]^=1;l.sync_check=0;
        assert(!data_bar(f,411));f[offsets[i]]^=1;
    }
    l.sync_check=0;l.queue=1;assert(!link_tx_queue(&l,411));
    l.queue=3;l.ba_reply=4;assert(!data_bar_window(&l));
    l.ba_reply=5;l.sync_sent=1;assert(!data_bar_window(&l));
    l.sync_seq=410;assert(data_bar_window(&l));
    firing=true;assert(!data_bar_window(&l));firing=false;
    l.sync_mapped=2;l.sync_seq=l.queued=411;assert(data_bar_window(&l));
    l.sync_parked=true;l.sync_tail=32;
    servicing=false;
    assert(!data_bar_window(&l) && !link_publish(NULL,NULL));
    h.maps=411;h.unmaps=409;l.freed=410;
    assert(!retire_data_prefix(&l) && !resume_bar(&l));
    h.unmaps=410;l.freed=409;
    assert(!retire_data_prefix(&l) && !resume_bar(&l));
    l.freed=410;
    assert(retire_data_prefix(&l) && l.sync_released==1);
    assert(!resume_bar(&l) && l.sync_parked); /* changed producer */
    l.sync_tail=16;
    assert(resume_bar(&l) && !l.sync_parked && !resume_bar(&l));
    l.sync_sent=l.sync_released=STA_DATA_BAR_MAX;assert(!data_bar_window(&l));
    servicing=false;bus=NULL;
}
static void tx_boundaries(void) {
    struct sta_scan s={.tx_base={PA_BASE},.tx_min_bytes=4096};
    struct sta_hold h={.maps=256,.unmaps=255};
    struct sta_bus ops={.pool=memory,.physical=PA_BASE,.capacity=sizeof memory,.scan=&s,.hold=&h};
    struct sta_link l={.data_mode=true,.done={255},.finished=255,.freed=255,.published=255};
    bus=&ops;
    uint32_t *ring=(void *)memory;
    ring[0]=123;
    assert(!tx_producer(&l,PA_BASE,false));
    ring[4*255]=0xf0000000;
    assert(!tx_producer(&l,PA_BASE+16,false));
    assert(!tx_producer(&l,PA_BASE,true));
    s.tx_min_bytes=4080;
    assert(!tx_producer(&l,PA_BASE,false));
    s.tx_min_bytes=4096;
    h.unmaps--;
    assert(!tx_producer(&l,PA_BASE,false));
    h.unmaps++;
    l.freed--;
    assert(!tx_producer(&l,PA_BASE,false));
    l.freed++;
    assert(!l.tx_slots[0] && ring[0]==123);
    assert(tx_producer(&l,PA_BASE,false) && l.tx_slots[0]==256 && !ring[0]);
    l.done[0]++;
    assert(!tx_producer(&l,PA_BASE,false));
    assert(!tx_producer(&l,PA_BASE+257*16,false));
    bus=NULL;
    uint8_t pn[]={0,1,0,0x20,0,0,0,0};
    assert(data_packet_number(pn,256) && !data_packet_number(pn,255));
    pn[7]=1;
    assert(!data_packet_number(pn,256) && data_packet_number(pn,(1ull<<40)+256));
    pn[3]=0;
    assert(!data_packet_number(pn,(1ull<<40)+256));
}

static unsigned turn_command,turn_count;
static unsigned turn_read(unsigned offset) {
    assert(offset==4);
    return turn_command;
}
static bool turn_change_owner(void) {
    ++turn_count;
    turn_command|=MASTER;
    return true;
}
static void connect_boundaries(void) {
    struct sta_result r={0};
    struct sta_hold h={0};
    struct sta_link l={0};
    const struct sta_bus ops={.read=turn_read,.connect_turn=turn_change_owner,.hold=&h,.link=&l};
    bus=&ops;result=&r;turn_command=MEM|INTX_OFF;
    assert(connect_ready(NULL));
    starting=true;assert(!connect_ready(NULL));starting=false;
    servicing=true;assert(!connect_ready(NULL));servicing=false;
    assert(!connect_turn(NULL) && turn_count==1 && r.refused==BAD_QUEUE && r.detail==0x511);
    r=(struct sta_result){.mastered=true,.published=true};
    unsigned unused=0;
    l.queued=1;
    assert(!connect_turn(&unused) && turn_count==1 && r.refused==BAD_QUEUE);
    r.refused=0;
    h.maps=l.published=l.finished=l.freed=1;
    assert(!connect_turn(&unused) && turn_count==1 && r.refused==BAD_QUEUE);
    bus=NULL;result=NULL;
}

static void desktop_boundaries(void) {
    connect_boundaries();
    tx_boundaries();
    uint8_t frame[NET_DEVICE_FRAME_MAX]={0};
    frame[12]=8;frame[14]=0x45;frame[16]=5;frame[17]=220;
    assert(lease_ethernet(frame,sizeof frame,true) && !lease_ethernet(frame,sizeof frame-1,true));
    assert(!lease_ethernet(frame,sizeof frame+1,true));
    frame[16]=0;frame[17]=20;
    assert(lease_ethernet(frame,34,true) && !lease_ethernet(frame,33,true));
    frame[14]=0x46;
    assert(!lease_ethernet(frame,38,true));
    frame[14]=0x45;frame[0]=2;
    assert(!lease_ethernet(frame,34,false));
    frame[0]=1;
    assert(!lease_ethernet(frame,34,true));
    memset(frame,255,6);
    assert(lease_ethernet(frame,34,false));
    frame[6]=1;
    assert(!lease_ethernet(frame,34,false));
    frame[6]=0;frame[13]=1;
    assert(!lease_ethernet(frame,34,true));
    frame[13]=6;
    assert(!lease_ethernet(frame,34,true) && !lease_ethernet(frame,42,true));
    assert(!sta_data_body(43) && sta_data_body(44) && sta_data_body(1524) && !sta_data_body(1525));
    struct sta_result r={.initial_index=0x8000,.ring_slots=1024,.staged=POSTED};
    result=&r;
    assert(sta_lifetime_limit(false,MAX_CONSUMED)==MAX_CONSUMED);
    assert(sta_lifetime_limit(true,MAX_CONSUMED)>2*MAX_CONSUMED);
    for(unsigned i=0;i<2*MAX_CONSUMED;i++) {
        unsigned done;
        r.consumed=r.completed=r.refilled=i;
        assert(reader_count(0x20008000+16*((i+1)%1024),&done) && done==i+1);
        assert(!reader_count(0x20008000+16*((i+1023)%1024),&done));
        assert(!reader_count(0x20008000+16*((i+POSTED+1)%1024),&done));
    }
    result=NULL;
}

static bool proof_success(void) {
    return PROOF("pairbarleaserefill") || PROOF("pairbarleaserefilllow") ||
                PROOF("pairbarleaserefillworker") || peer_early() || (rxba_case() && peer_tid()) || PROOF("pairbarleaserxba") || PROOF("pairbarleasemax") || PROOF("pairbarleasegateway") || PROOF("pairbarleasednsretry") || PROOF("pairbarlease") || PROOF("pairbarleasegroup") || PROOF("") || PROOF("plain") || PROOF("shared") ||
                PROOF("pair") || PROOF("pairshared") || PROOF("pairreverse") || PROOF("pairlate") ||
                PROOF("pairbar") || PROOF("pairbarsame") || PROOF("pairbarwrap") ||
                PROOF("pairbarrsne") || PROOF("pairbarrsneshort") || PROOF("pairbarrsnelong") ||
                PROOF("pairbarfourgroup") || PROOF("pairbarfourquiet") || PROOF("pairbarfourmic") ||
                PROOF("pairbarfourcrc") || PROOF("pairbarfourforeign") ||
                PROOF("pairbarwire") || PROOF("pairbarwireboth") || PROOF("pairbarwireplain");
}

#if defined(SRVROS_AIR71_ATTACH) && defined(SRVROS_AIR71_RECEIVE)
static int air71_proof_trial(void) {
    assert(proof_case() && lease_case()==air71_dhcp);
    uint8_t pmk[32]={1},sn[32]={2},next[32]={3};
    for(int m=STA_PREPARE;m<=STA_ASSOCIATE;m++)air_bcm4360_prepare(m);
    air_bcm4360_prove(pmk,sn,true,next,true);
    for(unsigned i=0;i<32;i++)assert(!pmk[i] && !sn[i] && !next[i]);
    assert(!grants && !preparing && !prove_mode && !rejoin.enabled && !lease.requested);
    air_bcm4360_prove(pmk,sn,!air71_dhcp,NULL,false);
    assert(!grants && !preparing && !prove_mode && !lease.requested);
    memcpy(pmk,hs_pmk,32);memcpy(sn,hs_sn,32);
    if(PROOF("badkey"))pmk[1]^=1;
    if(air71_worker) {
        memcpy(next,PROOF("pairbarleaserejoinsamenonce")?hs_sn:lease_again_sn,32);
        on_controller=true;
    }
    air_bcm4360_prove(pmk,sn,air71_dhcp,air71_worker?next:NULL,false);
    for(unsigned i=0;i<32;i++)assert(!pmk[i] && !sn[i]);
    air_bcm4360_prepare(STA_ASSOCIATE);
    const struct sta_link *l=&link_result;
    if(air71_worker) {
        bool good=PROOF("pairbarleaserejoin") || PROOF("pairbarleasegapdelay");
        unsigned replies=0;
#ifdef SRVROS_AIR71_GATEWAY
        if(PROOF("pairbarleasearpreply")) {
            assert(series.replies==8 && series.limited==2 && series.rejected);
            good=true;replies=8;
        }
#endif
        if(!preparing) {
            /* Refusing a duplicate nonce leaves only the initial detach
             * checkpoint. Evaluate the same final result as the kernel. */
            assert(PROOF("pairbarleaserejoinsamenonce") && !grants && !rejoin.enabled);
            air_bcm4360_result();
            assert(!strcmp(phase,"checkpoint"));
        }
        for(unsigned i=0;i<32;i++)assert(!next[i] && !rejoin.pmk[i] && !rejoin.nonce[i]);
        assert(!provider_live && !running_service && !maps && !bus && !session_os && !watching);
        assert(!(cfg[1]&MASTER) && (cfg[1]&INTX_OFF) && (!eligible || !eligible(NULL)));
        for(unsigned i=0;i<sizeof secret;i++)assert(!((uint8_t *)&secret)[i]);
        if(good!=passed)fprintf(stderr,"phase=%s epoch=%lu ready=%u retired=%u series=%u polls=%lu rx=%lu tx=%u scrubs=%u\n",
            phase,epoch,passed,retired,series.completed,lease.turns,lease.packets,l->data_tx,rejoin.scrubs);
        assert(good==passed && good==rejoin.complete);
        if(good) {
#ifdef SRVROS_AIR71_ENDURANCE
            assert(series.window==4);
            for(unsigned i=0;i<=series.window;i++) {
                const struct route_counts *c=&series.path[i];
                assert(c->sealed_syn==(i%2?0u:1u) && c->accepted==(i%2?0u:3u));
                assert(c->tcp==c->accepted && c->synack==(i%2?0u:1u));
            }
#endif
            if(air71_endurance)assert(series.span>=60000000 && series.turns>5000 && series.max_poll_gap<250000);
            if(PROOF("pairbarleasegapdelay"))assert(series.busy_ticks==5 && !series.drain_timeout);
            assert(!series.carrier_down && !series.inject_loss && !series.loss_verified && series.span>=4000000);
            assert(epoch==2 && grants==2 && calls==3 && detaches==3 && rejoin.first && retired);
            assert(!strcmp(phase,"worker-complete") && lease.service==2 && rejoin.worker==lease.service);
            assert(lease.worker && lease.stopped && lease.retired && lease.cleared && lease.packets==9);
            assert(lease.http_status==200 && series.completed==3 && series.span>=2500000 && series.acks==9);
            assert(proof_erased && l->removed && l->disconnected && l->leave_released && l->data_tx==23+replies);
            assert(rejoin.scrubs==2 && rejoin.reuses==1 && pool_blank() && !radio_result.active);
        } else if(PROOF("pairbarleaserejoinsamenonce"))assert(!grants && !preparing);
        else if(PROOF("pairbarleaserejointag") || PROOF("pairbarleaserejoinalias"))
            assert(epoch==2 && grants==1 && !rejoin.reuses);
        else if(PROOF("pairbarleaserejoinmic"))assert(epoch==2 && grants==2 && !l->verified);
        else if(PROOF("pairbarleaserejoinup"))assert(epoch==2 && calls==3 && grants==1);
        else if(PROOF("pairbarleaselosssilent") || PROOF("pairbarleaselossfault")) {
            assert(epoch==1 && !rejoin.first && series.completed==3 && series.inject_loss);
            assert(!series.carrier_down && !series.loss_verified && lease.stopped && lease.cleared);
            assert(series.loss_waits==(PROOF("pairbarleaselosssilent")?25u:1u));
        }
#ifdef SRVROS_AIR71_ENDURANCE
        else if(PROOF("pairbarleaseidlesyn")) {
            assert(epoch==1 && !rejoin.first && series.completed==1 && series.window==2);
            assert(series.path[0].synack==1 && !series.path[1].sealed_syn);
            assert(series.path[2].sealed_syn==1 && !series.path[2].tcp);
            assert(lease.http_end==NET_HTTP_SYN_TIMEOUT && !lease.get && !series.inject_loss);
            assert(lease.stopped && lease.cleared && lease.retired && l->disconnected && retired);
        }
#endif
        else if(PROOF("pairbarleasegapexpired") || PROOF("pairbarleasegapstarve")) {
            assert(air71_endurance && epoch==1 && !rejoin.first && series.completed==1);
            assert(series.turns<=125 && lease.stopped && lease.cleared && !series.inject_loss);
        }
        else if(PROOF("pairbarleasegapstuck")) {
            assert(epoch==1 && !rejoin.first && series.completed==1 && series.drain_timeout);
            assert(series.busy_ticks<=25 && lease.stopped && l->data_fault && !l->leave);
        }
        else if(PROOF("pairbarleaseseriesbad"))assert(epoch==1 && series.completed==1 && lease.http_status==503);
        else if(PROOF("pairbarleaseseriesstall"))assert(epoch==1 && series.completed==2 && !lease.http_status);
        else assert(epoch==1 && !rejoin.first && !series.completed);
        printf("PASS Air7,1 worker %s\n",scenario);
        return 0;
    }
    assert(proof_erased && retired && !bus && !maps && !session_os && !watching && !held_buffer);
    assert(grants==1 && exposed && frees==1 && calls==2 && !(cfg[1]&MASTER) && (cfg[1]&INTX_OFF));
    assert(!client_mode && lease.requested==air71_dhcp && !l->data_mode && !provider_live);
    assert(!lease.worker && (air71_http || (!lease.arp && !lease.queries && !lease.syn)));
    assert(air71_dhcp || !l->data_tx);
    assert(radio_result.stopped && radio_result.fenced && l->installed==l->removed);
    for(unsigned i=0;i<sizeof secret;i++)assert(!((uint8_t *)&secret)[i]);
    for(unsigned i=0;i<sizeof live_join;i++)assert(!((uint8_t *)&live_join)[i]);
    if(air71_dhcp) {
        bool success=air71_http?(PROOF("pairbarlease") || PROOF("pairbarleasegateway") ||
            PROOF("pairbarleasemax") || PROOF("pairbarleasednsretry")):
            PROOF("pairbarlease") || PROOF("pairbarleasegroup");
        if(passed!=success)fprintf(stderr,"phase=%s step=%u configured=%d cleared=%d tx=%u released=%u rx=%u check=%u\n",
            phase,l->proof_step,lease.configured,lease.cleared,l->data_tx,l->data_released,l->protected_checked,l->check);
        assert(passed==success && lease.configured==(air71_http || success));
        assert(lease.registered && lease.admitted && lease.retired && lease.cleared);
        /* The sealed registry keeps its slot but must refuse every callback. */
        struct net_device_link down;
        uint8_t frame[64]={0};
        const struct net_device_ops id={.context=&secret.wire.data,.send=lease_send};
        assert(!net_device_selected_is(&id) && !net_device_link(&down));
        assert(!net_device_poll(1,false) && !net_device_send(frame,sizeof frame));
        assert(!lease_probe.identity && !deferred.size && l->active && l->removed);
        if(air71_http && PROOF("pairbarleasehttprelease")) {
            assert(!passed && !series.completed && lease.reset && lease.http_end==NET_HTTP_GUARD_FAILED);
            assert(l->data_fault && l->data_tx==l->data_released+1 && !l->leave);
            printf("PASS Air7,1 rejected missing TCP reset release and retired provider\n");
            return 0;
        }
        assert(!l->data_fault && l->data_tx==l->data_released && l->data_tx<=(air71_http?20u:3u));
        assert(scan.policy_restored && radio_result.filter_restored && l->disconnected);
        assert(radio_result.unmaps==radio_result.rx_maps+radio_result.tx_maps && l->finished==l->freed);
        assert(!radio_result.allocated && !radio_result.active && !radio_result.timers && !radio_result.pending);
        if(air71_http) {
            assert(lease.offer && lease.ack && lease.arp==1 && lease.queries<=3 && !home.connected);
            if(success) {
                assert(!strcmp(phase,"http-complete") && series.completed==1 && lease.answer);
                assert(lease.gateway==PROOF("pairbarleasegateway") && lease.http_arp==!lease.gateway);
                assert(lease.syn==1 && lease.get==1 && lease.acks==3 && lease.reset==1 && lease.tcp_rx==3);
                assert(lease.http_status==200 && lease.http_resolved && lease.dns_end==NET_DNS_ANSWER);
            } else {
                assert(!series.completed && strcmp(phase,"http-complete"));
                if(!lease.answer)assert(!lease.syn && !lease.get);
            }
            printf("PASS Air7,1 HTTP %s\n",scenario);
            return 0;
        }
        if(success) {
            assert(!strcmp(phase,"dhcp-complete") && l->data_tx==2 && lease.offer && lease.ack);
            assert(lease.delivered==2 && lease.received==2 && l->protected_valid);
        } else assert(!lease.ack && strcmp(phase,"dhcp-complete"));
        printf("PASS Air7,1 DHCP %s\n",scenario);
        return 0;
    }
    if(passed!=proof_success())fprintf(stderr,"phase=%s step=%u check=%u maps=%u finished=%u\n",
        phase,l->proof_step,l->check,radio_result.tx_maps,l->finished);
    assert(passed==proof_success());
    if(passed) {
        assert(!strcmp(phase,"handshake-complete") && detaches==2 && l->associated && l->disconnected);
        assert(l->verified && l->active && l->removed && l->m2_released && l->m4_released);
        assert(scan.policy_restored && radio_result.filter_restored && networks.removed);
        assert(radio_result.unmaps==radio_result.rx_maps+radio_result.tx_maps && l->finished==l->freed);
        assert(!radio_result.allocated && !radio_result.active && !radio_result.timers && !radio_result.pending);
        bool absent=PROOF("pairbarfourquiet") || PROOF("pairbarfourforeign") || PROOF("pairbarfourcrc");
        assert(l->protected_checked==!absent && l->protected_valid==(!absent && !PROOF("pairbarfourmic")));
    }
    printf("PASS Air7,1 WPA2 %s\n",scenario);
    return 0;
}

#endif
static int check_association(void) {
    bool ok=IS("rxscanfocustxprobelinkleavedeauth") || IS("rxscanfocustxprobelinkleavelate") ||
        IS("rxscanfocustxprobelinkleavemalformed") || IS("rxscanfocustxprobelinkvendorwideparkleave") ||
        IS("rxscanfocustxprobelinkvendorwidepark") || IS("rxscanfocustxprobelinkvendorwideparkraw") ||
        IS("rxscanfocustxprobelinkvendorwideparkswitch") || IS("rxscanfocustxprobelinkvendorwidesix") || IS("rxscanfocustxprobelinkvendorwide") || IS("rxscanfocustxprobelinkvendorwideforty") ||
        IS("rxscanfocustxprobelinkvendor") || IS("rxscanfocustxprobelink") || IS("rxscanfocustxprobelinkleave") || IS("rxscanfocustxprobelinksplit");
    struct sta_link *l=&link_result;
    if(passed!=ok)fprintf(stderr,"phase=%s stage=%u check=%u maps=%u unmaps=%u rx=%u status=%u detail=%x service=%u\n",
        phase,l->stage,l->check,proposal.maps,proposal.unmaps,radio_result.consumed,radio_result.refused,radio_result.detail,radio_result.service_gate);
    assert(passed==ok && retired && !maps && !bus && !held_buffer && !session_os && !(cfg[1]&MASTER));
    assert(probe_result.matching==1 && radio_result.stopped && radio_result.fenced);
    if(ok) {
        assert(l->associated && l->disconnected && l->auth_reply && l->assoc_reply && l->callbacks==3u+vendor_case()+departure_case());
        assert(l->auth_format==(vendor_case()?2u:1u) && l->auth_check==5 && !l->blocked_stage);
        assert(l->eapol==1 && l->published==3u+vendor_case()+departure_case() && l->freed==l->published);
        assert(l->tx_only==departure_case()+(unsigned)(vendor_case() || IS("rxscanfocustxprobelinksplit")));
        assert(l->services==3+l->tx_only+IS("rxscanfocustxprobelinkleavelate"));
        assert(l->m1==!IS("rxscanfocustxprobelinkleavemalformed"));
        if(IS("rxscanfocustxprobelinkleavemalformed"))assert(l->listen_polls>=990 && l->listen_polls<=1000);
        if(IS("rxscanfocustxprobelinkleavelate"))assert(l->listen_polls==3);
        assert(l->leave==departure_case() && l->leave_released==departure_case());
        if(l->leave)assert(l->leave_peer==3 && l->leave_reason==(l->kind==0xc0?3:8) && l->leave_polls==1);
        assert(binding.ready && scan.policy_restored && networks.removed);
        assert(l->primary==161 && l->channel_checks==l->auth+l->assoc+l->leave);
        if(wide_case()) {
            if(IS("rxscanfocustxprobelinkvendorwidesix")) {
                assert(radio_result.ring_count==6 && radio_result.ring_frees==6 && radio_result.ring_live==5);
                assert(radio_result.ring_prior==1 && radio_result.ring_heads==15);
            }
            assert(l->home_checks==(parked_case()?IS("rxscanfocustxprobelinkvendorwideparkswitch")?1:2+l->leave:0));
            assert(l->probe_spec==0xd0a1 && l->tx_spec==(IS("rxscanfocustxprobelinkvendorwideforty")?0xd99f:0xe39b));
            assert(spec_reads==2+l->leave && l->peer_spec==0xe39b && l->probe_center==155);
            assert(l->width==(IS("rxscanfocustxprobelinkvendorwideforty")?40:80));
        } else assert(!spec_reads && l->width==20);
    } else if(departure_case()) {
        assert(l->associated && l->disconnected && scan.policy_restored && radio_result.filter_restored);
        assert(!radio_result.refused && !l->leave_released && l->freed==4 && proposal.phase==5);
        if(IS("rxscanfocustxprobelinkleavetimeout")) {
            assert(l->leave && l->published==4 && !l->blocked_stage && l->leave_polls==200);
        } else {
            assert(!l->leave && l->blocked_stage==6 && l->published==3 && l->finished==3);
            assert(l->leave_peer==(IS("rxscanfocustxprobelinkleavepeer")?2u:IS("rxscanfocustxprobelinkleavebssid")?1u:3u));
        }
    } else if(wide_case()) {
        assert(l->blocked_stage==4 && l->check==6 && l->auth_format==2);
        assert(l->published==2 && l->finished==2 && l->freed==3 && !l->auth);
        assert(proposal.phase==5 && proposal.idle && scan.policy_restored && radio_result.filter_restored);
        assert(!radio_result.refused && !l->channel_checks && !l->associated);
    } else if(vendor_case()) {
        assert(l->blocked_stage==3 && !l->auth_format && l->auth_check>0 && l->auth_check<5);
        assert(l->probes==2 && !l->auth && l->published==2 && l->queued==3 && l->freed==3);
        assert(proposal.phase==5 && proposal.idle && scan.policy_restored && radio_result.filter_restored);
        assert(proposal.maps==3 && proposal.unmaps==3 && !radio_result.refused);
    } else if(IS("rxscanfocustxprobelinkstall"))assert(!stops && l->published==2 && l->finished==1);
    else if(IS("rxscanfocustxprobelinkrsn"))assert(l->published==2 && !l->assoc);
    else if(IS("rxscanfocustxprobelinkread") || IS("rxscanfocustxprobelinkreject"))assert(l->published==3 && !l->associated);
    else if(IS("rxscanfocustxprobelinkcrc") || IS("rxscanfocustxprobelinkpeer") ||
            IS("rxscanfocustxprobelinkdenied") || IS("rxscanfocustxprobelinksilent"))assert(l->published==2 && !l->auth_reply);
    else assert(l->published==1 && !l->auth);
    printf("PASS BCM4360 %s\n",scenario);
    return 0;
}

static int check_probe_once(void) {
    bool ok=IS("rxscanfocustxprobe") || IS("rxscanfocustxprobepad");
    bool blocked=IS("rxscanfocustxprobebad") || IS("rxscanfocustxprobechanged") ||
        IS("rxscanfocustxprobechannel") || IS("rxscanfocustxprobeexcursion");
    bool lost=IS("rxscanfocustxprobestall") || IS("rxscanfocustxprobejump") || IS("rxscanfocustxprobefault");
    assert(passed==ok && retired && !maps && !held_buffer && !bus && !(cfg[1]&MASTER));
    assert(radio_result.stopped && radio_result.fenced && proposal.requests==1 && proposal.queue==3);
    assert(probe_result.sent==!blocked && probe_result.consumed==(!lost && !blocked));
    if(lost) {
        assert(!stops && !proposal.unmaps && radio_result.refused && !proposal.cleared);
    } else {
        assert(proposal.idle && proposal.cleared && proposal.unmaps==1 && !outgoing);
        assert(scan.policy_restored && binding.ready && networks.removed);
        assert(probe_result.matching==ok);
        if(!blocked)assert(probe_result.gate==7 && probe_result.frames==!IS("rxscanfocustxprobesilent"));
    }
    printf("PASS BCM4360 %s\n",scenario);
    return 0;
}

static int check_held_tx(void) {
    if(IS("rxscanfocustxwatch")) {
        assert(!passed && retired && proposal.held && !held_buffer && !bus && !controller);
        assert(radio_result.timed_out && radio_result.fenced && radio_result.stopped && !stops && !(cfg[1]&MASTER));
        printf("PASS BCM4360 %s\n",scenario);
        return 0;
    }
    bool ok=IS("rxscanfocustx") || IS("rxscanfocustxlate") || IS("rxscanfocustxreturn");
    bool empty=IS("rxscanfocustxdenied") || IS("rxscanfocustxdrop");
    assert(retired && !maps && !outgoing && !held_buffer && !(cfg[1]&MASTER));
    assert(passed==ok && radio_result.stopped && radio_result.fenced && proposal.idle);
    assert(radio_result.tx_maps==!empty && radio_result.rx_maps+radio_result.tx_maps==radio_result.unmaps);
    assert(proposal.maps==proposal.unmaps && proposal.cleared==!empty);
    if(ok) {
        assert(retunes==IS("rxscanfocustxreturn"));
        assert(proposal.held && proposal.verified && proposal.phase==5 && proposal.requests==1);
        assert(proposal.kind==(IS("rxscanfocustxlate")?0x40:0xb0) && proposal.header==96);
        assert(scan.policy_restored && binding.ready && networks.verified && networks.removed);
    } else if(empty) {
        assert(!proposal.held && !proposal.requests && scan.policy_restored);
        assert(IS("rxscanfocustxdrop")?proposal.waits==20000:proposal.error==(unsigned)-23);
    } else if(IS("rxscanfocustxwrong") || IS("rxscanfocustxpeer"))assert(proposal.held && !proposal.verified);
    else if(IS("rxscanfocustxcancel"))assert(proposal.phase==3 && proposal.cancel==(unsigned)-1);
    else if(IS("rxscanfocustxaway"))assert(proposal.phase==4 && retunes==1);
    else assert(radio_result.refused==BAD_QUEUE);
    printf("PASS BCM4360 %s\n",scenario);
    return 0;
}

#ifdef SRVROS_AIR71_ENDURANCE
static void route_counts_test(void) {
    struct route_counts c={0};
    uint8_t e[54]={255,255,255,255,255,255,2,0,0,0,0,1,8,6,0,1,8,0,6,4,0,1};
    memcpy(e+22,e+6,6);
    memcpy(route.mac,e+6,6);
    route.router=e[31]=1;
    route.local=e[41]=2;
    observe_route(&c,e,42,false);
    memcpy(e,scan.station,6);
    observe_route(&c,e,42,false);
    e[21]=2;observe_route(&c,e,42,false);
    e[11]=e[27]=3;observe_route(&c,e,42,false);
    e[41]=3;observe_route(&c,e,42,false);
    assert(c.arp==5 && c.ask_local==2 && c.router_ask==2 && c.broadcast_ask==1);
    assert(c.router_reply==1 && c.changed==1 && route.mac[5]==1);
    e[13]=0;e[14]=0x45;e[20]=e[21]=0;e[23]=6;
    e[0]=255;observe_route(&c,e,54,false);
    memcpy(e,scan.station,6);observe_route(&c,e,54,false);
    e[11]=1;observe_route(&c,e,42,false);
    observe_route(&c,e,54,false);
    route.http_ip=lease_ip(e+26);route.local=lease_ip(e+30);
    observe_route(&c,e,54,false);
    route.client=49152;observe_route(&c,e,54,false);
    e[47]=0x12;observe_route(&c,e,54,true);
    assert(c.tcp==7 && c.accepted==1 && c.synack==1 && c.wrong_dst==1 &&
           c.wrong_hop==1 && c.header==1 && c.wrong_ip==1 && c.stale==1 && c.wrong_port==1);
    memset(&route,0,sizeof route);
}
#endif

int main(int argc,char **argv) {
#ifdef SRVROS_AIR71_ENDURANCE
    route_counts_test();
#endif
    assert(argc==2);scenario=argv[1];
#ifdef TEST_PRO112_WIFI
    if(IS("display-budget")) {
        /* Return from 854fd522c9e551c4. No window was published. */
        struct air61_read_series_result s={.state=AIR61_READ_REFUSED,.started=1};
        static struct air61_read_pass_result p={
            .census={.status=1,.pages=61},
            .window={.state=AIR61_WINDOW_REFUSED,.begin=168237,.end=243773,.fault="allocation-budget"}
        };
        assert(pro112_wifi_use_framebuffer(&s,&p));
        p.window.fault="publication-budget";
        p.window.frames[0]=4096;
        assert(!pro112_wifi_use_framebuffer(&s,&p));
        p.window.frees=1;
        assert(pro112_wifi_use_framebuffer(&s,&p));
        p.window.parent_attempts=1;
        assert(!pro112_wifi_use_framebuffer(&s,&p));
        p.window.parent_attempts=0;
        s.state=AIR61_READ_POISONED;
        assert(!pro112_wifi_use_framebuffer(&s,&p));
        s.state=AIR61_READ_REFUSED;
        p.window.fault="alias-census";
        assert(!pro112_wifi_use_framebuffer(&s,&p));
        puts("PASS Pro Wi-Fi framebuffer after display timeout");
        return 0;
    }
#endif
#ifdef SRVROS_AIR62_SAVED
    if(IS("totals")) {
        lease.frames_tx=4;lease.frames_rx=5;
        reset_generation();
        lease.frames_rx=1;
        struct air62_wifi_status w=air62_wifi_status();
        assert(!w.tx && w.rx==1 && w.total_tx==4 && w.total_rx==6);
        struct air62_ping_status p={0};
        air62_ping_record(&p,0x5101,25,false,true);
        air62_ping_record(&p,1,100,true,false);
        air62_ping_record(&p,2,100,true,true);
        air62_ping_record(&p,1,25,false,true);
        assert(p.gateway_tries==1 && p.gateway_ok==1 && p.manual_tries==2 && p.manual_ok==1);
        puts("PASS Air6,2 lease reset and ping accounting");
        return 0;
    }
#endif
    if(IS("dualband")) {
        networks.count=4;
        for(unsigned i=0;i<4;i++) {
            discovery.rows[i]=(struct wifi_observation){.size=1,.ssid={'X'},.channel=i?161:10};
            discovery.ap[i]=(struct air_ap){.psk=true,.chanspec=i?0xe39b:0x100a,.rssi=-60+(int)i};
        }
        discovery.rows[3].conflict=true;
        discovery.ap[0].rssi=-40;
        personal_catalog();
        assert(personal.row[0].channel==10 && personal.ap[0].rssi==-40);
#ifdef SRVROS_AIR71_RECONNECT
        assert(personal.count==2 && personal.row[1].channel==161 && personal.ap[1].rssi==-58);
#ifdef SRVROS_AIR71_SAVED
        /* A louder same-name 2.4 GHz peer must not steal a saved 5 GHz join. */
        for(unsigned i=0;i<2;i++) {
            personal.row[i].observations=1;
            personal.row[i].privacy=personal.row[i].rsn=true;
        }
        profile_load();
        struct saved_peer peer={.size=1,.channel=161,.ssid={'X'}};
        memcpy(peer.pmk,hs_pmk,32);
        assert(profile_commit(&peer,false));
        home.attempted=true;
        assert(profile_publish(1,1) && profiles.saved==3 && profiles.autojoin==1);
        struct srv_wifi_join req;
        struct wifi_service_command cmd;
        assert(wifi_service_take_join(home.owner,&home,&cmd,&req));
        assert(req.select.index==1 && !req.length && cmd.operation==SRV_WIFI_CONNECT);
        wifi_service_remove(home.owner);
#endif
#else
        assert(personal.count==1);
#endif
        puts("PASS BCM4360 dualband");
        return 0;
    }
    if(IS("profilestore")) {
        profile_load();
        assert(profiles.loaded && !profiles.present);
        struct saved_peer a={.size=3,.channel=6,.ssid={'X',0,'Y'}},b=a;
        b.ssid[2]='Z';
        memcpy(a.pmk,hs_pmk,32);memcpy(b.pmk,hs_sn,32);
        assert(profile_commit(&a,false) && profile_commit(&b,false));
        for(unsigned i=0;i+32<=PROFILE_BYTES;i++)
            assert(memcmp(profile_media+i,hs_pmk,32) && memcmp(profile_media+i,hs_sn,32));
        erase_private(&profiles,sizeof profiles);
        profile_load();
        assert(profiles.list.count==2 && !memcmp(&profiles.list.peer[0],&b,sizeof b));
        profile_rows();
        assert(profiles.saved==3 && profiles.offline==3 && profile_find(0)==&profiles.list.peer[0]);
        /* A missing favorite must never evict another visible saved peer. */
        personal.count=SRV_WIFI_ROWS;
        memset(personal.row,0,sizeof personal.row);
        personal.row[SRV_WIFI_ROWS-1]=(struct wifi_observation){.size=3,.ssid={'X',0,'Y'}};
        profile_rows();
        assert(profiles.offline==(1u<<(SRV_WIFI_ROWS-2)) &&
               profiles.saved==(3u<<(SRV_WIFI_ROWS-2)) &&
               profile_find(SRV_WIFI_ROWS-1)==&profiles.list.peer[1]);
        home.attempted=true;
        personal.count=0;
        assert(profile_publish(1,1) && profiles.retry_at && !profiles.autojoin);
        uint64_t stale=home.owner;
        wifi_service_remove(stale);
        personal.count=1;
        personal.row[0]=(struct wifi_observation){.size=3,.ssid={'X',0,'Y'},.channel=6,
            .observations=1,.privacy=true,.rsn=true};
        assert(profile_publish(1,1) && !profiles.retry_at && profiles.autojoin==1);
        struct srv_wifi_join req;
        struct wifi_service_command cmd;
        assert(!wifi_service_take_join(stale,&home,&cmd,&req));
        assert(wifi_service_take_join(home.owner,&home,&cmd,&req));
        assert(req.select.index==0 && !req.length && cmd.operation==SRV_WIFI_CONNECT);
        wifi_service_remove(home.owner);
        profile_write_failure=true;
        assert(!profile_commit(&a,true) && profiles.list.count==2);
        profile_write_failure=false;
        assert(profile_commit(&a,true) && profiles.list.count==1);
        profile_written=false;
        profile_load();
        assert(profiles.loaded && !profiles.present && !profiles.list.count);
        profile_written=true;
        erase_private(&profiles,sizeof profiles);
        profile_load();
        assert(profiles.list.count==1 && !memcmp(&profiles.list.peer[0],&b,sizeof b));
        profile_media[23]^=32;
        erase_private(&profiles,sizeof profiles);
        profile_load();
        assert(!profiles.loaded && profiles.error && !profiles.list.count && !profile_commit(&a,false));
        personal.enabled=true;
        link_result.last_peer_us=7;
        assert(!profile_link_missing(9000000));
        link_result.peer_beacons=3;
        assert(!profile_link_missing(8000006) && profile_link_missing(8000007));
        puts("PASS BCM4360 profilestore");
        return 0;
    }
#ifdef TEST_PRO112_WIFI
    bool air61_settings=!strncmp(scenario,"pro112-home",11);
    if(air61_settings)scenario++;
#elif defined(TEST_AIR62_WIFI)
    bool air61_settings=!strncmp(scenario,"air62-home",10);
#else
    bool air61_settings=!strncmp(scenario,"air61-home",10);
#endif
    if(air61_settings)scenario+=6;
    beacon_loss=IS("homebeaconloss");
    lease_loss=IS("homeexpiry");
    endurance=IS("homeendurance");
    empty_confirm=IS("homeempty");
    absent_confirm=IS("homeabsent");
#ifdef TEST_PRO112_WIFI
    home_sleep=IS("homesleep");
#else
    missing_checkpoint=IS("homesleepnolink");
    sleep_cycles=IS("homesleeptwice")?2u:(IS("homesleep") || missing_checkpoint);
    connected_sleep=sleep_cycles!=0;
    home_resume=IS("homeresume") || connected_sleep;
#endif
    cold_join=IS("homeautojoin") || home_resume || home_sleep;
    if(cold_join) {
        /* A previous boot committed a peer. Keep only the simulated media. */
        struct saved_peer saved={.size=AIR_HOME_SSID_SIZE,.channel=AIR_HOME_CHANNEL};
        memcpy(saved.ssid,AIR_HOME_SSID,saved.size);
        assert(wpa2_psk_pmk((const uint8_t *)"testpass",8,saved.ssid,saved.size,saved.pmk));
        profile_load();
        assert(profile_commit(&saved,false));
        erase_private(&saved,sizeof saved);
        erase_private(&profiles,sizeof profiles);
    }
    profile_case=cold_join || empty_confirm || IS("homeprofiles") || beacon_loss || lease_loss || endurance;
    manual_disconnect=IS("homedisconnect");
    manual_reconnect=IS("homereconnect");
    manual_case=manual_reconnect || manual_disconnect || absent_confirm || IS("homepassword") || profile_case;
    if(manual_case)scenario="rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientmanual";
    if(air61_settings)assert(manual_case);
    bool personal_case=IS("homecatalog");
    if(personal_case)scenario="rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientwide";
    if(IS("homewidth")) {
        desktop_boundaries();
        sync_boundaries();
        for(unsigned v=0;v<65536;v++)
            assert(sta_home_width(v)==(v==0xd0a1?20u:v==0xd99f?40u:v==0xe39b?80u:0u));
        assert(!sta_home_width(0xffffe39b));
        assert(sta_channel_width(1,0x1001)==20 && sta_channel_width(6,0x1808)==40);
        assert(sta_channel_width(36,0xe02a)==80 && sta_channel_width(48,0xe32a)==80);
        assert(sta_channel_width(149,0xe09b)==80 && sta_channel_width(153,0xd997)==40);
        assert(!sta_channel_width(40,0xe02a) && !sta_channel_width(149,0xe39b));
        assert(!sta_channel_width(52,0xd034) && !sta_channel_width(12,0x100c));
        assert(!sta_channel_width(6,0xd006) && !sta_channel_width(165,0xe39b));
        puts("PASS BCM4360 homewidth");return 0;
    }
    if(IS("authwire")) {
        uint8_t f[53]={0};
        unsigned check;
        const uint8_t ie[]={221,9,0,16,24,2,0xff,8,1,0,0};
        f[26]=1;memcpy(f+30,ie,sizeof ie);memcpy(f+41,ie,sizeof ie);
        for(unsigned n=0;n<=sizeof f;n++) {
            unsigned expected=n==30?1:n==41?2:0;
            assert(link_auth_format(f,n,&check)==expected);
            assert((check==5)==!!expected);
        }
        for(unsigned i=24;i<36;i++)for(unsigned bit=1;bit<=128;bit*=2) {
            f[i]^=bit;
            assert(!link_auth_format(f,41,&check) && check!=5);
            f[i]^=bit;
        }
        puts("PASS BCM4360 authwire");return 0;
    }
    if(IS("joinwire")) { test_join_wire();puts("PASS BCM4360 joinwire");return 0; }
    if(IS("rank")) { scenario="rxscandense";test_rank();puts("PASS BCM4360 rank");return 0; }
    miss_twice=IS("air61-focus-absent");
    retry_focus=miss_twice || IS("air61-focus-retry");
    if(retry_focus)scenario="air61-rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientwide";
    air61_rx=air61_settings || !strncmp(scenario,"air61-rxscan",12);
    bool inherited=IS("air61-rxscan-stale"),fatal=IS("air61-rxscan-fatal");
    sticky_status=IS("air61-rxscan-sticky");
    late_status=IS("air61-rxscan-late");
    startup_status=IS("air61-rxscan-startup");
    if(inherited || fatal || sticky_status || late_status || startup_status)scenario="rxscan";
    else if(air61_rx && !air61_settings)scenario+=6;
    air71_rx=!strncmp(scenario,"air71-rx",8);
    if(air71_rx)scenario+=6;
    rx_mode=strncmp(scenario,"rx",2)==0;
    aperture=(uintptr_t)bars;
    cfg[0]=0x43a014e4;cfg[1]=0x100006;cfg[2]=0x02800003;
    cfg[4]=REG|4;cfg[6]=RAM|4;cfg[11]=0x0117106b;
    cfg[0x34/4]=0x48;cfg[0x48/4]=0xac01;cfg[0xac/4]=0x10;
    if(home_resume)cfg[0xb4/4]=0x103c10;
    cfg[WINDOW/4]=COMMON+4096;
    uint32_t *cc=(void *)(bars+(REG-RAM));
    cc[0]=0x15034360;cc[0xfc/4]=0x1810a000;
    if(IS("legacy"))rom[10]=0x4bf82001;
    if(IS("truncated"))rom[21]=0x13d;
    if(IS("oldcore"))rom[6]=0x1d004211;
    if(IS("board") || IS("air71sub"))cfg[11]++;
    if(IS("air71bar"))cfg[6]^=0x400000;
    if(IS("cycle"))cfg[0xac/4]=0x4810;
    if(IS("busy"))cfg[0xb4/4]=32<<16;
    if(IS("silicon"))cc[0]=0x4331;
    enum sta_mode mode=link_case()?STA_ASSOCIATE:probe_case()?STA_PROBE_ONCE:tx_case()?STA_TX_HOLD:
        scan_case()?STA_PASSIVE:rx_mode?STA_RECEIVE:STA_PREPARE;
    air_bcm4360_prepare(mode);
    assert(!calls && !writes);
    bool air61_test=display_profile_is_air61_wifi_board();
#ifdef TEST_AIR62_WIFI
    air61_test=air61_settings;
    if(!air61_settings) {
        air61_rx=true;
        cfg[4]=dev.bar[0]=0xb0600004;
        cfg[6]=dev.bar[2]=0xb0400004;
        if(IS("bar"))cfg[6]^=0x400000;
        assert(!air_bcm4360_probe(IS("scope")?AIR_BCM_HOME:AIR_BCM_PROFILES));
        assert(!calls && !writes && !maps && !grants);
        return 0;
    }
#endif
#ifdef TEST_PRO112_WIFI
    dev.bus=IS("bus")?3:2;
    cfg[4]=dev.bar[0]=0xa0600004;
    cfg[6]=dev.bar[2]=0xa0400004;
    static const struct { unsigned offset; uint32_t expected; } pro112_endpoint[]={
        {0,0x43a014e4},{4,0x08100402},{8,0x02800003},{12,0x40},
        {0x10,0xa0600004},{0x14,0},{0x18,0xa0400004},{0x1c,0},
        {0x2c,0x0134106b},{0x34,0x48},{0x3c,0x100},{0x48,0xfe035801},
        {0x4c,0x4108},{0x58,0x806805},{0x68,0x44ac09},
        {0x70,0x18101000},{0x74,0},{0x78,0},{0x80,0x18001000},{0x84,0},
        {0xac,0x20010},{0xb4,0x00123c10},{0xbc,0x10110143}
    };
    for(unsigned i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++)
        cfg[pro112_endpoint[i].offset/4]=pro112_endpoint[i].expected;
    cfg[1]=0x08100006;
    if(IS("board"))cfg[11]=0x0117106b;
    if(IS("msi"))cfg[0x58/4]|=1u<<16;
    air61_rx=true;
    if(!air61_settings) {
        if(IS("bar"))cfg[6]^=0x400000;
        assert(!air_bcm4360_probe(IS("scope")?AIR_BCM_HOME:AIR_BCM_PROFILES));
        assert(!maps && !grants && retired);
        if(IS("shadow"))assert(calls==1 && detaches==1 && !(cfg[1]&MASTER));
        else assert(!calls && !writes);
        return 0;
    }
#else
    if(air61_test && !IS("air61wrong")) {
        cfg[4]=dev.bar[0]=0xb0600004;
        cfg[6]=dev.bar[2]=0xb0400004;
        if(IS("air61live"))cfg[6]^=0x400000;
        if(IS("air61sub"))cfg[11]++;
    }
#endif
    if(inherited || sticky_status || late_status || fatal)
        cfg[0xb4/4]=(fatal?0x16u:0x13u)<<16;
    bool air61_hold=air61_rx && tx_case();
    bool air61_probe=air61_rx && probe_case();
    bool air61_assoc=air61_rx && link_case();
    bool air61_wpa=air61_rx && proof_case();
    bool air61_check=air61_wpa && lease_case();
    bool prepare_trial=IS("air61prepare") || IS("air71prepare");
#ifdef SRVROS_AIR71_PREPARE
    prepare_trial=display_profile_is_air71_board() && !IS("air71attach");
#endif
    bool clean=air_bcm4360_probe(air71_home && !IS("air71attach") ? AIR_BCM_HOME : air61_settings ? AIR_BCM_PROFILES : air61_check && air_bcm4360_interactive() ? AIR_BCM_HOME :
        air61_check ? AIR_BCM_CHECK : air61_wpa ? AIR_BCM_WPA :
        air61_assoc ? AIR_BCM_ASSOC : air61_probe ? AIR_BCM_PROBE :
        air61_hold || (air71_hold && (air71_rx || IS("air71both") || IS("air71sub") || IS("air71bar"))) ?
        (air71_wpa?AIR_BCM_WPA:air71_assoc?AIR_BCM_ASSOC:air71_probe?AIR_BCM_PROBE:AIR_BCM_HOLD) : air61_rx || air71_rx ||
        (air71_receive && (IS("air71both") || IS("air71sub") || IS("air71bar"))) ? AIR_BCM_PASSIVE :
        IS("air61tx") ? AIR_BCM_TRANSFER :
        prepare_trial ? AIR_BCM_PREPARE : AIR_BCM_ATTACH);
    if(air71_home) {
        if(!manual_case) {
            assert(!clean && !calls && !writes && !grants);
            return 0;
        }
        assert(clean && layout==&air71 && retired && !exposed);
        air_bcm4360_personal(true);
        air_bcm4360_prepare(STA_ASSOCIATE);
        assert(!personal.enabled && !preparing && !grants);
    }
#ifdef SRVROS_AIR71_ATTACH
#ifdef SRVROS_AIR71_RECEIVE
    if(air71_rx) {
        assert(clean && retired && layout==&air71 && calls==1 && detaches==1 && frees==1);
        if(air71_wpa)return air71_proof_trial();
        if(air71_hold) {
            enum sta_mode allowed=air71_assoc?STA_ASSOCIATE:air71_probe?STA_PROBE_ONCE:STA_TX_HOLD;
            for(int m=STA_PREPARE;m<=STA_ASSOCIATE;m++)if(m!=(int)allowed)air_bcm4360_prepare(m);
            assert(!preparing && !grants && calls==1 && !receive_master(true));
            air_bcm4360_prepare(allowed);
            air_bcm4360_prepare(allowed);
            assert(grants==1 && exposed && frees==1 && calls==2 && !watching && (cfg[1]&INTX_OFF));
            assert(probe_once_mode==air71_probe && association_mode==air71_assoc);
            assert(air71_assoc || !link_result.published);
            assert(!prove_mode && !client_mode && !link_result.proof_step && !link_result.m2 &&
                !link_result.m4 && !link_result.data_mode && !link_result.data_tx);
            assert(!probe_result.sent || (air71_probe && probe_result.channel==161 &&
                (!probe_result.scan_channel || probe_result.scan_channel==161)));
            if(probe_result.consumed) {
                assert(probe_result.polls>=250 && probe_result.polls<=500 && !probe_result.fault);
                assert(probe_result.producer==((probe_result.initial+16)&65535));
                assert(probe_result.reader==(0x20000000|probe_result.producer));
            }
            for(unsigned i=0;i<sizeof discovery;i++)assert(!((uint8_t *)&discovery)[i]);
            for(unsigned i=0;i<sizeof scan.data/sizeof *scan.data;i++)assert(!scan.data[i] && !focused.data[i]);
            for(unsigned i=0;i<sizeof live_join;i++)assert(!((uint8_t *)&live_join)[i]);
            if(air71_assoc && passed) {
                assert(link_result.stage==7 && link_result.check==8 && !link_result.read_error);
                assert(radio_result.tx_maps==link_result.finished && link_result.finished==link_result.published);
                assert(radio_result.unmaps==radio_result.rx_maps+radio_result.tx_maps);
                assert(!link_result.auth_status && !link_result.assoc_status && proposal.idle);
            }
            if(passed)assert(!strcmp(phase,air71_assoc?"associated":air71_probe?"probe-reply":"tx-held") && detaches==2 && radio_result.filter_restored &&
                !radio_result.allocated && !radio_result.active && !radio_result.timers && !radio_result.pending &&
                !radio_result.down_pending && !radio_result.packets && !radio_result.refused);
            if(air71_assoc)return check_association();
            return air71_probe?check_probe_once():check_held_tx();
        }
        for(int m=STA_PREPARE;m<=STA_ASSOCIATE;m++)if(m!=(air71_discover?STA_PASSIVE:STA_RECEIVE))air_bcm4360_prepare(m);
        assert(!preparing && !grants && calls==1 && !receive_master(true));
        air_bcm4360_prepare(air71_discover?STA_PASSIVE:STA_RECEIVE);
        air_bcm4360_prepare(air71_discover?STA_PASSIVE:STA_RECEIVE);
        const struct sta_result *r=&radio_result;
        if(air71_discover) {
            bool ok=IS("rxscan") || IS("rxscandense") || IS("rxscanskip") || IS("rxscanfilter") ||
                IS("rxscanpartial") || IS("rxscanpartgrow") || IS("rxscannoevent") || IS("rxscannosupp") ||
                IS("rxscanwake") || IS("rxscanband") || IS("rxscanmutedpc") || IS("rxscansparse") ||
                IS("rxscanopen") || IS("rxscanmixed");
            assert(calls==2 && !maps && !watching && !(cfg[1]&MASTER) && (cfg[1]&INTX_OFF));
            assert(!policy_writes && !r->tx_maps && !focused.complete && (!grants || r->fenced));
            for(unsigned i=0;i<sizeof discovery;i++)assert(!((uint8_t *)&discovery)[i]);
            for(unsigned i=0;i<sizeof scan.data;i++)assert(!((uint8_t *)scan.data)[i]);
            assert(passed==ok);
            if(ok) {
                assert(grants==1 && exposed && frees==1 && retired && detaches==2 && r->stopped &&
                    r->filter_restored && !r->packets && !r->timers && !r->allocated && !r->pending &&
                    !r->down_pending && r->unmaps==r->rx_maps && !strcmp(phase,"discovered"));
                assert(networks.published && networks.verified && networks.removed && networks.signal_count==networks.count);
                assert(networks.count==(IS("rxscandense")?64u:IS("rxscanskip")?1u:2u));
                if(IS("rxscanopen"))assert(!networks.privacy && !networks.rsn && !networks.psk);
                if(IS("rxscanmixed"))assert(networks.wpa==1 && networks.rsn==1 && networks.psk==1);
                if(IS("rxscan"))assert(networks.low==1 && networks.high==1 && networks.psk==2);
            } else if(IS("rxscannosignal"))assert(networks.removed && !networks.signal_count);
            return 0;
        }
        bool grant=!IS("rxringdirty") && !IS("rxholepci") && !IS("rxwrongchannel");
        bool success=sustained?
            (IS("rxwrap") || IS("rxwraplow") || IS("rxwraplarge") || IS("rxwrapcross") ||
             IS("rxwrapfilter") || IS("rxwrapmixed")):
            (IS("rxok") || IS("rxpad") || IS("rxburst") || IS("rxholes"));
        assert(grants==grant && exposed==grant && frees==2-grants && calls==2);
        assert(!maps && !watching && !(cfg[1]&MASTER) && (cfg[1]&INTX_OFF));
        assert(!r->tx_maps && !r->tx_fault && !networks.published);
        if(sustained) {
            assert(r->polls<=360000 && r->elapsed_us<=45000000);
            if(success) {
                unsigned total=(model_slots()+16+burst_size()-1)/burst_size()*burst_size();
                assert(r->ring_slots==model_slots() && r->refilled==total && r->completed==total);
                assert(r->rounds==total/burst_size() && r->consumed==total && r->processed==total);
                assert(r->recycled==total-burst_size() && r->rx_maps==total+256);
                assert(r->live_tail==ring_pa+16*((256+total)%model_slots()));
                assert(r->timer_calls && r->timer_requests && r->timer_requests==r->timer_repeats);
                assert(r->filter_refreshes==(IS("rxwrapfilter")?periodic_calls:IS("rxwrapmixed")?(periodic_calls+1)/2:0));
            }
            if(IS("rxlive") || IS("rxlivemore"))assert(r->rounds==2 && r->refilled==16 && !passed);
            if(IS("rxwrapnoend") || IS("rxwrapwrong"))assert(r->refilled==248);
            if(IS("rxwrapalias"))assert(r->refilled==256);
            if(IS("rxwraprewind"))assert(r->refilled==512 && !r->completed);
            if(IS("rxwrapstall"))assert(r->timed_out && !stops && detaches==1);
        } else assert(!r->rounds && !r->refilled && r->polls<=8000);
        assert(!grant || r->fenced);
        assert(retired==!(IS("rxstuck") || IS("rxmacdrift")));
        assert(passed==success);
        if(success)assert(r->beacon_fcs && r->stopped && r->filter_restored && r->published &&
                          r->rx_maps==256+r->refilled && r->unmaps==r->rx_maps && !r->packets && !r->timers && !r->allocated &&
                          !r->pending && !r->down_pending && detaches==2 && !strcmp(phase,sustained?"sustained":"received"));
        if(IS("rxfcs"))assert(r->checked_frames && r->beacons && !r->beacon_fcs);
        if(IS("rxquiet"))assert(r->polls==8000 && r->stopped && !r->completed);
        if(IS("rxburst") && !sustained)assert(r->polls<8000 && r->checked_frames==8);
        if(IS("rxstuck"))assert(!r->stopped && detaches==1);
#elif defined(SRVROS_AIR71_PREPARE)
    if(IS("air71prepare") || IS("air71changed") || IS("air71lost") || IS("air71blocked") ||
       IS("air71nochannels") || IS("air71checkpoint")) {
        assert(clean && retired && layout==&air71 && calls==1 && detaches==1 && frees==1);
        for(int m=STA_RECEIVE;m<=STA_ASSOCIATE;m++)air_bcm4360_prepare(m);
        assert(!preparing && !grants && calls==1 && !receive_master(true));
        if(IS("air71checkpoint")) {
            air_bcm4360_result();
            assert(!passed && retired && !strcmp(phase,"checkpoint") && calls==1);
            return 0;
        }
        if(IS("air71changed"))cfg[6]^=0x400000;
        if(IS("air71lost"))cfg[1]|=MASTER;
        air_bcm4360_prepare(STA_PREPARE);
        air_bcm4360_prepare(STA_PREPARE);
        assert(!grants && !exposed && !maps && !bus && !controller && !timers);
        if(IS("air71changed") || IS("air71lost")) {
            assert(!passed && calls==1 && retired==!IS("air71lost"));
        } else {
            assert(retired && calls==2 && detaches==2 && frees==2 && !(cfg[1]&MASTER) && (cfg[1]&INTX_OFF));
            if(IS("air71blocked") || IS("air71nochannels"))assert(!passed);
            else assert(passed && !strcmp(phase,"prepared") && radio_result.powered &&
                        radio_result.held && radio_result.verified==1 && radio_result.unmaps==1);
        }
#else
    if(IS("air71attach")) {
        assert(clean && retired && layout==&air71 && calls==1 && detaches==1 && frees==1);
        assert(!strcmp(phase,"detached") && cfg[WINDOW/4]==COMMON+4096);
        assert(!(cfg[1]&MASTER) && (cfg[1]&INTX_OFF) && !maps && !bus && !controller && !timers);
        assert(!air_bcm4360_probe(AIR_BCM_ATTACH) && !receive_master(true));
        air_bcm4360_prepare(STA_PREPARE);
        air_bcm4360_personal(true);
        assert(!preparing && !personal.enabled && !exposed && !grants && calls==1);
#endif
    } else assert(!clean && !calls && !writes && !maps && !grants);
    return 0;
#endif
    if(air61_rx) {
        assert(status_writes==(unsigned)(inherited || sticky_status || late_status || pro_home()));
        if(fatal || sticky_status) {
            assert(!clean && retired && !grants && !calls && !maps && !(cfg[1]&MASTER));
            assert(!strcmp(phase,"pcie-baseline"));return 0;
        }
#ifdef TEST_PRO112_WIFI
        assert(clean && layout==&pro112 && status_writes==1 && air61_pcie.baseline==0x10);
#else
        assert(clean && layout==&air61);
#endif
        if(inherited || late_status)assert(air61_pcie.baseline==0x11);
        if(startup_status) {
            air_bcm4360_prepare(STA_PASSIVE);
            assert(!passed && retired && !grants && !status_writes && air61_pcie.listen==0x13);
            assert(!radio_result.attempted && !maps && detaches==2 && !radio_result.allocated);return 0;
        }
        if(late_status) {
            cfg[0xb4/4]|=2u<<16;
            air_bcm4360_prepare(STA_PASSIVE);
            assert(!passed && retired && !grants && calls==1 && status_writes==1);
            assert(air61_pcie.reclaim==0x13 && !maps && !(cfg[1]&MASTER));return 0;
        }
        air_bcm4360_prepare(STA_RECEIVE);
        air_bcm4360_prepare(air61_hold ? STA_PASSIVE : STA_TX_HOLD);
        air_bcm4360_prepare(air61_probe ? STA_TX_HOLD : STA_PROBE_ONCE);
        air_bcm4360_prepare(air61_assoc ? STA_PROBE_ONCE : STA_ASSOCIATE);
        if(air61_wpa) {
            uint8_t key[32]={1},challenge[32]={2};
            air_bcm4360_prepare(STA_ASSOCIATE);
            air_bcm4360_prove(key,challenge,true,NULL,false);
            for(unsigned i=0;i<32;i++)assert(!key[i] && !challenge[i]);
        }
        air_bcm4360_personal(air61_settings);
        assert(!preparing && !personal.enabled && !prove_mode && !grants && calls==1);
    } else if(air61_test) {
        assert(!maps && !bus && !controller && !timers && retired);
        if(IS("air61prepare")) {
            assert(clean && calls==1 && detaches==1 && frees==1 && !(cfg[1]&MASTER));
            air_bcm4360_prepare(STA_RECEIVE);
            air_bcm4360_prepare(STA_PASSIVE);
            air_bcm4360_prepare(STA_ASSOCIATE);
            assert(!preparing && !grants && calls==1);
            air_bcm4360_prepare(STA_PREPARE);
            assert(passed && retired && !strcmp(phase,"prepared") && calls==2 && detaches==2);
            assert(radio_result.powered && radio_result.held && radio_result.verified==1);
            assert(!grants && !exposed && !(cfg[1]&MASTER) && !maps && !bus && !controller && !timers);
            assert(frees==2 && radio_result.rx_maps==1 && radio_result.unmaps==1);
        } else if(IS("air61attach")) {
            assert(clean && calls==1 && detaches==1 && frees==1 && !(cfg[1]&MASTER));
            assert(cfg[WINDOW/4]==COMMON+4096 && !strcmp(phase,"detached"));
            air_bcm4360_prepare(STA_PREPARE);
            air_bcm4360_personal(true);
            assert(!preparing && !personal.enabled && !grants && calls==1);
        } else assert(!clean && !calls && !writes);
        return 0;
    }
    assert(!maps && !bus && !controller && !timers);
    if(clean)assert(frees==1 && !(cfg[1]&MASTER) && retired && cfg[WINDOW/4]==COMMON+4096);
    if(IS("changed"))cfg[11]++;
    if(proof_case()) {
        uint8_t pmk[32],sn[32];
        memcpy(pmk,hs_pmk,32);memcpy(sn,hs_sn,32);
        if(PROOF("badkey"))pmk[1]^=1;
        uint8_t next[32];
        memcpy(next,lease_again_sn,32);
        bool parked_error=PROOF("pairbarleaseclientparkexit") || PROOF("pairbarleaseclientparkpool");
        bool probe_error=PROOF("pairbarleaseclientlost") || PROOF("pairbarleaseclientreject") ||
            PROOF("pairbarleaseclientchanged") || PROOF("pairbarleaseclientpool");
        bool app=probe_error || air_bcm4360_interactive() || parked_error || missing_address() || long_client() || bad_sync() || PROOF("pairbarleaseclientempty") ||
            PROOF("pairbarleaseclientstart") || PROOF("pairbarleaseclientdns");
        if(app)memcpy(next,lease_idle_sn,32);
        bool twice=app || PROOF("pairbarleaserejointag") || PROOF("pairbarleaserejoinalias") ||
            PROOF("pairbarleaserejoin") || PROOF("pairbarleaserejoinpool") ||
            PROOF("pairbarleaserejoinmic") || PROOF("pairbarleaserejoinup") ||
            PROOF("pairbarleaserejoinsamenonce") || PROOF("pairbarleaserejoinexit");
        if(PROOF("pairbarleaserejoinsamenonce"))memcpy(next,sn,32);
        if(lease_case()) {
            bool early=PROOF("pairbarleaseownerspawn") || PROOF("pairbarleaseownerid") ||
                PROOF("pairbarleaseowneropen");
            if(personal_case)air_bcm4360_personal(true);
#ifdef SRVROS_AIR72_S3_HOME
            if(connected_sleep) {
                assert(!air_bcm4360_arm_sleep(NULL,1));
                assert(!air_bcm4360_arm_sleep(air72_radio_park,0));
                assert(air_bcm4360_arm_sleep(air72_radio_park,missing_checkpoint?2:sleep_cycles));
                assert(!air_bcm4360_sleep_request(false) && !air_bcm4360_sleep_request(true));
                assert(!air_bcm4360_arm_sleep(air72_radio_park,missing_checkpoint?2:sleep_cycles));
            }
#endif
            if(manual_case)bcm_controller_run(NULL,NULL,NULL,true);
            else bcm_controller_run(pmk,sn,(twice || early)?next:NULL,app);
            if(launched)assert(!pthread_join(controller_thread,NULL));
#ifdef SRVROS_AIR72_S3_HOME
            assert(link_snapshots==(connected_sleep?sleep_cycles:(unsigned)home_resume));
#endif
            if(retry_focus)assert(startup_filters==2);
#ifdef SRVROS_AIR62_SAVED
            if(cold_join)assert(air62_session.auto_attempts==1 && air62_session.auto_connected==1 && air62_session.saved && !air62_session.saves && air62_session.leases==1);
            if(IS("homeprofiles"))assert(air62_session.saves && air62_session.leases==2);
#endif
            if(miss_twice) {
                assert(!passed && retired && !binding.ready && !home.owner && !radio_result.tx_maps);
                assert(!maps && !(cfg[1]&MASTER) && !provider_live && pool_blank());
                puts("PASS BCM4360 air61-focus-absent");
                return 0;
            }
            if(home_sleep) {
                assert(home.closed && home.exited && home.removed && home.exit_connected);
                assert(rejoin.complete && passed && retired && epoch==3 && !provider_live);
                assert(pool_blank() && !maps && !(cfg[1]&MASTER) && proof_erased);
                puts("PASS Pro11,2 two lid disconnects, idle radio, three saved joins and clean exit");
                return 0;
            }
            if(endurance || cold_join) {
                assert(home.closed && home.exited && home.removed && home.exit_connected);
                assert(rejoin.complete && passed && retired && epoch==sleep_cycles+1 && !provider_live);
                if(connected_sleep) {
                    assert(sleep_link.restored==sleep_cycles && !sleep_link.parked &&
                           grants==2*epoch && rejoin.scrubs==grants);
                    assert(sleep_link.confirmed==sleep_cycles && !air_bcm4360_sleep_request(true));
                    printf("PASS Air7,2 saved link, full retirement, S3 handoffs=%u fresh leases=%u missing checkpoint=%u\n",
                           sleep_cycles,sleep_cycles+1,missing_checkpoint);
                }
                assert(pool_blank() && !maps && !(cfg[1]&MASTER) && proof_erased);
                puts(cold_join?"PASS BCM4360 saved profile startup without input":"PASS BCM4360 homeendurance 2h simulated, seven HTTP flows, four renewals, one GTK rotation");
                return 0;
            }
            if(profile_case) {
                assert(home.closed && home.exited && home.removed && !home.exit_connected);
                assert(rejoin.complete && passed && retired && epoch==2 && !provider_live);
                assert(rejoin.scrubs==(beacon_loss?8u:6u) && pool_blank() && !maps && !(cfg[1]&MASTER));
                for(unsigned i=0;i<sizeof profiles;i++)assert(!((uint8_t *)&profiles)[i]);
                profile_load();
                assert(profiles.loaded && profiles.present && !profiles.list.count);
                assert(!profiles.error);
                assert(wildcards==(unsigned)empty_confirm);
                puts(empty_confirm?"PASS BCM4360 homeempty":lease_loss?"PASS BCM4360 homeexpiry":beacon_loss?"PASS BCM4360 homebeaconloss":"PASS BCM4360 homeprofiles");
                return 0;
            }
            if(manual_case) {
#ifdef TEST_PRO112_WIFI
                assert(!session_only && !profile_written && home.connected && lease.configured && pro112_wifi_idle());
#endif
#ifdef TEST_AIR62_WIFI
                struct air62_wifi_status wifi=air62_wifi_status();
#ifdef SRVROS_AIR62_SAVED
                assert(!session_only && wifi.total_tx>=wifi.tx && wifi.total_rx>=wifi.rx && wifi.leases);
#else
                assert(session_only);
#endif
                assert(!profile_written && wifi.attached && wifi.started && wifi.published &&
                       wifi.rows && wifi.connected && wifi.configured && wifi.removed && wifi.retired && wifi.closed);
#endif
                assert(home.rejections==1 && home.closed && home.exited && home.removed && home.exit_connected!=manual_disconnect);
                assert(rejoin.complete && passed && retired && epoch==(manual_reconnect?2u:1u) && proof_erased && !provider_live);
                assert(rejoin.scrubs==(manual_reconnect?4u:3u) && pool_blank() && !maps && !(cfg[1]&MASTER));
                for(unsigned i=0;i<sizeof personal;i++)assert(!((uint8_t *)&personal)[i]);
                assert(wildcards==(unsigned)absent_confirm);
                puts(manual_reconnect?"PASS BCM4360 homereconnect":manual_disconnect?"PASS BCM4360 homedisconnect":absent_confirm?"PASS BCM4360 homeabsent":"PASS BCM4360 homepassword");
                return 0;
            }
            if(personal_case) {
                assert(scans==1 && home.started && rejoin.complete && epoch==3);
                for(unsigned i=0;i<sizeof personal;i++)assert(!((uint8_t *)&personal)[i]);
            }
            assert(bcm_state()==BCM_DONE && !bcm_job.pmk && !bcm_job.nonce && !bcm_job.next);
            assert(!air_bcm4360_home_start() && !air_bcm4360_home_stop());
            assert(!air_bcm4360_packet_owner(1,2));
            for(unsigned i=0;i<32;i++)assert(!pmk[i] && !sn[i] && (!(twice || early) || !next[i]));
            if(early) {
                assert(!grants && !maps && !(cfg[1]&MASTER) && !bcm_job.started && !bcm_job.closed);
                assert(launched==!PROOF("pairbarleaseownerspawn"));
                assert(preparing==PROOF("pairbarleaseowneropen"));
                printf("PASS BCM4360 %s\n",scenario);
                return 0;
            }
        } else air_bcm4360_prove(pmk,sn,false,NULL,false);
        if(app) {
            assert(proof_erased && !maps && retired && !(cfg[1]&MASTER) && !provider_live && !deferred.size);
            assert(!socket_handle && !user_client && !running_service && (!eligible || !eligible(NULL)));
            for(unsigned i=0;i<32;i++)assert(!rejoin.nonce[i] && !rejoin.pmk[i]);
            assert(rejoin.surveyed && home.removed);
            if(home.connected) {
                assert(connection_clock.setup_turns==2 && connection_clock.link_turns);
                assert(connection_clock.link_peak>=radio_result.probe_us && radio_result.probe_us==probe_result.polls*100u);
                assert(probe_result.polls==(PROOF("pairbarleaseclientlate")?250u:8u));
                assert(probe_result.matching==1 && probe_result.frames==1);
                assert(connection_clock.turns>=2 && connection_clock.peak>=2000 && connection_clock.peak<=2350);
                assert(connection_clock.connected>=connection_clock.address_start+lease.address_us);
            }
            if(missing_address() || delayed_address())assert(address_turns);
            if(probe_error) {
                assert(!passed && !home.connected && !lease.admitted && !home.closed && !radio_result.active);
                assert(!link_result.stage && !link_result.auth && !link_result.installed && !rejoin.first);
                if(PROOF("pairbarleaseclientreject")) {
                    assert(!rejoin.retries && grants==2 && probe_result.addressed && !probe_result.matching);
                } else if(PROOF("pairbarleaseclientpool")) {
                    assert(rejoin.retries==1 && grants==2 && !pool_blank() && !exposed);
                } else {
                    assert(rejoin.retries==1 && grants==3 && pool_blank());
                    if(PROOF("pairbarleaseclientchanged"))assert(!scan.live_peer && !radio_result.tx_maps);
                    else assert(rejoin.scrubs==3 && probe_result.polls==250 && !probe_result.candidates);
                }
            } else if(air_bcm4360_interactive()) {
                bool ok=!PROOF("pairbarleaseclientcrash");
                assert(model_exit && !client.phase && !client.completed && !client.http_pid);
                assert(home.exit_connected==ok && home.closed==ok && home.exited==ok && passed==ok);
                assert(rejoin.complete==ok && rejoin.ended==ok && epoch==1 && home.connected);
                assert(lease.stopped && lease.cleared && lease.retired && radio_result.fenced);
                assert(grants==2 && rejoin.scrubs==2 && pool_blank());
            } else if(parked_error) {
                assert(!passed && !rejoin.first && !home.connect && !home.closed && !lease.worker);
                assert(grants==1 && calls==2 && detaches==2 && !rejoin.reuses && rejoin.scrubs==1);
                assert(pool_blank()==PROOF("pairbarleaseclientparkexit"));
            } else if(missing_address()) {
                bool offer=PROOF("pairbarleaseclientnoack");
                assert(!passed && !rejoin.first && home.connect && !home.connected && !lease.worker);
                assert(lease.address_reported && lease.cleared && lease.retired && !lease.configured);
                assert(lease.end==NET_DHCP_TIME_LIMIT && lease.address_us>=10000000 && lease.address_us<10100000);
                assert(lease.discover==(offer?1u:4u) && lease.offer==offer &&
                       lease.request==(offer?3u:0u) && !lease.ack && lease.bootstrap_rx==offer);
                assert(link_result.data_tx==4 && link_result.data_released==4 && !radio_result.active);
                assert(grants==2 && rejoin.scrubs==2 && pool_blank());
            } else if(PROOF("pairbarleaseclientnonce")) {
                assert(!passed && !rejoin.complete && !rejoin.ended && !home.closed && home.removed);
                assert(epoch==2 && grants==3 && rejoin.scrubs==3 && rejoin.reuses==2 && pool_blank());
                assert(client.cycles==2 && client.completed==1 && lease.retired && lease.cleared);
            } else if(long_client()) {
                assert(bcm_job.started && bcm_job.closed && bcm_job.owner==1 && bcm_job.caller==4);
                unsigned retries=PROOF("pairbarleaseclientretry");
                assert(rejoin.retries==retries && epoch==3 && client.idle_us>=2000000 && client.generation==3);
                assert(grants==4+retries && detaches==5+retries);
                assert(model_exit && home.exit_connected && home.closed && client.phase==5 && home.command.serial==6);
                assert(passed && rejoin.complete && client.cycles==3 && lease.client && lease.cleared && lease.retired);
                assert(allocations==2 && frees==1 && rejoin.scrubs==4+retries && rejoin.reuses==3+retries && pool_blank());
                assert(!client.http_pid && client.completed==2 && waits==6);
                assert(lease.stopped && lease.queued && lease.fin==1 && !lease.reset && lease.packets==6);
            } else {
                assert(!passed && !rejoin.first && !lease.client && grants==2);
                if(bad_sync()) {
                    unsigned prior=PROOF("pairbarleaseclientchainbad");
                    assert(link_result.sync_mapped==prior+1 && link_result.sync_check==3 && link_result.sync_sent==prior);
                    assert(link_result.sync_chained==prior && link_result.sync_deferred==prior);
                    assert(link_result.blocked_stage==8 && link_result.queued==link_result.published+1);
                    assert(lease.stopped && lease.cleared && lease.retired && radio_result.fenced);
                    assert(!radio_result.active && !radio_result.allocated && !packets && !outgoing);
                }
                if(PROOF("pairbarleaseclientempty"))assert(lease.syn && lease.frames_rx>=4);
                else assert(!lease.syn);
            }
            printf("PASS BCM4360 %s\n",scenario);
            return 0;
        }
        if(twice) {
            for(unsigned i=0;i<32;i++)assert(!pmk[i] && !sn[i] && !next[i] && !rejoin.pmk[i] && !rejoin.nonce[i]);
            assert(retired && !maps && !bus && !session_os && !(cfg[1]&MASTER) && !provider_live);
            if(PROOF("pairbarleaserejoinsamenonce"))assert(!preparing && !grants && !rejoin.enabled);
            else {
                assert(allocations==2 && frees==1 && rejoin.pool==PA_BASE && rejoin.alias==memory);
                if(PROOF("pairbarleaserejoinpool") || PROOF("pairbarleaserejointag") ||
                   PROOF("pairbarleaserejoinalias"))assert(!rejoin.reuses && calls==2 && rejoin.scrubs==1);
                assert(proof_erased && rejoin.first && home.removed && !running_service && !eligible(NULL));
                if(PROOF("pairbarleaserejoin")) {
                    assert(rejoin.scrubs==2 && rejoin.reuses==1 && pool_blank());
                    assert(passed && rejoin.complete && grants==2 && calls==3 && detaches==3 && frees==1);
                    assert(home.closed && home.exited && client.phase==4 && client.cycles==2 && client.generation==2);
                    assert(lease.service==rejoin.worker && lease.stopped && lease.retired && lease.cleared);
                    assert(lease.packets==9 && series.completed==3 && lease.http_status==200 && lease.ack);
                    assert(link_result.disconnected && link_result.removed && radio_result.fenced);
                } else {
                    assert(!passed && !rejoin.complete && grants==1+PROOF("pairbarleaserejoinmic"));
                    if(PROOF("pairbarleaserejoinmic"))assert(link_result.m2 && !link_result.verified && !lease.admitted);
                }
            }
            printf("PASS BCM4360 %s\n",scenario);
            return 0;
        }
        for(unsigned i=0;i<32;i++)assert(!pmk[i] && !sn[i]);
        assert(proof_erased);
    } else if(!IS("attach")) {
        air_bcm4360_prepare(mode);
        air_bcm4360_prepare(mode);
    }
    assert(!air_bcm4360_probe(AIR_BCM_TRANSFER));
    assert(!dma_owner.root && !dma_owner.physical && !dma_owner.pool);
    if(lease_case() && retired) {
        struct srv_wifi_snapshot snapshot;
        assert(client.scanning && !home.scanning);
        assert(wifi_service_snapshot(client.scanning,&snapshot)==SRV_WIFI_STALE);
    }
    if(PROOF("pairbarleasescanexit")) {
        assert(!passed && retired && !maps && !bus && !session_os && !(cfg[1]&MASTER));
        assert(home.started && !home.owner && !home.connect && !home.turns && !lease.admitted);
        assert(radio_result.fenced && radio_result.stopped && radio_result.detail==0x510);
        assert(!radio_result.tx_maps && !radio_result.packets && !radio_result.allocated);
        printf("PASS BCM4360 %s\n",scenario);
        return 0;
    }
    if(PROOF("pairbarleasedmaearly") || PROOF("pairbarleasedmaroot") || PROOF("pairbarleasedmatag") ||
       PROOF("pairbarleasedmapat") || PROOF("pairbarleasedmapool") || PROOF("pairbarleasedmaram") ||
       PROOF("pairbarleasedmaregs")) {
        bool early=PROOF("pairbarleasedmaearly");
        assert(user_roots && home.started && !home.owner && !grants && !exposed && !(cfg[1]&MASTER));
        assert(!passed && retired && !maps && !bus && !session_os && !lease.admitted && !radio_result.published);
        assert(dma_owner.passes==!early && radio_result.attempted==!early && frees==2-PROOF("pairbarleasedmatag"));
        if(!early)assert(radio_result.verified==256 && radio_result.detail==0x220);
        if(PROOF("pairbarleasedmaram"))assert(dma_owner.bar_pages==511);
        if(PROOF("pairbarleasedmaregs"))assert(dma_owner.bar_pages==519);
        printf("PASS BCM4360 %s\n",scenario);
        return 0;
    }
    if(proof_case()) {
        bool ok=proof_success();
        struct sta_link *l=&link_result;
        if(lease_case() && (passed!=ok || !lease.admitted))
            fprintf(stderr,"dhcp reg=%u admitted=%u d=%u o=%u r=%u a=%u configured=%u cleared=%u retired=%u end=%u fault=%u check=%u sent=%u rx=%u\n",
                lease.registered,lease.admitted,lease.discover,lease.offer,lease.request,lease.ack,
                lease.configured,lease.cleared,lease.retired,lease.end,l->data_fault,l->data_check,l->data_tx,lease.received);
        if(passed!=ok)fprintf(stderr,"phase=%s stage=%u check=%u proof=%u code=%u m2check=%u published=%u refused=%u detail=%x\n",
            phase,l->stage,l->check,l->proof_step,l->proof_error,l->m2_check,l->published,radio_result.refused,radio_result.detail);
        assert(passed==ok && retired && !maps && !bus && !session_os && !(cfg[1]&MASTER));
        assert(l->m1==1 && l->associated && radio_result.stopped && radio_result.fenced);
        assert(l->installed==l->removed);
        if(!l->verified)assert(!l->installed && !l->m4 && !l->active);
        if(lease_case()) {
            assert(l->m4_released && l->installed && l->removed && l->active && lease.admitted && lease.retired);
            bool failed_dns=PROOF("pairbarleasearp") || PROOF("pairbarleasednsmic") || PROOF("pairbarleasednspeer");
            bool failed_series=PROOF("pairbarleaseseriesexpired") || PROOF("pairbarleaseseriesport");
            bool failed_http=failed_series || PROOF("pairbarleaseseriesbad") || PROOF("pairbarleaseseriesstall") || PROOF("pairbarleasehttppeer") || PROOF("pairbarleasehttpmic") ||
                PROOF("pairbarleasehttpbad") || PROOF("pairbarleasehttpstall") || PROOF("pairbarleasehttprelease");
            bool failed_worker=PROOF("pairbarleaseworkerspawn") || PROOF("pairbarleaseworkersame") ||
                PROOF("pairbarleaseworkerstarve");
            if(lease.worker) {
                assert(lease.stopped && !eligible(NULL) && !lease.dispatch && !running_service);
                run_service(2);
            }
            assert(lease.configured==(ok || PROOF("pairbarleasehomeexit") || repeat_refill_case() || failed_http || failed_dns || failed_worker || rxba_case()) && !secret.wire.data.tx_size && !data_iface && escape==outer_escape);
            if(PROOF("pairbarleasestall")) {
                assert(pump_abandoned && l->data_fault && !l->data_tx && !l->data_released && !stops);
                assert(l->published==l->finished+1 && !lease.ack && !lease.offer);
                assert(outgoing && !session_os);
            } else assert(!outgoing);
            if(ok) {
                assert(home.closed && home.exited && home.removed && client.phase==4);
                assert(home.turns && home.scan_us && client.scan_samples==home.turns+1);
                assert(client.scanning!=client.owner && client.owner==home.owner);
                assert(lease.cleared && lease.discover==1u+PROOF("pairbarleasemax") && lease.offer==1 && lease.request==1 && lease.ack==1);
                unsigned rx=4+PROOF("pairbarleasednsretry");
                unsigned n=PROOF("pairbarleasemax")?7:rx;
                unsigned queries=n-lease.discover-2;
                assert(lease.worker && lease.stopped && lease.service==2 && lease.supervisor==1);
                if(repeat_refill_case()) {
                    unsigned repeats=PROOF("pairbarleaserefillworker")?NET_HTTP_SERIES_COUNT:1;
                    assert(!waiting_dns && radio_result.idle_requests==repeats && radio_result.idle_suppressed==repeats);
                    unsigned expected=ring_pa+16*((POSTED+repeated_at)%model_slots());
                    assert(radio_result.idle_refilled==repeated_at && radio_result.idle_value==expected);
                    assert(repeated_tail==(PROOF("pairbarleaserefill")?expected:(expected&0xffff)));
                    assert(radio_result.idle_readback==repeated_tail && radio_result.refilled>repeated_at);
                }
                assert(lease.turns>=18 && lease.packets==9 && series.completed==3 && series.acks==9 && series.received==9);
                assert(lease.http_status==200 && lease.http_end==NET_HTTP_ANSWER && lease.http_resolved);
                assert(lease.syn==1 && lease.get==1 && lease.acks==3 && lease.reset==1 && lease.tcp_rx==3);
                assert(lease.http_arp==!lease.gateway);
                n+=18+lease.http_arp;
                rx+=9+lease.http_arp;
                assert(lease.received==rx && lease.delivered==rx && l->protected_valid && l->data_check==5);
                assert(l->data_tx==n && l->data_released==n && l->finished==9+n+rxba_case() && l->freed==l->finished);
                assert(l->rxba_sent==rxba_case() && l->rxba_sent==l->rxba_released);
                if(rxba_case()) {
                    assert(l->rxba_seen==1 && l->rxba_valid==1 && l->rxba_check==6);
                    assert(l->rxba_queues==(1u<<peer_queue()) && l->rxba_tids==(1u<<peer_tid()));
                    assert(scan.tx_empty_after==(15u & ~(8u|l->rxba_queues)));
                }
                if(peer_early()) {
                    bool burst=PROOF("pairbarleaserxbaburst");
                    assert(l->data_peak==(burst?STA_DATA_RX:2) && l->data_drops==burst && !l->data_pending);
                    assert(l->protected_checked==l->data_peak+rx-1 && l->data_rx==l->protected_checked+burst);
                }
                assert(lease.answer && lease.resolved && lease.queries==queries && lease.arp==1);
                assert(lease.gateway==PROOF("pairbarleasegateway") && lease.dns_end==NET_DNS_ANSWER);
                assert(l->leave_released && l->disconnected && scan.policy_restored);
            } else if(rxba_case()) {
                assert(lease.cleared && lease.arp==1 && !lease.queries && l->data_fault);
                assert(!l->rxba_sent && !l->rxba_released && l->data_tx==3 && !l->leave);
                if(!l->rxba_valid)assert(radio_result.refused==BAD_QUEUE && radio_result.detail==161 && !l->rxba_mapped);
                else if(PROOF("pairbarleaserxbaqueue")) {
                    assert(!l->rxba_check && radio_result.refused==BAD_QUEUE && radio_result.detail==0x2c4);
                } else if(PROOF("pairbarleaserxbadrift")) {
                    /* A change after the held write fails revalidation. No
                     * cancellation through the untrusted descriptor. */
                    assert(l->rxba_check==5 && l->queued==l->published+1 && l->finished==l->published);
                } else assert(l->rxba_mapped==1 && l->blocked_stage==8);
                assert(l->rxba_type==(PROOF("pairbarleaserxbaaction")?1u:2u));
            } else if(repeat_refill_case()) {
                assert(lease.queries==1 && !lease.answer && !lease.worker && lease.cleared && l->data_fault);
                assert(radio_result.refilled==repeated_at && radio_result.live_tail==repeated_tail);
                assert(radio_result.idle_requests==1u+PROOF("pairbarleaserefillmixed"));
                assert(!radio_result.idle_suppressed && radio_result.fenced);
                assert(radio_result.consumed==repeated_at && radio_result.service_gate==2 && !l->leave);
            } else if(PROOF("pairbarleasehomeexit")) {
                assert(lease.stopped && lease.cleared && series.completed==1 && home.connected);
                assert(!home.disconnect && !home.closed && !home.exited && home.removed);
            } else if(failed_series) {
                assert(home.connected && !home.disconnect && !home.closed && home.removed);
                assert(series.completed==1 && lease.stopped && lease.cleared && !lease.http_status);
                assert(lease.packets==3 && !lease.syn && !lease.get && l->data_tx==11 && l->data_released==11);
            } else if(failed_worker) {
                assert(lease.cleared && !lease.http_status && !lease.service && !lease.packets && !lease.get);
                if(PROOF("pairbarleaseworkerspawn"))assert(!lease.worker && !lease.syn && !l->data_fault);
                else assert(lease.worker && l->data_fault && lease.http_end==NET_HTTP_GUARD_FAILED);
            } else if(PROOF("pairbarleasehttprelease")) {
                assert(lease.cleared && lease.reset && lease.http_end==NET_HTTP_GUARD_FAILED && !lease.http_status);
                assert(l->data_fault && l->data_tx==l->data_released+1 && !l->leave);
            } else if(failed_http) {
                assert(lease.answer && lease.cleared && lease.syn && lease.http_resolved && !l->data_fault);
                assert(l->data_tx==l->data_released && l->leave_released && l->disconnected && scan.policy_restored);
                if(PROOF("pairbarleaseseriesbad")) {
                    assert(lease.http_status==503 && series.completed==1 && home.connected && !home.disconnect);
                    assert(lease.reset && lease.packets==5 && lease.stopped && l->data_tx==16);
                } else if(PROOF("pairbarleaseseriesstall")) {
                    assert(lease.http_end==NET_HTTP_RESPONSE_TIMEOUT && series.completed==2);
                    assert(!lease.http_status && lease.reset && lease.stopped && lease.packets==8 && l->data_tx==22);
                } else if(PROOF("pairbarleasehttpbad"))
                    assert(lease.http_end==NET_HTTP_ANSWER && lease.http_status==503 && lease.reset);
                else if(PROOF("pairbarleasehttpstall"))
                    assert(lease.http_end==NET_HTTP_RESPONSE_TIMEOUT && !lease.http_status && lease.reset);
                else assert(lease.http_end==NET_HTTP_SYN_TIMEOUT && !lease.get && !lease.tcp_rx && !lease.reset);
            } else if(failed_dns) {
                bool arp=PROOF("pairbarleasearp");
                assert(!lease.answer && lease.cleared && lease.arp==1 && lease.resolved!=arp);
                assert(lease.queries==(arp?0:3) && l->data_tx==l->data_released);
                assert(lease.dns_end==(arp?NET_DNS_ARP_WAIT_LIMIT:NET_DNS_QUERY_WAIT_LIMIT));
                assert(l->leave_released && l->disconnected && scan.policy_restored);
            } else if(pump_abandoned)assert(PROOF("pairbarleasestall"));
            else if(l->blocked_stage) {
                assert(l->blocked_stage==8 && !l->data_tx && l->data_fault);
            } else if(PROOF("pairbarleasetimeout"))assert(l->data_tx==1 && !l->data_released);
            else {
                assert(lease.cleared && l->data_tx==2 && l->data_released==2 && !lease.ack);
                if(PROOF("pairbarleasereplay"))assert(lease.offer==1 && lease.received==1);
                else assert(!lease.offer && lease.discover==2 && lease.received==PROOF("pairbarleasewrong"));
            }
        } else if(ok) {
            assert(l->m2==1 && l->m2_released && l->m3 && l->verified && l->proof_step==11);
            assert(l->installed && l->m4==1 && l->m4_check==4 && l->m4_released && l->active);
            assert(l->m4_queue==l->m2_queue && l->m4_kind==l->m2_kind && l->m4_length+l->station_bytes==l->m2_length);
            bool absent=PROOF("pairbarfourquiet") || PROOF("pairbarfourforeign") || PROOF("pairbarfourcrc");
            assert(l->protected_rx==!absent && l->protected_checked==!absent);
            assert(l->protected_valid==(!absent && !PROOF("pairbarfourmic")));
            assert(l->m4_polls==(l->protected_valid?1:4000));
            bool shared=PROOF("shared") || PROOF("pairshared") || bar_case();
            assert(l->m2_queue==(shared?3:1) && l->done[3]==5u+2*shared+pair_case()+bar_case());
            assert(l->leave_released && l->disconnected && scan.policy_restored && l->finished==7u+pair_case()+bar_case());
            assert(l->ba_sent==pair_case() && !ba_packet && l->freed==l->finished);
            if(PROOF("pairlate") || bar_case())assert(l->m2_polls==2);
            if(bar_case())assert(l->bar_seq==7 && l->bar_sent==1 && l->bar_released &&
                l->ba_reply==5 && l->ba_accepted==32 && l->bar_check==6 &&
                l->bar_advance==PROOF("pairbarwrap"));
            if(pair_case())assert(l->ba_seq==5 && l->ba_check==4 && l->ba_tid==7 && l->ba_window==64);
            assert(l->raw_m3==wire_case() && l->sta_m3==(!wire_case() || PROOF("pairbarwireboth")));
        } else if(l->installed) {
            assert(l->verified && !l->active && !l->protected_valid);
            if(PROOF("pairbarfourrepeat"))assert(l->m4_released && l->repeat_m3);
            else if(PROOF("pairbarfourexit"))assert(l->m4_released && l->peer_exit==0xa0 && l->peer_reason==8);
            else if(PROOF("pairbarfourtimeout"))assert(l->m4 && !l->m4_released && l->m4_polls==4000);
            else {
                assert(!l->m4 && !l->m4_released);
                if(PROOF("pairbarfournone"))assert(!l->m4_check);
                else assert(l->blocked_stage==8 && l->m4_check==
                    (PROOF("pairbarfourchannel")?4:PROOF("pairbarfourbytes")?3:PROOF("pairbarfourqueue")?1:2));
            }
        } else if(wire_case()) {
            assert(l->m2_released && l->bar_released && !l->verified && l->disconnected && scan.policy_restored);
            if(PROOF("pairbarwireconflict"))assert(l->rx_conflict && !l->m3);
            else if(PROOF("pairbarwireexit"))assert(l->peer_exit==0xc0 && l->peer_reason==17 && !l->m3);
            else if(PROOF("pairbarwiremic"))assert(l->m3 && l->proof_error==WPA2_HS_RX_MIC);
            else assert(!l->raw_m3 && !l->sta_m3 && !l->m3 && l->m2_polls==10000);
        } else if(bar_case()) {
            assert(l->ba_sent && l->m2 && !l->verified && !l->bar_released && !outgoing);
            assert(l->published==6u+PROOF("pairbarrepeat") && l->bar_sent==PROOF("pairbarrepeat"));
            unsigned reason=PROOF("pairbarframe")?1:(PROOF("pairbarpeer") || PROOF("pairbaraddr"))?2:
                (PROOF("pairbarcontrol") || PROOF("pairbartraffic") || PROOF("pairbarfragment"))?3:
                (PROOF("pairbaradvance") || PROOF("pairbarchange"))?5:
                (PROOF("pairbarchannel") || PROOF("pairbarrepeat"))?6:4;
            assert(l->bar_check==reason);
        } else if(pair_case()) {
            assert(!l->ba_sent && !l->m2 && !l->m3 && !ba_packet && !outgoing && l->published==4);
            assert(l->blocked_stage==8 || radio_result.refused || !scan.complete);
            unsigned reason=PROOF("pairpeer")?2:PROOF("pairaction")?3:PROOF("pairtoken")?5:
                PROOF("pairpolicy")?6:PROOF("pairwindow")?8:PROOF("pairfragment")?9:
                PROOF("pairrevise")?10:4;
            assert(l->ba_check==reason);
        } else if(PROOF("mic") || PROOF("badkey") || PROOF("replay")) {
            assert(l->m2_released && l->m3 && !l->verified && l->disconnected);
        } else if(PROOF("wrongpeer") || PROOF("timeout")) {
            assert(l->m2 && !l->m3 && !l->verified && l->m2_polls==10000);
        } else assert(l->blocked_stage==8 && !l->m2 && l->published==4);
        printf("PASS BCM4360 %s\n",scenario);
        return 0;
    }
    if(link_case())return check_association();
    if(probe_case())return check_probe_once();
    if(tx_case())return check_held_tx();
    bool twice=IS("rxlive") || IS("rxlivemore");
    bool wrapped=IS("rxwrapfilter") || IS("rxwrapmixed") || IS("rxwraplow") || IS("rxwrap") || IS("rxwraplarge") || IS("rxwrapcross");
    unsigned finish=(model_slots()+16+burst_size()-1)/burst_size()*burst_size();
    bool partial_ok=IS("rxscanparttwice") || IS("rxscanpartial") || IS("rxscanpartretry") || IS("rxscanpartgrow") ||
        IS("rxscanpartgap") || IS("rxscanpartdone");
    bool denied=IS("rxscanpolicydeny") || IS("rxscancipherdeny") || IS("rxscanreadback");
    bool scanned=(focus_case() && !IS("rxscanfocusabort")) || partial_ok || denied || IS("rxscannoauth") || IS("rxscandense") || IS("rxscannosupp") || IS("rxscanmutedpc") || IS("rxscanmuteentry") || IS("rxscanwake") || IS("rxscanband") || IS("rxscanfilter") || IS("rxscansparse") || IS("rxscan") || IS("rxscannoevent") || IS("rxscanskip");
    bool rx_success=IS("rxringdirect") || IS("rxringretry") || scanned || wrapped || twice || discovery_case() || IS("rxok") || IS("rxholes") || IS("rxpad") || IS("rxburst") ||
        IS("rxfcs") || IS("rxtruncated");
    assert(!maps && (passed && retired)==(IS("ok") || IS("batch") || IS("attach") || IS("airbase") || rx_success));
    assert(!watching);
    if(rx_mode) {
        bool expected=rx_success || (scan_case() && !IS("rxscannohome")) || wrap_case() || live_case() || IS("rxquiet") || IS("rxempty") || IS("rxbadindex") ||
            IS("rxerror") || IS("rxstuck") || IS("rxdenied") || IS("rxlength") ||
            IS("rxrewind") || IS("rxmacdrift") || IS("rxlatebad");
        assert(grants==expected && exposed==expected && frees==2-grants && !(cfg[1]&MASTER));
        assert(!grants || radio_result.fenced);
        if(IS("rxringdirect") || IS("rxringretry")) {
            unsigned retries=IS("rxringretry")?2:0;
            assert(radio_result.ring_live==6 && radio_result.ring_prior==retries && radio_result.ring_heads==15);
            assert(radio_result.ring_count==6+retries && radio_result.ring_frees==6+retries);
        }
        if(IS("rxringalias") || IS("rxringreceive") || IS("rxringshort") || IS("rxringdirty"))
            assert(!grants && radio_result.rx_gate==3 && radio_result.ring_heads!=15);
        if(IS("rxringfreed"))assert(!grants && radio_result.rx_gate==2 && radio_result.tx_fault==1);
        if(IS("rxstuck"))assert(!radio_result.stopped && !stops && detaches==1);
        if(IS("rxholes"))assert(radio_result.aux_holes==0x3c && radio_result.aux_ones==0x3c);
        if(IS("rxholewrite"))assert(radio_result.aux_writes==0x20);
        if(IS("rxholedrift"))assert(radio_result.aux_changed==8);
        if(IS("rxholepci"))assert(radio_result.pcie_status==8);
        bool drift=IS("rxscanread") || IS("rxscanmac") || IS("rxwrapwake") || IS("rxmacdrift") || IS("rxwrapmac") || IS("rxwrapinherited");
        if(drift)assert(!radio_result.filter_restored && !stops && detaches==1);
        if(IS("rxscanabort") || IS("rxscanheld")) {
            assert(!scan.complete && scan.delta==MAC_WAKE && !radio_result.filter_restored);
            assert(radio_result.mac_after==0xc4020403 && stops==1 && radio_result.refused);
            assert(!radio_result.active && radio_result.rx_maps==radio_result.unmaps);
        } else if(grants && !IS("rxstuck") && !drift)
            assert(radio_result.filter_restored && radio_result.mac_before==radio_result.mac_after);
        if(IS("rxlatebad"))assert(radio_result.checked_frames==7 && !radio_result.received);
        if(IS("rxquiet"))assert(radio_result.polls==8000 && radio_result.tsf_delta==800000);
        if(scan_case()) {
            if(IS("rxscannohome")) {
                assert(!scans && !grants && !radio_result.attempted && !radio_result.active);
                printf("PASS BCM4360 %s\n",scenario);
                return 0;
            }
            assert(radio_result.fenced && !radio_result.tx_maps);
            assert(scans==(unsigned)focus_case()+!(IS("rxscandenied") || IS("rxscanactive") || IS("rxscanwatch")));
            for(unsigned i=0;i<sizeof scan.data/sizeof *scan.data;i++)assert(!scan.data[i] && !focused.data[i]);
            for(unsigned i=0;i<6;i++)assert(!scan.station[i]);
            if(focus_case()) {
                assert(focused.complete && focused.partials==1 && focused.home_reads==2 && focused.visits==2);
                assert(binding.ready==(IS("rxscanfocus") || IS("rxscanfocusecho") || IS("rxscanfocusunsupported")));
                if(binding.ready)assert(scan.station_ready==7 && scan.station_samples==3 && scan.live_peer);
                if(IS("rxscanfocusdirty"))assert(scan.live_peer && !binding.ready);
                for(unsigned j=0;j<sizeof live_join;j++)assert(!((uint8_t *)&live_join)[j]);
                assert(binding.conflict==IS("rxscanfocusconflict"));
                if(IS("rxscanfocusecho"))assert(binding.echoes==1 && networks.count==1);
                if(IS("rxscanfocusabort"))assert(!scan.complete && !scan.probes && !networks.published);
                if(IS("rxscanfocusbad"))assert(!binding.parsed);
                assert(scan.tx_empty_before==15 && scan.tx_min_bytes==4096);
                assert(scan.tx_empty_after==(IS("rxscanfocusdirty")?7u:15u));
                if(IS("rxscanfocusmac"))assert(scan.station_ready==1);
                if(IS("rxscanfocusunsupported"))assert(!scan.station_error && scan.station_sources==4);
                if(IS("rxscanfocusecho"))assert(scan.station_sources==7);
                if(IS("rxscanfocus"))assert(scan.station_sources==15);
            }
            if(IS("rxscanmuteheld")) {
                assert(scan.tx_paused==15 && scan.tx_stops==4 && !scan.tx_resumes && !scan.complete);
            } else if(!strncmp(scenario,"rxscanmute",10) && !scanned) {
                assert(!scan.tx_paused && !scan.tx_stops && !scan.tx_resumes && scan.tx_offset);
                assert(radio_result.refused==BAD_QUEUE && radio_result.detail==scan.tx_offset);
            }
            if(scanned) {
                if(IS("rxscanwake") || IS("rxscanmutedpc") || IS("rxscanmuteentry")) {
                    assert(scan.tx_seen==15 && !scan.tx_paused && scan.tx_stops==4 && scan.tx_resumes==4);
                    assert(scan.tx_repeats==IS("rxscanwake") && scan.tx_offset==0x280);
                    assert(scan.tx_wanted==scan.tx_after && (scan.tx_before^scan.tx_after)==2);
                }
                if(wake_case()) {
                    assert(scan.start_mac==0xc4020403 && scan.transitions==3 && !scan.delta);
                    assert(scan.changed==(MAC_WAKE|MAC_GMODE) && scan.hw_channel==6 && !scan.scan_channel);
                    assert(scan.refreshes==(IS("rxscanband")?3:1));
                    assert(radio_result.filter_refreshes==(IS("rxscanwake")?2:0));
                } else assert(scan.refreshes==(IS("rxscanfilter")?10:0));
                unsigned polls=partial_ok?5:4;
                if(IS("rxscanparttwice"))polls=6;
                if(IS("rxscanpartgap") || IS("rxscanpartretry") || IS("rxscanpartgrow"))polls=7;
                assert(scan.complete && scan.passive==1 && scan.visits==2 && scan.polls==polls);
                assert(scan.events==(unsigned)!IS("rxscannoevent")+IS("rxscanpartdone")+IS("rxscanparttwice"));
                assert(scan.partials==(unsigned)partial_ok+IS("rxscanparttwice") && scan.status==(partial_ok && !IS("rxscanpartdone")?8u:0));
                assert(scan.fetches==(IS("rxscanpartretry") || IS("rxscanpartgrow")?3u:1));
                assert(scan.capacity==(IS("rxscanpartgrow")?65536u:16384));
                assert(scan.probes==3 && scan.readable==(IS("rxscannosupp")?3u:IS("rxscannoauth")?5u:7));
                if(IS("rxscannoauth"))assert(!policy_writes && !idle_reads && !scan.policy_step);
                else {
                    assert(scan.policy_restored && !scan.restore_error && idle_reads==2);
                    assert(auth_mask==0x40 && wsec_mask==2 && policy_writes==(IS("rxscanpolicydeny")?3u:4u));
                    assert(scan.policy_verified==!denied && !!scan.policy_error==denied);
                }
                assert(scan.supp_error==(IS("rxscannosupp")?(unsigned)-23:0));
                assert(networks.published && networks.verified && networks.removed);
                assert(scan.visits_low==1 && networks.psk==networks.count);
                if(IS("rxscanfocusecho"))assert(!networks.low && networks.high==1);
                else if(IS("rxscandense")) {
                    assert(networks.count==64 && networks.rejected==2 && networks.channels==2);
                    assert(networks.stale==1 && networks.unlisted==1 && !networks.excess && !networks.invalid);
                    assert(networks.pages==3 && networks.first_low==23 && networks.first_high==1);
                    assert(networks.first_psk==24 && networks.low==48 && networks.high==16);
                } else {
                    assert(networks.low==1 && networks.high==!IS("rxscanskip") && networks.channels==networks.count);
                    assert(networks.rejected==IS("rxscanskip") && networks.rejected==networks.invalid);
                }
                /* The final channel poll closes RX before the next deferred
                 * call, even if a burst arrived in the preceding delay. */
                unsigned rounds=((polls-1+(focus_case()?5:0))*256-1)/80;
                assert(radio_result.refilled==rounds*burst_size() && radio_result.recycled==(rounds-1)*burst_size());
                assert(radio_result.unmaps==256+radio_result.refilled && radio_result.beacon_fcs==8);
                assert(radio_result.first_count==burst_size() && radio_result.rounds==rounds);
            } else assert(!networks.published);
            if(IS("rxscanlinked"))assert(idle_reads==1 && !policy_writes && !scan.complete);
            if(IS("rxscanrelink"))assert(idle_reads==2 && !scan.policy_restored && !scan.complete);
            if(IS("rxscanpolicytx"))assert(policy_writes==1 && radio_result.refused && !scan.complete);
            if(IS("rxscanrestore"))assert(policy_writes==4 && scan.restore_error && !scan.policy_restored && auth_mask==0x40);
            if(IS("rxscanpartaway") || IS("rxscanpartfail") || IS("rxscanerror"))assert(!scan.fetches);
            if(IS("rxscanpartfail") || IS("rxscanpartlate"))assert(scan.status==4 && !scan.probes);
            if(IS("rxscanquerytx"))assert(scan.probes==1 && !scan.tx_stops && radio_result.refused);
            if(IS("rxscanshort"))assert(scan.fetches==3 && scan.capacity==65536 && !scan.probes);
            if(IS("rxscanneverready"))assert(scan.fetches==9 && scan.retries==8 && !scan.probes);
            if(IS("rxscanwatch"))assert(radio_result.timed_out && !stops);
            if(stalled_scan() || IS("rxscantimeout"))assert(!scan.complete && radio_result.elapsed_us>=15000000);
            printf("PASS BCM4360 %s\n",scenario);
            return 0;
        }
        if(rx_success) {
            unsigned count=IS("rxburst") || discovery_case() || twice || wrapped?8:1;
            if(count==8)assert(radio_result.irq_polled && radio_result.irq_claimed==!IS("rxunclaimed") &&
                   radio_result.irq_deferred==radio_result.irq_claimed);
            assert(radio_result.completed==(wrapped?finish:twice?16:count) && radio_result.checked_frames==count);
            assert(radio_result.beacons==(IS("rxtruncated")?0:count));
            assert(radio_result.beacon_fcs==(IS("rxtruncated") || IS("rxfcs")?0:count));
        }
        for(unsigned i=0;i<sizeof discovery;i++)assert(!((uint8_t *)&discovery)[i]);
        for(unsigned i=0;i<sizeof saved_rx;i++)assert(!((uint8_t *)&saved_rx)[i]);
        assert(!cached && !servicing && !firing);
        unsigned refreshes=IS("rxwrapfilter")?periodic_calls:IS("rxwrapmixed")?(periodic_calls+1)/2:0;
        assert(radio_result.filter_refreshes==refreshes);
        if(wrapped) {
            assert(radio_result.timer_mac==radio_result.mac_listen);
            assert(radio_result.timer_return==((IS("rxwrapfilter") || (IS("rxwrapmixed") && (periodic_calls&1)))?
                radio_result.mac_before:radio_result.mac_listen));
            assert(radio_result.ring_slots==model_slots() && radio_result.refilled==finish);
            assert(radio_result.consumed==radio_result.completed && radio_result.live_tail==ring_pa+16*((256+finish)%model_slots()));
            assert(radio_result.recycled==radio_result.consumed-burst_size() && radio_result.cached_peak<=2*burst_size());
            assert(one_shots==1 && periodic_calls>1 && radio_result.timer_calls==1+periodic_calls);
            assert(radio_result.timer_requests==periodic_calls && radio_result.timer_repeats==periodic_calls);
            assert(radio_result.timer_refilled>=model_slots()-256);
            assert(radio_result.refill_requests==radio_result.rounds);
        } else if(wrap_case()) {
            assert(radio_result.stopped && radio_result.fenced && !networks.published);
            if(IS("rxwrapmute"))assert(radio_result.refused==BAD_QUEUE && radio_result.detail==0x240);
            if(IS("rxwrapstall"))assert(radio_result.timed_out && !stops && detaches==1);
            if(IS("rxwrapinherited") || IS("rxwrapqueue") || IS("rxwrapadvance") || IS("rxwrapstale") || IS("rxwraphigh") ||
               IS("rxwraphalf") || IS("rxwrapsecond") || IS("rxwrapdrift") || IS("rxwrapdesc") || IS("rxwrapmac")) {
                assert(radio_result.refused && radio_result.refilled<256 && periodic_calls==1);
                assert(radio_result.timer_requests==1u+IS("rxwrapsecond")-IS("rxwraphalf"));
                assert(radio_result.timer_repeats==(IS("rxwrapinherited") || IS("rxwrapsecond") || IS("rxwrapdrift") || IS("rxwrapdesc") || IS("rxwrapmac")));
            }
            if(IS("rxwrapnoend") || IS("rxwrapwrong"))assert(radio_result.refilled==248);
            if(IS("rxwrapalias"))assert(radio_result.refilled==256);
            if(IS("rxwraprewind"))assert(radio_result.refilled==512 && !radio_result.completed);
        }
        if(twice) {
            assert(radio_result.rounds==2 && radio_result.consumed==16 && radio_result.refilled==16);
            assert(radio_result.first_refill==8 && radio_result.first_count==8 && radio_result.processed==16);
            assert(radio_result.service_gate==6 && radio_result.dpc_calls==(IS("rxlivemore")?3:2));
            assert(radio_result.live_tail==radio_result.requested+256 && radio_result.rx_maps==272);
        } else if(live_case()) {
            assert(!radio_result.refilled && !radio_result.rounds && radio_result.stopped && radio_result.refused);
            if(IS("rxlivetimeout") || IS("rxlivewatch"))assert(!stops && radio_result.timed_out && detaches==1);
        }
        if(discovery_case() || twice || wrapped) {
            assert(networks.published && networks.verified && networks.removed);
            assert(networks.count==(IS("rxlist")?2:1) && networks.rsn==networks.count);
            assert(networks.decoded==(IS("rxchannel")?4:8) && networks.rejected==8-networks.decoded);
            assert(networks.visible==(IS("rxhidden")?0:networks.count));
            assert(networks.conflicts==IS("rxconflict") && networks.psk==networks.visible-networks.conflicts);
        } else assert(!networks.published && (live_case() || wrap_case() || !networks.decoded));
        if(rx_success)assert(radio_result.nonempty && radio_result.stopped &&
            radio_result.received && radio_result.unmaps==256+radio_result.refilled && !radio_result.allocated);
        printf("PASS BCM4360 %s\n",scenario);
        return 0;
    }
    if(IS("noirq") || IS("board") || IS("profile") || IS("cycle"))assert(!calls && !writes);
    else {
        assert(!(cfg[1]&MASTER));
        if(IS("busy"))assert(!retired && !calls && delays==2000);
        else if(IS("partial") || IS("silicon") || IS("legacy") || IS("truncated") || IS("oldcore"))assert(!calls && retired);
        else {
            unsigned expected=1+(probe_passed && !IS("attach") && !IS("changed"));
            bool timeout=IS("spin") || IS("delay") || IS("poll") || IS("deadline");
            assert(calls==expected && detaches==expected-IS("failure")-timeout && frees==expected);
            assert(starts==expected-1 && stops==starts-timeout);
            if(timeout) {
                assert(radio_result.timed_out && radio_result.step==9 && radio_result.active==1);
                assert(!timers && !controller && !starting && !stopping && !bus && !result);
                if(IS("poll"))assert(radio_result.callbacks==4000000);
                if(IS("deadline"))assert(radio_result.callbacks==256);
            }
            if(IS("ok") || IS("batch")) {
                unsigned count=IS("batch")?64:1;
                assert(radio_result.held==1 && radio_result.verified==count && radio_result.rx_index==0);
                assert(radio_result.powered && radio_result.up && radio_result.init_calls==1);
                assert(radio_result.rx_maps==count && radio_result.unmaps==count && radio_result.staged==count);
                assert(!radio_result.packets && !radio_result.allocated && !radio_result.timers);
                assert(radio_result.milestones==(IS("batch")?0xbff6:0xa1f6) && radio_result.object_writes==1);
                assert(radio_result.ring_valid && radio_result.reclaimed==1 && radio_result.channels==34);
            }
            assert(retired!=IS("restore"));
            assert(air_result.reclaimed==1 && air_result.timers==0 && timers==NULL);
            assert(cfg[0x70/4]==0 && cfg[0xac/4]==0x10 && translated==expected);
            if(IS("capability") || IS("unlisted") || IS("unaligned"))assert(rejected==1);
            if(IS("master"))assert(air_result.refused==BAD_CFG && config_refused==4);
        }
        if(!IS("restore"))assert(cfg[WINDOW/4]==COMMON+4096);
    }
    printf("PASS BCM4360 %s\n",scenario);
}
