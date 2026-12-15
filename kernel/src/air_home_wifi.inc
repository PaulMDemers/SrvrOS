/* Air Home has no persistent secret store. Read from the local keyboard
 * before starting any desktop clients. Never use the serial/monitor reader. */
#include <srvros/edimax_home.h>
#include <srvros/wpa2_crypto.h>

static void air_wifi_erase(void *bytes,size_t n) {
    volatile uint8_t *p=bytes;
    while(n--) *p++=0;
}

static bool air_wifi_prompt(uint8_t pmk[32],bool replug,bool surprise) {
    console_set_framebuffer_muted(false);
    console_clear();
    if(surprise)console_write(
        "SrvrOS   |   Edimax live unplug test\n\n"
        "Enter the Wi-Fi password for " EDIMAX_HOME_SSID " using the US keyboard. Input is hidden.\n"
        "Empty Return skips the test. The password is not saved.\n\n"
        "1. Wait for the full-screen unplug prompt during gateway pings.\n"
        "2. Remove only the Edimax. Wait five seconds and reinsert in the same port.\n"
        "3. Leave the workspace drive attached. Recovery and HTTP verification are automatic.\n"
        "4. Sign in to Ubuntu for results. Photograph any stop screen.\n\nPassword: ");
    else if(replug)console_write(
        "SrvrOS   |   Edimax HTTP and USB test\n\n"
        "Enter the Wi-Fi password for " EDIMAX_HOME_SSID " using the US keyboard. Input is hidden.\n"
        "Empty Return skips the test. The password is not saved.\n\n"
        "1. Leave both USB devices attached during the HTTP and file checks.\n"
        "2. Wait for UNPLUG EDIMAX NOW. Remove only the Wi-Fi adapter.\n"
        "3. Wait five seconds and reconnect it to the same port within two minutes.\n"
        "4. The test reconnects, checks HTTP and files, saves and returns to Ubuntu.\n"
        "   Sign in to collect the results. Photograph any stop screen.\n\nPassword: ");
    else console_write("SrvrOS Home   |   Edimax USB Wi-Fi\n\n"
                  "Network: " EDIMAX_HOME_SSID "   (WPA2, 5 GHz)\n"
                  "Type your Wi-Fi password and press Return. Input is hidden.\n"
                  "Use the US keyboard layout. The password is not saved.\n"
                  "Press Return on an empty line for offline Home.\n\n"
                  "1. In Settings, select " EDIMAX_HOME_SSID " and click Connect. Wait for Connected.\n"
                  "   Click Disconnect, wait for Disconnected, then select the network again.\n"
                  "   Click Connect again and wait for Connected.\n"
                  "2. Remove only the Edimax while connected. Leave the workspace drive attached.\n"
                  "   Wait five seconds and reinsert in the same port. It reconnects automatically.\n"
                  "3. When Connected returns, click Disconnect. Wait for Disconnected.\n"
                  "   To exit Home, or if a step fails, press Ctrl+Option+Esc.\n"
                  "   Wait for the log to save, then type reboot and press Return.\n"
                  "   If the driver stops, photograph the screen before powering off.\n"
                  "4. Leave both USB devices connected. Sign in to Ubuntu to collect logs.\n\n"
                  "Password: ");
    console_sync();
    for (;;) {
        uint8_t pass[63]={0};
        unsigned length=0;
        uint64_t drops=keyboard_dropped_count();
        bool invalid=false;
        for (;;) {
            char c;
            if(!keyboard_try_read_char(&c)) { scheduler_yield();continue; }
            if(c=='\r' || c=='\n') break;
            if(c=='\b' || c==127) {
                if(length) pass[--length]=0;
            } else if(c>=32 && c<=126 && length<sizeof pass) pass[length++]=(uint8_t)c;
            else invalid=true;
        }
        invalid=invalid || drops!=keyboard_dropped_count();
        bool derived=!invalid && length &&
            wpa2_psk_pmk(pass,length,(const uint8_t *)EDIMAX_HOME_SSID,EDIMAX_HOME_SSID_SIZE,pmk);
        air_wifi_erase(pass,sizeof pass);
        if(derived || (!invalid && !length)) {
            console_clear();
            return derived;
        }
        console_write(replug?"\nUse 8 to 63 printable characters, or empty Return to skip.\nPassword: ":
                              "\nUse 8 to 63 printable characters, or an empty line for offline Home.\nPassword: ");
        console_sync();
    }
}

static bool air_wifi_launch(void *context) {
    struct wifi_desktop_capture *desktop=context;
    desktop->pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd","--home-wifi");
    return desktop->pid>0;
}

