/* Exercise the Air supervisor against a local keyboard and a synchronous
 * provider. The xHCI stack fixture separately owns the full packet path. */
#include <assert.h>
#include <srvros/wifi_abi.h>
#include <srvros/edimax_home.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <srvros/desktop_session.h>
#include <srvros/initramfs.h>
#include <srvros/wpa2_crypto.h>
#include <srvros/edimax_home.h>

struct wifi_desktop_capture { int64_t pid; bool surprise; };
static const char *input;
static bool available;
static unsigned offline,started,waited;
static uint8_t expected[32];
static const uint8_t *borrowed;
static bool keyboard_try_read_char(char *out) {
    assert(*input);
    *out=*input++;
    return true;
}
static uint64_t keyboard_dropped_count(void) {return 0;}
static void scheduler_yield(void) {assert(false);}
static bool quiet;
static void console_set_framebuffer_muted(bool muted) {quiet=muted;}
static unsigned prompts, replug_prompts, invites, checkpoints;
static void console_write(const char *text) {
    assert(!strstr(text,"fixture"));
    if(strstr(text,"Edimax HTTP and USB test") || strstr(text,"Edimax live unplug test")) {
        assert(!quiet && strstr(text,"five seconds") && strstr(text,"Empty Return") && strstr(text,"Input is hidden"));
        replug_prompts++;
    }
    if(!strncmp(text,"UNPLUG EDIMAX NOW",17))invites++;
    if(strstr(text,"SrvrOS Home")) {
        assert(!quiet && strstr(text,"Input is hidden") && strstr(text,"US keyboard"));
        assert(strstr(text,"select " EDIMAX_HOME_SSID) && strstr(text,"Wait for Connected"));
        assert(strstr(text,"Wait for Disconnected") && strstr(text,"reconnects automatically") && strstr(text,"Click Connect again"));
        assert(strstr(text,"Ctrl+Option+Esc") && strstr(text,"type reboot") && strstr(text,"Password: "));
        prompts++;
    }
}
static void console_printf(const char *fmt,...) {assert(!strstr(fmt,"fixture") && !strstr(fmt,"%s"));}
static void console_clear(void) {}
static bool console_sync(void) {return true;}
const struct initramfs_file *initramfs_find(const char *path) {
    static const struct initramfs_file fw={.data=(const uint8_t *)"fw",.size=2};
    assert(!strcmp(path,"/firmware/mt7610e.bin"));
    return &fw;
}
static bool xhci_wifi_home_ready(void) {return available;}
static bool xhci_wifi_home_firmware(const uint8_t *image,uint64_t n) {return n==2 && !memcmp(image,"fw",2);}
static bool xhci_wifi_cal5_cleanup_enable(void) {return true;}
static bool xhci_wifi_cal5_prime_enable(void) {return true;}
static bool xhci_wifi_cal5_survey_enable(void) {return true;}
static bool xhci_wifi_join5_radio_enable(void) {return true;}
static unsigned fault, saves, unmounts, captures;
static bool workspace_active(void) {return fault!=1;}
static bool workspace_log_start_cal5_capture(void) {return fault!=2;}
static bool workspace_log_quiesce(unsigned ms) {assert(ms==5000);return fault!=3;}
static bool scheduler_io_active(void) {return fault==4;}
static bool workspace_log_stop(void) {assert(!quiet);saves++;return fault!=5;}
static bool workspace_unmount(void) {assert(saves);unmounts++;return fault!=6;}
static bool xhci_wifi_desktop5_return_safe(void) {return started && fault!=7 && fault!=8;}
static int air_wifi_snapshot(struct srv_wifi_snapshot *s) {
    *s=(struct srv_wifi_snapshot){.owner=1,.generation=1,.adapter_count=1,.count=1,
        .flags=SRV_WIFI_CONTROL|SRV_WIFI_READY,.row={{.channel=161,.name=EDIMAX_HOME_SSID,
        .flags=SRV_WIFI_ROW_SELECTABLE}}};
    if(fault==9)s->row[0].name[0]='?';
    if(fault==10)s->row[0].flags=0;
    return SRV_WIFI_OK;
}
static bool xhci_wifi_capture_desktop_reconnect5(void *ctx,bool (*begin)(void *),bool (*running)(void *)){
    assert(quiet);
    captures++;
    if(fault!=8)assert(begin(ctx) && !running(ctx));
    return false;
}
static bool home_attached,close_failed,display_blocked,presenter_busy;
static unsigned stop_step;
static bool display_present_end_terminal(uint64_t pid) {assert(pid==41 && !stop_step);stop_step=1;return true;}
static bool intel_air_desktop_close(void) {assert(stop_step==1 && home_attached);stop_step=2;return !close_failed;}
static bool display_present_handoff_idle(void) {return !presenter_busy;}
static bool display_access_allowed(void) {return !display_blocked;}
static void console_emergency(void) {
    assert((!stop_step || stop_step==2) && !home_attached && !display_blocked && !presenter_busy);
    stop_step=3;
}
static void xhci_wifi_desktop5_print_hold(void) {assert(stop_step==3);stop_step=4;}
static void console_flush(void) {assert(stop_step==4);stop_step=5;}
static void halt_forever(void) {assert(false);}
static bool wifi_desktop_running(void *context) {return ((struct wifi_desktop_capture *)context)->pid==41;}
static void erased(void) {
    for(unsigned i=0;i<32;i++) assert(!borrowed[i]);
}
static bool process_run_elf_args(const char *path,const char *args) {
    assert(!strcmp(path,"/fat/bin/deskd") && !strcmp(args,"--home-wifi-radio"));
    erased();
    offline++;
    return true;
}
static int64_t process_spawn_background_elf_args_quiet(const char *path,const char *args) {
    if(!strcmp(path,"/init")){
        assert(!strcmp(args,"--air-edimax-surprise /work/srvros-work/Logs/session-0123456789abcdef-00") || !strcmp(args,"--air-edimax-replug /work/srvros-work/Logs/session-0123456789abcdef-00"));
        return 41;
    }
    assert(!strcmp(path,"/fat/bin/deskd") && !strcmp(args,"--home-wifi"));
    started++;
    return 41;
}
static int64_t process_wait(uint64_t pid,uint64_t *status,bool nohang) {
    assert(!nohang && pid==41);
    erased();
    waited++;
    *status=0;
    return 41;
}
static bool mock_home(void *ctx,bool (*start)(void *),bool (*running)(void *),const uint8_t key[32]) {
    assert(key==borrowed && !memcmp(key,expected,32));
    return start(ctx) && running(ctx);
}
bool desktop_home_session_run(void) {offline++;return true;}
bool desktop_home_session_managed(bool (*run)(void *),void *context) {
    borrowed=context;
    assert(run(context));
    erased();
    borrowed=NULL;
    return true;
}
static const char *workspace_log_directory(void){return "/work/srvros-work/Logs/session-0123456789abcdef-00";}
static bool workspace_log_wifi_replug_checkpoint(void){checkpoints++;return fault!=9;}
static bool xhci_wifi_home_replug(void *ctx,bool (*start)(void *),bool (*running)(void *),
                                  bool (*checkpoint)(void),void (*prompt)(void),const uint8_t key[32]){
    assert(quiet && !memcmp(key,expected,32));
    borrowed=key;
    assert(start(ctx) && running(ctx));
    if(fault==7)return false;
    prompt();
    return checkpoint();
}
static bool xhci_wifi_home_run(void *ctx,bool (*start)(void *),bool (*running)(void *),
                               bool (*checkpoint)(void),void (*prompt)(void),const uint8_t key[32]) {
    if(prompt)return xhci_wifi_home_replug(ctx,start,running,checkpoint,prompt,key);
    assert(checkpoint==workspace_log_wifi_replug_checkpoint);
    return mock_home(ctx,start,running,key);
}
static unsigned irq_stops;
static void air_wifi_disable_interrupts(void) {irq_stops++;}
#include "../kernel/src/air_home_wifi.inc"

