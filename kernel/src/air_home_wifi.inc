/* Air Home has no persistent secret store. Read from the local keyboard
 * before starting any desktop clients. Never use the serial/monitor reader. */
#include <srvros/edimax_home.h>
#include <srvros/wpa2_crypto.h>

static void air_wifi_erase(void *bytes,size_t n) {
    volatile uint8_t *p=bytes;
    while(n--) *p++=0;
}

static bool air_wifi_prompt(uint8_t pmk[32]) {
    console_set_framebuffer_muted(false);
    console_clear();
    console_write("SrvrOS Home   |   Edimax USB Wi-Fi\n\n"
                  "Network: " EDIMAX_HOME_SSID "   (WPA2, 5 GHz)\n"
                  "Type your Wi-Fi password and press Return. Input is hidden.\n"
                  "Use the US keyboard layout. The password is not saved.\n"
                  "Press Return on an empty line for offline Home.\n\n"
                  "In Settings, select the network and click Connect.\n"
                  "After Connected, click Disconnect and wait for Disconnected. Repeat once.\n"
                  "If the driver stops, photograph the screen before turning off the Mac.\n"
                  "Ctrl+Alt+Esc returns to the monitor.\n\nPassword: ");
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
        console_write("\nUse 8 to 63 printable characters, or an empty line for offline Home.\nPassword: ");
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

static bool air_wifi_run(void *context) {
    uint8_t *pmk=context;
    struct wifi_desktop_capture desktop={0};
    const struct initramfs_file *fw=initramfs_find("/firmware/mt7610e.bin");
    console_write("air-edimax: starting radio and surveying the network\n");
    console_sync();
    bool prepared=fw && xhci_wifi_home_ready() &&
        xhci_wifi_home_firmware(fw->data,fw->size) &&
        xhci_wifi_cal5_cleanup_enable() && xhci_wifi_cal5_prime_enable() &&
        xhci_wifi_cal5_survey_enable() && xhci_wifi_join5_radio_enable();
    bool complete=prepared && xhci_wifi_home_run(&desktop,air_wifi_launch,wifi_desktop_running,pmk);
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
        __asm__ volatile("cli":::"memory");
        (void)air_wifi_stop_screen((uint64_t)desktop.pid);
        halt_forever();
    }
    uint64_t status=0;
    return process_wait((uint64_t)desktop.pid,&status,false)==desktop.pid && !status;
}

static void air_wifi_session(void) {
    uint8_t pmk[32]={0};
    if(air_wifi_prompt(pmk))
        desktop_home_session_managed(air_wifi_run,pmk);
    else
        desktop_home_session_run();
    air_wifi_erase(pmk,sizeof pmk);
}