/* Terminal path only, with interrupts disabled. Returning the original
 * surface ends presentation, but the Air still excludes console writes
 * until the separate display lease is released. Never run home_close(),
 * its USB summary, or the workspace logger while the controller is held. */
static bool air_wifi_stop_screen(uint64_t pid) {
    if(home_attached) {
        if(!display_present_end_terminal(pid) || !intel_air_desktop_close())return false;
        home_attached=false;
    }
    if(!display_present_handoff_idle() || !display_access_allowed())return false;
    console_emergency();
    console_clear();
    console_write("Wi-Fi STOP. USB ownership retained. Photograph this screen.\n");
    xhci_wifi_desktop5_print_hold();
    console_write("Hold Power OFF, then Power ON for Ubuntu.\n");
    console_flush();
    return true;
}

static bool air_wifi_prepare(void) {
    const struct initramfs_file *fw=initramfs_find("/firmware/mt7610e.bin");
    console_write("air-edimax: starting radio and surveying the network\n");
    console_sync();
    return fw && xhci_wifi_home_ready() &&
        xhci_wifi_home_firmware(fw->data,fw->size) &&
        xhci_wifi_cal5_cleanup_enable() && xhci_wifi_cal5_prime_enable() &&
        xhci_wifi_cal5_survey_enable() && xhci_wifi_join5_radio_enable();
}

/* Inspect the same public row as Settings. Begin always succeeds so the
 * driver can close its window normally even if validation fails. */
struct air_wifi_probe { bool published,visible; };

static bool air_wifi_check_row(void *context) {
    struct air_wifi_probe *probe=context;
    static struct srv_wifi_snapshot cache;
    probe->published=true;
    if(air_wifi_snapshot(&cache)!=SRV_WIFI_OK || !cache.owner || !cache.generation ||
       cache.adapter_count!=1 || cache.count!=1 || cache.flags!=(SRV_WIFI_READY|SRV_WIFI_CONTROL) ||
       cache.row[0].channel!=161 || !(cache.row[0].flags&SRV_WIFI_ROW_SELECTABLE)) return true;
    for(unsigned i=0;i<sizeof EDIMAX_HOME_SSID;i++)
        if(cache.row[0].name[i]!=EDIMAX_HOME_SSID[i]) return true;
    probe->visible=true;
    return true;
}

static bool air_wifi_close_probe(void *context) {
    (void)context;
    return false; /* No Connect command, PMK or IP session. */
}

static bool air_wifi_auto(bool available) {
    console_set_framebuffer_muted(false);
    console_clear();
    console_write("SrvrOS   |   Edimax warm start test\n\n"
                  "Checking Wi-Fi discovery. Leave both USB devices attached.\n"
                  "Results will be saved before returning to Ubuntu.\n");
    console_sync();
    bool logging=workspace_active() && workspace_log_start_cal5_capture();
    bool parked=logging && workspace_log_quiesce(5000);
    struct air_wifi_probe probe={0};
    bool prepared=available && parked && air_wifi_prepare();
    if(prepared) {
        console_set_framebuffer_muted(true);
        /* The two-cycle return value is intentionally false for an early close. */
        (void)xhci_wifi_capture_desktop_reconnect5(&probe,air_wifi_check_row,air_wifi_close_probe);
        console_set_framebuffer_muted(false);
    }
    bool safe=prepared && xhci_wifi_desktop5_return_safe();
    console_printf("air-edimax-auto-result: available=%u parked=%u prepared=%u published=%u visible=%u return_safe=%u\n",
        (uint64_t)available,(uint64_t)parked,(uint64_t)prepared,
        (uint64_t)probe.published,(uint64_t)probe.visible,(uint64_t)safe);
    if((probe.published && !safe) || scheduler_io_active()) {
        console_write("USB ownership retained. No further workspace access.\n");
        return false;
    }
    console_write(probe.visible ? "Network selectable. Saving log.\n" : "Network unavailable. Saving log.\n");
    console_sync();
    bool saved=logging && workspace_log_stop();
    bool unmounted=saved && workspace_unmount();
    console_printf("air-edimax-auto: saved=%u unmounted=%u\n",(uint64_t)saved,(uint64_t)unmounted);
    if(unmounted) console_write("Returning to Ubuntu.\n");
    return unmounted;
}

