/* Exercise the Air supervisor against a local keyboard and a synchronous
 * provider. The xHCI stack fixture separately owns the full packet path. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <srvros/desktop_session.h>
#include <srvros/initramfs.h>
#include <srvros/wpa2_crypto.h>
#include <srvros/edimax_home.h>

struct wifi_desktop_capture { int64_t pid; };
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
static void console_set_framebuffer_muted(bool muted) {assert(!muted);}
static void console_write(const char *text) {assert(!strstr(text,"fixture"));}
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
static bool xhci_wifi_desktop5_return_safe(void) {return started!=0;}
static void xhci_wifi_desktop5_print_hold(void) {assert(false);}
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
static bool xhci_wifi_home_run(void *ctx,bool (*start)(void *),bool (*running)(void *),const uint8_t key[32]) {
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
    assert(!*input && started==1 && waited==1 && offline==2);
    puts("Air Home Wi-Fi PASS hidden entry, invalid input, offline fallback and key lifetime");
}
