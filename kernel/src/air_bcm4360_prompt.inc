/* Local-only credential input after the board and attach checkpoints.
 * Never poll the serial monitor or expose text to the boot logger. */
#include <srvros/air_home_network.h>
#ifdef SRVROS_AIR71_WPA
#include "console_local.h"
#endif
#include <srvros/wpa2_crypto.h>
#include <srvros/wpa2_nonce.h>

static void bcm_forget(void *p,size_t size) {
    volatile uint8_t *v=p;
    while(size--)*v++=0;
}

static bool bcm_local_prompt(uint8_t pmk[32],uint8_t nonce[32],bool handshake_only,bool interactive) {
    bcm_forget(pmk,32);bcm_forget(nonce,32);
    if(!xhci_keyboard_count())return false;
    char c=0;
    while(keyboard_try_read_char(&c)) {}
    console_clear();
    console_write("SrvrOS   |   Built-in Wi-Fi   |   WPA2 peer check\n\n");
#ifdef SRVROS_AIR71_WPA
    console_write("Confirm this is your network. If unsure, press Return to skip.\nNetwork   ");
    if(!console_local_label(AIR_HOME_SSID,AIR_HOME_SSID_SIZE))return false;
    console_write("\nEnter the Wi-Fi password and press Return.\n");
#else
    console_write("Enter the password for " AIR_HOME_SSID " and press Return.\n");
#endif
    console_write(
                  "Input is hidden. Use the US keyboard layout. The password is never saved.\n"
                  "An empty Return skips this test. The prompt closes after two minutes.\n\n"
                  "1. Leave power and the workspace drive connected.\n");
#ifdef SRVROS_AIR61_WIFI
    if(interactive)console_write(
        "2. In Settings > Wi-Fi, connect. Wait for Connected, then drag Settings for 8 seconds.\n"
        "3. Press Ctrl+Alt+G once for local gateway traffic. Watch the top bar.\n"
        "4. While Pinging, drag for 10 seconds, pause 5 seconds, drag for 10 seconds.\n"
        "5. Wait for Ping OK or failure (up to 90 seconds). Stay connected.\n"
        "6. Drag for 8 seconds, idle 30 seconds, then Ctrl+Alt+Esc for Ubuntu.\n\nPassword: ");
#else
    if(interactive)console_write(
        "2. In Settings select the network and click Connect. Move the pointer in circles.\n"
        "3. When Connected, click Disconnect. Wait for Disconnected, then reconnect.\n"
        "4. Drag Settings while connecting. Once Connected, leave Wi-Fi on and choose\n"
        "   SrvrOS > Return to console. Note any pauses. Ubuntu will restart.\n\nPassword: ");
#endif
    else {
        console_write(handshake_only ?
#ifdef SRVROS_AIR71_ENDURANCE
#ifdef SRVROS_AIR71_GATEWAY
                      "   Only the verified gateway can receive ARP replies.\n"
#endif
                      "2. Wait for two connections and three example.com GETs each.\n   Allow four minutes after input before restarting if stalled.\n   Local link loss is simulated. Leave the router on. Enter once.\n" :
#elif defined(SRVROS_AIR71_WORKER)
                      "2. Wait for two connections and three example.com GETs each.\n   Local link loss is simulated. Leave the router on. Enter once.\n" :
#elif defined(SRVROS_AIR71_HTTP)
                      "2. The Air checks DHCP, gateway, DNS and HTTP (example.com), then restarts.\n" :
#elif defined(SRVROS_AIR71_DHCP)
                      "2. The Air requests an IP address using encrypted DHCP, disconnects and restarts.\n" :
#else
                      "2. The Air checks WPA2 without IP traffic, disconnects and restarts.\n" :
#endif
                      "2. The Air tests WPA2, DHCP, DNS and HTTP, disconnects and restarts.\n");
        console_write("3. Sign in to Ubuntu for the result. If it stops after the prompt,\n"
                      "   photograph the last test line and restart manually.\n\nPassword: ");
    }
#ifdef SRVROS_AIR71_WPA
    if(!console_sync())return false;
#else
    console_sync();
#endif
    uint64_t start=timer_monotonic_us(),drops=keyboard_dropped_count();
    uint8_t pass[63]={0};
    unsigned n=0;
    bool invalid=false,ok=false;
    while(timer_monotonic_us()-start<120000000) {
        if(!keyboard_try_read_char(&c)) { scheduler_yield();continue; }
        if(c=='\r' || c=='\n') {
            if(drops!=keyboard_dropped_count())invalid=true;
            if(!invalid && !n)break;
            if(!invalid && n>=8) {
                ok=wpa2_nonce_generate(nonce) &&
                   wpa2_psk_pmk(pass,n,(const uint8_t *)AIR_HOME_SSID,AIR_HOME_SSID_SIZE,pmk);
                break;
            }
            bcm_forget(pass,sizeof pass);
            n=0;invalid=false;drops=keyboard_dropped_count();
            console_write("\nUse 8 to 63 printable characters. Empty Return skips.\nPassword: ");
            console_sync();
        } else if(c==8 || c==127) {
            if(n)pass[--n]=0;
        } else if(c>=32 && c<=126 && n<sizeof pass)pass[n++]=(uint8_t)c;
        else invalid=true;
    }
    bcm_forget(&c,sizeof c);
    bcm_forget(pass,sizeof pass);
    if(!ok) { bcm_forget(pmk,32);bcm_forget(nonce,32); }
    console_clear();
    return ok;
}