int main(void) {
    input="\n";
    air_wifi_session();
    assert(offline==1 && !started);
    input="fixture1\n";
    air_wifi_session();
    assert(offline==2 && !started);
    available=true;
    assert(wpa2_psk_pmk((const uint8_t *)"fixture1",8,(const uint8_t *)EDIMAX_HOME_SSID,
                        EDIMAX_HOME_SSID_SIZE,expected));
    input="short\nfixture1\t\n"
          "0123456789012345678901234567890123456789012345678901234567890123\n"
          "fixtureX\b1\r";
    air_wifi_session();
    assert(!*input && started==1 && waited==1 && offline==2 && prompts==3);
    for(unsigned fault=0;fault<5;fault++){
        stop_step=0;home_attached=fault!=4;
        close_failed=fault==1;display_blocked=fault==2;presenter_busy=fault==3;
        bool shown=air_wifi_stop_screen(41);
        assert(shown==(!fault || fault==4) && home_attached==close_failed);
        assert(stop_step==(shown?5u:2u));
    }
    for(fault=0;fault<=11;fault++) {
        saves=unmounts=captures=0;
        bool returned=air_wifi_auto(fault!=11);
        assert(returned==(!fault || fault==3 || fault>=8));
        assert(saves==(!fault || (fault>=3 && fault!=4 && fault!=7)));
        assert(unmounts==(saves && fault!=5));
        assert(captures==(!fault || (fault>=4 && fault!=11)));
        struct air_wifi_probe probe={0};
        assert(air_wifi_check_row(&probe) && probe.published && probe.visible==(fault!=9 && fault!=10));
        assert(!quiet && started==1 && offline==2 && prompts==3);
    }
    stop_step=0;home_attached=presenter_busy=display_blocked=false;
    for(unsigned n=0;n<5;n++){
        fault=n==1?7:n==2?9:0;
        input=n==3?"\n":"fixture1\n";
        saves=unmounts=waited=invites=checkpoints=0;
        assert(air_http_trial(n==4)==(n!=1));
        assert(!quiet && saves==(n!=1) && unmounts==saves && waited==(n==0 || n==2 || n==4));
        assert(invites==waited && checkpoints==waited && replug_prompts==n+1);
        borrowed=NULL;
    }
    assert(irq_stops==1);
    puts("Air HTTP PASS local prompt, checkpoint, child retirement, key erasure, cancellation and USB hold");
    puts("Air automatic Wi-Fi PASS discovery, early refusal, USB hold, save and unmount gates");
    puts("Air stop screen PASS presenter release, panel handback, blocked access and firmware fallback");
    puts("Air Home Wi-Fi PASS hidden entry, invalid input, offline fallback and key lifetime");
}