static bool air_wifi_run(void *context) {
    uint8_t *pmk=context;
    struct wifi_desktop_capture desktop={0};
    bool prepared=air_wifi_prepare();
    bool complete=prepared && xhci_wifi_home_run(&desktop,air_wifi_launch,wifi_desktop_running,
                                                 workspace_log_wifi_replug_checkpoint,NULL,pmk);
    air_wifi_erase(pmk,32);
    bool safe=xhci_wifi_desktop5_return_safe();
    console_printf("air-edimax: prepared=%u launched=%u two_cycles=%u return_safe=%u\n",
        (uint64_t)prepared,(uint64_t)(desktop.pid>0),(uint64_t)complete,(uint64_t)safe);
    if(desktop.pid<=0) {
        console_write("air-edimax: network unavailable, opening offline Home\n");
        return process_run_elf_args("/fat/bin/deskd",prepared ?
            "--home-wifi-discovery" : "--home-wifi-radio");
    }
    if(!safe) {
        /* Keep the USB gate held. No device access or workspace writes. */
        air_wifi_disable_interrupts();
        (void)air_wifi_stop_screen((uint64_t)desktop.pid);
        halt_forever();
    }
    uint64_t status=0;
    return process_wait((uint64_t)desktop.pid,&status,false)==desktop.pid && !status;
}

static void air_wifi_session(void) {
    uint8_t pmk[32]={0};
    if(air_wifi_prompt(pmk,false,false))
        desktop_home_session_managed(air_wifi_run,pmk);
    else
        desktop_home_session_run();
    air_wifi_erase(pmk,sizeof pmk);
}

static bool air_http_launch(void *context) {
    struct wifi_desktop_capture *desktop=context;
    const char *dir=workspace_log_directory();
    char args[128];
    const char *mode=desktop->surprise?"--air-edimax-surprise ":"--air-edimax-replug ";
    unsigned used=0;
    while(*mode)args[used++]=*mode++;
    if(!dir || !*dir)return false;
    while(*dir && used<sizeof args-1)args[used++]=*dir++;
    if(*dir)return false;
    args[used]=0;
    desktop->pid=process_spawn_background_elf_args_quiet("/init",args);
    return desktop->pid>0;
}

static void air_http_progress(const char *text) {
    console_set_framebuffer_muted(false);
    console_clear();
    console_write(text);
    console_sync();
    console_set_framebuffer_muted(true);
}

static void air_http_unplug(void) {
    air_http_progress("UNPLUG EDIMAX NOW\n\n"
                      "Leave the workspace drive attached. Remove only the Wi-Fi adapter.\n"
                      "Wait five seconds, then reinsert it in the same port within two minutes.\n"
                      "The second connection and return to Ubuntu are automatic.\n");
}

static bool air_http_checkpoint(void) {
    air_http_progress("Edimax detected. Saving the first log and reconnecting.\n"
                      "Leave both devices connected until Ubuntu returns.\n");
    return !scheduler_io_active() && workspace_log_wifi_replug_checkpoint();
}

/* One desktop provider, two physical USB lifetimes. Do not write to
 * the workspace while Wi-Fi owns an uncertain transfer. */
static bool air_http_trial(bool surprise) {
    struct wifi_desktop_capture desktop={.surprise=surprise};
    uint8_t pmk[32]={0};
    bool logging=workspace_active() && workspace_log_start_cal5_capture();
    bool parked=logging && workspace_log_quiesce(5000);
    bool entered=parked && air_wifi_prompt(pmk,true,surprise);
    if(entered)air_http_progress(surprise?
        "Connecting and starting continuous gateway traffic. Wait for the unplug prompt.\n":
        "Connecting and checking HTTP and files for at least 30 seconds.\n"
                                 "Keep both devices connected until the unplug prompt.\n");
    bool prepared=entered && air_wifi_prepare();
    bool radio=prepared && (surprise?xhci_wifi_home_run:xhci_wifi_home_replug)(
        &desktop,air_http_launch,wifi_desktop_running,air_http_checkpoint,air_http_unplug,pmk);
    air_wifi_erase(pmk,sizeof pmk);
    console_set_framebuffer_muted(false);
    if((desktop.pid>0 && !xhci_wifi_desktop5_return_safe()) || scheduler_io_active()){
        air_wifi_disable_interrupts();
        (void)air_wifi_stop_screen(0);
        return false;
    }
    uint64_t status=1;
    bool child=desktop.pid>0 && process_wait((uint64_t)desktop.pid,&status,false)==desktop.pid && !status;
    console_printf("air-http-final: entered=%u prepared=%u radio=%u child=%u safe=1\n",
        (uint64_t)entered,(uint64_t)prepared,(uint64_t)radio,(uint64_t)child);
    console_write(radio && child?"HTTP and file checks complete. Saving results.\n":"Test incomplete. Saving results.\n");
    console_sync();
    bool saved=logging && workspace_log_stop();
    bool unmounted=saved && workspace_unmount();
    console_printf("air-http-return: saved=%u unmounted=%u\n",(uint64_t)saved,(uint64_t)unmounted);
    if(unmounted)console_write("Returning to Ubuntu.\n");
    return unmounted;
}
