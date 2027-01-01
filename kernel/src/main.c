#if defined(SRVROS_AIR_BCM4360) || defined(SRVROS_AIR61_WIFI) || defined(SRVROS_AIR71_ATTACH)
#include "../diagnostics/bcm4360_sta.h"
#endif
#include <srvros/filesystem.h>
#ifdef SRVROS_AIR71_CPU_WAKE
#include "air71_timer.h"
#endif
#include "drivers/bcm43602_probe.h"
#include "drivers/pro121_display.h"
#include "drivers/pro121_home.h"
#ifdef SRVROS_PRO121_HOME_SCAN
#include "drivers/pro121_home_scan.h"
#endif
#ifdef SRVROS_PRO121_AUTO
#include "arch/x86_64/pro121_tick.h"
#endif
#ifdef SRVROS_PRO121_UPLOAD
#include "drivers/pro121_upload.h"
#endif
#include <srvros/intel_display_hda.h>
#include <srvros/intel_hda_owner.h>
#include <srvros/sync_timing.h>
#include <srvros/startup_journal.h>
#include <srvros/ap_probe.h>
#ifdef SRVROS_AIR72_PARK
#include "../diagnostics/air72_park.h"
#endif
#include <srvros/intel_boot_claim.h>
#include <srvros/intel_handoff.h>
#include <srvros/intel_gt_preflight.h>
#include <srvros/intel_gt_firmware.h>
#include <srvros/intel_gt_boot.h>
#include <srvros/intel_memory_trial.h>
#include <srvros/wifi_service.h>
#include <srvros/haswell_backing.h>
#include <srvros/haswell_firmware.h>
#include <srvros/haswell_cache_context.h>
#include <srvros/ecam_boot.h>
#include <srvros/air61_window.h>
#if defined(SRVROS_AIR61_READ_QUALIFICATION) || defined(SRVROS_PRO112_SERIES)
#include <srvros/air61_read_qualification.h>
#endif
#include <srvros/posix_capture.h>
#include <srvros/acpi.h>
#include <srvros/autotest.h>
#include <srvros/workspace.h>
#include <srvros/workspace_image.h>
#include <srvros/workspace_log.h>
#include <srvros/battery_diagnostic.h>
#include <srvros/battery_service.h>
#include <srvros/desktop_session.h>
#include <srvros/laptop_probe.h>
#include <srvros/intel_display_capture.h>
#include <srvros/intel_bdw_edp_baseline.h>
#include <srvros/intel_bdw_stolen_scanout.h>
#include <srvros/intel_dma_observe.h>
#include <srvros/x86_cache.h>
#include <srvros/intel_ggtt_window.h>
#include <srvros/intel_display_backing.h>
#include <srvros/intel_scanout_trial.h>
#include <srvros/backlight.h>
#include <srvros/gui.h>
#include <srvros/bcm4331_probe.h>
#include <srvros/bcm57765_probe.h>
#include <srvros/pro81_sdxc.h>
#include <srvros/pro81_desktop.h>
#include <srvros/pro81_network_s3.h>
#include <srvros/audio.h>
#include <srvros/capture_write_timing.h>
#include <srvros/audio_abi.h>
#include <srvros/audio_stream_abi.h>
#include <srvros/thermal.h>
#include <srvros/power.h>
#include <srvros/smc.h>
#include <srvros/aml_probe.h>
#include <srvros/trackpad_test.h>
#include <srvros/ahci.h>
#include <srvros/air62_efi.h>
#include <srvros/air62_ext4.h>
#include <srvros/arch.h>
#include <srvros/block.h>
#include <srvros/bootlog.h>
#include <srvros/console.h>
#include <srvros/e1000.h>
#include <srvros/ehci.h>
#include <srvros/exfat.h>
#include <srvros/heap.h>
#include <srvros/fpu.h>
#include <srvros/halt.h>
#include <srvros/initramfs.h>
#include "boot_image.h"
#include <srvros/installed_root.h>
#include <srvros/usb_storage.h>
#include <srvros/usb_media.h>
#include <srvros/intel_gfx.h>
#include <srvros/virtio_gpu_probe.h>
#include <srvros/virtio_input.h>
#include <srvros/virtio_rng.h>
#include <srvros/virtio_net.h>
#include <srvros/virtio_block.h>
#include <srvros/display_present.h>
#include <srvros/display_profile.h>
#include "machine_boot.h"
#include <srvros/pro112_surface.h>
#include <srvros/pro81_s3_display.h>
#include <srvros/pro81_display_probe.h>
#include <srvros/s3_interrupts.h>
#include <srvros/keyboard.h>
#include <srvros/lpss_spi.h>
#include <srvros/monitor.h>
#include <srvros/local_auth.h>
#include <srvros/mouse.h>
#include "drivers/air61_delivery.h"
#include <srvros/net.h>
#include <srvros/pci.h>
#include <srvros/net_device.h>
#include <srvros/pmm.h>
#include <srvros/process.h>
#include <srvros/http_child_preflight.h>
#include <srvros/http_network_vm.h>
#include <srvros/scheduler.h>
#include <srvros/latency.h>
#include <srvros/serial.h>
#include <srvros/timer.h>
#include <srvros/vfs.h>
#include <srvros/vfs_namespace.h>
#include <srvros/vmm.h>
#include <srvros/workqueue.h>
#include <srvros/xhci.h>
#include <srvros/mt76_probe.h>

#include <limine.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "boot_system_init.inc"
#include "air62_scanout.h"

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_bootloader_info_request bootloader_info_request;
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
extern volatile struct limine_framebuffer_request framebuffer_request;
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_smbios_request smbios_request;
extern volatile struct limine_rsdp_request rsdp_request;
extern volatile struct limine_module_request module_request;
bool lapic_init(void);
void lapic_timer_init(uint8_t vector, uint32_t initial_count);
bool ioapic_init(void);
bool ioapic_route_isa_irq(uint8_t irq, uint8_t vector);
bool ioapic_route_pci_irq(uint8_t irq, uint8_t vector);

static bool boot_verbose;

static bool virtio_service_ready(void *arg) {
    (void)arg; return virtio_input_ready() || virtio_rng_ready();
}
static bool virtio_poll_due(void *arg) { return timer_ticks()>=*(uint64_t *)arg; }
static void virtio_service(void *arg) {
    (void)arg;
    struct scheduler_wait_queue wake={0};
    for(;;) {
        /* Service threads own kernel CR3. Exclude IRQ reentry while publishing
         * device events and while the syscall consumes the private RNG pool. */
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        virtio_input_poll();
        virtio_rng_poll();
        if(flags&(1ull<<9)) __asm__ volatile("sti":::"memory");
        uint64_t due=timer_ticks()+1;
        if(!scheduler_wait_timeout(&wake,virtio_poll_due,&due,due)) scheduler_yield();
    }
}

static bool char_is_separator(char c) {
    return c == '\0' || c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* Explicit, bounded physical typing trial. Never consume serial input here. */
static void keyboard_capture(void) {
    static const struct { const char *prompt, *expected; } steps[] = {
        {"Press a (lowercase)", "a"},
        {"Hold Shift and press a, then release both", "A"},
        {"Press Caps Lock, release it, then press a", "A"},
        {"Press Caps Lock again, release it, then press a", "a"},
        {"Press Backspace (the Mac Delete key)", "\b"},
        {"Press Enter / Return", "\n"},
        {"Press Up arrow", "\x1b[A"}, {"Press Down arrow", "\x1b[B"},
        {"Press Left arrow", "\x1b[D"}, {"Press Right arrow", "\x1b[C"},
    };
    console_clear();
    console_write("SRVROS KEYBOARD TEST - use the built-in keyboard only\n"
        "Follow one instruction at a time. Release each key promptly.\n"
        "No shell commands needed. Each step allows 90 seconds.\n"
        "Wrong key? Try again. Only a timeout ends the test.\n"
        "Results are saved automatically; do not power off.\n\n");
    char c;
    while (keyboard_try_read_char(&c)) {}
    uint64_t dropped = keyboard_dropped_count();
    unsigned passed = 0;
    uint64_t retries = 0;
    bool ok = timer_reference_ready();
    for (unsigned i = 0; ok && i < sizeof(steps)/sizeof(steps[0]); i++) {
        console_printf("keyboard-test: step=%u %s\n", (uint64_t)i + 1, steps[i].prompt);
        console_sync();
        uint64_t deadline = timer_monotonic_us() + 90000000;
        unsigned n = 0;
        while (steps[i].expected[n] && timer_monotonic_us() < deadline) {
            if (keyboard_try_read_char(&c)) {
                if (c != steps[i].expected[n]) {
                    retries++;
                    console_printf("keyboard-test: retry step=%u received=%u; %s\n",
                        (uint64_t)i + 1, (uint64_t)(uint8_t)c, steps[i].prompt);
                    /* Restart escape-sequence matching, retaining a new ESC. */
                    n = c == steps[i].expected[0] ? 1 : 0;
                } else n++;
            } else scheduler_yield();
        }
        if (steps[i].expected[n]) {
            ok = false;
            console_printf("keyboard-test: timeout step=%u limit_seconds=90\n", (uint64_t)i + 1);
        }
        if (ok) { passed++; console_write("keyboard-test: step PASS\n"); }
    }
    ok = ok && passed == sizeof(steps)/sizeof(steps[0]) && keyboard_dropped_count() == dropped;
    console_printf("keyboard-test: result=%s passed=%u total=10 dropped=%u\n",
        ok ? "PASS" : "FAIL", (uint64_t)passed, keyboard_dropped_count() - dropped);
    console_printf("keyboard-test: retries=%u\n", retries);
    xhci_print_input_summary();
    console_write("Keyboard test finished. Saving results and returning to Ubuntu...\n");
}

static bool cmdline_has_token(const char *cmdline, const char *token) {
    if (cmdline == NULL || token == NULL || token[0] == '\0') {
        return false;
    }

    uint64_t token_len = 0;
    while (token[token_len] != '\0') {
        token_len++;
    }

    const char *p = cmdline;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            p++;
        }

        const char *start = p;
        uint64_t len = 0;
        while (!char_is_separator(p[len])) {
            len++;
        }

        if (len == token_len) {
            bool match = true;
            for (uint64_t i = 0; i < len; i++) {
                if (start[i] != token[i]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                return true;
            }
        }

        p += len;
    }
    return false;
}

enum local_auth_boot { LOCAL_AUTH_DEFAULT, LOCAL_AUTH_SIGNIN, LOCAL_AUTH_DESKTOP,
    LOCAL_AUTH_RECOVERY, LOCAL_AUTH_INVALID };

static enum local_auth_boot local_auth_boot_mode(const char *cmdline) {
    static const char key[] = "srvros.auth=";
    bool seen = false;
    for (const char *p = cmdline; p && *p;) {
        while (*p && char_is_separator(*p)) p++;
        const char *start = p;
        while (!char_is_separator(*p)) p++;
        size_t length = (size_t)(p - start);
        size_t i = 0;
        while (i < sizeof(key) - 1 && i < length && start[i] == key[i]) i++;
        if (i != sizeof(key) - 1) continue;
        if (seen) return LOCAL_AUTH_INVALID;
        seen = true;
    }
    if (!seen) return LOCAL_AUTH_DEFAULT;
    if (cmdline_has_token(cmdline, "srvros.auth=local")) return LOCAL_AUTH_SIGNIN;
    if (cmdline_has_token(cmdline, "srvros.auth=desktop")) return LOCAL_AUTH_DESKTOP;
    if (cmdline_has_token(cmdline, "srvros.auth=recovery")) return LOCAL_AUTH_RECOVERY;
    return LOCAL_AUTH_INVALID;
}

static bool trusted_local_signin(void) {
    static const char *const parents[] = {"/", "/fat", "/fat/bin", "/fat/etc"};
    for (size_t i = 0; i < sizeof(parents) / sizeof(parents[0]); i++) {
        const struct vfs_node *node = vfs_lookup(parents[i]);
        if (!node || node->type != VFS_NODE_DIRECTORY || node->metadata.uid != 0 ||
            (node->metadata.mode & 0022)) return false;
    }
    const struct vfs_node *store = vfs_lookup("/fat/etc/local-auth");
    const struct vfs_node *accounts = vfs_lookup("/fat/etc/local-auth/accounts");
    /* Recovery may reconstruct default metadata on an unprovisioned disk.
     * Only an administrator-provisioned private store enables sign-in. */
    if (!store || store->type != VFS_NODE_DIRECTORY || store->metadata.uid != 0 ||
        store->metadata.gid != 0 || (store->metadata.mode & 07777) != 0700 ||
        !accounts || accounts->type != VFS_NODE_FILE || accounts->metadata.uid != 0 ||
        accounts->metadata.gid != 0 || (accounts->metadata.mode & 07777) != 0600) return false;
    const struct vfs_node *program = vfs_lookup("/fat/bin/local-signin");
    return program && program->type == VFS_NODE_FILE && program->metadata.uid == 0 &&
        program->metadata.gid == 0 && (program->metadata.mode & 07777) == 0755;
}

/* Exact new probe recipes reject duplicate tokens before capture admission. */
#if defined(SRVROS_PRO112_WAKE) || defined(SRVROS_PRO112_PAIR)
#include "../diagnostics/pro112_wake_recipe.h"
#endif
#ifdef SRVROS_PRO112_SERIES
static bool pro112_window_option(const char *text,const char *expected) {
    const char key[]="srvros.vtd-window=";
    if(!cmdline_has_token(text,expected))return false;
    unsigned count=0;
    while(*text) {
        while(*text && char_is_separator(*text))text++;
        unsigned i=0;
        while(key[i] && key[i]==text[i])i++;
        if(!key[i])count++;
        while(*text && !char_is_separator(*text))text++;
    }
    return count==1;
}
#endif

static bool cmdline_tokens_unique(const char *text) {
    if (!text) return false;
    for (const char *a=text; *a;) {
        while (*a && char_is_separator(*a)) a++;
        if (!*a) break;
        const char *end=a;
        while (*end && !char_is_separator(*end)) end++;
        for (const char *b=end; *b;) {
            while (*b && char_is_separator(*b)) b++;
            const char *stop=b;
            while (*stop && !char_is_separator(*stop)) stop++;
            if (stop-b==end-a) {
                const char *x=a,*y=b;
                while (x<end && *x==*y) { x++; y++; }
                if (x==end) return false;
            }
            b=stop;
        }
        a=end;
    }
    return true;
}


/* Separate opt-in connection recipe: legacy one-shot dispatch is unchanged.
 * Every staged v138 parent is required, and another Wi-Fi owner cannot piggyback
 * on the new token. UUID/release stay machine-local boot parameters. */
/* A separate automatic calibration-only owner; no connection/credential token
 * may enter through a permissive parent recipe. */
static bool wifi_early5_recipe(const char *cmdline) {
    static const char *const required[]={
        "srvros.storage=ram",
        "srvros.capture=wifi-firmware",
        "srvros.usb-wifi=probe",
        "srvros.wifi-mac-startup=1",
        "srvros.wifi-mcu-probe=1",
        "srvros.wifi-radio-reset=1",
        "srvros.wifi-write-probe=1",
        "srvros.wifi-pair-probe=1",
        "srvros.wifi-timing-probe=1",
        "srvros.wifi-mac-basics=1",
        "srvros.wifi-mac-format=1",
        "srvros.wifi-bbp-ready=1",
        "srvros.wifi-bbp-core=1",
        "srvros.wifi-bbp-front=1",
        "srvros.wifi-bbp-agc=1",
        "srvros.wifi-bbp-batch=1",
        "srvros.wifi-compact=1",
        "srvros.wifi-agc-more=1",
        "srvros.wifi-agc-next=1",
        "srvros.wifi-agc-tail=1",
        "srvros.wifi-rxc-start=1",
        "srvros.wifi-rxc-tail=1",
        "srvros.wifi-txbe-start=1",
        "srvros.wifi-bbp-table=1",
        "srvros.wifi-mac-route=1",
        "srvros.wifi-mac-policy=1",
        "srvros.wifi-mac-policy-validate=1",
        "srvros.wifi-mac-protect=1",
        "srvros.wifi-mac-contention=1",
        "srvros.wifi-mac-txsw=1",
        "srvros.wifi-mac-beacon=1",
        "srvros.wifi-mac-vht=1",
        "srvros.wifi-mac-buffer=1",
        "srvros.wifi-mac-fce-observe=1",
        "srvros.wifi-mac-fce-validate=1",
        "srvros.wifi-mac-ampdu=1",
        "srvros.wifi-bbp-after-mac=1",
        "srvros.wifi-bbp-switch=1",
        "srvros.wifi-dcoc=1",
        "srvros.wifi-skey=1",
        "srvros.wifi-wcid=1",
        "srvros.wifi-mac-tail=1",
        "srvros.wifi-mac-fixed=1",
        "srvros.wifi-efuse-map=1",
        "srvros.wifi-mac-address=1",
        "srvros.wifi-mac-address-validate=1",
        "srvros.wifi-mac-board=1",
        "srvros.wifi-ant-snapshot=1",
        "srvros.wifi-ant-init=1",
        "srvros.wifi-rf-probe=1",
        "srvros.wifi-rf-table=1",
        "srvros.wifi-rf-bank5=1",
        "srvros.wifi-rf-bank6=1",
        "srvros.wifi-rf-vga=1",
        "srvros.wifi-5ghz-prereq=1",
        "srvros.wifi-5ghz-band=1",
        "srvros.wifi-5ghz-channel=1",
        "srvros.wifi-a20-cycle=1",
        "srvros.wifi-frontend=1",
        "srvros.wifi-pa5-cycle=1",
        "srvros.wifi-bbp5-cycle=1",
        "srvros.wifi-held-channel=1",
        "srvros.wifi-trim5-channel=1",
        "srvros.wifi-dac5=1",
        "srvros.wifi-vco5=1",
        "srvros.wifi-channel-vco5=1",
        "srvros.wifi-cal5=1",
        "srvros.wifi-early5=1",
        "srvros.startup-journal=1",
        "srvros.capture-failure=reboot",
    };
    if(!cmdline_tokens_unique(cmdline))return false;
    bool compare_early=cmdline_has_token(cmdline,"srvros.wifi-early5-timing=early");
    bool compare_late=cmdline_has_token(cmdline,"srvros.wifi-early5-timing=late");
    if(compare_early && compare_late)return false;
    for(size_t i=0;i<sizeof required/sizeof required[0];i++)
        if(!cmdline_has_token(cmdline,required[i]))return false;
    for(const char *p=cmdline;*p;) {
        while(*p && char_is_separator(*p))p++;
        const char *end=p;while(*end && !char_is_separator(*end))end++;
        if(end==p)break;
        static const char *const prefixes[]={"srvros.wifi-","srvros.capture=","srvros.capture-failure=","srvros.usb-wifi=","srvros.storage=","srvros.desktop=","srvros.startup-","srvros.http-"};
        bool restricted=false,found=false;
        for(size_t i=0;i<sizeof prefixes/sizeof prefixes[0];i++){
            const char *a=p,*b=prefixes[i];while(a<end && *b && *a==*b){a++;b++;}
            if(!*b)restricted=true;
        }
        if(restricted){
            for(size_t i=0;i<sizeof required/sizeof required[0];i++){
                const char *a=p,*b=required[i];while(a<end && *b && *a==*b){a++;b++;}
                if(a==end && !*b)found=true;
            }
            const char *mode=compare_early?"srvros.wifi-early5-timing=early":compare_late?"srvros.wifi-early5-timing=late":"";
            const char *a=p,*b=mode;while(a<end && *b && *a==*b){a++;b++;}
            if(a==end && !*b)found=true;
            if(!found)return false;
        }
        p=end;
    }
    return true;
}

static bool wifi_connection5_recipe(const char *cmdline,bool desktop) {
    const bool reconnect=cmdline_has_token(cmdline,"srvros.wifi-reconnect5=1");
    const bool http=cmdline_has_token(cmdline,"srvros.wifi-reconnect5-http=1");
    const bool prime=cmdline_has_token(cmdline,"srvros.wifi-cal5-prime=1");
    const bool survey=cmdline_has_token(cmdline,"srvros.wifi-survey5=1");
    const bool journal=cmdline_has_token(cmdline,"srvros.startup-journal=1");
    const bool desktop_owner=cmdline_has_token(cmdline,"srvros.wifi-desktop-owner=1");
    const bool desktop_reconnect=cmdline_has_token(cmdline,"srvros.wifi-desktop-reconnect=1");
    const bool desktop_auto_http=cmdline_has_token(cmdline,"srvros.wifi-desktop-auto-http=1");
    const bool desktop_reattach=cmdline_has_token(cmdline,"srvros.wifi-desktop-reattach=1");
    const bool desktop_replug=cmdline_has_token(cmdline,"srvros.wifi-desktop-replug=1");
    const bool desktop_active_remove=cmdline_has_token(cmdline,"srvros.wifi-desktop-active-remove=1");
    if(desktop){
        if((desktop_active_remove && (desktop_reattach || desktop_reconnect)) ||
           (desktop_replug && !desktop_reattach) || !desktop_owner || reconnect || http || !prime || !survey || !journal ||
           (desktop_reconnect && desktop_reattach) || (desktop_auto_http && !desktop_reconnect) ||
           !cmdline_has_token(cmdline,"srvros.wifi-first-auth5=1") ||
           !cmdline_has_token(cmdline,"srvros.trackpad=gestures") ||
           cmdline_has_token(cmdline,"srvros.startup-diagnostic=1"))return false;
    }else if(!reconnect || desktop_owner)return false;
    if(cmdline_has_token(cmdline,"srvros.wifi-first-auth5=1") &&
       !survey)return false;
    if(survey && (!prime || (!desktop && !http)))return false;
    static const char *const required[]={
        "srvros.storage=ram","srvros.capture=wifi-firmware","srvros.usb-wifi=probe",
        "srvros.wifi-mac-startup=1","srvros.wifi-mcu-probe=1","srvros.wifi-radio-reset=1",
        "srvros.wifi-write-probe=1","srvros.wifi-pair-probe=1","srvros.wifi-timing-probe=1",
        "srvros.wifi-mac-basics=1","srvros.wifi-mac-format=1","srvros.wifi-bbp-ready=1",
        "srvros.wifi-bbp-core=1","srvros.wifi-bbp-front=1","srvros.wifi-bbp-agc=1",
        "srvros.wifi-bbp-batch=1","srvros.wifi-compact=1","srvros.wifi-agc-more=1",
        "srvros.wifi-agc-next=1","srvros.wifi-agc-tail=1","srvros.wifi-rxc-start=1",
        "srvros.wifi-rxc-tail=1","srvros.wifi-txbe-start=1","srvros.wifi-bbp-table=1",
        "srvros.wifi-mac-route=1","srvros.wifi-mac-policy=1","srvros.wifi-mac-policy-validate=1",
        "srvros.wifi-mac-protect=1","srvros.wifi-mac-contention=1","srvros.wifi-mac-txsw=1",
        "srvros.wifi-mac-beacon=1","srvros.wifi-mac-vht=1","srvros.wifi-mac-buffer=1",
        "srvros.wifi-mac-fce-observe=1","srvros.wifi-mac-fce-validate=1","srvros.wifi-mac-ampdu=1",
        "srvros.wifi-bbp-after-mac=1","srvros.wifi-bbp-switch=1","srvros.wifi-dcoc=1",
        "srvros.wifi-skey=1","srvros.wifi-wcid=1","srvros.wifi-mac-tail=1",
        "srvros.wifi-mac-fixed=1","srvros.wifi-efuse-map=1","srvros.wifi-mac-address=1",
        "srvros.wifi-mac-address-validate=1","srvros.wifi-mac-board=1","srvros.wifi-ant-snapshot=1",
        "srvros.wifi-ant-init=1","srvros.wifi-rf-probe=1","srvros.wifi-rf-table=1",
        "srvros.wifi-rf-bank5=1","srvros.wifi-rf-bank6=1","srvros.wifi-rf-vga=1",
        "srvros.wifi-5ghz-prereq=1","srvros.wifi-5ghz-band=1","srvros.wifi-5ghz-channel=1",
        "srvros.wifi-a20-cycle=1","srvros.wifi-frontend=1","srvros.wifi-pa5-cycle=1",
        "srvros.wifi-bbp5-cycle=1","srvros.wifi-held-channel=1","srvros.wifi-trim5-channel=1",
        "srvros.wifi-dac5=1","srvros.wifi-vco5=1","srvros.wifi-channel-vco5=1",
        "srvros.wifi-cal5=1","srvros.wifi-cal5-cleanup=1","srvros.wifi-discovery5=1",
        "srvros.wifi-power5=1","srvros.wifi-handoff5=1","srvros.wifi-peer5=1",
        "srvros.wifi-tx5-owner=1","srvros.wifi-join5=1","srvros.wifi-eapol5=1",
        "srvros.wifi-stream5=1","srvros.wifi-stack5=1","srvros.capture-failure=reboot",
    };
    if(!cmdline_tokens_unique(cmdline))return false;
    for(size_t i=0;i<sizeof required/sizeof required[0];i++)
        if(!cmdline_has_token(cmdline,required[i]))return false;
    if(cmdline_has_token(cmdline,"srvros.http-child-preflight=1"))return false;
    if(prime && ((!desktop && !http) || !journal))return false;
    for(const char *p=cmdline;*p;) {
        while(*p && char_is_separator(*p))p++;
        if(!*p)break;
        const char *end=p;while(*end && !char_is_separator(*end))end++;
        bool restricted=false;
        static const char *const prefixes[]={"srvros.wifi-","srvros.capture=","srvros.capture-failure=","srvros.usb-wifi=","srvros.storage=","srvros.desktop="};
        for(size_t i=0;i<sizeof prefixes/sizeof prefixes[0];i++) {
            const char *a=p,*b=prefixes[i];while(a<end && *b && *a==*b){a++;b++;}
            if(!*b)restricted=true;
        }
        if(restricted) {
            bool match=false;
            for(size_t i=0;i<sizeof required/sizeof required[0];i++) {
                const char *a=p,*b=required[i];while(a<end && *b && *a==*b){a++;b++;}
                if(a==end && !*b)match=true;
            }
            const char *const optional[]={
                desktop?"srvros.wifi-desktop-owner=1":"srvros.wifi-reconnect5=1",
                "srvros.wifi-reconnect5-http=1","srvros.wifi-cal5-prime=1",
                "srvros.wifi-survey5=1","srvros.wifi-first-auth5=1",
                desktop?"srvros.wifi-desktop-auto-http=1":"srvros.wifi-reconnect5=1"
            };
            for(size_t i=0;i<sizeof optional/sizeof optional[0];i++) {
                const char *a=p,*b=optional[i];while(a<end && *b && *a==*b){a++;b++;}
                if(a==end && !*b)match=true;
            }
            if(desktop) {
                const char *a=p,*b=desktop_reattach?"srvros.wifi-desktop-reattach=1":"srvros.wifi-desktop-reconnect=1";
                while(a<end && *b && *a==*b){a++;b++;}
                if(a==end && !*b)match=true;
                if(desktop_replug || desktop_active_remove){
                    a=p;b=desktop_replug?"srvros.wifi-desktop-replug=1":"srvros.wifi-desktop-active-remove=1";
                    while(a<end && *b && *a==*b){a++;b++;}
                    if(a==end && !*b)match=true;
                }
            }
            if(!match)return false;
        }
        p=end;
    }
    return true;
}

static bool wifi_reconnect5_recipe(const char *cmdline) {
    return wifi_connection5_recipe(cmdline,false);
}

static const char *kernel_cmdline(void) {
    if (executable_cmdline_request.response == NULL) {
        return "";
    }
    const char *cmdline = executable_cmdline_request.response->cmdline;
    return cmdline != NULL ? cmdline : "";
}

static bool boot_debug_requested(const char *cmdline) {
    return cmdline_has_token(cmdline, "debug") ||
        cmdline_has_token(cmdline, "srvros.debug") ||
        cmdline_has_token(cmdline, "srvros.debug=1") ||
        cmdline_has_token(cmdline, "srvros.log=debug") ||
        cmdline_has_token(cmdline, "srvros.log=trace") ||
        cmdline_has_token(cmdline, "srvros.log=verbose");
}

static bool boot_a1466_capture_requested(const char *cmdline) {
    return cmdline_has_token(cmdline, "srvros.a1466.capture") ||
        cmdline_has_token(cmdline, "srvros.a1466.capture=1") ||
        cmdline_has_token(cmdline, "srvros.capture=a1466") ||
        cmdline_has_token(cmdline, "a1466.capture");
}

static void boot_set_framebuffer_quiet(bool quiet) {
    console_set_framebuffer_muted(quiet);
}

static void boot_status(const char *message) {
    bool muted = console_framebuffer_muted();
    console_set_framebuffer_muted(false);
    console_write(message);
    console_set_framebuffer_muted(muted);
}

static const char *memmap_type_name(uint64_t type) {
    switch (type) {
    case LIMINE_MEMMAP_USABLE:
        return "usable";
    case LIMINE_MEMMAP_RESERVED:
        return "reserved";
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
        return "acpi reclaim";
    case LIMINE_MEMMAP_ACPI_NVS:
        return "acpi nvs";
    case LIMINE_MEMMAP_BAD_MEMORY:
        return "bad";
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
        return "boot reclaim";
    case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
        return "kernel/modules";
    case LIMINE_MEMMAP_FRAMEBUFFER:
        return "framebuffer";
    case LIMINE_MEMMAP_RESERVED_MAPPED:
        return "reserved mapped";
    default:
        return "unknown";
    }
}

static void print_memmap(void) {
    struct limine_memmap_response *memmap = memmap_request.response;
    if (memmap == NULL) {
        console_write("memmap: unavailable\n");
        return;
    }

    console_printf("memmap: %u entries\n", memmap->entry_count);
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];
        console_printf("  [%u] base=%x length=%x type=%s\n",
            i,
            entry->base,
            entry->length,
            memmap_type_name(entry->type));
    }
}

static void test_pmm(void) {
    uint64_t before = pmm_free_frames();
    uint64_t frame = pmm_alloc_frame();

    if (frame == 0) {
        console_write("pmm: test allocation failed\n");
        halt_forever();
    }

    console_printf("pmm: test alloc phys=%x virt=%x free_before=%u free_after=%u\n",
        frame,
        (uint64_t)pmm_phys_to_virt(frame),
        before,
        pmm_free_frames());

    pmm_free_frame(frame);
    console_printf("pmm: test free complete free=%u\n", pmm_free_frames());
}

static void test_heap(void) {
    uint64_t before = heap_free_bytes();
    uint64_t *numbers = kmalloc(sizeof(uint64_t) * 8);
    char *zeroes = kcalloc(32, 1);

    if (numbers == NULL || zeroes == NULL) {
        console_write("heap: test allocation failed\n");
        halt_forever();
    }

    for (uint64_t i = 0; i < 8; i++) {
        numbers[i] = 0x1000 + i;
    }

    for (uint64_t i = 0; i < 32; i++) {
        if (zeroes[i] != 0) {
            console_write("heap: calloc test failed\n");
            halt_forever();
        }
    }

    console_printf("heap: test alloc a=%x b=%x first=%x last=%x free_before=%u free_after=%u\n",
        (uint64_t)numbers,
        (uint64_t)zeroes,
        numbers[0],
        numbers[7],
        before,
        heap_free_bytes());

    kfree(numbers);
    kfree(zeroes);

    console_printf("heap: test free complete free=%u used=%u\n",
        heap_free_bytes(),
        heap_used_bytes());
}

static void test_vmm(void) {
    uint64_t physical = pmm_alloc_frame();
    uint64_t mapped = 0xffffc00290000000ull;
    uint64_t translated = 0;

    if (physical == 0) {
        console_write("vmm: test frame allocation failed\n");
        halt_forever();
    }

    if (!vmm_map_page(mapped, physical, VMM_PAGE_WRITABLE | VMM_PAGE_NO_EXECUTE)) {
        console_write("vmm: test mapping failed\n");
        halt_forever();
    }

    volatile uint64_t *slot = (volatile uint64_t *)mapped;
    *slot = 0x737276726f73564dull;

    if (*slot != 0x737276726f73564dull ||
        !vmm_virt_to_phys(mapped, &translated) ||
        translated != physical) {
        console_write("vmm: test mapping verification failed\n");
        halt_forever();
    }

    console_printf("vmm: test map virt=%x phys=%x value=%x\n",
        mapped,
        physical,
        *slot);
}

static void load_initramfs(void) {
    if (module_request.response == NULL || module_request.response->module_count == 0) {
        initramfs_init(NULL, 0);
        return;
    }

    for (uint64_t i = 0; i < module_request.response->module_count; i++) {
        struct limine_file *module = module_request.response->modules[i];
        if (module->string != NULL && module->string[0] == 'i') {
            initramfs_init_mapped(module->address, module->size, vmm_boot_image);
            return;
        }
    }

    struct limine_file *module = module_request.response->modules[0];
    initramfs_init_mapped(module->address, module->size, vmm_boot_image);
}

static void partition_name(char *out, uint64_t out_size, const char *base, uint64_t number) {
    uint64_t pos = 0;
    while (base[pos] != '\0' && pos + 1 < out_size) {
        out[pos] = base[pos];
        pos++;
    }
    if (pos + 1 < out_size) {
        out[pos++] = 'p';
    }

    char digits[20];
    uint64_t digit_count = 0;
    do {
        digits[digit_count++] = (char)('0' + (number % 10));
        number /= 10;
    } while (number != 0 && digit_count < sizeof(digits));

    while (digit_count > 0 && pos + 1 < out_size) {
        out[pos++] = digits[--digit_count];
    }
    out[pos] = '\0';
}

static void mount_exfat_volume(bool diagnostic_ram, bool live_ram, bool boot_image_only, bool clean, bool ram_fallback) {
    bool copy_ram = diagnostic_ram || live_ram;
    struct block_device *disk = (copy_ram || boot_image_only) ? NULL : block_find("ahci0");
    if (!disk && !copy_ram && !boot_image_only) disk=block_find("virtio0");
    if (disk != NULL && fs_mount_block(fs_driver_named("exfat"), "/fat", disk, clean ? FS_CLEAN : FS_NORMAL)) {
        return;
    }
    if (disk != NULL) {
        block_register_gpt_partitions(disk);
        uint64_t order[] = {
            2, 1, 3, 4, 5, 6, 7, 8,
            9, 10, 11, 12, 13, 14, 15, 16,
            17, 18, 19, 20, 21, 22, 23, 24,
            25, 26, 27, 28, 29, 30, 31, 32,
        };
        for (uint64_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
            char name[16];
            partition_name(name, sizeof(name), disk->name, order[i]);
            struct block_device *partition = block_find(name);
            if (partition != NULL && fs_mount_block(fs_driver_named("exfat"), "/fat", partition, clean ? FS_CLEAN : FS_NORMAL)) {
                return;
            }
        }
    }

    console_write("exfat: trying initramfs fallback /srvros.exfat\n");
    const struct vfs_node *node = vfs_lookup("/srvros.exfat");
    const uint8_t *data;
    uint64_t size;

    if (node == NULL || !vfs_read_all(node, &data, &size)) {
        console_write("exfat: initramfs fallback /srvros.exfat not found\n");
        return;
    }

    console_printf("exfat: fallback image size=%u bytes\n", size);
    /* Desktop applications need a writable temporary directory. Only
     * allow a volatile fallback on diskless boots, never after a failed
     * disk mount or during a read-only storage trial. */
    if (copy_ram || (ram_fallback && !disk && !boot_image_only)) {
        struct block_device *ram = block_register_boot_ram(diagnostic_ram ? "posix-scratch" : "live-ram", data, size);
        if (diagnostic_ram) {
            console_printf("posix-capture: scratch_copy=%s bytes=%u volatile=yes\n", ram ? "ready" : "FAILED", size);
            if (!ram || !fs_mount_block(fs_driver_named("exfat"), "/fat", ram, FS_NORMAL)) console_write("exfat: fallback block mount failed\n");
            return;
        }
        if (ram && fs_mount_block(fs_driver_named("exfat"), "/fat", ram, FS_VOLATILE_BOOT)) {
            console_write("storage: writable RAM system volume; changes are volatile\n");
            return;
        }
        console_write("storage: writable RAM copy unavailable; using read-only boot image\n");
    }
    struct block_device *device = block_register_memory("initramfs-exfat", data, size, 512);
    if (device == NULL) {
        console_write("exfat: fallback block registration failed\n");
        return;
    }
    if (!fs_mount_block(fs_driver_named("exfat"), "/fat", device, FS_BOOT_IMAGE)) {
        console_write("exfat: fallback block mount failed\n");
    }
}

static void persist_bootlog(void) {
    fs_create_directory("/fat/var");
    fs_create_directory("/fat/var/log");
    if (bootlog_persist("/fat/var/log/boot.log")) {
        console_write("bootlog: persisted /fat/var/log/boot.log\n");
    } else {
        console_write("bootlog: persist skipped\n");
    }
}

static bool idle_capture_due(void *arg) { return timer_ticks()>=*(uint64_t *)arg; }

struct wifi_desktop_capture {
    int64_t pid;
    bool reconnect,reattach,replug,active_remove,realtek,netgear,netgear_auto,netgear_replug,netgear_replug_check;
    bool edimax_auto_http,surprise;
};
static bool wifi_desktop_check_replug(void) {
    int64_t pid=process_spawn_background_elf_args_quiet("/init","--netgear-replug-check");
    uint64_t status=0;
    return pid>0 && process_wait((uint64_t)pid,&status,false)==pid && !status;
}
static bool wifi_desktop_launch(void *context) {
    struct wifi_desktop_capture *desktop=context;
    if(desktop->netgear_auto || desktop->edimax_auto_http) {
        console_set_framebuffer_muted(false);
        desktop->pid=process_spawn_background_elf_args_quiet("/init",
            desktop->edimax_auto_http?"--edimax-http-trial":"--netgear-trial");
        return desktop->pid>0;
    }
    desktop->pid=process_spawn_background_elf_args_quiet("/fat/bin/deskd",
        desktop->netgear_replug_check?"--wifi-netgear-replug-check":desktop->netgear_replug?"--wifi-netgear-replug-trial":desktop->netgear?"--wifi-netgear-trial":desktop->realtek?"--wifi-realtek-trial":desktop->active_remove?"--wifi-active-remove-trial":desktop->replug?"--wifi-replug-trial":desktop->reattach?"--wifi-reattach-trial":desktop->reconnect?"--wifi-reconnect-trial":"--wifi-managed-trial");
    return desktop->pid>0;
}
static bool wifi_desktop_running(void *context) {
    const struct wifi_desktop_capture *desktop=context;
    return desktop->pid>0 && !process_exit_status((uint64_t)desktop->pid,NULL);
}

static bool wifi_ui_cache_report(const char *phase,bool allow_empty) {
    static struct srv_wifi_snapshot cache;
    struct wifi_service_counts counts;
    uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    int result=wifi_service_snapshot(0,&cache);wifi_service_counts(&counts);
    if(flags&(1ull<<9))__asm__ volatile("sti":::"memory");
    unsigned selectable=0;
    for(unsigned i=0;i<cache.count && i<SRV_WIFI_ROWS;i++)if(cache.row[i].flags&SRV_WIFI_ROW_SELECTABLE)selectable++;
    console_printf("wifi-ui-cache: phase=%s status=%u owner=%u generation=%u adapters=%u ready=%u rows=%u selected=%u selectable=%u identifiers_logged=0\n",
        phase,(uint64_t)result,cache.owner,cache.generation,(uint64_t)cache.adapter_count,
        (uint64_t)((cache.flags&SRV_WIFI_READY)!=0),(uint64_t)cache.count,(uint64_t)cache.selected,(uint64_t)selectable);
    console_printf("wifi-ui-counts: phase=%s published=%u reads=%u selected=%u stale=%u refused=%u removed=%u identifiers_logged=0\n",
        phase,counts.published,counts.reads,counts.selected,counts.stale,counts.refused,counts.removed);
    return wifi_service_trial_ready(result,&cache,allow_empty);
}

/* Explicit listening capture only. Five immutable six-second channel fixtures;
 * no disk stress, desktop or firmware probing. Failed retirement retains state. */
static void audio_listen_pause(void) {
    static struct scheduler_wait_queue wait;
    uint64_t tick=timer_ticks()+1;
    if(!scheduler_wait_timeout(&wait,idle_capture_due,&tick,tick))scheduler_yield();
}
static bool audio_listen_control(unsigned op,unsigned value) {
    if(audio_request(op,value))return false;
    uint64_t until=timer_monotonic_us()+2000000;
    struct srv_audio_status s;
    do {audio_status(&s);if(!s.pending)return s.state==SRV_AUDIO_READY && !s.error;
        audio_listen_pause();}while(timer_monotonic_us()<until);
    return false;
}
/* Two brief cues bracket isolated storage measurements; no PCM load overlaps. */
static bool storage_only_cue(void) {
    struct srv_audio_status before,now;audio_status(&before);
    if(before.state!=SRV_AUDIO_READY || before.pending || before.volume!=1 ||
       (before.capabilities&SRV_AUDIO_CAP_PCM_BUSY) || audio_request(SRV_AUDIO_TEST,0))return false;
    uint64_t start=timer_monotonic_us();
    do {
        audio_status(&now);
        if(!now.pending && now.state==SRV_AUDIO_READY && !now.error &&
           now.tests_completed==before.tests_completed+1 && now.volume==1)return true;
        if(now.error || timer_monotonic_us()<start)return false;
        audio_listen_pause();
    }while(timer_monotonic_us()-start<2000000);
    return false;
}
static bool storage_only_capture(unsigned version) {
    console_write("Storage-only comparison: six balanced32KiB pairs, maximum180seconds.\n"
        "Volume1%; brief start/end cues only. No input required; automatic Ubuntu return.\n");
    bool quiesced=workspace_log_quiesce(5000);
    bool configured=quiesced && audio_listen_control(SRV_AUDIO_OUTPUT,SRV_AUDIO_SPEAKERS) &&
        audio_listen_control(SRV_AUDIO_VOLUME,1);
    bool first=configured && storage_only_cue();
    bool measured=first && (version==3?workspace_storage_compare_metadata():version==2?workspace_storage_compare_trace():workspace_storage_compare());
    bool second=measured && storage_only_cue();
    bool stopped=audio_listen_control(SRV_AUDIO_STOP,0);
    bool quiet=stopped && audio_listen_control(SRV_AUDIO_VOLUME,1);
    bool ok=measured && second && quiet;
    console_printf("storage-only-audio: volume=1 cues=%u stopped=%s quiet=%s clean=%s\n",
        (uint64_t)first+(uint64_t)second,stopped?"yes":"NO",quiet?"yes":"NO",ok?"yes":"NO");
    if(!ok) {
        console_write("Storage-only comparison FAILED/incomplete; live ownership retained on uncertainty.\n"
            "Photograph this screen if needed. Automatic Ubuntu return in30seconds.\n");
        console_sync();timer_delay_us(30000000);
    }
    return ok;
}
static bool audio_listen_capture(void) {
    struct srv_audio_status s;audio_status(&s);
    if(s.state!=SRV_AUDIO_READY || s.pending || (s.capabilities&SRV_AUDIO_CAP_PCM_BUSY)) {
        console_write("audio-listen: REFUSED output unavailable/busy\n");return false;
    }
    console_write("Audio listening check: five 6-second LEFT / RIGHT / STEREO cycles at25%.\n"
        "Listen only. Built-in quiet gaps are intentional. Automatic Ubuntu return.\n");
    bool ok=audio_listen_control(SRV_AUDIO_OUTPUT,SRV_AUDIO_SPEAKERS) &&
        audio_listen_control(SRV_AUDIO_VOLUME,25);
    uint64_t begin=timer_monotonic_us(),deadline=begin+35000000,bytes=0,underruns=0;
    unsigned completed=0;
    for(unsigned i=0;ok && i<5;i++) {
        console_printf("audio-listen: play=%u/5 seconds=6 volume=25\n",(uint64_t)i+1);
        int64_t pid=process_spawn_background_elf_args_quiet("/fat/bin/playwav","/fat/share/examples/stereo.wav");
        if(pid<1){ok=false;break;}
        uint64_t status=1;int64_t result;
        while((result=process_wait((uint64_t)pid,&status,true))==0 && timer_monotonic_us()<deadline)audio_listen_pause();
        if(result==0) {
            (void)audio_request(SRV_AUDIO_STOP,0);
            (void)process_signal_target(pid,9);
            uint64_t retire=timer_monotonic_us()+5000000;
            while((result=process_wait((uint64_t)pid,&status,true))==0 && timer_monotonic_us()<retire)audio_listen_pause();
            ok=false;
        }
        if(result==0) {
            console_write("audio-listen: HALTED player retirement incomplete; live state retained\n");
            console_sync();__asm__ volatile("cli":::"memory");halt_forever();
        }
        struct srv_pcm_status pcm;uint64_t owner;
        audio_stream_snapshot(&pcm,&owner);
        ok=ok && result==pid && status==0 && owner==0 && pcm.state==SRV_PCM_DONE &&
            pcm.submitted_bytes==1152000 && pcm.underruns==0;
        bytes+=pcm.submitted_bytes;underruns+=pcm.underruns;
        if(ok)completed++;
    }
    bool stopped=audio_listen_control(SRV_AUDIO_STOP,0);
    bool quiet=stopped && audio_listen_control(SRV_AUDIO_VOLUME,1);
    uint64_t elapsed=timer_monotonic_us()-begin;
    ok=ok && completed==5 && elapsed>=30000000 && elapsed<35000000 && quiet;
    console_printf("audio-listen: result=%s plays=%u seconds=30 volume=25 bytes=%u underruns=%u elapsed_us=%u stopped=%s quiet=%s\n",
        ok?"PASS":"FAIL",(uint64_t)completed,bytes,underruns,elapsed,stopped?"yes":"NO",quiet?"yes":"NO");
    audio_print_status();return ok;
}


/* Explicit boot-only diagnostic, before runtime drivers or user processes.
 * The secondary VirtIO device never becomes the inherited display owner. */
static void report_virtio_present_end(bool restored) {
    struct virtio_gpu_present_stats stats;
    virtio_gpu_present_get_stats(&stats);
    console_printf("virtio-gpu-present: frames=%u skipped=%u copied_bytes=%u transferred_bytes=%u reset=%s\n",
        stats.presented_frames, stats.skipped_frames, stats.copied_bytes,
        stats.transferred_bytes, restored ? "ok" : "failed");
}

static enum virtio_gpu_layout virtio_layout;
static bool begin_virtio_present(void) {
    return virtio_gpu_present_begin_layout(virtio_layout);
}

static struct display_present_backend virtio_present_backend = {
    .use_inherited_staging = true,
    .prepare = virtio_gpu_present_prepare,
    .available = virtio_gpu_present_available,
    .active = virtio_gpu_present_active,
    .begin = begin_virtio_present,
    .frame = virtio_gpu_present_frame,
    .end = virtio_gpu_present_end,
    .configure = virtio_gpu_present_configure,
    .damage = virtio_gpu_present_damage,
    .set_checkpoint = virtio_gpu_present_set_checkpoint,
    .report_end = report_virtio_present_end,
};

static void boot_virtio_gpu_probe(void) {
    uint64_t physical=0;
    if(!framebuffer_request.response || !framebuffer_request.response->framebuffer_count ||
       !vmm_virt_to_phys((uint64_t)framebuffer_request.response->framebuffers[0]->address,&physical)) {
        console_write("virtio-gpu-probe: SKIP status=no-inherited-framebuffer\n");
        return;
    }
    struct virtio_gpu_probe_result result={0};
    bool ok=virtio_gpu_probe_run(physical,&result);
    console_printf("virtio-gpu-probe: %s status=%s width=%u height=%u fence=%u reset=%u quarantined=%u\n",
        ok?"PASS":result.status==VGPU_PROBE_UNAVAILABLE?"SKIP":"FAIL",
        virtio_gpu_probe_status_name(result.status),(uint64_t)result.width,(uint64_t)result.height,
        (uint64_t)result.fence_ok,(uint64_t)result.reset_ok,(uint64_t)result.quarantined);
}

#ifdef SRVROS_INTEL_GT_EARLY
#include "drivers/intel_gt_early.inc"
#ifdef SRVROS_AIR71_TRANSFER
#include "drivers/air71_marker.inc"
#endif
#ifdef SRVROS_AIR71_CRST
#include "drivers/air71_audio_panel.inc"
#endif
#ifdef SRVROS_AIR71_VCS1_RTC
/* Enter only from the verified RTC interval. Normal device startup stays
 * blocked until graphics, RTC, local timer and AP ownership all return. */
bool air_vcs1_capture(void) {
    extern bool intel_vcs1_rtc_complete(void);
    return early_takeover() && intel_vcs1_rtc_complete();
}
#endif
#ifdef SRVROS_INTEL_GT_DESKTOP
extern bool intel_air_desktop_reserve(void);
extern bool intel_air_desktop_open(struct limine_framebuffer *);
extern bool intel_air_desktop_close(void);
extern void intel_air_desktop_report(void);

#ifdef SRVROS_AIR_DESKTOP
static bool home_attached;
static const char *home_options;
/* Only the two ordinary Air7,2 RAM Home recipes. The controller still
 * validates the board, disk, GPT and filesystem before publishing /ssd. */
static bool home_ssd_requested(const char *options) {
    /* The S3 trial uses the ordinary desktop command line, but only the
     * parked USB workspace has a suspend and resume path. Leave AHCI off. */
    if (initramfs_find("/Air72-S3.entry")) return false;
    return cmdline_has_token(options,"srvros.storage=ram") &&
        cmdline_has_token(options,"srvros.desktop=session") &&
        cmdline_has_token(options,"srvros.smc=read-only") &&
        !cmdline_has_token(options,"srvros.aml=probe") &&
        (cmdline_has_token(options,"srvros.bcm4360=desktop") ||
         cmdline_has_token(options,"srvros.usb-network=ecm")) &&
        ahci_air72_platform();
}

static bool home_open(void) {
    if (home_attached) return false;
    if (home_ssd_requested(home_options) && !initramfs_find("/cfg/usb-write-trial.bin") &&
        !monitor_air72_home_open()) {
        console_sync();
        halt_forever();
    }
    home_attached=intel_air_desktop_open(framebuffer_request.response->framebuffers[0]);
    bool clean=home_attached || (display_access_allowed() && display_present_handoff_idle());
#ifdef SRVROS_AIR71_HOME
    const char *backend="air71";
#ifdef SRVROS_AIR71_SERVICES
    /* On framebuffer fallback keep audio keys and report unavailable
     * brightness through the same presenter gate. Never write PWM directly. */
    if (clean && cmdline_has_token(home_options,"srvros.laptop-services=brightness")) {
        bool range=cmdline_has_token(home_options,"srvros.smc=air71-range");
        gui_light_air71(range || cmdline_has_token(home_options,"srvros.smc=air71-keys"),range);
    }
#endif
#else
    const char *backend="air72";
#endif
    console_printf("desktop-home: display=%s early=%s\n",
        home_attached?backend:clean?"framebuffer":"blocked",early_stop);
    if (!clean && !monitor_air72_home_close()) halt_forever();
    return clean;
}

static bool home_close(void) {
    bool finished=monitor_air72_home_close();
#ifdef SRVROS_AIR71_SERVICES
    struct gui_light_stats keys=gui_light_stop();
    if(cmdline_has_token(home_options,"srvros.smc=air71-keys") ||
       cmdline_has_token(home_options,"srvros.smc=air71-range")) {
        finished=smc_air71_light_finish();
        struct smc_power_trace t;
        smc_power_trace_read(&t);
        console_printf("air71-keylight: F5=%u F6=%u checked=%u match=%u flags=%x up=%u down=%u peak=%u level=%u auto_off=%u off=%u errors=%u finished=%u slider=%u merged=%u limits=%u\n",
            (uint64_t)keys.kbd_dim,(uint64_t)keys.kbd_raise,(uint64_t)t.keyboard_checked,
            (uint64_t)t.keyboard_match,(uint64_t)t.keyboard_attributes,(uint64_t)t.light_up,
            (uint64_t)t.light_down,(uint64_t)t.light_peak,(uint64_t)t.light_level,
            (uint64_t)t.light_auto_off,(uint64_t)t.light_off,(uint64_t)t.light_errors,(uint64_t)finished,
            (uint64_t)t.light_slider,(uint64_t)t.light_merged,(uint64_t)t.light_limits);
    }
    console_printf("air71-keys: dim=%u raise=%u lowered=%u raised=%u\n",
        (uint64_t)keys.dim,(uint64_t)keys.raise,(uint64_t)keys.lowered,(uint64_t)keys.raised);
#endif
    bool ok=!home_attached || intel_air_desktop_close();
    if (ok) home_attached=false;
    console_printf("desktop-home: options=%s\n",home_options);
    xhci_print_input_summary();
    intel_air_desktop_report();
    return ok && finished;
}
extern bool intel_air_desktop_recent_frame(void);
static const struct desktop_display home_display={
    .open=home_open,.close=home_close,.recent_frame=intel_air_desktop_recent_frame
};
static int air_wifi_snapshot(struct srv_wifi_snapshot *cache) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    int result=wifi_service_snapshot(0,cache);
    if(flags&(1ull<<9)) __asm__ volatile("sti":::"memory");
    return result;
}
static void air_wifi_disable_interrupts(void) {
    __asm__ volatile("cli":::"memory");
}
#include "air_home_wifi.inc"
#else
/* Use the same Apple endpoint as the ordinary attended desktop. The
 * keyboard and trackpad are separate interfaces on one USB device. */
static struct xhci_trackpad_capture desktop_pad;
static bool desktop_input_ready(void) {
    xhci_trackpad_snapshot(&desktop_pad);
    return desktop_pad.found && desktop_pad.ready &&
        desktop_pad.pointer_enabled && desktop_pad.gestures_enabled;
}
#endif
#endif
#endif

static bool startup_journal_admitted;

static void air61_ssd_refuse(void) {
    boot_set_framebuffer_quiet(false);
    console_write("air61-ssd: REFUSED platform or invalid profile; restart manually\n");
    console_sync();
    halt_forever();
}

static void ssd_save_receipt(const char *cmdline, const char *receipt, bool discovery) {
    console_write("Saving the SSD probe receipt to the USB workspace.\n");
    if (!discovery) xhci_init();
    arch_enable_interrupts();
    workspace_boot(cmdline);
    bool saved = workspace_active() && !vfs_lookup(receipt) && bootlog_persist(receipt);
    bool unmounted = !workspace_active() || workspace_unmount();
    if (saved && unmounted) {
        console_write("SSD probe receipt saved. Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("SSD probe receipt unavailable or USB teardown failed. Photograph this screen and restart manually.\n");
    console_sync();
    halt_forever();
}

static void air61_ssd_trial(const char *cmdline, bool discovery) {
    bool port_state = cmdline_has_token(cmdline, "srvros.ssd-port-state=1");
    bool reset = cmdline_has_token(cmdline, "srvros.ssd-reset=port0");
    bool partition = cmdline_has_token(cmdline, "srvros.ssd-partition-read=1");
    const char *receipt = "/work/srvros-work/air61-ssd-probe.log";
    if (port_state) receipt = "/work/srvros-work/air61-ssd-port-state.log";
    if (reset) receipt = "/work/srvros-work/air61-ssd-port-reset.log";
    if (partition) receipt = "/work/srvros-work/air61-ssd-partition-read.log";
    if (discovery) receipt = "/work/srvros-work/air61-ssd-discovery.log";
    boot_set_framebuffer_quiet(false);
    console_clear();
    console_write(partition ? "Air6,1 read-only SSD probe. Checking GPT and EFI partition reads.\n" :
        "Air6,1 read-only SSD probe. Checking controller and sampling raw sectors.\n");
    if (!display_profile_is_air61() || !cmdline_tokens_unique(cmdline) ||
        (reset && !port_state) || (partition && !reset) ||
        (discovery && !partition) || !cmdline_has_token(cmdline, "srvros.storage=ram"))
        air61_ssd_refuse();
    console_printf("air61-ssd: profile %s\n", cmdline);
    enum ahci_probe_result result = discovery ? ahci_air61_discovery() : ahci_air61_probe(port_state, reset, partition);
    if (result == AHCI_PROBE_UNSAFE || result == AHCI_PROBE_REFUSED) {
        console_printf("air61-ssd: %s; photograph this screen and restart manually\n",
            result == AHCI_PROBE_UNSAFE ? "HALTED AHCI quiescence unproved" : "REFUSED controller or disk");
        console_sync();
        halt_forever();
    }
    console_printf("air61-ssd: result=%s internal_mounted=no ata_writes=0\n",
        result == AHCI_PROBE_PASS ? "PASS" : "FAIL");
    ssd_save_receipt(cmdline, receipt, discovery);
}

static unsigned scratch_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 16;
}

static bool scratch_take(const char **cursor, const char *literal) {
    const char *next = *cursor;
    while (*literal) if (*next++ != *literal++) return false;
    *cursor = next;
    return true;
}

static void air72_ssd_trial(const char *p) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    char volume[9]={0}, release[17]={0};
    char receipt[]="/work/srvros-work/air72-ssd-0000000000000000.log";
    char *digits=receipt+sizeof(receipt)-sizeof("0000000000000000.log");
    if (!ahci_air72_platform() ||
        !scratch_take(&p,"srvros.storage=ram srvros.capture=air72-ssd-")) goto refuse;
    bool write=scratch_take(&p,"write");
    if ((!write && !scratch_take(&p,"read-only")) ||
        !scratch_take(&p," srvros.workspace-volume=")) goto refuse;
    for (unsigned i=0;i<8;i++) {
        if (scratch_hex(*p)>=16) goto refuse;
        volume[i]=*p++;
    }
    if (!scratch_take(&p," srvros.ssd-release=")) goto refuse;
    for (unsigned i=0;i<16;i++) {
        if (scratch_hex(*p)>=16) goto refuse;
        digits[i]=release[i]=*p++;
    }
    if (*p) goto refuse;
    console_write(write ? "Air7,2 Ubuntu SSD write trial. Keep AC and the USB connected.\n" :
                  "Air7,2 automatic read-only SSD test. Keep the USB connected.\n");
    xhci_init();
    arch_enable_interrupts();
    if (!workspace_mount(volume) || vfs_lookup(receipt)) {
        if (workspace_active() && !workspace_unmount()) goto unsafe;
        console_write("air72-check: USB unavailable or receipt already exists. SSD untouched.\n");
    } else {
        console_printf("air72-check: release=%s workspace=%s\n",release,volume);
        console_write("Checking Ubuntu files and SSD shutdown.\n");
        bool passed=false;
        if (!monitor_air72_check(&passed,write ? release : NULL)) goto unsafe;
        console_printf("air72-check: release=%s result=%s\n",release,passed ? "PASS" : "FAIL");
        bool saved=bootlog_persist(receipt);
        if (!workspace_unmount() || !saved) goto unsafe;
        console_write("air72-check: report saved, USB unmounted\n");
    }
    console_write("Returning to Ubuntu.\n");
    console_sync();
    arch_reboot_unattended();
refuse:
    console_write("air72-check: REFUSED platform or invalid profile\n");
    console_sync();
    halt_forever();
unsafe:
    console_write("air72-check: HALTED. Stop or report unverified. Photograph this screen and power off.\n");
    console_sync();
    halt_forever();
}

static bool air62_ssd_profile(const char *p, bool partition, bool fat, bool ext4, bool walk,
                              bool files, bool ranges, bool browse, char release[16]) {
    bool session = scratch_take(&p, "srvros.storage=ram srvros.desktop=session srvros.ssd=read-only srvros.workspace-volume=");
    if (!session && !scratch_take(&p, "srvros.storage=ram srvros.capture=air62-ssd-read-only srvros.workspace-volume="))
        return false;
    for (unsigned i = 0; i < 8; i++) if (scratch_hex(*p++) >= 16) return false;
    bool standard = session && scratch_take(&p, " srvros.desktop-release=");
    if (!standard && !scratch_take(&p, " srvros.ssd-release=")) return false;
    for (unsigned i = 0; i < 16; i++) {
        if (scratch_hex(*p) >= 16) return false;
        release[i] = *p++;
    }
    if (standard) return browse && !partition && !fat && !ext4 && !walk && !files && !ranges &&
        (!*p || (scratch_take(&p, " srvros.ssd-health=read") &&
         (!*p || ((scratch_take(&p, " srvros.air62-home=trial") || scratch_take(&p, " srvros.air62-home=daily") ||
                   scratch_take(&p, " srvros.air62-home=scanout") || scratch_take(&p, " srvros.air62-home=backing") ||
#ifdef SRVROS_AIR62_SAVED
                   scratch_take(&p, " srvros.air62-home=saved") ||
#elif defined(SRVROS_AIR62_WIFI)
                   scratch_take(&p, " srvros.air62-home=wifi") ||
#elif defined(SRVROS_AIR62_PRESENT)
                   scratch_take(&p, " srvros.air62-home=present") ||
#elif defined(SRVROS_AIR62_MOTION)
                   scratch_take(&p, " srvros.air62-home=motion") ||
#elif defined(SRVROS_AIR62_FLIP)
                   scratch_take(&p, " srvros.air62-home=flip") ||
#elif defined(SRVROS_AIR62_REHEARSE)
                   scratch_take(&p, " srvros.air62-home=map") ||
#endif
                   scratch_take(&p, " srvros.air62-home=ggtt")) && !*p))));
    if (session) return browse && !partition && !fat && !ext4 && !walk && !files && !ranges &&
        scratch_take(&p, " srvros.ssd-browse=") &&
        (scratch_take(&p, "desktop") || scratch_take(&p, "files")) && !*p;
    if (browse) return !partition && !fat && !ext4 && !walk && !files && !ranges &&
        scratch_take(&p, " srvros.ssd-browse=") &&
        (scratch_take(&p, "1") || scratch_take(&p, "auto") ||
         scratch_take(&p, "general") || scratch_take(&p, "explore") ||
         scratch_take(&p, "desktop") || scratch_take(&p, "files")) && !*p;
    if (partition && !scratch_take(&p, " srvros.ssd-partition-read=1")) return false;
    if (fat && (!partition || !scratch_take(&p, " srvros.ssd-efi-fat32=1"))) return false;
    if (ext4 && (!partition || fat || !scratch_take(&p, " srvros.ssd-ext4-super=1"))) return false;
    if (walk && (!ext4 || !scratch_take(&p, " srvros.ssd-ext4-walk=1"))) return false;
    if (files && (!walk || !scratch_take(&p, " srvros.ssd-ext4-files=1"))) return false;
    if (ranges && (!files || !scratch_take(&p, " srvros.ssd-ext4-ranges=1"))) return false;
    return !*p;
}

static void air62_ssd_trial(const char *cmdline) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    bool partition = cmdline_has_token(cmdline, "srvros.ssd-partition-read=1");
    bool fat = cmdline_has_token(cmdline, "srvros.ssd-efi-fat32=1");
    bool ext4 = cmdline_has_token(cmdline, "srvros.ssd-ext4-super=1");
    bool walk = cmdline_has_token(cmdline, "srvros.ssd-ext4-walk=1");
    bool files = cmdline_has_token(cmdline, "srvros.ssd-ext4-files=1");
    bool ranges = cmdline_has_token(cmdline, "srvros.ssd-ext4-ranges=1");
    /* Keep the previous trial's receipt. Only the validated release digits
     * replace the placeholder, leaving the fixed suffix and NUL intact. */
    char receipt[] = "/work/srvros-work/air62-ssd-files-0000000000000000.log";
    char *release = receipt + sizeof(receipt) - sizeof("0000000000000000.log");
    if (!display_profile_is_air62_board() ||
        !air62_ssd_profile(cmdline, partition, fat, ext4, walk, files, ranges, false, release)) {
        console_write("air62-ssd: REFUSED platform or invalid profile; restart manually\n");
        console_sync();
        halt_forever();
    }
    console_write("Air6,2 read-only SSD check. Leave USB connected. Automatic return to Ubuntu.\n");
    console_printf("air62-ssd: profile %s\n", cmdline);
    pci_init();
    enum ahci_probe_result result = ahci_air62_probe(partition,
        ranges ? AIR62_EXT4_RANGES : files ? AIR62_EXT4_FILES : walk ? AIR62_EXT4_WALK : ext4 ? AIR62_EXT4_SUPER : AIR62_EFI,
        ranges ? air62_ext4_ranges : files ? air62_ext4_files : walk ? air62_ext4_walk : ext4 ? air62_ext4_check : fat ? air62_efi_check : NULL);
    if (result == AHCI_PROBE_UNSAFE || result == AHCI_PROBE_REFUSED) {
        console_printf("air62-ssd: %s. Photograph this screen and restart manually.\n",
            result == AHCI_PROBE_UNSAFE ? "HALTED AHCI quiescence unproved" : "REFUSED controller or disk");
        console_sync();
        halt_forever();
    }
    console_printf("air62-ssd: result=%s internal_mounted=no ata_writes=0\n",
        result == AHCI_PROBE_PASS ? "PASS" : "FAIL");
    ssd_save_receipt(cmdline, files ? receipt :
        walk ? "/work/srvros-work/air62-ssd-walk.log" :
        ext4 ? "/work/srvros-work/air62-ssd-ext4.log" :
        fat ? "/work/srvros-work/air62-ssd-fat.log" :
        partition ? "/work/srvros-work/air62-ssd-partition.log" :
        "/work/srvros-work/air62-ssd-probe.log", false);
}

static bool scratch_profile(const char *cmdline, bool internal, char volume[9], char identity[129], uint8_t proof[64]) {
    if (!scratch_take(&cmdline, "srvros.storage=ram srvros.capture=") ||
        !scratch_take(&cmdline, internal ? "air61-ssd-work" : "air61-ssd-scratch") ||
        !scratch_take(&cmdline, " srvros.workspace-volume="))
        return false;
    for (unsigned i = 0; i < 8; i++) {
        if (scratch_hex(*cmdline) >= 16) return false;
        volume[i] = *cmdline++;
    }
    volume[8] = 0;
    if (!scratch_take(&cmdline, " srvros.ssd-fixture=")) return false;
    for (unsigned i = 0; i < 128; i++) {
        unsigned nibble = scratch_hex(*cmdline);
        if (nibble >= 16) return false;
        identity[i] = *cmdline++;
        if (i & 1) proof[i / 2] |= nibble;
        else proof[i / 2] = nibble << 4;
    }
    identity[128] = 0;
    return !*cmdline;
}

static void scratch_path(char path[80], const char *identity, const char *filename) {
    const char *prefix = "/work/srvros-work/air61-ssd-";
    while (*prefix) *path++ = *prefix++;
    for (unsigned i = 0; i < 24; i++) *path++ = *identity++;
    while ((*path++ = *filename++)) {}
}

static void scratch_halt(const char *message) {
    console_printf("air61-scratch: %s\n", message);
    console_sync();
    halt_forever();
}

static void air61_scratch_trial(const char *cmdline, bool internal) {
    char volume[9], identity[129];
    uint8_t proof[64];
    boot_set_framebuffer_quiet(false);
    console_clear();
    if (!display_profile_is_air61() || !scratch_profile(cmdline, internal, volume, identity, proof))
        scratch_halt("REFUSED platform or invalid profile");

    char armed[80], written[80], verified[80];
    scratch_path(armed, identity, "-armed.log");
    scratch_path(written, identity, "-write.log");
    scratch_path(verified, identity, "-verify.log");
    xhci_init();
    arch_enable_interrupts();
    if (!workspace_mount(volume)) scratch_halt("REFUSED evidence USB unavailable");
    bool prior_arm = vfs_lookup(armed) != NULL;
    bool verify = vfs_lookup(written) != NULL;
    if (prior_arm != verify || vfs_lookup(verified)) {
        bool parked = workspace_unmount();
        scratch_halt(parked ? "REFUSED existing or interrupted trial" : "HALTED USB unmount failed");
    }
    console_printf("air61-scratch: profile %s\n", cmdline);
    console_printf("air61-scratch: phase=%s\n", verify ? "verify" : "write");
    bool arm_saved = verify || bootlog_persist(armed);
    if (!workspace_unmount() || !arm_saved) scratch_halt("HALTED attempt marker or USB unmount failed");

    enum ahci_probe_result result = ahci_air61_scratch(proof, verify, internal);
    if (result == AHCI_PROBE_UNSAFE)
        scratch_halt("HALTED AHCI ownership unproved, photograph this screen");
    console_printf("air61-scratch: result=%s internal_mounted=no\n",
        result == AHCI_PROBE_PASS ? "PASS" : "FAIL");
    const char *receipt = result == AHCI_PROBE_PASS ? (verify ? verified : written) : NULL;
    char failed[80];
    if (!receipt) {
        scratch_path(failed, identity, verify ? "-verify-failed.log" : "-write-failed.log");
        receipt = failed;
    }
    if (!workspace_mount(volume)) scratch_halt("HALTED receipt USB unavailable");
    bool saved = !vfs_lookup(receipt) && bootlog_persist(receipt);
    if (!workspace_unmount() || !saved) scratch_halt("HALTED receipt or USB unmount failed");
    if (result != AHCI_PROBE_PASS) scratch_halt("FAIL receipt saved, power off");
    if (verify && !internal) scratch_halt("PASS reboot readback saved, power off before reinstalling Ubuntu SSD");
    if (internal)
        console_write(verify ? "air61-scratch: reboot readback saved. Returning to Ubuntu.\n" :
            "air61-scratch: write and flush saved. Returning to Ubuntu before readback.\n");
    else console_write("air61-scratch: write and flush receipt saved. Rebooting to verify.\n");
    console_sync();
    arch_reboot_unattended();
}

static void startup_checkpoint(uint32_t phase,uint64_t flags) {
    if(!startup_journal_admitted)return;
    if(startup_journal_checkpoint(phase,flags))return;
    boot_set_framebuffer_quiet(false);
    console_write("Startup diagnostic could not commit its independent record. Earlier records remain on the internal disk. Return to Ubuntu manually.\n");
    console_sync();halt_forever();
}

#ifdef SRVROS_PRO112_BROKER
#include "../diagnostics/pro112_broker.inc"
#endif
#ifdef SRVROS_PRO112_INTERACTIVE
static bool home112_logged;
#endif
static void retina_desktop_trial(const char *cmdline) {
#ifdef SRVROS_PRO112_BROKER
    broker112_report();
#endif
    bool saved = false;
    bool sound_trial = cmdline_has_token(cmdline,"srvros.sound-trial=1");
    console_printf("retina-trial: boot options=%s\n", cmdline);
    struct console_display_info display;
    if (console_display_info(&display)) {
        console_printf("retina-trial: firmware scale=%u\n", (uint64_t)display_profile_scale(display.width, display.height));
    }
    if (!sound_trial && display_profile_is_pro112_board()) {
        const struct limine_framebuffer_response *r = framebuffer_request.response;
        const struct limine_framebuffer *fb = r && r->framebuffer_count == 1 && r->framebuffers ?
            r->framebuffers[0] : NULL;
        const struct pci_device *gpu = pci_find_by_class(3, 0);
        struct pro112_surface surface;
        const char *status = pro112_surface_check(gpu, fb, vmm_virt_to_phys, &surface);
        console_printf("pro112-surface: v=1 cpu_view=%s pages=%u offset=%x bar2=%x pitch=%u ownership=0\n",
            status, (uint64_t)surface.pages, surface.offset, gpu ? (uint64_t)gpu->bar[2] : 0,
            fb ? fb->pitch : 0);
    }
#ifdef SRVROS_PRO112_DISPLAY
    extern void pro112_hold_check(bool);
    extern bool pro112_hold_finish(bool);
    extern void pro112_shadow_start(struct limine_framebuffer_response *);
    extern bool pro112_shadow_stop(void);
    bool hold_clean=true;
#endif
    /* An untimed trial needs rolling snapshots after the boot log wraps. */
    if (!workspace_active()) {
        console_write("retina-trial: workspace unavailable; desktop skipped\n");
#ifdef SRVROS_PRO112_ECAM
    } else if (!(display_profile_is_pro112_board() && !sound_trial ?
#ifdef SRVROS_PRO112_INTERACTIVE
                 (home112_logged || workspace_log_start_extended_capture()) : workspace_log_start())) {
#elif defined(SRVROS_PRO112_APPS)
                 workspace_log_start_extended_capture() : workspace_log_start())) {
#elif defined(SRVROS_PRO112_ALIAS)
                 workspace_log_start_large_capture() : workspace_log_start())) {
#else
                 workspace_log_start_capture() : workspace_log_start())) {
#endif
#else
    } else if (!(sound_trial ? workspace_log_start_sound_trial() : workspace_log_start())) {
#endif
        console_write("retina-trial: logging unavailable; desktop skipped\n");
    } else {
        const char *args = sound_trial ? "--sound-trial --scale=2" :
            cmdline_has_token(cmdline,"srvros.retina-screenshot=1") ? "--retina-screenshot" : "--retina-trial";
        bool launch=true;
#ifdef SRVROS_PRO112_BROKER
        launch=broker112.vm;
#endif
#ifdef SRVROS_PRO112_SERIES
        extern bool xhci_pro112_trial_input_ready(void);
        if(display_profile_is_pro112_board() && !sound_trial) {
#ifdef SRVROS_PRO112_GT
            launch=false;
            console_write("pro112-gt-auto: desktop=0 saving=1\n");
#else
            launch=xhci_pro112_trial_input_ready();
            console_printf("pro112-input: topcase_ready=%u launch=%u\n",(uint64_t)launch,(uint64_t)launch);
            if(!launch)console_write("retina-trial: built-in input unavailable; desktop skipped\n");
#endif
        }
#endif
#ifdef SRVROS_PRO112_DISPLAY
        pro112_hold_check(false);
        /* A skipped desktop cannot consume the presentation handoff. */
        if(launch)pro112_shadow_start(framebuffer_request.response);
#endif
        bool returned = launch && process_run_elf_args("/fat/bin/deskd", args);
#ifdef SRVROS_PRO112_DISPLAY
        /* Drain the periodic reader before clearing or releasing its RAM. */
        hold_clean=workspace_log_quiesce(10000) && pro112_shadow_stop() && pro112_hold_finish(returned);
#ifdef SRVROS_PRO112_PRESENT
        hold_clean=hold_clean && q112_release();
#endif
#endif
        if (sound_trial) audio_print_status();
        xhci_print_input_summary();
        console_printf("retina-trial: desktop returned=%u\n", (uint64_t)returned);
        saved = workspace_log_stop();
    }
#ifdef SRVROS_PRO112_DISPLAY
    /* Missing workspace or logging failure also ends the reservation. */
#ifdef SRVROS_PRO112_PRESENT
    hold_clean=hold_clean && pro112_hold_finish(false) && q112_release();
#endif
    if (!hold_clean || !pro112_hold_finish(false)) {
        if (workspace_active()) workspace_unmount();
        boot_set_framebuffer_quiet(false);
        console_write("Pro11,2: reservation cleanup failed. Restart manually.\n");
        console_sync();
        halt_forever();
    }
#endif
    if (!workspace_active() || workspace_unmount()) {
        console_printf("retina-trial: saved=%u USB unmounted=yes; returning to Ubuntu\n", (uint64_t)saved);
        console_sync();
        arch_reboot_unattended();
    }
    boot_set_framebuffer_quiet(false);
    console_write("Retina trial: workspace unmount failed. Restart manually after recording this message.\n");
    console_sync();
    __asm__ volatile("cli":::"memory");
    halt_forever();
}

static bool journaled_usb_radio_recipe(const char *cmdline,const char *capture) {
    const struct { const char *prefix; unsigned hex_digits; } tokens[] = {
        {"srvros.storage=ram",0},
        {"srvros.workspace-volume=",8},
        {"srvros.desktop-release=",16},
        {capture,0},
        {"srvros.startup-journal=1",0},
        {"srvros.capture-failure=reboot",0},
    };
    for(size_t i=0;i<sizeof tokens/sizeof tokens[0];i++) {
        while(*cmdline && char_is_separator(*cmdline))cmdline++;
        for(const char *p=tokens[i].prefix;*p;p++)
            if(*cmdline++!=*p)return false;
        for(unsigned n=0;n<tokens[i].hex_digits;n++) {
            char c=*cmdline++;
            if(!((c>='0' && c<='9') || (c>='a' && c<='f')))return false;
        }
        if(!char_is_separator(*cmdline))return false;
    }
    while(*cmdline && char_is_separator(*cmdline))cmdline++;
    return !*cmdline;
}

static bool ehci_trial_release(const char *cmdline, char release[17], const char *mode, char log_volume[9]) {
    const char *prefix[] = { "srvros.storage=ram srvros.ehci=", mode, " srvros.ehci-release=" };
    for (unsigned i = 0; i < sizeof(prefix) / sizeof(prefix[0]); i++) {
        for (const char *p = prefix[i]; *p; p++) {
            if (*cmdline++ != *p) return false;
        }
    }
    for (unsigned i = 0; i < 16; i++) {
        char c = *cmdline++;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        release[i] = c;
    }
    release[16] = '\0';
    if (!*cmdline) return true;
    if (!log_volume) return false;
    for (const char *p = " srvros.ehci-log-volume="; *p; p++) {
        if (*cmdline++ != *p) return false;
    }
    for (unsigned i = 0; i < 8; i++) {
        char c = *cmdline++;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        log_volume[i] = c;
    }
    log_volume[8] = '\0';
    return !*cmdline;
}

static void ehci_ethernet_trial(const char *release, const char *volume, bool packets) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    console_printf("MacBookPro8,1 wired Ethernet %s. Release %s.\n", packets ? "packet and DHCP trial" : "probe", release);
    console_write("Keep the Ethernet cable and flash drive connected. No input needed.\n");
    console_sync();

    /* The Q35 refusal rehearsal uses the ordinary USB workspace fallback. */
    xhci_init();
    bool mounted = ehci_desktop_workspace_start(volume);
    console_printf("ehci-ethernet: release=%s phase=startup workspace=%u\n", release, (uint64_t)mounted);
    bool startup = mounted && ehci_ethernet_workspace_report(release, true);
    console_printf("ehci-ethernet: startup_report=%s; sampling the controller and PHY\n",
        startup ? "saved" : "unverified");
    console_sync();

    enum bcm57765_probe_result result = packets ? bcm57765_packet_trial() : bcm57765_probe();
    const char *state = result == BCM57765_DHCP_OK ? "DHCP_OK" : result == BCM57765_LINK_UP ? "LINK_UP" :
        result == BCM57765_LINK_DOWN ? "LINK_DOWN" :
        result == BCM57765_REFUSED ? "REFUSED" :
        result == BCM57765_UNSAFE ? "UNSAFE" : "INCOMPLETE";
    console_printf("ehci-ethernet: release=%s phase=final result=%s packet_io=%u\n",
        release, state, (uint64_t)packets);
    bool final = mounted && ehci_ethernet_workspace_report(release, false);
    bool retired = ehci_desktop_workspace_stop();
    console_printf("ehci-ethernet: startup=%s final=%s workspace_retirement=%s\n",
        startup ? "saved" : "unverified", final ? "saved" : "unverified", retired ? "safe" : "unverified");
    if (retired && result != BCM57765_UNSAFE) {
        console_write("Ethernet probe finished. Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("A device did not retire cleanly. Restart manually to return to Ubuntu.\n");
    console_sync();
    halt_forever();
}

struct s3_lid_checkpoint {
    const char *release;
    bool retired;
};

static void ehci_sdxc_trial(const char *release, const char *volume, enum pro81_sdxc_mode mode) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    bool active = mode != PRO81_SDXC_PROBE;
    const char *title = mode == PRO81_SDXC_WRITE ? "exFAT scratch-file trial" :
        mode == PRO81_SDXC_MOUNT ? "read-only exFAT trial" :
        mode == PRO81_SDXC_READ ? "read-only block trial" : "host probe";
    console_printf("MacBookPro8,1 SDXC %s. Release %s.\n", title, release);
    console_write(active ? "Leave the SD card and USB flash drive attached. No input needed.\n" :
        "Leave the flash drive attached. The probe reads host registers and returns to Ubuntu.\n");
    console_sync();
    xhci_init(); /* Workspace fallback for the foreign-platform VM. */
    bool mounted = ehci_desktop_workspace_start(volume);
    bool startup = mounted && ehci_sdxc_workspace_report(release, true);
    bool sdxc_safe = true;
    const char *result = startup ? pro81_sdxc_probe(mode, &sdxc_safe) : "INCOMPLETE";
    console_printf("ehci-sdxc-pci: release=%s phase=final result=%s\n", release, result);
    bool final = mounted && ehci_sdxc_workspace_report(release, false);
    bool retired = ehci_desktop_workspace_stop();
    console_printf("ehci-sdxc-pci: startup=%s final=%s workspace_retirement=%s\n",
        startup ? "saved" : "unverified", final ? "saved" : "unverified", retired ? "safe" : "unverified");
    if (retired && sdxc_safe && (!active || final)) {
        console_write("SDXC host probe finished. Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("SDXC or workspace cleanup could not be verified. Restart manually to return to Ubuntu.\n");
    console_sync();
    halt_forever();
}

#ifdef SRVROS_AIR61_DESKTOP
struct limine_framebuffer *air61_desktop_fb(void) {
    struct limine_framebuffer_response *r=framebuffer_request.response;
    return r && r->framebuffer_count==1 && r->framebuffers ? r->framebuffers[0] : NULL;
}
bool air61_drag_trial,air61_sustained;
bool air61_home,air61_session,air61_laptop_services;
#ifdef SRVROS_AIR61_HOME_IDLE
extern bool air61_adaptive_trial,air61_adaptive_home;
extern uint64_t air61_released_at(uint64_t us);
#endif
static uint64_t air61_last_present;
void air61_presented(void) {
    __atomic_store_n(&air61_last_present,timer_monotonic_us(),__ATOMIC_RELEASE);
}
#ifdef SRVROS_AIR61_SERVICES
/* One logger writer. Preserve the first 96 quiet checkpoints independently
 * of the rotating USB log. All values are cached, no extra device queries. */
static struct air61_point {
    uint64_t us,ticks,idle,switches,energy_us,energy,source_us;
    uint64_t uv,mperf;
    struct power_idle_raw residency;
    uint32_t shift,flags,charge,fan,valid,mhz;
    int32_t temp;
    int64_t current;
} air61_points[96];
static unsigned air61_count;
static void air61_checkpoint(void) {
    unsigned i=__atomic_load_n(&air61_count,__ATOMIC_RELAXED);
    if(i>=sizeof(air61_points)/sizeof(air61_points[0]))return;
    struct scheduler_stats cpu;scheduler_snapshot(&cpu);
    struct battery_service_status b;battery_service_status(&b);
    struct power_snapshot p;power_status(&p);
    struct srv_smc_status fan;smc_status(&fan);
    struct srv_thermal_status t;thermal_status(&t);
    air61_points[i]=(struct air61_point){
        .us=timer_monotonic_us(),.ticks=cpu.sampled_ticks,.idle=cpu.idle_ticks,.switches=cpu.switches,
        .energy_us=p.raw.us,.energy=p.raw.energy,.shift=(p.flags&POWER_ENERGY_VALID)?p.energy_shift:0,
        .uv=b.sample.voltage_uv,.mperf=p.raw.mperf,
        .mhz=(p.flags&POWER_FREQUENCY_VALID)?p.nominal_mhz:0,
        .valid=p.idle.valid,.residency=p.idle.raw,
        .flags=b.flags,.charge=b.sample.relative_soc,.current=b.sample.current_ua,.source_us=b.sample.completed_us,
        .fan=fan.fan_millirpm,.temp=t.package_mc};
    __atomic_store_n(&air61_count,i+1,__ATOMIC_RELEASE);
}
static void air61_report_points(void) {
    unsigned count=__atomic_load_n(&air61_count,__ATOMIC_ACQUIRE);
    for(unsigned i=0;i<count;i++) {
        const struct air61_point *r=air61_points+i;
        const uint64_t *t=r->residency.ticks;
#ifdef SRVROS_AIR61_HOME_IDLE
        if(air61_adaptive_trial)
            console_printf("air61-gap: us=%u released_us=%u\n",r->us,air61_released_at(r->us));
#endif
        console_printf("air61-idle: us=%u ticks=%u idle=%u switches=%u energy_us=%u energy=%u shift=%u battery_us=%u flags=%u soc=%u ua=%d fan_millirpm=%u package_mc=%d "
            "uv=%u mperf=%u mhz=%u valid=%u t0=%u t1=%u c3=%u c6=%u c7=%u pc2=%u pc3=%u pc6=%u pc7=%u pc8=%u pc9=%u pc10=%u\n",
            r->us,r->ticks,r->idle,r->switches,r->energy_us,r->energy,(uint64_t)r->shift,r->source_us,
            (uint64_t)r->flags,(uint64_t)r->charge,r->current,(uint64_t)r->fan,(int64_t)r->temp,
            r->uv,r->mperf,(uint64_t)r->mhz,(uint64_t)r->valid,r->residency.tsc_begin,r->residency.tsc_end,
            t[0],t[1],t[2],t[3],t[4],t[5],t[6],t[7],t[8],t[9]);
    }
}
#endif
static bool air61_recent(void) {
    /* A long frame or stationary hold is still part of a drag. */
    if(air61_session && mouse_primary_held())return true;
    uint64_t last=__atomic_load_n(&air61_last_present,__ATOMIC_ACQUIRE);
    uint64_t now=timer_monotonic_us();
    /* Leave room for a short pause or re-grip before starting synchronous I/O. */
    bool recent=last && now>=last && now-last<(air61_session?300000u:150000u);
#ifdef SRVROS_AIR61_SERVICES
    if(!recent && air61_laptop_services && display_profile_is_air61_board())air61_checkpoint();
#endif
    return recent;
}

/* Only the terminal Air trial owns this init tree. Start it after mapping
 * admission and retire every descendant before verifying sole-root return. */
static int air61_compare(const char *a,const char *b) {
    while(*a && *a==*b){a++;b++;}
    return *a-*b;
}
static unsigned air61_services(uint64_t token) {
    uint64_t index=0,pid;
    const char *name,*state;
    unsigned mask=0;
    while((index=process_list(index,&pid,&name,&state))) {
        if(process_lifetime_of(pid)!=token || air61_compare(state,"background"))continue;
        if(!air61_compare(name,"/init"))mask|=1;
        if(!air61_compare(name,"/fat/bin/svscan"))mask|=2;
        if(!air61_compare(name,"/fat/bin/webd"))mask|=4;
    }
    return mask;
}
static bool air61_retire(uint64_t token) {
    if(!process_lifetime_revoke(token))return false;
    uint64_t start=timer_monotonic_us();
    do {
        struct process_lifetime_status state;
        if(!process_lifetime_drain(token) || !process_lifetime_status(token,&state))return false;
        if(!state.members)return process_lifetime_release(token);
        scheduler_yield();
    } while(timer_monotonic_us()-start<2000000);
    return false;
}
static bool air61_run_desktop(const char *args) {
    if(!vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()))return false;
    __asm__ volatile("sti" ::: "memory");
    unsigned status=1;
    uint64_t token=0;
    bool ready=true;
    if(air61_sustained) {
        token=process_lifetime_create();
        int64_t pid=token?process_lifetime_spawn(token,"/init","--system"):-1;
        ready=pid>0 && process_set_reaper(pid) && process_wait_startup(pid,200);
        uint64_t start=timer_monotonic_us();
        while(ready && (air61_services(token)&3)!=3 && timer_monotonic_us()-start<1000000)scheduler_yield();
        unsigned mask=token?air61_services(token):0;
        ready=ready && (mask&3)==3 && workspace_log_active();
        console_printf("air61-system: pid=%u services=%u ready=%u start_us=%u\n",
            (uint64_t)pid,(uint64_t)mask,(uint64_t)ready,timer_monotonic_us());
    }
    bool ok;
#ifdef SRVROS_AIR61_SERVICES
    if(air61_laptop_services) {
        bool native=display_profile_is_air61_board();
        if(ready && native) {gui_light_air61();air61_delivery_begin();}
        ok=ready && battery_home_desktop_logged_session_run(
            rsdp_request.response?rsdp_request.response->address:NULL,memmap_request.response);
        if(ready && native) {
            const struct air61_deliveries *log=air61_delivery_end();
            uint64_t n=log->total>AIR61_DELIVERIES?AIR61_DELIVERIES:log->total;
            console_printf("air61-deliveries: retained=%u dropped=%u\n",n,log->total-n);
            for(uint64_t i=0;i<n;i++) {
                const struct air61_delivery *r=&log->rows[i];
                console_printf("air61-delivery: v1 %u %u %u %u %u %u %u %u %u %u %u\n",
                    i+1,r->previous,r->scan,r->oldest,r->newest,r->first_report,
                    r->last_report,r->max_gap,r->reports,r->changed,r->empty);
            }
        }
        struct battery_service_status battery;
        battery_service_status(&battery);
        if(native) {
            struct gui_light_stats keys=gui_light_stop();
            bool stopped=smc_quiesce();
            struct smc_power_trace k;smc_power_trace_read(&k);
            console_printf("air61-keys: down=%u up=%u lower=%u raise=%u f5=%u f6=%u checked=%u match=%u attr=%u baseline=%u peak=%u final=%u errors=%u stopped=%u\n",
                (uint64_t)keys.dim,(uint64_t)keys.raise,(uint64_t)keys.lowered,(uint64_t)keys.raised,
                (uint64_t)keys.kbd_dim,(uint64_t)keys.kbd_raise,(uint64_t)k.keyboard_checked,
                (uint64_t)k.keyboard_match,(uint64_t)k.keyboard_attributes,(uint64_t)k.light_baseline,
                (uint64_t)k.light_peak,(uint64_t)k.light_level,(uint64_t)k.light_errors,(uint64_t)stopped);
            console_printf("air61-keyboard: slider=%u auto_off=%u off=%u\n",
                (uint64_t)k.light_slider,(uint64_t)k.light_auto_off,(uint64_t)k.light_off);
            air61_report_points();
            if(!stopped)ok=false;
        }
        console_printf("air61-services: completed=%u battery_state=%u error=%u attempts=%u rejected=%u\n",
            (uint64_t)ok,(uint64_t)battery.state,(uint64_t)battery.error,battery.attempts,battery.rejected);
    } else
#endif
    ok=ready && (air61_home ? desktop_home_run_logged(!air61_session) :
                      process_run_elf_args_status("/fat/bin/deskd",args,&status));
    if(air61_sustained) {
        uint64_t end=timer_monotonic_us();
        unsigned mask=token?air61_services(token):0;
        bool retired=token && air61_retire(token);
        console_printf("air61-system-end: services=%u retired=%u end_us=%u\n",
            (uint64_t)mask,(uint64_t)retired,end);
        ok=ok && (mask&3)==3 && retired && workspace_log_active();
    }
    __asm__ volatile("cli" ::: "memory");
    return ok && (air61_home || !status);
}
#ifdef SRVROS_AIR61_WIFI
#include "air_bcm4360_prompt.inc"
#include "air61_wifi.inc"
#endif
bool air61_desktop_client(void) {
#ifdef SRVROS_AIR61_WIFI
    if(air61_radio.armed)return air61_wifi_session();
#endif
    return air61_run_desktop(air61_sustained?"--air61-sustained":air61_drag_trial?"--air61-drag":"--air61-window");}
#include "../diagnostics/air61_client_fixture.inc"
#endif

#if SRVROS_PRO81_PRIVATE == 7
#define DISPLAY_MODE "display-desktop"
#define DISPLAY_PASS "PRESENTED"
bool pro81_desktop_client(unsigned pass) {
    if (pass > 1 || !vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space())) return false;
    console_printf("pro81-desktop: launching=%u\n", (uint64_t)pass+1);
    __asm__ volatile ("sti" ::: "memory");
    bool ok = process_run_elf_args("/fat/bin/deskd", pass ? "--pro81-reopen" : "--pro81-present");
    __asm__ volatile ("cli" ::: "memory");
    return ok;
}
#elif SRVROS_PRO81_PRIVATE == 6
#define DISPLAY_MODE "display-motion"
#define DISPLAY_PASS "ROTATED"
#elif SRVROS_PRO81_PRIVATE == 5
#define DISPLAY_MODE "display-present"
#define DISPLAY_PASS "RESTORED"
#elif SRVROS_PRO81_PRIVATE == 4
#define DISPLAY_MODE "display-ring"
#define DISPLAY_PASS "PARKED"
#elif SRVROS_PRO81_PRIVATE == 3
#define DISPLAY_MODE "display-wake"
#define DISPLAY_PASS "QUIET"
#elif SRVROS_PRO81_PRIVATE == 2
#define DISPLAY_MODE "display-flip"
#define DISPLAY_PASS "RESTORED"
#elif SRVROS_PRO81_PRIVATE == 1
#define DISPLAY_MODE "display-own"
#define DISPLAY_PASS "OWNED"
#else
#define DISPLAY_MODE "display-probe"
#define DISPLAY_PASS "CAPTURED"
#endif

static bool pro81_display_resident;
static struct {
    enum pro81_desktop_kind kind;
    bool sdxc, telemetry, degraded, wired, wifi;
} pro81_profile;
#if !defined(SRVROS_PRO81_PRIVATE) && !defined(SRVROS_INTEL_GT_EARLY) && !defined(SRVROS_AIR_DESKTOP)
#define PRO81_REGULAR_DISPLAY
static enum pro81_display_result regular_display_init(struct limine_framebuffer *fb) {
    enum pro81_display_result result = pro81_display_init(fb, memmap_request.response);
    pro81_display_resident = result == PRO81_CAPTURED;
    console_printf("pro81-display: backend=%s\n", pro81_display_resident ? "double-buffered" :
        result == PRO81_REFUSED ? "inherited" : "quarantined");
    return result;
}

/* Exercise unmodified ordinary launches, including console handback. */
static enum pro81_display_result regular_display_test(struct limine_framebuffer *fb) {
    enum pro81_display_result result = regular_display_init(fb);
    if (result != PRO81_CAPTURED) return result;
    for (unsigned pass = 1; pass <= 2; ++pass) {
        console_printf("pro81-display: launching=%u --apps\n", (uint64_t)pass);
        __asm__ volatile ("sti" ::: "memory");
        bool ok = process_run_elf_args("/fat/bin/deskd", "--apps");
        __asm__ volatile ("cli" ::: "memory");
        if (!display_present_handoff_idle()) return PRO81_MAPPING_FAULT;
        if (!ok || !pro81_display_session_restored(pass) ||
            !vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space())) return PRO81_REFUSED;
        console_printf("pro81-display: returned=%u console=ready\n", (uint64_t)pass);
        console_sync();
    }
    return result;
}
#endif

static void ehci_display_trial(const char *release, const char *volume, bool desktop, bool input, bool regular) {
    if (desktop) __asm__ volatile ("cli" ::: "memory");
    boot_set_framebuffer_quiet(false);
    console_clear();
    console_printf("MacBookPro8,1 %s. Release %s.\n", regular ? "display-regular" : DISPLAY_MODE, release);
    console_write(regular ? "Keep USB attached. Use Return to console twice.\n" : desktop ? "Keep USB attached. Follow the checklist in Text twice.\n" :
                           "Keep the flash drive attached. No input needed.\n");
    console_sync();
    if (!desktop) xhci_init(); /* Disposable USB workspace on Q35. */
    bool mounted = ehci_desktop_workspace_start(volume);
    console_printf("ehci-snb-disp: release=%s phase=startup workspace=%u\n", release, (uint64_t)mounted);
    bool startup = mounted && ehci_display_workspace_report(release, true);
    struct limine_framebuffer_response *r = framebuffer_request.response;
    enum pro81_display_result result = PRO81_REFUSED;
    if (startup && (!desktop || input)) {
#if SRVROS_PRO81_PRIVATE == 7
        console_write("Two desktop passes. Use Return to console after each.\n"
                      "If unresponsive, wait three minutes, then photograph and restart.\n");
#elif SRVROS_PRO81_PRIVATE == 6
        console_write("Watch the white stripe move right on teal, then left on purple.\n"
                      "Look for breaks, scrambled tiles or flicker, then the console.\n"
                      "Keep USB attached. If stuck for 60 seconds, photograph and restart.\n");
#elif SRVROS_PRO81_PRIVATE == 5
        console_write("Testing GPU mapping restoration, then one brief teal image and return.\n"
                      "Keep USB connected. If stuck for 60 seconds, photograph the screen and restart.\n");
#elif SRVROS_PRO81_PRIVATE == 4
        console_write("Checking the idle blitter before a single disable. No flip.\n");
#elif SRVROS_PRO81_PRIVATE == 3
        console_write("Checking panel and GPU mappings, then waking and sampling the engines. No flip.\n");
#else
        if (!regular) console_write("Checking the inherited panel and sampling Pipe A twice.\n");
#endif
        console_sync();
        struct limine_framebuffer *fb = r && r->framebuffer_count == 1 && r->framebuffers ?
            r->framebuffers[0] : NULL;
#ifdef SRVROS_PRO81_PRIVATE
        result = pro81_private_trial(fb, memmap_request.response);
#else
#ifdef PRO81_REGULAR_DISPLAY
        if (regular && desktop) result = regular_display_test(fb);
        else
#endif
        result = pro81_display_probe(fb, memmap_request.response);
#endif
    }
    bool input_retired = true;
    if (desktop) {
        __asm__ volatile ("sti" ::: "memory");
        input_retired = ehci_desktop_trackpad_stop();
        __asm__ volatile ("cli" ::: "memory");
        console_printf("pro81-desktop: input=%u retired=%u\n", (uint64_t)input, (uint64_t)input_retired);
    }
    const char *status = !startup || !input_retired || (desktop && !input) ? "INCOMPLETE" :
        result == PRO81_CAPTURED ? (regular ? "PRESENTED" : DISPLAY_PASS) :
        result == PRO81_MAPPING_FAULT ? "FAULT" : "REFUSED";
    console_printf("ehci-snb-disp: release=%s phase=final result=%s\n", release, status);
    bool final = startup && ehci_display_workspace_report(release, false);
    bool retired = ehci_desktop_workspace_stop();
    console_printf("ehci-snb-disp: startup=%s final=%s workspace_retirement=%s\n",
        startup ? "saved" : "unverified", final ? "saved" : "unverified", retired ? "safe" : "unverified");
    if (input_retired && retired && final && result != PRO81_MAPPING_FAULT) {
        console_write("Display probe finished. Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("Report or cleanup incomplete. Photograph this screen and restart manually.\n");
    console_sync();
    halt_forever();
}

static bool ehci_lid_checkpoint_and_retire(void *context) {
    struct s3_lid_checkpoint *checkpoint = context;
    bool saved = !checkpoint->release || ehci_lid_update_startup_report(checkpoint->release);
    if (saved) checkpoint->retired = ehci_desktop_workspace_stop();
    console_printf("s3-workspace: sleep_checkpoint=%u checkpoint_retired=%u\n",
        (uint64_t)saved, (uint64_t)checkpoint->retired);
    return checkpoint->retired;
}

static void ehci_lid_trial(const char *release, const char *volume, bool s3_preflight, bool s3_sleep) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    console_printf("MacBookPro8,1 %s. Release %s.\n", s3_sleep ? "S3 lid sleep trial" : s3_preflight ? "S3 preflight" : "lid trial", release);
    console_write(s3_preflight ? "Keep the USB flash drive attached. No input needed.\n" :
        "Keep the USB flash drive and charger attached. Start with the lid open.\n");
    console_sync();

    xhci_init(); /* Workspace fallback for the foreign-platform VM. */
    bool mounted = ehci_desktop_workspace_start(volume);
    bool model = display_profile_is_pro81();
    uint8_t closed = 0;
    bool sampled = mounted && model && !s3_preflight && !s3_sleep && smc_lid_probe_start() && smc_lid_probe_read(&closed);
    console_printf("ehci-lidstate: release=%s phase=startup workspace=%u model=%u sample=%u raw=%u\n",
        release, (uint64_t)mounted, (uint64_t)model, (uint64_t)sampled, (uint64_t)closed);
    bool existing = mounted && s3_sleep && model && ehci_lid_startup_report_exists(release);
    bool startup = mounted && !existing && ehci_lid_workspace_report(release, true);
    bool preflight = s3_preflight && startup && s3_pro81_preflight(memmap_request.response);
    if (s3_preflight && startup) {
        bool retired = ehci_desktop_workspace_stop();
        bool mode = retired && preflight && s3_pro81_mode_roundtrip();
        bool reopened = retired && ehci_desktop_workspace_start(volume);
        console_printf("s3-workspace: before_retired=%u reopened=%u mode_roundtrip=%u\n",
            (uint64_t)retired, (uint64_t)reopened, (uint64_t)mode);
        mounted = reopened || workspace_active();
    }
    bool slept = false;
    if (existing) console_write("ehci-lidstate: existing startup report; skipped S3 on this restart\n");
    if (s3_sleep && startup && model) {
        struct s3_lid_checkpoint checkpoint = {.release = release};
        bool usb_safe = true;
        slept = s3_pro81_lid_sleep(rsdp_request.response ? rsdp_request.response->address : NULL,
            memmap_request.response, release, ehci_lid_checkpoint_and_retire, &checkpoint, &usb_safe, NULL, NULL);
        bool reopened = checkpoint.retired && usb_safe && ehci_desktop_workspace_start(volume);
        if (reopened) s3_pro81_lid_rtc_usb_ready();
        console_printf("s3-workspace: before_retired=%u reopened=%u usb_safe=%u\n",
            (uint64_t)checkpoint.retired, (uint64_t)reopened, (uint64_t)usb_safe);
        mounted = checkpoint.retired ? reopened : workspace_active();
    }
    unsigned transitions = 0;
    unsigned samples = 0;
    uint64_t elapsed = 0;
    if (startup && sampled && !closed) {
        console_write("Lid capture ready. Close the lid for five seconds and reopen it. Repeat when prompted.\n");
        console_sync();
        uint64_t start = timer_monotonic_us();
        uint64_t next_reminder = 15000000;
        while (transitions < 4 && elapsed < 90000000) {
            uint8_t next;
            if (!timer_delay_us(100000) || !smc_lid_probe_read(&next)) {
                console_write("ehci-lidstate: sampling failed\n");
                break;
            }
            samples++;
            elapsed = timer_monotonic_us() - start;
            if (elapsed >= next_reminder && !closed && next == closed) {
                console_write("Lid capture is waiting. Close the lid for five seconds, then reopen it.\n");
                console_sync();
                next_reminder = elapsed + 15000000;
            }
            if (next == closed) continue;
            closed = next;
            console_printf("ehci-lidstate: edge=%u raw=%u elapsed_us=%u\n",
                (uint64_t)++transitions, (uint64_t)closed, elapsed);
            if (transitions == 2) {
                console_write("First cycle recorded. Close the lid for five seconds and reopen it again.\n");
                console_sync();
            }
        }
    }
    console_printf("ehci-lidstate: samples=%u elapsed_us=%u last_raw=%u\n",
        (uint64_t)samples, elapsed, (uint64_t)closed);
    const char *result = !model ? "REFUSED" : preflight ? "CAPTURED" :
        (s3_sleep ? slept && mounted : transitions == 4) ? "PASS" : "INCOMPLETE";
    console_printf("ehci-lidstate: release=%s phase=final result=%s edges=%u sleep=%u\n",
        release, result, (uint64_t)transitions, (uint64_t)slept);
    bool final = mounted && ehci_lid_workspace_report(release, false);
    bool retired = ehci_desktop_workspace_stop();
    if (s3_sleep && final && retired) s3_pro81_lid_rtc_finish();
    console_printf("ehci-lidstate: startup=%s final=%s workspace_retirement=%s\n",
        startup ? "saved" : "unverified", final ? "saved" : "unverified", retired ? "safe" : "unverified");
    if (retired) {
        console_write("Lid trial finished. Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("Workspace retirement could not be verified. Restart manually to return to Ubuntu.\n");
    console_sync();
    halt_forever();
}

static void ehci_bcm4331_trial(const char *release, const char *volume, enum bcm4331_probe_mode mode) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    const char *trial = mode == BCM4331_STATION_RECONNECT ? "gateway and reconnect trial" :
        mode == BCM4331_STATION_DHCP ? "WPA2 and DHCP trial" : mode == BCM4331_STATION ? "station trial" :
        mode == BCM4331_CHANNEL10 ? "channel 10 trial" :
        mode == BCM4331_FIRMWARE ? "firmware trial" : "topology probe";
    console_printf("MacBookPro8,1 internal Wi-Fi %s. Release %s.\n", trial, release);
    console_write("Leave Ethernet and the flash drive connected. No input needed.\n");
    console_sync();
    xhci_init(); /* Provides the USB workspace in the Q35 refusal rehearsal. */
    bool mounted = ehci_desktop_workspace_start(volume);
    console_printf("ehci-wifi4331: release=%s phase=startup workspace=%u\n", release, (uint64_t)mounted);
    bool startup = mounted && ehci_bcm4331_workspace_report(release, true);
    console_printf("ehci-wifi4331: startup_report=%s; reading PCIe and BCMA topology\n", startup ? "saved" : "unverified");
    console_sync();

    enum bcm4331_probe_result result = bcm4331_probe(mode);
    const char *state = result == BCM4331_RECONNECT_OK ? "RECONNECT_OK" :
        result == BCM4331_DHCP_OK ? "DHCP_OK" : result == BCM4331_ASSOCIATED ? "ASSOCIATED" :
        result == BCM4331_BEACON_OK ? "BEACON_OK" : result == BCM4331_FIRMWARE_OK ? "FIRMWARE_OK" :
        result == BCM4331_TOPOLOGY_OK ? "TOPOLOGY_OK" : result == BCM4331_REFUSED ? "REFUSED" :
        result == BCM4331_UNSAFE ? "UNSAFE" : "INCOMPLETE";
    console_printf("ehci-wifi4331: release=%s phase=final result=%s\n", release, state);
    bool final = mounted && ehci_bcm4331_workspace_report(release, false);
    bool retired = ehci_desktop_workspace_stop();
    console_printf("ehci-wifi4331: startup=%s final=%s workspace_retirement=%s\n",
        startup ? "saved" : "unverified", final ? "saved" : "unverified", retired ? "safe" : "unverified");
    if (retired && result != BCM4331_UNSAFE) {
        console_printf("Wi-Fi %s finished. Returning to Ubuntu.\n", trial);
        console_sync();
        arch_reboot_unattended();
    }
    console_write("A device did not retire cleanly. Restart manually to return to Ubuntu.\n");
    console_sync();
    halt_forever();
}

/* Leave interrupts masked for the caller's pre-userspace storage work. */
static void ehci_desktop_startup_trace(const char *release, bool trackpad_ready) {
    console_write("Capturing topcase queues and saving a startup report before opening the desktop...\n");
    console_sync();
    uint64_t start = timer_monotonic_us();
    while (trackpad_ready && timer_monotonic_us() - start < 1200000u) scheduler_yield();
    __asm__ volatile ("cli" : : : "memory");
    console_printf("ehci-desktop-startup: release=%s phase=startup\n", release);
    ehci_desktop_trackpad_print_trace("startup");
}

static void ehci_desktop_return(bool report_saved, bool checkpoint_saved) {
    if (report_saved) {
        console_write("USB report saved. Restarting into Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    if (checkpoint_saved) console_write("The startup report is on the flash drive.\n");
    console_write("USB report save could not be verified. Photograph this screen before restarting.\n");
    console_sync();
    halt_forever();
}

static struct {
    struct s3_lid_checkpoint checkpoint;
    const char *volume;
    bool enabled, startup, mounted, attempted, slept, resumed, report_written;
    bool regular, blocked_until_open, wired, wifi;
    unsigned cycles;
    uint64_t firmware_pci_count;
    bool firmware_bus_master[PCI_MAX_DEVICES];
} desktop_lid;
static bool desktop_lid_sensor_ready;

void gdt_resume_tss(void);

static uint64_t desktop_lid_read_msr(uint32_t number) {
    uint32_t low, high;
    __asm__ volatile ("rdmsr" : "=a"(low), "=d"(high) : "c"(number));
    return ((uint64_t)high << 32) | low;
}

static void desktop_lid_write_msr(uint32_t number, uint64_t value) {
    __asm__ volatile ("wrmsr" : : "c"(number), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)) : "memory");
}

static void desktop_lid_finish(bool desktop_passed, bool retired) {
    const char *release = desktop_lid.checkpoint.release;
    bool passed = desktop_passed && desktop_lid.resumed && retired && ehci_desktop_trackpad_verified();
    if (desktop_lid.regular) passed = passed && desktop_lid.cycles >= 2;
    console_printf("ehci-lidstate: release=%s phase=final result=%s edges=0 sleep=%u\n",
        release, passed ? "PASS" : "INCOMPLETE", (uint64_t)desktop_lid.slept);
    bool final = desktop_lid.mounted && ehci_lid_desktop_report(release, &desktop_lid.report_written);
    bool workspace_retired = ehci_desktop_workspace_stop();
    if (final && workspace_retired) s3_pro81_lid_rtc_finish();
    ehci_desktop_return(final && workspace_retired && retired, desktop_lid.startup);
}

static void desktop_lid_wake_report(const char *stage) {
    const char *release = desktop_lid.checkpoint.release;
    if (!release) return;
    console_printf("ehci-lidstate: release=%s phase=wake-checkpoint stage=%s\n", release, stage);
    if (!ehci_lid_desktop_report(release, &desktop_lid.report_written))
        console_printf("pro81-desktop-lid: checkpoint write failed stage=%s\n", stage);
}

/* Snapshot inherited firmware state before an SrvrOS driver can claim PCI. */
static void desktop_lid_capture_pci(void) {
    desktop_lid.firmware_pci_count = pci_device_count();
    for (uint64_t i = 0; i < desktop_lid.firmware_pci_count; i++) {
        uint16_t command = pci_read_config16(pci_device_at(i), 4);
        desktop_lid.firmware_bus_master[i] = command != UINT16_MAX && (command & 4);
    }
}

/* The early S3 trial leaves unused firmware endpoints alone. The regular
 * desktop may only do the same with no additional DMA owners. */
static bool desktop_lid_dma_ready(const struct pci_device *network) {
    if (!desktop_lid.firmware_pci_count || desktop_lid.firmware_pci_count != pci_device_count()) return false;
    if (!network && !net_device_registry_empty()) {
        console_write("pro81-desktop-lid: sleep deferred; network provider is active\n");
        return false;
    }
    bool ready = true;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *dev = pci_device_at(i);
        if (!dev || dev->class_code == 0x06) continue;
        if (dev == network) continue; /* The network driver owns its DMA fence. */
        bool owned = dev->bus == 0 && dev->vendor_id == 0x8086 &&
            ((dev->device == 2 && !dev->function && dev->device_id == 0x0126) ||
             (dev->device == 0x1a && dev->function == 7 && dev->device_id == 0x1c2d) ||
             (dev->device == 0x1d && dev->function == 7 && dev->device_id == 0x1c26));
        if (owned) continue;
        uint16_t command = pci_read_config16(dev, 4);
        bool xhci_present = dev->class_code == 0x0c && dev->subclass == 3 && dev->prog_if == 0x30;
        if (!xhci_present && command != UINT16_MAX && (!(command & 4) || desktop_lid.firmware_bus_master[i])) continue;
        /* Firmware may leave an unused endpoint powered down after wake.
         * All-ones in both reads is absence, not an enabled command bit. */
        if (!xhci_present && desktop_lid.cycles && desktop_lid.firmware_bus_master[i] &&
            command == UINT16_MAX && pci_read_config32(dev, 0) == UINT32_MAX) continue;
        console_printf("pro81-desktop-lid: sleep deferred active PCI endpoint=%u:%u.%u vendor=%x id=%x command=%x\n",
            (uint64_t)dev->bus, (uint64_t)dev->device, (uint64_t)dev->function,
            (uint64_t)dev->vendor_id, (uint64_t)dev->device_id, (uint64_t)command);
        ready = false;
    }
    return ready;
}

static bool desktop_lid_storage_ready(void) {
    return pro81_sdxc_desktop_can_sleep() && !workspace_log_active() && workspace_suspend_ready() &&
        ehci_desktop_workspace_resume_possible();
}

static bool desktop_lid_resume_network(const struct pci_device *network, bool woke) {
    if (!network) return true;
    if (desktop_lid.wifi) {
        bool routed = !woke || pro81_network_s3_restore(network);
        if (woke) pro81_network_s3_trace("after-routing");
        bcm4331_desktop_s3_resume(woke, routed);
        return routed;
    }
    return bcm57765_wired_s3_resume(woke);
}

int pro81_desktop_lid_state(void) {
    if(!desktop_lid_sensor_ready)return -1;
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    uint8_t closed=0;
    bool acquired = smc_desktop_hold();
    bool sampled = acquired && smc_lid_probe_read(&closed);
    if (acquired) smc_desktop_release(false);
    if(flags & (1ull << 9))__asm__ volatile ("sti" : : : "memory");
    return !acquired ? 0 : sampled ? closed!=0 : -1;
}

static int desktop_lid_transition(bool regular, bool *did_wake) {
    const struct pci_device *network = NULL;
    uint64_t display_pid = pro81_display_resident ? process_pid(process_current()) : 0;
    if (regular) {
        desktop_lid.blocked_until_open = true;
        if (pro81_profile.kind && !audio_pro81_park()) {
            console_write("pro81-profile: sleep deferred for audio\n");
            return 2;
        }
        if (desktop_lid.wired) network = bcm57765_wired_s3_device();
        if (desktop_lid.wifi) network = bcm4331_desktop_s3_device();
        if ((pro81_display_resident && (!display_present_active() || !display_present_owned_staging(display_pid))) ||
            (pro81_profile.sdxc && !network) || !desktop_lid_storage_ready() || !desktop_lid_dma_ready(network) ||
            scheduler_io_active() || ((desktop_lid.wired || desktop_lid.wifi) && !network)) {
            console_write("pro81-desktop-lid: sleep deferred; storage or device ownership is busy\n");
            return 2;
        }
        if (network) {
            __asm__ volatile ("sti" : : : "memory");
            bool paused = desktop_lid.wifi ? bcm4331_desktop_s3_pause() : bcm57765_wired_s3_pause();
            __asm__ volatile ("cli" : : : "memory");
            if (!paused) {
                return 2;
            }
        }
        if (!desktop_lid_storage_ready() || !scheduler_io_begin()) {
            desktop_lid_resume_network(network, false);
            return 2;
        }
    }
    desktop_lid.attempted = true;
    console_write("pro81-desktop-lid: lid close detected\n");
    /* The polling worker must get a timer turn to retire its queues. */
    __asm__ volatile ("sti" : : : "memory");
    bool retired = ehci_desktop_trackpad_stop();
    __asm__ volatile ("cli" : : : "memory");
    if (regular) scheduler_io_end();
    if (!retired) {
        desktop_lid_resume_network(network, false);
        return -1;
    }
    if (!scheduler_s3_park()) {
        desktop_lid_resume_network(network, false);
        return -1;
    }
    uint64_t fs = desktop_lid_read_msr(0xc0000100), gs = desktop_lid_read_msr(0xc0000101);
    uint64_t pat = desktop_lid_read_msr(0x277);
    struct fpu_state fpu = {0};
    fpu_save(&fpu);
    uint64_t user_root = vmm_current_address_space();
    vmm_switch_address_space(vmm_kernel_address_space());

    bool had_workspace = workspace_active();
    desktop_lid.checkpoint.retired = false;
    const struct limine_framebuffer_response *fb = framebuffer_request.response;
#ifdef PRO81_REGULAR_DISPLAY
    if (display_pid && !pro81_display_suspend(display_pid)) {
        /* The isolated lid checklist has already retired input. Save the
         * failure and retire the USB workspace before the one-shot return.
         * Never enter S3 or hand a failed lease back to the desktop. */
        if (desktop_lid.startup && had_workspace && !desktop_lid.wired && !desktop_lid.wifi)
            desktop_lid_finish(false, retired);
        if (had_workspace) desktop_lid_wake_report("present-retire-fault");
        halt_forever();
    }
#endif
    bool captured = !regular || (fb && fb->framebuffer_count && pro81_s3_display_capture(fb->framebuffers[0]));
    struct s3_interrupt_state interrupts;
    bool irq_saved = captured && (!regular || desktop_lid_dma_ready(network)) &&
        s3_interrupts_capture(&interrupts, "pre-sleep");
    if (irq_saved && network) {
        irq_saved = desktop_lid.wifi ? pro81_network_s3_save(network) : bcm57765_wired_s3_quiesce();
        if (irq_saved && pro81_profile.sdxc) irq_saved = pro81_network_s3_include_sdxc();
        if (desktop_lid.wifi) console_printf("pro81-network-pci: routing_saved=%u\n", (uint64_t)irq_saved);
    }
    bool usb_safe = true, woke = false;
    bool slept = irq_saved && s3_pro81_lid_sleep(rsdp_request.response ? rsdp_request.response->address : NULL,
        memmap_request.response, desktop_lid.checkpoint.release,
        ehci_lid_checkpoint_and_retire, &desktop_lid.checkpoint, &usb_safe, &woke,
        network ? pro81_network_s3_trace : NULL);
    *did_wake = woke;
    desktop_lid.slept |= slept;
    gdt_resume_tss();
    desktop_lid_write_msr(0xc0000100, fs);
    desktop_lid_write_msr(0xc0000101, gs);
    fpu_restore(&fpu);
    bool clock = woke && s3_interrupts_restore(&interrupts);
    uint64_t wake_pat = desktop_lid_read_msr(0x277);
    console_printf("pro81-desktop-display: pat_before=%x pat_after=%x\n", pat, wake_pat);
    bool reopened = had_workspace && desktop_lid.checkpoint.retired && usb_safe &&
        ehci_desktop_workspace_start(desktop_lid.volume);
    if (reopened) s3_pro81_lid_rtc_usb_ready();
    desktop_lid.mounted = desktop_lid.checkpoint.retired ? reopened : workspace_active();
    console_printf("s3-workspace: before_retired=%u reopened=%u usb_safe=%u\n",
        (uint64_t)desktop_lid.checkpoint.retired, (uint64_t)reopened, (uint64_t)usb_safe);
    if (reopened) desktop_lid_wake_report("workspace");
    bool display = woke && clock && pat == wake_pat && pro81_s3_display_restore();
    if (reopened) desktop_lid_wake_report("display");
#ifdef PRO81_REGULAR_DISPLAY
    /* A refused sleep also needs the parked lease back. Never rebind
     * before LVDS has retired its temporary mappings and restored Pipe A. */
    if (display_pid && (!woke || display)) {
        if (!pro81_s3_display_mappings_clean() || !pro81_display_resume(display_pid, woke)) {
            if (desktop_lid.mounted) desktop_lid_wake_report("present-resume-fault");
            halt_forever();
        }
        if (reopened) desktop_lid_wake_report("present");
    }
#endif
    bool delivered = display && s3_interrupts_check_timer();
    if (reopened) desktop_lid_wake_report("interrupts");
    bool input = ((delivered && (regular || reopened)) || (regular && !woke)) &&
        ehci_desktop_trackpad_start(desktop_lid.startup);
    bool workspace_ready = had_workspace ? desktop_lid.mounted : !workspace_active();
    if (delivered || !woke) {
        bool routed = desktop_lid_resume_network(network, woke);
        if (woke && pro81_profile.sdxc && !pro81_sdxc_desktop_resume(network && routed))
            pro81_profile.degraded = true;
        if (!audio_pro81_restore(woke) || !routed) pro81_profile.degraded = true;
    }
    desktop_lid.resumed = slept && input && workspace_ready;
    if (desktop_lid.resumed) desktop_lid.cycles++;
    console_printf("pro81-desktop-lid: s3=%u lapic=%u scanout=%u interrupts=%u topcase=%u workspace=%u\n",
        (uint64_t)slept, (uint64_t)clock, (uint64_t)display, (uint64_t)delivered, (uint64_t)input, (uint64_t)reopened);
    if (!delivered && (!regular || woke)) {
        if (desktop_lid.startup) desktop_lid_finish(false, true);
        console_sync();
        halt_forever();
    }
    if (reopened) desktop_lid_wake_report("desktop-handoff");
    if (regular) s3_pro81_lid_rtc_finish();
    vmm_switch_address_space(user_root);
    scheduler_s3_unpark();
    if (regular && input && workspace_ready && !slept) return 2;
    return desktop_lid.resumed ? 1 : -1;
}

#if defined(SRVROS_AIR_BCM4360) && !defined(SRVROS_AIR71_WIFI_HOME)
static int air72_desktop_lid_poll(void);
#endif

#ifdef SRVROS_PRO112_INTERACTIVE
static void sleep112_halt(void) {
    __asm__ volatile ("sti; hlt; cli" ::: "memory");
}
#include "../diagnostics/pro112_sleep.inc"
#endif

int s3_desktop_lid_poll(void) {
#if defined(SRVROS_AIR_BCM4360) && !defined(SRVROS_AIR71_WIFI_HOME)
    if(display_profile_is_air72_board())return air72_desktop_lid_poll();
#endif
#ifdef SRVROS_PRO112_INTERACTIVE
    if (unified112) {
        uint64_t saved;
        __asm__ volatile ("pushfq; popq %0; cli" : "=r"(saved) : : "memory");
        int result=sleep112_poll();
        if (saved & (1ull<<9)) __asm__ volatile ("sti" ::: "memory");
        return result;
    }
#endif
    bool regular = desktop_lid.regular;
    if (!desktop_lid.enabled || (!regular && desktop_lid.attempted)) return -1;
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    if (!smc_desktop_hold()) {
        if (flags & (1ull << 9)) __asm__ volatile ("sti" ::: "memory");
        return 0; /* Retry after the current telemetry transaction. */
    }
    uint8_t closed;
    bool sampled = smc_lid_probe_read(&closed);
    if (sampled && !closed) desktop_lid.blocked_until_open = false;
    if (!sampled || !closed || desktop_lid.blocked_until_open) {
        smc_desktop_release(false);
        if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
        return sampled ? 0 : -1;
    }
    bool woke = false;
    int result = desktop_lid_transition(regular, &woke);
    /* Early deferrals precede the scheduler park. Restore any idle audio
     * lease taken before a network/storage refusal. */
    __asm__ volatile ("cli" ::: "memory");
    if (!audio_pro81_restore(false)) pro81_profile.degraded = true;
    smc_desktop_release(woke);
    /* Only the attended Ethernet checklist plays a cue. Queue it after
     * unpark so the regular audio worker services it alongside deskd. */
    if (result == 1 && woke && pro81_profile.kind == PRO81_DESKTOP_CHECK) {
        struct srv_audio_status audio;
        audio_status(&audio);
        bool queued = !pro81_profile.degraded && audio.state == SRV_AUDIO_READY &&
            !audio.pending && !audio.error && audio.volume == 25 &&
            audio.tests_completed + 1 == desktop_lid.cycles &&
            audio.tests_started == audio.tests_completed && !audio_request(SRV_AUDIO_TEST, 0);
        if (!queued) pro81_profile.degraded = true;
        console_printf("pro81-audio: cycle=%u queued=%u volume=%u\n", (uint64_t)desktop_lid.cycles,
            (uint64_t)queued, (uint64_t)audio.volume);
    }
    if (flags & (1ull << 9)) __asm__ volatile ("sti" ::: "memory");
    return result;
}

static void regular_desktop_lid_prepare(const char *release, const char *volume, bool input) {
    __asm__ volatile ("cli" : : : "memory");
    desktop_lid.regular = true;
    desktop_lid.checkpoint.release = release;
    desktop_lid.volume = volume;
    if (release) {
        desktop_lid.mounted = ehci_desktop_workspace_start(volume);
        console_printf("ehci-lidstate: release=%s phase=startup workspace=%u model=1 sample=0 raw=0\n",
            release, (uint64_t)desktop_lid.mounted);
        desktop_lid.startup = desktop_lid.mounted && ehci_lid_workspace_report(release, true);
    }
    uint8_t closed = 1;
    desktop_lid.enabled = input && (!release || desktop_lid.startup) &&
        smc_lid_probe_start() && smc_lid_probe_read(&closed);
    desktop_lid.blocked_until_open = closed != 0;
    console_printf("pro81-desktop-lid: regular armed=%u report=%u\n",
        (uint64_t)desktop_lid.enabled, (uint64_t)desktop_lid.startup);
    __asm__ volatile ("sti" : : : "memory");
}

static void ehci_desktop_lid_trial(const char *release, const char *volume) {
    if (!display_profile_is_pro81()) ehci_lid_trial(release, volume, false, true);
    boot_set_framebuffer_quiet(false);
    desktop_lid.checkpoint.release = release;
    desktop_lid.volume = volume;
    desktop_lid.mounted = ehci_desktop_workspace_start(volume);
    struct s3_interrupt_state interrupts;
    (void)s3_interrupts_capture(&interrupts, "desktop-boot");
    console_printf("ehci-lidstate: release=%s phase=startup workspace=%u model=1 sample=0 raw=0\n",
        release, (uint64_t)desktop_lid.mounted);
    desktop_lid.startup = desktop_lid.mounted && ehci_lid_workspace_report(release, true);
    const struct limine_framebuffer_response *fb = framebuffer_request.response;
    bool display = fb && fb->framebuffer_count && pro81_s3_display_capture(fb->framebuffers[0]);
    bool input = ehci_desktop_trackpad_start(true);
    uint8_t closed = 1;
    desktop_lid.enabled = desktop_lid.startup && display && input && smc_lid_probe_start() &&
        smc_lid_probe_read(&closed) && !closed;
    if (desktop_lid.enabled)
        console_write("Lid sleep trial ready. Close the lid now when the desktop checklist appears.\n");
    arch_enable_interrupts();
    bool timer = timer_wait_ticks_bounded(5, 100000000);
    if (timer) scheduler_enable_io_services();
    bool passed = desktop_lid.enabled && timer &&
        process_run_elf_args("/fat/bin/deskd", "--ehci-desktop-lid-trial");
    desktop_lid.enabled = false;
    bool retired = ehci_desktop_trackpad_stop();
    __asm__ volatile ("cli" : : : "memory");
    desktop_lid_finish(passed, retired);
}

static void ehci_desktop_trial(const char *release, const char *volume, bool trackpad_ready, bool timer_running,
    bool trace, bool gestures) {
    boot_set_framebuffer_quiet(false);
    bool checkpoint_saved = false;
    if (trace) {
        ehci_desktop_startup_trace(release, trackpad_ready);
        checkpoint_saved = ehci_desktop_trackpad_checkpoint(release, volume);
        __asm__ volatile ("sti" : : : "memory");
        console_printf("ehci-desktop-startup: USB checkpoint=%s\n", checkpoint_saved ? "saved" : "unverified");
    }
    console_printf("ehci-desktop: opening desktop release=%s\n", release);
    console_sync();
    bool desktop_passed = timer_running && process_run_elf_args("/fat/bin/deskd",
        gestures ? "--ehci-gesture-trial" : trace ? "--ehci-topcase-trial" : "--ehci-trackpad-trial");
    bool retired = ehci_desktop_trackpad_stop();
    bool passed = trackpad_ready && desktop_passed && retired && ehci_desktop_trackpad_verified();
    if (gestures) passed = passed && ehci_desktop_trackpad_gestures_verified();
    console_printf("ehci-desktop: release=%s result=%s desktop=%s retirement=%s\n", release,
        passed ? "PASS" : "INCOMPLETE", desktop_passed ? "passed" : "unverified", retired ? "safe" : "unverified");
    console_write("Saving desktop trial to the USB workspace...\n");
    console_sync();
    __asm__ volatile ("cli" : : : "memory");
    if (trace) ehci_desktop_trackpad_print_trace("final");
    ehci_desktop_return(retired && ehci_desktop_trackpad_save(release, volume), checkpoint_saved);
}

static bool ehci_saved_document(const char *path, const uint8_t *seed, uint64_t seed_size) {
    static const char expected[] = "Ehci-42";
    const struct vfs_node *node = vfs_lookup(path);
    const uint8_t *data;
    uint64_t size;
    if (!node || node->size != seed_size + sizeof(expected) - 1 || !vfs_read_all(node, &data, &size)) return false;
    bool exact = size == seed_size + sizeof(expected) - 1;
    for (uint64_t i = 0; exact && i < seed_size; i++) exact = data[i] == seed[i];
    for (unsigned i = 0; exact && i < sizeof(expected) - 1; i++) exact = data[seed_size + i] == (uint8_t)expected[i];
    vfs_release_data(node, data);
    return exact;
}

enum ehci_workspace_trial {
    EHCI_WORKSPACE_FILE, EHCI_WORKSPACE_BRIGHTNESS, EHCI_WORKSPACE_AUDIO, EHCI_WORKSPACE_TELEMETRY,
    EHCI_WORKSPACE_BATTERY, EHCI_WORKSPACE_ETHERNET, EHCI_WORKSPACE_WIFI, EHCI_WORKSPACE_WIFI_LOSS,
    EHCI_WORKSPACE_WIFI_GAP, EHCI_WORKSPACE_WIFI_RANGE, EHCI_WORKSPACE_WIFI_STARTUP, EHCI_WORKSPACE_SDXC,
    EHCI_WORKSPACE_CURSOR
};

static bool ehci_battery_report(const char *phase) {
    struct battery_service_status status;
    smc_battery_status(&status);
    bool fresh=(status.flags&BATTERY_CACHE_FRESH)!=0,ac=(status.flags&BATTERY_CACHE_AC_PRESENT)!=0;
    console_printf("pro81-battery: phase=%s state=%u fresh=%u ac=%u generation=%u soc=%u voltage_uv=%u current_ua=%d remaining_uah=%u full_uah=%u attempts=%u rejected=%u error=%u\n",
        phase,(uint64_t)status.state,(uint64_t)fresh,(uint64_t)ac,status.sample.generation,
        (uint64_t)status.sample.relative_soc,status.sample.voltage_uv,status.sample.current_ua,
        status.sample.remaining_capacity,status.sample.full_capacity,status.attempts,status.rejected,(uint64_t)status.error);
    return fresh && ac && status.sample.current_ua>=0;
}

struct ehci_telemetry_sample {
    uint64_t cpu_samples, fan_samples;
    bool fresh;
};

static struct ehci_telemetry_sample ehci_telemetry_report(const char *phase) {
    struct srv_thermal_status cpu;
    struct srv_smc_status fan;
    thermal_status(&cpu);
    smc_status(&fan);
    uint64_t now=timer_monotonic_us();
    uint64_t cpu_age=now>=cpu.sampled_us?now-cpu.sampled_us:UINT64_MAX;
    uint64_t fan_age=now>=fan.sampled_us?now-fan.sampled_us:UINT64_MAX;
    unsigned temperature_flags=SRV_THERMAL_CORE_VALID|SRV_THERMAL_PACKAGE_VALID|SRV_THERMAL_TARGET_VALID;
    bool cpu_fresh=cpu.state==SRV_THERMAL_ACTIVE && (cpu.flags&temperature_flags)==temperature_flags &&
        cpu.samples && cpu_age<=3000000;
    bool fan_fresh=fan.state==SRV_SMC_ACTIVE && (fan.flags&SRV_SMC_FAN_VALID) &&
        fan.fan_count==1 && !fan.failures && fan.samples && fan_age<=3000000;
    console_printf("pro81-telemetry: phase=%s cpu_state=%u cpu_fresh=%u core_mc=%d package_mc=%d target_mc=%d cpu_samples=%u cpu_age_us=%u\n",
        phase,(uint64_t)cpu.state,(uint64_t)cpu_fresh,(int64_t)cpu.core_mc,(int64_t)cpu.package_mc,
        (int64_t)cpu.target_mc,cpu.samples,cpu.samples?cpu_age:0);
    console_printf("pro81-telemetry: phase=%s fan_state=%u fan_fresh=%u fans=%u fan_millirpm=%u fan_samples=%u fan_age_us=%u smc_failures=%u smc_error=%u\n",
        phase,(uint64_t)fan.state,(uint64_t)fan_fresh,(uint64_t)fan.fan_count,(uint64_t)fan.fan_millirpm,
        fan.samples,fan.samples?fan_age:0,fan.failures,(uint64_t)fan.error);
    return (struct ehci_telemetry_sample){cpu.samples,fan.samples,cpu_fresh && fan_fresh};
}

/* Only the attended profile waits for samples. Normal login never waits
 * for optional providers. A wake discards the partial battery sample. */
static bool pro81_profile_check(const char *phase) {
    struct battery_service_status battery;
    struct srv_audio_status audio;
    uint64_t start = timer_monotonic_us();
    do {
        smc_battery_status(&battery);
        audio_status(&audio);
        if (((battery.flags & BATTERY_CACHE_FRESH) || !pro81_profile.telemetry) &&
            !audio.pending && audio.state != SRV_AUDIO_PLAYING) break;
        scheduler_yield();
    } while (timer_monotonic_us() - start < 4500000);
    int brightness = backlight_percent(0);
    bool fresh = ehci_telemetry_report(phase).fresh;
    bool power = ehci_battery_report(phase);
    bool sound = audio.state == SRV_AUDIO_READY && !audio.pending && !audio.error &&
        audio.tests_started == desktop_lid.cycles && audio.tests_completed == desktop_lid.cycles &&
        audio_pro81_quiet();
    console_printf("pro81-audio: phase=%s started=%u completed=%u position=%u quiet=%u error=%u\n",
        phase, (uint64_t)audio.tests_started, (uint64_t)audio.tests_completed,
        (uint64_t)audio.last_position, (uint64_t)sound, (uint64_t)audio.error);
    bool ok = pro81_profile.telemetry && fresh && power && sound && brightness > 0 &&
        pro81_profile.sdxc && pro81_sdxc_desktop_can_sleep() && desktop_lid.wired &&
        !pro81_profile.degraded;
    console_printf("pro81-profile: phase=%s ready=%u brightness=%u audio=%u battery=%u thermal=%u generation=%u\n",
        phase, (uint64_t)ok, (uint64_t)(brightness > 0 ? brightness : 0), (uint64_t)sound,
        (uint64_t)power, (uint64_t)fresh, battery.sample.generation);
    return ok;
}

/* These services are boot-scoped. User switches and compositor handoffs
 * keep them running. Only the terminal shutdown path retires them. */
static bool pro81_profile_stop(void) {
    bool smc = !pro81_profile.telemetry || smc_quiesce();
    bool network = true;
    if (pro81_profile.wired) (void)bcm57765_wired_finish(&network);
    if (pro81_profile.wifi) (void)bcm4331_desktop_finish(&network);
    __asm__ volatile ("cli" ::: "memory");
    bool audio = audio_pro81_park();
    bool sdxc = true;
    if (pro81_profile.sdxc) (void)pro81_sdxc_desktop_finish(false, &sdxc);
    __asm__ volatile ("sti" ::: "memory");
    console_printf("pro81-profile: stopped smc=%u network=%u audio=%u sdxc=%u\n",
        (uint64_t)smc, (uint64_t)network, (uint64_t)audio, (uint64_t)sdxc);
    return smc && network && audio && sdxc;
}

static void ehci_sdxc_auto_trial(const char *release, const char *volume) {
    boot_set_framebuffer_quiet(false);
    console_clear();
    console_printf("MacBookPro8,1 SDXC initialization trace. Release %s.\n", release);
    console_write("Leave the SD card and USB flash drive attached. No input needed.\n");
    console_sync();
    __asm__ volatile ("cli" : : : "memory");
    bool mounted = ehci_desktop_workspace_start(volume);
    bool startup = mounted && ehci_sdxc_workspace_report(release, true);
    __asm__ volatile ("sti" : : : "memory");
    bool native = display_profile_is_pro81();
    if (startup && native) pro81_sdxc_desktop_capture();
    __asm__ volatile ("cli" : : : "memory");
    bool retired;
    bool passed = pro81_sdxc_desktop_finish(true, &retired);
    console_printf("ehci-sdxc-pci: release=%s phase=final result=%s\n", release,
        !native ? "REFUSED" : startup && passed ? "INIT_OK" : "INCOMPLETE");
    bool saved = mounted && ehci_sdxc_workspace_report(release, false);
    bool flash_retired = ehci_desktop_workspace_stop();
    console_printf("ehci-sdxc-pci: startup=%s final=%s workspace_retirement=%s\n",
        startup ? "saved" : "unverified", saved ? "saved" : "unverified", flash_retired ? "safe" : "unverified");
    ehci_desktop_return(saved && retired && flash_retired, startup);
}

static void ehci_desktop_workspace_trial(const char *release, const char *volume, bool trackpad_ready,
    bool timer_running, enum ehci_workspace_trial kind, enum bcm57765_wired_trial wired_trial) {
    char args[] = "--ehci-file-trial /work/srvros-work/ehci-desktop-0000000000000000.txt";
    char *path = args + sizeof("--ehci-file-trial ") - 1;
    for (unsigned i = 0; i < 16; i++) path[sizeof("/work/srvros-work/ehci-desktop-") - 1 + i] = release[i];
    boot_set_framebuffer_quiet(false);
    bool file_trial=kind==EHCI_WORKSPACE_FILE, audio_trial=kind==EHCI_WORKSPACE_AUDIO;
    bool telemetry_trial=kind==EHCI_WORKSPACE_TELEMETRY,battery_trial=kind==EHCI_WORKSPACE_BATTERY;
    bool ethernet_trial=kind==EHCI_WORKSPACE_ETHERNET, signal_trial=kind==EHCI_WORKSPACE_WIFI_LOSS;
    bool local_gap=kind==EHCI_WORKSPACE_WIFI_GAP, range_trial=kind==EHCI_WORKSPACE_WIFI_RANGE;
    bool wifi_startup=kind==EHCI_WORKSPACE_WIFI_STARTUP;
    bool sdxc_trial=kind==EHCI_WORKSPACE_SDXC;
    bool cursor_trial=kind==EHCI_WORKSPACE_CURSOR;
    bool wifi_trial=kind==EHCI_WORKSPACE_WIFI || signal_trial || local_gap || range_trial || wifi_startup;
    if (!file_trial && !telemetry_trial && !battery_trial && !ethernet_trial && !wifi_trial && !sdxc_trial && !cursor_trial)
        laptop_pro81_brightness_init();
    if (audio_trial) {
        audio_init_pro81();
        struct srv_audio_status audio;
        audio_status(&audio);
        console_printf("pro81-audio: phase=startup provider=%s volume=%u\n",
            audio.state==SRV_AUDIO_READY?"ready":"unavailable",(uint64_t)audio.volume);
    }
    struct ehci_telemetry_sample first={0};
    if (telemetry_trial) {
        console_write("Starting read-only CPU and fan telemetry. Keep the flash drive connected.\n");
        console_sync();
        thermal_init();
        smc_init();
        uint64_t start=timer_monotonic_us();
        struct srv_smc_status fan;
        smc_status(&fan);
        while(fan.state==SRV_SMC_STARTING && timer_monotonic_us()-start<2000000) {
            scheduler_yield();
            smc_status(&fan);
        }
        first=ehci_telemetry_report("startup");
    }
    if (battery_trial) {
        console_write("Starting the battery and charger trial. Keep the charger and flash drive connected until prompted.\n");
        console_sync();
        smc_battery_init();
        uint64_t start=timer_monotonic_us();
        struct battery_service_status status;
        smc_battery_status(&status);
        while(status.state==BATTERY_SERVICE_STARTING && timer_monotonic_us()-start<2000000) {
            scheduler_yield();
            smc_battery_status(&status);
        }
        ehci_battery_report("startup");
    }
    ehci_desktop_startup_trace(release, trackpad_ready);
    bool mounted = ehci_desktop_workspace_start(volume);
    if (wifi_trial) console_printf("ehci-wifi4331: release=%s phase=startup workspace=%u\n", release, (uint64_t)mounted);
    bool checkpoint_saved = mounted && (wifi_trial ? ehci_bcm4331_workspace_report(release, true) :
        ethernet_trial ? ehci_ethernet_workspace_report(release, true) :
        sdxc_trial ? ehci_sdxc_workspace_report(release, true) : ehci_desktop_workspace_report(release, true));
    console_printf("ehci-desktop-startup: USB checkpoint=%s\n", checkpoint_saved ? "saved" : "unverified");
    const struct vfs_node *checklist = vfs_lookup("/fat/share/Trackpad trial.txt");
    const uint8_t *seed = NULL;
    uint64_t seed_size = 0;
    bool seeded = file_trial && checkpoint_saved && checklist && checklist->size <= 1024 && !vfs_lookup(path) &&
        vfs_read_all(checklist, &seed, &seed_size) && fs_write_file(path, seed, seed_size) && workspace_flush_committed();
    if (ethernet_trial && !wired_trial && checkpoint_saved && timer_running) {
        bool network = bcm57765_desktop_start();
        console_printf("ehci-desktop-ethernet: network_started=%u\n", (uint64_t)network);
    }
    if ((local_gap || range_trial || wifi_startup) && checkpoint_saved && timer_running)
        bcm4331_desktop_begin_automatic_trial();
    __asm__ volatile ("sti" : : : "memory");
    console_printf("ehci-desktop: opening desktop release=%s\n", release);
    const char *desktop_args=wired_trial==BCM57765_WIRED_CONNECTED?"--ehci-ethernet-connected":
        wired_trial==BCM57765_WIRED_DISCONNECTED?"--ehci-ethernet-disconnected":
        wifi_startup?"--ehci-wifi-startup-trial":range_trial?"--ehci-wifi-range-trial":
        local_gap?"--ehci-wifi-gap-trial":wifi_trial?"--ehci-wifi-trial":
        ethernet_trial?"--ehci-ethernet-trial":battery_trial?"--ehci-battery-trial":
        telemetry_trial?"--ehci-telemetry-trial":audio_trial?"--ehci-audio-trial":
        sdxc_trial?"--ehci-sdxc-trial":cursor_trial?"--ehci-cursor-trial":file_trial?args:"--ehci-brightness-trial";
    /* Measure the interactive session only. Exclude the seed, report
     * writes and the final verification read from the storage totals. */
    bool measure = file_trial && seeded && timer_running && latency_reset();
    if (measure) scheduler_io_observe_reset();
    bool desktop_passed = (!file_trial || seeded) && timer_running &&
        process_run_elf_args("/fat/bin/deskd",desktop_args);
    if (measure) {
        struct latency_stats stats;
        latency_stop();
        latency_snapshot(&stats);
        console_printf("ehci-desktop-file-latency: tick_max_us=%u input_gaps=%u input_max_us=%u owner_max_us=%u gate_max_us=%u usb_commands=%u usb_flushes=%u\n",
            stats.tick_gap.max_us, stats.input_poll_gap.count, stats.input_poll_gap.max_us,
            stats.io_owner.max, stats.io_gate.max, stats.usb_commands, stats.usb_flushes);
        scheduler_print_io_owners();
    }
    bool sound_quiet = audio_trial && audio_listen_control(SRV_AUDIO_STOP,0) && audio_pro81_quiet();
    bool smc_stopped = (telemetry_trial || battery_trial) && smc_quiesce();
    bool network_retired = true;
    bool network_passed = wifi_trial ? bcm4331_desktop_finish(&network_retired) :
        wired_trial ? bcm57765_wired_finish(&network_retired) :
        ethernet_trial && bcm57765_desktop_finish(&network_retired);
    bool retired = ehci_desktop_trackpad_stop();
    __asm__ volatile ("cli" : : : "memory");
    bool sdxc_retired = true;
    bool checked=false;
    if (wifi_trial) {
        checked = network_passed;
    } else if (ethernet_trial) {
        checked = network_passed && (!wired_trial || desktop_passed);
    } else if (battery_trial) {
        bool reconnected=ehci_battery_report("final");
        checked=desktop_passed && reconnected && smc_stopped;
        console_printf("pro81-battery: result=%s smc_quiesced=%u\n",checked?"PASS":"INCOMPLETE",(uint64_t)smc_stopped);
    } else if (telemetry_trial) {
        struct ehci_telemetry_sample last=ehci_telemetry_report("final");
        checked=first.fresh && last.fresh && last.cpu_samples>=first.cpu_samples+10 &&
            last.fan_samples>=first.fan_samples+10 && smc_stopped;
        console_printf("pro81-telemetry: result=%s smc_quiesced=%u\n",
            checked?"PASS":"INCOMPLETE",(uint64_t)smc_stopped);
        smc_print_status();
    } else if (sdxc_trial) {
        checked = pro81_sdxc_desktop_finish(false, &sdxc_retired);
    } else if (cursor_trial) {
        checked = desktop_passed;
    } else if (!file_trial) {
        struct backlight_trial result=backlight_pro81_finish();
        checked=result.low && result.high && result.restored;
        console_printf("pro81-backlight: result=%s initial_duty=%u last_duty=%u writes=%u low=%u high=%u restored=%u\n",
            checked ? "PASS" : "INCOMPLETE", (uint64_t)result.initial_duty, (uint64_t)result.final_duty,
            (uint64_t)result.writes, (uint64_t)result.low, (uint64_t)result.high, (uint64_t)result.restored);
    } else {
        checked = seeded && vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()) &&
            ehci_saved_document(path, seed, seed_size);
        if (seed) vfs_release_data(checklist, seed);
        console_printf("ehci-desktop-file: release=%s path=%s seeded=%u exact=%u\n", release, path,
            (uint64_t)seeded, (uint64_t)checked);
    }
    if (audio_trial) {
        struct srv_audio_status audio;
        audio_status(&audio);
        checked=audio.tests_completed>0 && sound_quiet && audio.state==SRV_AUDIO_READY && !audio.error;
        console_printf("pro81-audio: phase=final result=%s started=%u completed=%u position=%u quiet=%u error=%u\n",
            checked?"PASS":"INCOMPLETE",audio.tests_started,audio.tests_completed,(uint64_t)audio.last_position,
            (uint64_t)sound_quiet,(uint64_t)audio.error);
    }
    bool input_checked = telemetry_trial || battery_trial || local_gap || range_trial || wifi_startup || (trackpad_ready &&
        (ethernet_trial || sdxc_trial || cursor_trial || ehci_desktop_trackpad_verified()));
    bool passed = checkpoint_saved && input_checked && desktop_passed && retired && network_retired && checked;
    console_printf("ehci-desktop: release=%s result=%s desktop=%s retirement=%s\n", release,
        passed ? "PASS" : "INCOMPLETE", desktop_passed ? "passed" : "unverified", retired ? "safe" : "unverified");
    if (wifi_trial) console_printf("ehci-wifi4331: release=%s phase=final result=%s\n", release,
        passed ? (wifi_startup ? "STARTUP_OK" : range_trial ? "RANGE_OK" : local_gap ? "LOCAL_GAP_OK" :
            signal_trial ? "SIGNAL_OK" : "DESKTOP_OK") :
            !network_retired ? "UNSAFE" : "INCOMPLETE");
    if (sdxc_trial) console_printf("ehci-sdxc-pci: release=%s phase=final result=%s\n",
        release, passed ? "FILES_OK" : "INCOMPLETE");
    ehci_desktop_trackpad_print_trace("final");
    bool saved = mounted && vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()) &&
        (wifi_trial ? ehci_bcm4331_workspace_report(release, false) : ethernet_trial ? ehci_ethernet_workspace_report(release, false) :
            sdxc_trial ? ehci_sdxc_workspace_report(release, false) : ehci_desktop_workspace_report(release, false));
    bool flash_retired = ehci_desktop_workspace_stop();
    console_printf("ehci-desktop-%s: report=%s flash-retirement=%s\n",
        wifi_trial?"wifi":ethernet_trial?"ethernet":battery_trial?"battery":telemetry_trial?"telemetry":audio_trial?"audio":sdxc_trial?"sdxc":cursor_trial?"cursor":file_trial?"file":"brightness",
        saved ? "saved" : "unverified",
        flash_retired ? "safe" : "unverified");
    ehci_desktop_return(saved && retired && network_retired && sdxc_retired && flash_retired, checkpoint_saved);
}

#ifdef SRVROS_PRO121_AUTO
#include "drivers/pro121_wake_policy.h"
#endif
#if defined(SRVROS_AIR_BCM4360) || defined(SRVROS_AIR71_WPA)
#include "air_bcm4360_prompt.inc"
#endif
#ifdef SRVROS_AIR_BCM4360
#include "air_bcm4360_input.inc"
#ifdef SRVROS_AIR71_SAVED
#include "air71_battery_tables.inc"
#endif
#include "air_bcm4360_home.inc"
#endif

#ifdef SRVROS_AIR72_S3_HOME
static void air72_arm_with_usb_halted(void) {
    s3_air72_progress(2);
    s3_air72_preflight(memmap_request.response,
        initramfs_find("/Air72-S3.entry") ? AIR72_ENTRY :
        initramfs_find("/Air72-S3.return") ? AIR72_RETURN :
        initramfs_find("/Air72-S3.controller") ? AIR72_CONTROLLER :
        initramfs_find("/Air72-S3.peers") ? AIR72_PEERS :
        initramfs_find("/Air72-S3.wake") ? AIR72_WAKE :
        initramfs_find("/Air72-S3.route") ? AIR72_ROUTE :
        initramfs_find("/Air72-S3.lid") ? AIR72_LID :
        (initramfs_find("/Air72-S3.connect") || initramfs_find("/Air72-S3.reset")) ? AIR72_CONNECT :
        initramfs_find("/Air72-S3.state") ? AIR72_IRQ : AIR72_ARM);
}
#endif

/* The task opening the recovered volume starts before the disk is
 * parked. Never expose a mount to the boot caller until the same task
 * has consumed the new ticket and finished all filesystem activity. */
static struct {
    struct scheduler_wait_queue gate;
    uint64_t ticket, worker;
    bool done, mounted;
} resume_work;

static bool resume_requested(void *arg) {
    (void)arg;
    return resume_work.ticket!=0;
}

static void resume_workspace(void *arg) {
    (void)arg;
    uint64_t id=scheduler_current_thread_id();
    resume_work.worker=id;
    while (!resume_requested(NULL))
        if (!scheduler_wait(&resume_work.gate,resume_requested,NULL)) return;
    uint64_t ticket=resume_work.ticket;
    bool same=id && id==scheduler_current_thread_id() && !scheduler_s3_parked() && !scheduler_io_active();
    resume_work.mounted=same && workspace_sleep_parked(ticket) && workspace_sleep_reopen(ticket) &&
        workspace_active() && !workspace_sleep_parked(ticket);
    console_printf("s3-workspace: same_task=%u generation=%u mounted=%u\n",
        (uint64_t)same,ticket,(uint64_t)resume_work.mounted);
    __atomic_store_n(&resume_work.done,true,__ATOMIC_RELEASE);
}

static bool prepare_workspace_resume(void) {
    if (resume_work.worker || !scheduler_spawn("resume-workspace",resume_workspace,NULL)) return false;
    for (unsigned i=0;i<128 && !resume_work.gate.waiters;i++) scheduler_yield();
    return resume_work.worker && resume_work.gate.waiters==1 && !resume_work.ticket;
}

static bool finish_workspace_resume(uint64_t old,uint64_t ticket) {
    if (!old || ticket<=old || !workspace_sleep_parked(ticket) || scheduler_s3_parked() ||
        resume_work.ticket || resume_work.gate.waiters!=1) return false;
    resume_work.ticket=ticket;
    if (scheduler_wake_count(&resume_work.gate,1)!=1) return false;
    for (unsigned i=0;i<100000;i++) {
        if (__atomic_load_n(&resume_work.done,__ATOMIC_ACQUIRE)) return resume_work.mounted;
        scheduler_yield();
    }
    return false;
}

/* The pinned mount and keyboard share a controller. Keep the same
 * volume generation while attaching the top case on a different port. */
static bool s3_attach_input(struct block_device *parent) {
    if (!parent || !workspace_suspend_ready() || !workspace_references_disk(parent)) return false;
    uint64_t hold=workspace_mount_hold_acquire();
    if (!hold) return false;
    bool input=xhci_resume_home_input(parent);
    bool held=workspace_mount_hold_valid(hold) && workspace_references_disk(parent);
    return workspace_mount_hold_release(hold) && held && input;
}

#ifdef SRVROS_AIR72_S3_HOME
#include "air72_home_s3.inc"
#endif

bool s3_desktop_sleep(uint64_t owner, bool request) {
#ifdef SRVROS_AIR72_S3_HOME
    if (!home_sleep_requested || !bcm_home_ready || !owner || owner!=(uint64_t)bcm_home_pid ||
        bcm_state()!=BCM_RUNNING || !bcm_battery_started) return false;
    if (request) {
        struct srv_audio_status audio;
        audio_status(&audio);
        if (audio.pending || audio.state==SRV_AUDIO_PLAYING || (audio.capabilities&SRV_AUDIO_CAP_PCM_BUSY) ||
            !smc_air72_sleep_ready() || !workspace_suspend_ready()) return false;
    }
    return air_bcm4360_sleep_request(request);
#else
    (void)owner;
    (void)request;
    return false;
#endif
}

static uint64_t q35_receipt_ticket;
static bool q35_inspect_workspace(struct block_device *parent) {
    if (!scheduler_s3_park()) return false;
    bool ok = workspace_log_s3_check(parent) && scheduler_s3_parked() && !scheduler_io_active();
    scheduler_s3_unpark();
    console_printf("q35-s3-usb: parked_inspection=%u\n", (uint64_t)ok);
    return ok;
}

static bool q35_record_workspace(struct block_device *parent) {
    if (!scheduler_s3_park()) return false;
    q35_receipt_ticket = workspace_log_s3_save(parent);
    bool ok = workspace_sleep_parked(q35_receipt_ticket) && scheduler_s3_parked() && !scheduler_io_active();
    scheduler_s3_unpark();
    console_printf("q35-s3-usb: receipt_readback=%u\n", (uint64_t)ok);
    return ok;
}

static bool q35_sleep_while_halted(void) {
    s3_interrupts_rehearse();
    return s3_q35_fixture(rsdp_request.response ? rsdp_request.response->address : NULL,
                          memmap_request.response);
}

void kmain(void) {
    serial_init();
    console_write("\n\nsrvros: entering kernel\n");
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
        console_write("limine: requested base revision is unsupported\n");
        halt_forever();
    }
    const char *cmdline = kernel_cmdline();
    enum machine_boot_mode machine_mode = machine_boot_mode(cmdline, module_request.response);
    if (machine_mode == MACHINE_REFUSE) {
        console_write("machine-profile: refused mixed or invalid boot options\n");
        halt_forever();
    }
    const bool pro_home=cmdline_has_token(cmdline,"srvros.desktop=pro121-home");
    bool pro_native=false;
#ifdef SRVROS_PRO121_HOME_SCAN
    if(!pro_home)halt_forever();
#endif
    if(pro_home && !pro121_home_recipe(cmdline)) {
        console_write("pro121-home: refused conflicting boot options\n");
        halt_forever();
    }
#ifdef SRVROS_PRO121_AUTO
    if(!p121_recipe(cmdline)) {
        console_write("pro121-cycle: invalid recipe, stopped\n");
        halt_forever();
    }
#endif
    bool ehci_keyboard_trial = cmdline_has_token(cmdline, "srvros.ehci=keyboard-trial");
    bool ehci_keyboard_monitor = cmdline_has_token(cmdline, "srvros.ehci=keyboard-monitor");
    bool ehci_trackpad_trial = cmdline_has_token(cmdline, "srvros.ehci=trackpad-trial");
    bool ehci_ethernet_probe = cmdline_has_token(cmdline, "srvros.ehci=ethernet-probe");
    bool ehci_ethernet_dhcp = cmdline_has_token(cmdline, "srvros.ehci=ethernet-dhcp");
    bool ehci_ethernet = ehci_ethernet_probe || ehci_ethernet_dhcp;
    enum pro81_sdxc_mode sdxc_mode = cmdline_has_token(cmdline, "srvros.ehci=sdxc-write") ? PRO81_SDXC_WRITE :
        cmdline_has_token(cmdline, "srvros.ehci=sdxc-mount") ? PRO81_SDXC_MOUNT :
        cmdline_has_token(cmdline, "srvros.ehci=sdxc-read") ? PRO81_SDXC_READ : PRO81_SDXC_PROBE;
    bool sdxc_auto_trial = cmdline_has_token(cmdline, "srvros.ehci=sdxc-auto");
    bool ehci_sdxc = sdxc_auto_trial || sdxc_mode != PRO81_SDXC_PROBE || cmdline_has_token(cmdline, "srvros.ehci=sdxc-probe");
    bool sdxc_desktop_trial = cmdline_has_token(cmdline, "srvros.ehci=sdxc-desktop");
    bool ehci_s3_preflight = cmdline_has_token(cmdline, "srvros.ehci=s3-preflight");
    bool ehci_s3_sleep = cmdline_has_token(cmdline, "srvros.ehci=s3-lid-sleep");
    bool ehci_s3_desktop = cmdline_has_token(cmdline, "srvros.ehci=s3-desktop");
    bool ehci_s3_wired = cmdline_has_token(cmdline, "srvros.ehci=s3-regular-wired");
    bool ehci_s3_wifi = cmdline_has_token(cmdline, "srvros.ehci=s3-regular-wifi");
    bool wifi_resume_check = cmdline_has_token(cmdline, "srvros.pro81-wifi-resume-check=1");
    bool wifi_lid_trial = ehci_s3_wifi || wifi_resume_check;
    bool ehci_s3_regular = ehci_s3_wired || wifi_lid_trial || cmdline_has_token(cmdline, "srvros.ehci=s3-regular");
    bool ehci_lid = ehci_s3_sleep || ehci_s3_preflight || cmdline_has_token(cmdline, "srvros.ehci=lid-probe");
    bool ehci_wifi4331_firmware = cmdline_has_token(cmdline, "srvros.ehci=wifi4331-firmware");
    bool ehci_wifi4331_channel10 = cmdline_has_token(cmdline, "srvros.ehci=wifi4331-channel10");
    bool ehci_wifi4331_station = cmdline_has_token(cmdline, "srvros.ehci=wifi4331-station");
    bool ehci_wifi4331_dhcp = cmdline_has_token(cmdline, "srvros.ehci=wifi4331-dhcp");
    bool ehci_wifi4331_reconnect = cmdline_has_token(cmdline, "srvros.ehci=wifi4331-reconnect");
    bool ehci_wifi4331 = ehci_wifi4331_reconnect || ehci_wifi4331_dhcp || ehci_wifi4331_station || ehci_wifi4331_channel10 ||
        ehci_wifi4331_firmware || cmdline_has_token(cmdline, "srvros.ehci=wifi4331-probe");
    enum bcm4331_probe_mode wifi4331_mode = ehci_wifi4331_reconnect ? BCM4331_STATION_RECONNECT :
        ehci_wifi4331_dhcp ? BCM4331_STATION_DHCP : ehci_wifi4331_station ? BCM4331_STATION :
        ehci_wifi4331_channel10 ? BCM4331_CHANNEL10 : ehci_wifi4331_firmware ? BCM4331_FIRMWARE : BCM4331_TOPOLOGY;
    bool ehci_file_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-file");
    bool ehci_cursor_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-cursor");
    bool ehci_brightness_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-brightness");
    bool ehci_audio_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-audio");
    bool ehci_telemetry_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-telemetry");
    bool ehci_battery_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-battery");
    bool ehci_wifi_loss = cmdline_has_token(cmdline, "srvros.ehci=desktop-wifi-loss");
    bool ehci_wifi_gap = cmdline_has_token(cmdline, "srvros.ehci=desktop-wifi-gap");
    bool ehci_wifi_range = cmdline_has_token(cmdline, "srvros.ehci=desktop-wifi-range");
    bool ehci_wifi_startup = cmdline_has_token(cmdline, "srvros.ehci=desktop-wifi-startup");
    bool ehci_wifi_desktop = ehci_wifi_startup || ehci_wifi_range || ehci_wifi_gap || ehci_wifi_loss ||
        cmdline_has_token(cmdline, "srvros.ehci=desktop-wifi");
    enum bcm57765_wired_trial wired_trial = cmdline_has_token(cmdline, "srvros.ehci=desktop-ethernet-connected") ?
        BCM57765_WIRED_CONNECTED : cmdline_has_token(cmdline, "srvros.ehci=desktop-ethernet-disconnected") ?
        BCM57765_WIRED_DISCONNECTED : BCM57765_WIRED_NORMAL;
    bool ehci_ethernet_desktop = wired_trial || cmdline_has_token(cmdline, "srvros.ehci=desktop-ethernet");
    const char *ehci_workspace_mode = wired_trial == BCM57765_WIRED_CONNECTED ? "desktop-ethernet-connected" :
        wired_trial == BCM57765_WIRED_DISCONNECTED ? "desktop-ethernet-disconnected" :
        ehci_ethernet_desktop ? "desktop-ethernet" : ehci_wifi_startup ? "desktop-wifi-startup" :
        ehci_wifi_range ? "desktop-wifi-range" : ehci_wifi_gap ? "desktop-wifi-gap" :
        ehci_wifi_loss ? "desktop-wifi-loss" : ehci_wifi_desktop ? "desktop-wifi" :
        ehci_battery_trial ? "desktop-battery" : ehci_telemetry_trial ? "desktop-telemetry" :
        ehci_audio_trial ? "desktop-audio" : ehci_brightness_trial ? "desktop-brightness" :
        sdxc_desktop_trial ? "sdxc-desktop" : ehci_cursor_trial ? "desktop-cursor" : ehci_file_trial ? "desktop-file" : NULL;
    bool ehci_desktop_gestures = cmdline_has_token(cmdline, "srvros.ehci=topcase-gestures");
    bool ehci_desktop_trace = ehci_workspace_mode || ehci_desktop_gestures ||
        cmdline_has_token(cmdline, "srvros.ehci=topcase-desktop");
    bool ehci_trackpad_desktop_trial = ehci_desktop_trace || cmdline_has_token(cmdline, "srvros.ehci=trackpad-desktop");
    bool ehci_regular_input = cmdline_has_token(cmdline, "srvros.ehci=trackpad");
    bool ehci_desktop_input = ehci_trackpad_desktop_trial || ehci_regular_input || ehci_s3_regular;
    const char *ehci_trial_mode = ehci_trackpad_trial ? "trackpad-trial" :
        ehci_keyboard_monitor ? "keyboard-monitor" : ehci_keyboard_trial ? "keyboard-trial" :
        cmdline_has_token(cmdline, "srvros.ehci=split-trial") ? "split-trial" : NULL;
    bool ehci_trial = ehci_trial_mode != NULL;
    char trial_release[17];
    char ehci_log_volume[9] = {0};
    bool regular_test = cmdline_has_token(cmdline, "srvros.ehci=display-regular");
#ifndef PRO81_REGULAR_DISPLAY
    if (regular_test) halt_forever();
#endif
    bool ehci_display = regular_test || cmdline_has_token(cmdline, "srvros.ehci=" DISPLAY_MODE);
#ifdef SRVROS_PRO81_PRIVATE
    if (!ehci_display) halt_forever();
#else
    if (cmdline_has_token(cmdline, "srvros.ehci=display-own") ||
        cmdline_has_token(cmdline, "srvros.ehci=display-desktop") ||
        cmdline_has_token(cmdline, "srvros.ehci=display-motion") ||
        cmdline_has_token(cmdline, "srvros.ehci=display-present") ||
        cmdline_has_token(cmdline, "srvros.ehci=display-ring") ||
        cmdline_has_token(cmdline, "srvros.ehci=display-wake") ||
        cmdline_has_token(cmdline, "srvros.ehci=display-flip")) halt_forever();
#endif
    if (ehci_display && (!ehci_trial_release(cmdline, trial_release, regular_test ? "display-regular" : DISPLAY_MODE, ehci_log_volume) ||
        !ehci_log_volume[0])) {
        console_write("ehci-snb-disp: invalid boot profile\n");
        halt_forever();
    }
#ifdef SRVROS_INTEL_GT_EARLY
    if (ehci_display) halt_forever();
#endif
    if (ehci_wifi4331 && (!ehci_trial_release(cmdline, trial_release,
            ehci_wifi4331_reconnect ? "wifi4331-reconnect" : ehci_wifi4331_dhcp ? "wifi4331-dhcp" :
            ehci_wifi4331_station ? "wifi4331-station" : ehci_wifi4331_channel10 ? "wifi4331-channel10" :
            ehci_wifi4331_firmware ? "wifi4331-firmware" : "wifi4331-probe",
            ehci_log_volume) ||
            !ehci_log_volume[0])) {
        console_write("ehci-wifi4331: invalid boot profile\n");
        halt_forever();
    }
    if (ehci_ethernet && (!ehci_trial_release(cmdline, trial_release,
            ehci_ethernet_dhcp ? "ethernet-dhcp" : "ethernet-probe", ehci_log_volume) ||
            !ehci_log_volume[0])) {
        console_write("ehci-ethernet: invalid boot profile\n");
        halt_forever();
    }
    if (ehci_sdxc && (!ehci_trial_release(cmdline, trial_release,
            sdxc_auto_trial ? "sdxc-auto" : sdxc_mode == PRO81_SDXC_WRITE ? "sdxc-write" : sdxc_mode == PRO81_SDXC_MOUNT ? "sdxc-mount" :
            sdxc_mode == PRO81_SDXC_READ ? "sdxc-read" : "sdxc-probe",
            ehci_log_volume) || !ehci_log_volume[0])) {
        console_write("ehci-sdxc: invalid boot profile\n");
        halt_forever();
    }
    if ((ehci_lid || ehci_s3_desktop || ehci_s3_regular) && (!ehci_trial_release(cmdline, trial_release,
        wifi_resume_check ? "trackpad srvros.pro81-wifi-resume-check=1" :
        ehci_s3_wifi ? "s3-regular-wifi" : ehci_s3_wired ? "s3-regular-wired" : ehci_s3_regular ? "s3-regular" : ehci_s3_desktop ? "s3-desktop" :
        ehci_s3_sleep ? "s3-lid-sleep" : ehci_s3_preflight ? "s3-preflight" : "lid-probe", ehci_log_volume) ||
        !ehci_log_volume[0])) {
        console_write("ehci-lidstate: invalid boot profile\n");
        halt_forever();
    }
    if (ehci_trackpad_desktop_trial && (!ehci_trial_release(cmdline, trial_release,
            ehci_workspace_mode ? ehci_workspace_mode : ehci_desktop_gestures ? "topcase-gestures" :
            ehci_desktop_trace ? "topcase-desktop" : "trackpad-desktop", ehci_log_volume) ||
            !ehci_log_volume[0])) {
        console_write("ehci-desktop: invalid boot profile\n");
        halt_forever();
    }
    if (ehci_trackpad_desktop_trial || ehci_ethernet || ehci_wifi4331 || ehci_sdxc || ehci_lid || ehci_s3_desktop || ehci_s3_regular)
        bootlog_extend_capture();
    bool startup_diagnostic=cmdline_has_token(cmdline,"srvros.startup-diagnostic=1");
    bool reconnect_journal=cmdline_has_token(cmdline,"srvros.startup-journal=1");
    bool startup_journal_requested=startup_diagnostic || reconnect_journal;
    const char *netgear_identity_token="srvros.capture=wifi-rtl8822bu";
    const char *netgear_firmware_token="srvros.capture=wifi-rtl8822bu-firmware";
    const char *netgear_board_token="srvros.capture=wifi-rtl8822bu-board";
    const char *netgear_phy_token="srvros.capture=wifi-rtl8822bu-phy";
    const char *netgear_rx_token="srvros.capture=wifi-rtl8822bu-passive";
    const char *netgear_wpa_token="srvros.capture=wifi-rtl8822bu-wpa2";
    const char *netgear_desktop_token="srvros.capture=wifi-rtl8822bu-desktop";
    const char *netgear_auto_token="srvros.capture=wifi-rtl8822bu-auto";
    const char *netgear_replug_token="srvros.capture=wifi-rtl8822bu-replug";
    const char *netgear_replug_check_token="srvros.capture=wifi-rtl8822bu-replug-check";
    bool netgear_auto=cmdline_has_token(cmdline,netgear_auto_token);
    bool netgear_replug_check=cmdline_has_token(cmdline,netgear_replug_check_token);
    bool netgear_replug=netgear_replug_check || cmdline_has_token(cmdline,netgear_replug_token);
    bool netgear_desktop=netgear_auto || netgear_replug || cmdline_has_token(cmdline,netgear_desktop_token);
    bool netgear_wpa=netgear_desktop || cmdline_has_token(cmdline,netgear_wpa_token);
    bool netgear_rx=netgear_wpa || cmdline_has_token(cmdline,netgear_rx_token);
    bool netgear_phy=netgear_rx || cmdline_has_token(cmdline,netgear_phy_token);
    bool netgear_board=netgear_phy || cmdline_has_token(cmdline,netgear_board_token);
    bool netgear_firmware=netgear_board || cmdline_has_token(cmdline,netgear_firmware_token);
    bool netgear_capture=netgear_firmware || cmdline_has_token(cmdline,netgear_identity_token);
    const char *realtek_desktop_token="srvros.capture=wifi-rtl8188cu-desktop";
    const char *realtek_ip_token="srvros.capture=wifi-rtl8188cu-ip";
    const char *realtek_wpa_token="srvros.capture=wifi-rtl8188cu-wpa2";
    const char *realtek_passive_token="srvros.capture=wifi-rtl8188cu-passive";
    const char *realtek_firmware_token="srvros.capture=wifi-rtl8188cu-firmware";
    const char *realtek_identity_token="srvros.capture=wifi-rtl8188cu";
    bool rtl8188cu_ip=cmdline_has_token(cmdline,realtek_ip_token);
    bool rtl8188cu_desktop=cmdline_has_token(cmdline,realtek_desktop_token);
    bool rtl8188cu_wpa2=rtl8188cu_desktop || rtl8188cu_ip || cmdline_has_token(cmdline,realtek_wpa_token);
    bool rtl8188cu_passive=rtl8188cu_wpa2 || cmdline_has_token(cmdline,realtek_passive_token);
    bool rtl8188cu_firmware=rtl8188cu_passive || cmdline_has_token(cmdline,realtek_firmware_token);
    bool rtl8188cu_capture=rtl8188cu_firmware || cmdline_has_token(cmdline,realtek_identity_token);
    if(netgear_capture && !journaled_usb_radio_recipe(cmdline,netgear_replug_check?netgear_replug_check_token:netgear_replug?netgear_replug_token:netgear_auto?netgear_auto_token:netgear_desktop?netgear_desktop_token:netgear_wpa?netgear_wpa_token:netgear_rx?netgear_rx_token:netgear_phy?netgear_phy_token:netgear_board?netgear_board_token:
        netgear_firmware?netgear_firmware_token:netgear_identity_token))halt_forever();
    if(rtl8188cu_capture && !journaled_usb_radio_recipe(cmdline,rtl8188cu_desktop?realtek_desktop_token:rtl8188cu_ip?realtek_ip_token:rtl8188cu_wpa2?realtek_wpa_token:rtl8188cu_passive?realtek_passive_token:
        rtl8188cu_firmware?realtek_firmware_token:realtek_identity_token))halt_forever();
    bool usb_radio_capture=rtl8188cu_capture || netgear_capture;
    if(startup_journal_requested && (!(usb_radio_capture || wifi_reconnect5_recipe(cmdline) || wifi_early5_recipe(cmdline) ||
                                       wifi_connection5_recipe(cmdline,true)) ||
        (startup_diagnostic && reconnect_journal)))halt_forever();
    boot_verbose = boot_debug_requested(cmdline);
    bool a1466_capture = boot_a1466_capture_requested(cmdline);

#ifdef SRVROS_INTEL_GT_EARLY
    if (!early_select(cmdline)) {
        console_write("intel-early: refused boot profile before framebuffer attachment\n");
        halt_forever();
    }
#else
    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count > 0) {
        struct limine_framebuffer *console_fb=framebuffer_request.response->framebuffers[0];
        bool readable_ehci=ehci_trial || ehci_lid || ehci_sdxc || ehci_display;
        bool readable_capture=machine_mode == MACHINE_OBSERVE || readable_ehci || startup_journal_requested ||
            cmdline_has_token(cmdline,"srvros.wifi-desktop-owner=1") || cmdline_has_token(cmdline,"srvros.desktop=retina-trial");
        uint64_t readable_width = readable_ehci ? 1280 : 1920;
        uint64_t readable_height = readable_ehci ? 800 : 960;
        uint64_t console_scale=readable_capture && console_fb->width>=2880 && console_fb->height>=1440?3:
            readable_capture && console_fb->width>=readable_width && console_fb->height>=readable_height?2:1;
        console_init_scaled(console_fb,console_scale);
#ifdef SRVROS_AIR71_AP_TIMER
        console_write("ap-step: 01 SrvrOS processor and interrupt check. Keep USB and AC connected.\n");
        console_sync();
#endif
        if(readable_capture)console_printf("diagnostic-console: version=1 scale=%u cell_width=%u cell_height=%u\n",
            console_scale,8*console_scale,16*console_scale);
        boot_set_framebuffer_quiet(!boot_verbose);
        if (!boot_verbose) {
            boot_status("srvros: booting (quiet mode)\n");
        }
    }

#endif
#ifdef SRVROS_INTEL_STOLEN_CAPTURE
    if(!intel_stolen_probe_recipe(cmdline)){console_write("Stolen census kernel requires exact terminal read-only recipe\n");halt_forever();}
#endif
    if (ehci_trial) {
        bool valid = ehci_trial_release(cmdline, trial_release, ehci_trial_mode,
            ehci_trackpad_trial ? ehci_log_volume : NULL);
        if (ehci_keyboard_monitor || ehci_trackpad_trial) boot_set_framebuffer_quiet(false);
        else ehci_trial_screen(valid ? trial_release : "invalid", ehci_keyboard_trial);
        if (!valid) {
            console_write("ehci-trial: invalid boot profile. Photograph the screen and return to Ubuntu.\n");
            console_sync();
            halt_forever();
        }
        console_write("Preparing the RAM-only EHCI diagnostic...\n");
        console_sync();
        boot_set_framebuffer_quiet(true);
    }

#ifdef SRVROS_AIR61_READ_QUALIFICATION
#ifdef SRVROS_AIR61_REGISTER_SAMPLE
    if(!cmdline_has_token(cmdline,"srvros.vtd-window=air61-two-pass-read-only")){console_write("Register sample kernel requires explicit read-only token\n");halt_forever();}
#else
    if(!cmdline_has_token(cmdline,"srvros.vtd-window=air61-two-pass-no-read")){console_write("Two-pass kernel requires explicit qualification token\n");halt_forever();}
#endif
#endif
#ifdef SRVROS_AP_PROBE
    if(!cmdline_has_token(cmdline,"srvros.capture=haswell-backing") &&
       !cmdline_has_token(cmdline,"srvros.capture=haswell-firmware") &&
       !cmdline_has_token(cmdline,"srvros.capture=ap-ownership") &&
       !(cmdline_has_token(cmdline,"srvros.capture=cpu-load") && cmdline_has_token(cmdline,"srvros.ap=c3-test"))) {
        console_write("ap-owner: dedicated diagnostic requires capture token; memory retained\n");
        halt_forever();
    }
#endif
    if (cmdline[0] != '\0') {
        console_printf("cmdline: %s\n", cmdline);
    }

    if (bootloader_info_request.response != NULL) {
        console_printf("bootloader: %s %s\n",
            bootloader_info_request.response->name,
            bootloader_info_request.response->version);
    }

    if (hhdm_request.response != NULL) {
        console_printf("hhdm offset: %x\n", hhdm_request.response->offset);
    }

#ifdef SRVROS_AIR71_AP_TIMER
#ifdef SRVROS_AIR71_ALLIDLE
    if(!cmdline_has_token(cmdline,"srvros.ap-timer=allidle-v1") ||
#elif defined(SRVROS_AIR71_CYCLES)
    if(!cmdline_has_token(cmdline,"srvros.ap-timer=cycles-v1") ||
#elif defined(SRVROS_AIR71_SINGLE)
    if(!cmdline_has_token(cmdline,"srvros.ap-timer=single-v1") ||
#else
    if(!cmdline_has_token(cmdline,"srvros.ap-timer=poll-v1") ||
#endif
       !cmdline_has_token(cmdline,"srvros.capture=ap-ownership"))halt_forever();
    boot_status("ap-step: 05 Preparing interrupt table and memory\n");
#endif
    block_init();
    arch_init();
    /* The firmware parser can use SIMD, which arch_init enables. */
    display_profile_init(smbios_request.response, memmap_request.response,
        hhdm_request.response ? hhdm_request.response->offset : 0);
    if (machine_mode == MACHINE_OBSERVE) {
        boot_set_framebuffer_quiet(false);
        console_clear();
        console_write("SrvrOS machine identification  |  Observation only\n\n");
        machine_report();
        console_write("machine-profile-end: observation complete before PCI startup\n");
        console_sync();
        halt_forever();
    }
    if (display_profile_is_air62()) {
        console_printf("display-profile: MacBookAir6,2 board=%s scale=1\n",
            display_profile_is_air62_board() ? "matched" : "unverified");
    }
    arch_test_breakpoint();
    pmm_init(memmap_request.response,
        hhdm_request.response != NULL ? hhdm_request.response->offset : 0);
#ifdef SRVROS_PRO112_WIFI
    extern bool process_bootstrap_table(void);
    if (!process_bootstrap_table()) {
        console_write("process: cannot allocate process table\n");
        halt_forever();
    }
#endif
    acpi_init(rsdp_request.response != NULL ? rsdp_request.response->address : NULL);
#ifdef SRVROS_AIR71_SAVED
    air71_battery_tables("discovery");
#endif
    vmm_init();
    load_initramfs();
    test_pmm();
    heap_init();
    test_heap();
    /* VFS imports may grow beyond the bootstrap node block. */
    vfs_init();
    if (!vfs_register_null_device()) {
        console_write("vfs: cannot register /dev/null\n");
        halt_forever();
    }
    scheduler_init();
    workqueue_init();
    if (!scheduler_start_idle_worker()) {
        console_write("scheduler: idle worker failed\n");
    }
    timer_reference_init();
#ifdef SRVROS_AIR71_AP_TIMER
    extern bool air_timer_early(const char *,bool *);
    bool early_timer_ok=false;
    boot_set_framebuffer_quiet(false);
    boot_status("ap-step: 10 Mapping local interrupt controller\n");
    console_sync();
    if(!lapic_init())halt_forever();
#ifdef SRVROS_AIR71_ALLIDLE
    if(!ioapic_init())halt_forever();
#endif
    boot_status("ap-step: 20 Verifying processor topology\n");
    if(!air_timer_early(cmdline,&early_timer_ok)) {
        console_write("ap-step: 85 HALTED unsafe handback. Photograph screen and restart into Ubuntu.\n");
        console_sync();
        halt_forever();
    }
    console_write(early_timer_ok?"ap-step: 90 PASS. Starting devices for USB save\n":
        "ap-step: 90 REFUSED. Starting devices for USB save\n");
    console_sync();
    (void)timer_delay_us(2000000);
    boot_set_framebuffer_quiet(!boot_verbose);
#endif
#ifdef SRVROS_INTEL_GT_EARLY
#ifdef SRVROS_AIR71_JOINT_IDLE
    if (!lapic_init()) halt_forever();
#endif
#ifdef SRVROS_AIR71_VCS1_RTC
    extern bool air_timer_early(const char *,bool *);
    bool rtc_pass=false;
    console_write("ap-step: 01 SrvrOS RTC and temporary VCS1 trial\n");
    console_write("ap-step: 05 Preparing private timers before graphics\n");
    console_write("ap-step: 10 Mapping interrupt controllers\n");
    if(!lapic_init() || !ioapic_init())halt_forever();
    console_write("ap-step: 20 Verifying processor topology\n");
    if(!air_timer_early(cmdline,&rtc_pass))halt_forever();
    /* A topology refusal still needs a clean graphics release. With no
     * active RTC context the write gate is closed. Never retry a takeover. */
    if (!(early_attempted ? early_returned : early_takeover())) {
#else
    if (!early_takeover()) {
#endif
        console_write("intel-early: halted before console or device drivers, no retry\n");
        halt_forever();
    }
#if !defined(SRVROS_INTEL_GT_HANDOFF_ONLY) && !defined(SRVROS_INTEL_GT_PRESENT)
    console_write("intel-early: returned before device startup, submitted=0 firmware_grant=0\n");
#endif
#ifdef SRVROS_AIR_DESKTOP
    home_options=cmdline;
    console_printf("desktop-home: options=%s\n",home_options);
    bool reserved=intel_air_desktop_reserve();
#ifdef SRVROS_AIR71_HOME
    desktop_session_set_display(&home_display,cmdline_has_token(cmdline,"srvros.battery=on"));
#else
    desktop_session_set_display(&home_display,false);
#endif
    console_printf("desktop-home: reserved=%u early=%s\n",(uint64_t)reserved,early_stop);
#elif defined(SRVROS_INTEL_GT_DESKTOP)
    bool desktop_reserved=intel_air_desktop_reserve();
#endif
    console_init(framebuffer_request.response->framebuffers[0]);
#ifdef SRVROS_AIR71_TRANSFER
    if(rtc_pass && !air71_marker(6))rtc_pass=false;
#endif
    boot_set_framebuffer_quiet(!boot_verbose);
#ifdef SRVROS_AIR_DESKTOP
    boot_status("srvros: starting devices\n");
#ifdef SRVROS_AIR71_ATTACH
    if(!intel_gt_boot_gt_bootstrap_recipe(cmdline))halt_forever();
    bootlog_extend_capture_to(BOOTLOG_CAL5_CAPTURE_CAPACITY);
    console_set_framebuffer_muted(false);
    console_clear();
#ifdef SRVROS_AIR71_GATEWAY
    console_write("SrvrOS   |   Air7,1 gateway trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_ENDURANCE)
    console_write("SrvrOS   |   Air7,1 endurance trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_WORKER)
    console_write("SrvrOS   |   Air7,1 worker trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_HTTP)
    console_write("SrvrOS   |   Air7,1 HTTP trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_DHCP)
    console_write("SrvrOS   |   Air7,1 encrypted DHCP trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_WPA)
    console_write("SrvrOS   |   Air7,1 WPA2 trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_ASSOC)
    console_write("SrvrOS   |   Air7,1 Association trial. Channel 161. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_PROBE)
    console_write("SrvrOS   |   Air7,1 Single probe trial. Channel 161. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_HOLD)
    console_write("SrvrOS   |   Air7,1 Held TX trial. No packet sent. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_DISCOVER)
    console_write("SrvrOS   |   Air7,1 Receive-only trial. Passive discovery. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_SUSTAIN)
    console_write("SrvrOS   |   Air7,1 Receive-only trial. Channel 161, up to 45 seconds. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_RECEIVE)
    console_write("SrvrOS   |   Air7,1 Receive-only trial. Leave AC and USB connected.\n");
#elif defined(SRVROS_AIR71_PREPARE)
    console_write("SrvrOS   |   Air7,1 radio preparation. Leave AC and USB connected.\n");
#else
    console_write("SrvrOS   |   Air7,1 Wi-Fi attach only. Leave AC and USB connected.\n");
#endif
    console_flush();
    console_set_framebuffer_muted(true);
#elif defined(SRVROS_AIR_BCM4360)
#ifdef SRVROS_AIR72_RC6
    bcm_power=cmdline_has_token(cmdline,"srvros.bcm4360=rc6");
    if(!bcm_power)halt_forever();
#elif defined(SRVROS_AIR72_IDLE)
    bcm_power=cmdline_has_token(cmdline,"srvros.bcm4360=idle");
    if(!bcm_power)halt_forever();
#elif defined(SRVROS_AIR72_PARK)
    bcm_power=cmdline_has_token(cmdline,"srvros.bcm4360=park");
    if(!bcm_power)halt_forever();
#else
    bcm_discharge=cmdline_has_token(cmdline,"srvros.bcm4360=discharge");
    bcm_power=bcm_discharge || cmdline_has_token(cmdline,"srvros.bcm4360=power");
#endif
#ifdef SRVROS_AIR71_WIFI_HOME
    if(!intel_gt_boot_gt_bootstrap_recipe(cmdline))halt_forever();
    bcm_ordinary=true;
#else
    bcm_ordinary=bcm_power || cmdline_has_token(cmdline,"srvros.bcm4360=desktop");
#endif
    bool bcm_check=cmdline_has_token(cmdline,"srvros.bcm4360=check");
    bcm_interactive=bcm_ordinary || cmdline_has_token(cmdline,"srvros.bcm4360=home");
    bool bcm_proof=bcm_check || bcm_interactive || cmdline_has_token(cmdline,"srvros.bcm4360=wpa-proof");
    bool bcm_assoc=bcm_proof || cmdline_has_token(cmdline,"srvros.bcm4360=associate");
    bool bcm_probe=bcm_assoc || cmdline_has_token(cmdline,"srvros.bcm4360=probe-once");
    bool bcm_hold=bcm_probe || cmdline_has_token(cmdline,"srvros.bcm4360=tx-hold");
    bool bcm_receive=bcm_hold || cmdline_has_token(cmdline,"srvros.bcm4360=receive");
    bool bcm_prepare=bcm_receive || cmdline_has_token(cmdline,"srvros.bcm4360=prepare");
    bool bcm_trial=bcm_prepare || cmdline_has_token(cmdline,"srvros.bcm4360=attach");
    if(!bcm_trial)halt_forever();
    bootlog_extend_capture_to(BOOTLOG_CAL5_CAPTURE_CAPACITY);
    console_set_framebuffer_muted(false);
    console_clear();
    console_write(bcm_ordinary?"SrvrOS   |   Starting Home\n":"SrvrOS   |   Internal Wi-Fi test\n\nStarting the workspace for diagnostic logs.\n");
    console_flush();
    console_set_framebuffer_muted(true);
#endif
#elif defined(SRVROS_INTEL_GT_HANDOFF_ONLY) || defined(SRVROS_INTEL_GT_PRESENT)
    boot_set_framebuffer_quiet(false);
    intel_observation_report(early_stop);
#ifdef SRVROS_AIR71_VCS1_RTC
    boot_status(rtc_pass?"SrvrOS: 32 idle waits at VCS1 10, verified return to 64.\n":
                         "SrvrOS: idle comparison refused or incomplete. Graphics released.\n");
    boot_status(rtc_pass?"ap-step: 90 PASS. Starting devices for USB save\n":
                         "ap-step: 90 REFUSED. Starting devices for USB save\n");
    console_sync();
    (void)timer_delay_us(2000000);
#endif
#ifdef SRVROS_AIR71_RC6_IDLE
    /* early_takeover has verified handback and released the display lease. */
    extern bool intel_rc6_baseline_ready(void);
    extern bool air_timer_early(const char *,bool *);
    bool paired_ready=intel_rc6_baseline_ready(), paired_pass=false;
    boot_status("ap-step: 01 SrvrOS RC6 baseline. Keep USB and AC connected.\n");
    boot_status(paired_ready?"ap-step: 05 VCS1 verified at 64 twice. Graphics released.\n":
                             "ap-step: 05 REFUSED graphics baseline. Skipping CPU waits.\n");
    boot_status("ap-step: 10 Mapping interrupt controllers\n");
    console_sync();
    if(!lapic_init() || !ioapic_init())halt_forever();
    if(paired_ready) {
        boot_status("ap-step: 20 Verifying processor topology\n");
        if(!air_timer_early(cmdline,&paired_pass)) {
            console_write("ap-step: 85 HALTED unsafe handback. Photograph screen and restart into Ubuntu.\n");
            console_sync();
            halt_forever();
        }
        console_write(paired_pass?"ap-step: 90 PASS. Starting devices for USB save\n":
                                  "ap-step: 90 REFUSED. Starting devices for USB save\n");
        console_sync();
        (void)timer_delay_us(2000000);
    }
#endif
    boot_status("srvros: GPU observation ended, starting USB logging\n");
    console_sync();
    boot_set_framebuffer_quiet(!boot_verbose);
#else
    boot_status("srvros: early GPU checks returned, starting devices\n");
#endif
#endif
    timer_wall_init();
#if !defined(SRVROS_AIR71_JOINT_IDLE) && !defined(SRVROS_AIR71_AP_TIMER) && !defined(SRVROS_AIR71_RC6_IDLE) && !defined(SRVROS_AIR71_VCS1_RTC)
    lapic_init();
#endif
    lapic_timer_init(32, 10000000);
    bool keyboard_ready = !ehci_keyboard_trial && !ehci_keyboard_monitor && !ehci_trackpad_trial && keyboard_init();
    bool mouse_ready = keyboard_ready ? mouse_init() : false;
#if !defined(SRVROS_AIR71_ALLIDLE) && !defined(SRVROS_AIR71_RC6_IDLE) && !defined(SRVROS_AIR71_VCS1_RTC)
    ioapic_init();
#endif
    if (keyboard_ready) {
        ioapic_route_isa_irq(1, 33);
    }
    if (ioapic_route_isa_irq(4, 36)) {
        serial_enable_interrupts();
    }
    if (mouse_ready) {
        ioapic_route_isa_irq(12, 44);
    }
    bool ssd_files = cmdline_has_token(cmdline, "srvros.ssd-browse=files");
    bool ssd_desktop = ssd_files || cmdline_has_token(cmdline, "srvros.ssd-browse=desktop");
    bool explore = cmdline_has_token(cmdline, "srvros.ssd-browse=explore");
    bool ssd_general = ssd_desktop || explore || cmdline_has_token(cmdline, "srvros.ssd-browse=general");
    bool ssd_auto = ssd_files || explore || cmdline_has_token(cmdline, "srvros.ssd-browse=auto");
    bool ssd_browse = ssd_general || ssd_auto || cmdline_has_token(cmdline, "srvros.ssd-browse=1");
    char ssd_release[16];
    bool ssd_session = cmdline_has_token(cmdline, "srvros.ssd=read-only");
    bool standard_desktop = ssd_session && !ssd_browse;
    bool home_trial = cmdline_has_token(cmdline,"srvros.air62-home=trial");
#ifdef SRVROS_AIR62_REHEARSE
#ifdef SRVROS_AIR62_SAVED
    bool map62 = cmdline_has_token(cmdline,"srvros.air62-home=saved");
#elif defined(SRVROS_AIR62_WIFI)
    bool map62 = cmdline_has_token(cmdline,"srvros.air62-home=wifi");
#elif defined(SRVROS_AIR62_PRESENT)
    bool map62 = cmdline_has_token(cmdline,"srvros.air62-home=present");
#elif defined(SRVROS_AIR62_MOTION)
    bool map62 = cmdline_has_token(cmdline,"srvros.air62-home=motion");
#elif defined(SRVROS_AIR62_FLIP)
    bool map62 = cmdline_has_token(cmdline,"srvros.air62-home=flip");
#else
    bool map62 = cmdline_has_token(cmdline,"srvros.air62-home=map");
#endif
    if(!map62)halt_forever();
#else
    const bool map62=false;
#endif
    bool ggtt62 = map62 || cmdline_has_token(cmdline,"srvros.air62-home=ggtt");
    bool backing62 = ggtt62 || cmdline_has_token(cmdline,"srvros.air62-home=backing");
    bool observe62 = backing62 || cmdline_has_token(cmdline,"srvros.air62-home=scanout");
    bool home62 = observe62 || home_trial || cmdline_has_token(cmdline,"srvros.air62-home=daily");
    if (ssd_browse || ssd_session || home62) {
#ifdef SRVROS_AIR62_WIFI
        if (!display_profile_is_air62_wifi_board() || !cmdline_tokens_unique(cmdline)) {
            console_write("air62-ssd: REFUSED platform or invalid profile; restart manually\n");
            console_sync();
            halt_forever();
        }
#endif
        if ((home62 && !standard_desktop) || !display_profile_is_air62_board() ||
            !air62_ssd_profile(cmdline,false,false,false,false,false,false,true,ssd_release)) {
            console_write("air62-ssd: REFUSED platform or invalid profile; restart manually\n");
            console_sync();
            halt_forever();
        }
        if (standard_desktop) ssd_browse = ssd_general = ssd_desktop = true;
    } else if (cmdline_has_token(cmdline, "srvros.capture=air62-ssd-read-only")) {
        bootlog_extend_capture();
        air62_ssd_trial(cmdline);
        halt_forever();
    }
    bool window_requested=cmdline_has_token(cmdline,"srvros.vtd-window=air61-no-read");
#ifdef SRVROS_AIR61_READ_QUALIFICATION
    if(window_requested)halt_forever();
    const bool window_test=false;
#else
    bool window_test=window_requested;
#endif
    bool ecam_test=cmdline_has_token(cmdline,"srvros.ecam=air61-2m-test");
#ifdef SRVROS_AIR61_REGISTER_SAMPLE
    if(cmdline_has_token(cmdline,"srvros.vtd-window=air61-two-pass-no-read"))halt_forever();
    bool read_test=cmdline_has_token(cmdline,"srvros.vtd-window=air61-two-pass-read-only");
#else
    if(cmdline_has_token(cmdline,"srvros.vtd-window=air61-two-pass-read-only"))halt_forever();
    bool read_test=cmdline_has_token(cmdline,"srvros.vtd-window=air61-two-pass-no-read");
#endif
    if(read_test && (window_test || !ecam_test))halt_forever();
#ifndef SRVROS_AIR61_READ_QUALIFICATION
    if(read_test){console_write("Two-pass qualification requires its isolated kernel\n");halt_forever();}
#endif
    if(window_test && !ecam_test)halt_forever();
    if(ecam_test) {
#ifdef SRVROS_AP_PROBE
        if(!cmdline_has_token(cmdline,"srvros.capture=haswell-firmware") || !cmdline_has_token(cmdline,"srvros.hsw-cache=alias-nx-preinit"))haswell_ecam_boot_fail_closed("invalid opt-in profile");
        boot_status("ecam-boot-progress: fresh pre-PCI admission; no user input required\n");
        bool prepared=haswell_ecam_boot_prepare();
        if((prepared && !haswell_ecam_boot_handoff()) || vmm_ecam_boot_result()->state==ECAM_POISONED)haswell_ecam_boot_fail_closed("pre-PCI publication failed");
#else
        boot_set_framebuffer_quiet(false);console_write("ECAM test requires the isolated diagnostic kernel\n");halt_forever();
#endif
    }
#ifdef SRVROS_AIR_DESKTOP
    bool intel_display_capture_requested=false;
#elif defined(SRVROS_INTEL_GT_EARLY)
    bool intel_display_capture_requested=true;
#else
#ifdef SRVROS_PRO112_ECAM
    bool retina_ecam=display_profile_is_pro112_board() &&
        cmdline_has_token(cmdline,"srvros.desktop=retina-trial") &&
        cmdline_has_token(cmdline,"srvros.storage=ram") &&
        !cmdline_has_token(cmdline,"srvros.sound-trial=1");
    if(retina_ecam) {
#if defined(SRVROS_PRO112_APPS) || defined(SRVROS_PRO112_INTERACTIVE)
        bootlog_extend_capture_to(BOOTLOG_EXTENDED_CAPTURE_CAPACITY);
#elif defined(SRVROS_PRO112_ALIAS)
        bootlog_extend_capture_to(BOOTLOG_LARGE_CAPTURE_CAPACITY);
#else
        bootlog_extend_capture();
#endif
        boot_status("Pro11,2: checking large PCI configuration pages before enumeration");
        bool prepared=haswell_ecam_boot_prepare();
        if((prepared && !haswell_ecam_boot_handoff()) ||
           vmm_ecam_boot_result()->state==ECAM_POISONED)
            haswell_ecam_boot_fail_closed("Pro11,2 ECAM publication failed");
    }
#endif
    pci_init();
#ifdef SRVROS_PRO112_ECAM
    if(retina_ecam) {
        const struct ecam_boot_result *r=vmm_ecam_boot_result();
        if(r->state==ECAM_ACTIVE && r->adoptions!=1)
            haswell_ecam_boot_fail_closed("Pro11,2 missing PCI adoption");
        console_printf("pro112-ecam: state=%u adopted=%u invalidations=%u vt_d_reads=0 gpu_writes=0\n",
            (uint64_t)r->state,(uint64_t)r->adoptions,(uint64_t)r->invalidations);
        if(r->state!=ECAM_ACTIVE)haswell_ecam_boot_failure_report();
    }
#endif
    pro_native=pro_home && laptop_pro121_identity();
    if(cmdline_has_token(cmdline,"srvros.bcm43602=inventory") &&
       (pro_native || cmdline_has_token(cmdline,"srvros.desktop=trial"))) {
        bool copy=cmdline_has_token(cmdline,"srvros.bcm43602-fw=copy");
        bool start=cmdline_has_token(cmdline,"srvros.bcm43602-fw=start");
        bool rings=cmdline_has_token(cmdline,"srvros.bcm43602-fw=rings");
        bool control=cmdline_has_token(cmdline,"srvros.bcm43602-fw=control");
        bool isolation=cmdline_has_token(cmdline,"srvros.bcm43602-dma=observe");
        bool requesters=cmdline_has_token(cmdline,"srvros.bcm43602-dma=requesters");
        bool engines=cmdline_has_token(cmdline,"srvros.bcm43602-dma=engines");
        if((unsigned)copy+start+rings+control+isolation+requesters+engines>1) console_write("bcm43602: refused conflicting profiles\n");
        else bcm43602_inventory(cmdline_has_token(cmdline,"srvros.bcm43602-layout=trial"),
                           cmdline_has_token(cmdline,"srvros.bcm43602-layout=halted"),
                           copy?BCM43602_COPY:start?BCM43602_START:rings?BCM43602_RINGS:
                           control?BCM43602_CONTROL:isolation?BCM43602_ISOLATION:
                           requesters?BCM43602_REQUESTERS:engines?BCM43602_ENGINES:BCM43602_NONE);
    }
    bool intel_display_capture_requested=cmdline_has_token(cmdline,"srvros.capture=intel-display");
#ifdef SRVROS_PRO121_AUTO
    const bool cycle_pro=laptop_pro121_identity();
#endif
    bool pro121_panel=cmdline_has_token(cmdline,"srvros.pro121-display=observe");
#ifdef SRVROS_PRO121_HOME_SCAN
    pro121_panel=pro_native;
#endif
    unsigned intel_client=(pro121_panel || intel_display_capture_requested || ehci_display)?INTEL_BOOT_OBSERVER:
        (cmdline_has_token(cmdline,"srvros.capture=haswell-backing") ||
         cmdline_has_token(cmdline,"srvros.capture=haswell-firmware"))?INTEL_BOOT_BLOCKED:INTEL_BOOT_LEGACY;
#if defined(SRVROS_PRO112_BROKER) && !defined(SRVROS_PRO112_PRESENT) && !defined(SRVROS_PRO112_LIVE)
    intel_client=INTEL_BOOT_BLOCKED;
#endif
#ifdef SRVROS_PRO81_PRIVATE
    intel_client = INTEL_BOOT_PRO81;
#elif defined(PRO81_REGULAR_DISPLAY)
    /* The checked trial grammar above rejects any extra flags. All other
     * diagnostic and recovery recipes retain their own hardware policy. */
    pro81_profile.kind = pro81_desktop_select(display_profile_is_pro81_board(), cmdline,
        cmdline_has_token(cmdline, "srvros.ehci=s3-regular"));
    bool regular_display = (regular_test && display_profile_is_pro81_board()) || pro81_profile.kind;
    if (regular_display) intel_client = INTEL_BOOT_PRO81;
#endif
#ifdef SRVROS_PRO112_DISPLAY
    bool pro112_observe=display_profile_is_pro112_board() && intel_client==INTEL_BOOT_LEGACY &&
        cmdline_has_token(cmdline,"srvros.desktop=retina-trial") &&
        cmdline_has_token(cmdline,"srvros.storage=ram") && !cmdline_has_token(cmdline,"srvros.sound-trial=1");
    if (pro112_observe) intel_client=INTEL_BOOT_OBSERVER;
#endif
    if(map62)intel_client=INTEL_BOOT_BLOCKED;
    if(!intel_boot_select(intel_client))console_write("intel-boot-claim: policy selection refused\n");
    if(pro121_panel && !intel_display_capture_requested && !ehci_display) {
        struct limine_framebuffer_response *r=framebuffer_request.response;
        if(cmdline_has_token(cmdline,"srvros.storage=ram") &&
           cmdline_has_token(cmdline,"srvros.bcm43602-dma=engines") &&
           bcm43602_engine_fenced() && laptop_pro121_identity() &&
           r && r->framebuffer_count==1 && r->framebuffers && r->framebuffers[0]) {
            console_write("pro121-display: observing inherited scanout\n");
            pro121_display_observe(r->framebuffers[0],laptop_pro121_identity,
#ifdef SRVROS_PRO121_HOME_SCAN
                bcm43602_engine_fenced,true,true);
#else
                cmdline_has_token(cmdline,"srvros.pro121-ggtt=read-only")?bcm43602_engine_fenced:NULL,
                cmdline_has_token(cmdline,"srvros.pro121-fences=read-only"),
                cmdline_has_token(cmdline,"srvros.pro121-private=ram"));
#endif
        } else console_write("pro121-display: refused prerequisites\n");
    }
#ifdef SRVROS_PRO112_DISPLAY
    if (pro112_observe) {
        /* Independent measurement. A refusal still permits the CPU-only trial. */
#ifdef SRVROS_PRO112_ALIAS
        const struct ecam_boot_result *ecam=vmm_ecam_boot_result();
        bool captured=retina_ecam && timer_reference_ready() && ecam->state==ECAM_ACTIVE &&
            ecam->adoptions==1 && ecam->invalidations==39936 && haswell_alias_context_run();
        console_printf("pro112-alias: v=1 phase=post-pci complete=%u vt_d_reads=0 gpu_writes=0\n",(uint64_t)captured);
#else
        bool captured=timer_reference_ready() && haswell_cache_context_run();
#endif
        console_printf("pro112-preflight: cache=%u dma=0 slots=0 gpu_writes=0\n",(uint64_t)captured);
#ifdef SRVROS_PRO112_SAMPLE
        bool selected=captured && cmdline_tokens_unique(cmdline) &&
            pro112_window_option(cmdline,"srvros.vtd-window=pro112-read-only");
#if defined(SRVROS_PRO112_REHEARSE) || defined(SRVROS_PRO112_PAIR)
        selected=selected && pro112_wake_recipe(cmdline);
#endif
        bool sampled=selected && haswell_air61_register_sample();
#ifdef SRVROS_PRO112_WIFI
        wifi_fb112=selected && !sampled && cmdline_has_token(cmdline,"srvros.pro112-interactive=full") &&
            pro112_wifi_use_framebuffer(vmm_air61_read_window_result(),vmm_air61_read_window_pass(0));
#endif
#if defined(SRVROS_PRO112_REHEARSE) || defined(SRVROS_PRO112_PAIR)
        bool qualified=sampled;
#endif
        console_printf("pro112-sample: attempted=%u complete=%u unit=0 target_writes=0\n",
            (uint64_t)selected,(uint64_t)sampled);
#elif defined(SRVROS_PRO112_SERIES)
        bool selected=captured && cmdline_tokens_unique(cmdline) &&
            pro112_window_option(cmdline,"srvros.vtd-window=pro112-no-read");
        bool qualified=selected && haswell_air61_read_qualify();
        console_printf("pro112-series: attempted=%u complete=%u target_reads=0 target_writes=0\n",
            (uint64_t)selected,(uint64_t)qualified);
#elif defined(SRVROS_PRO112_WINDOW)
        /* Sole pre-display owner, before USB/user roots. The window gate
         * repeats admission with IRQs masked and retires without a load. */
        bool retired=captured && haswell_air61_window_run();
        console_printf("pro112-window: attempted=%u retired=%u target_reads=0 target_writes=0\n",
            (uint64_t)captured,(uint64_t)retired);
#endif
#ifdef SRVROS_PRO112_GT
        boot_set_framebuffer_quiet(false);
#ifdef SRVROS_PRO112_WAKE
        qualified=qualified && pro112_wake_recipe(cmdline);
#ifdef SRVROS_PRO112_INTERACTIVE
        console_write("Interactive Retina desktop. Command-Space launches apps. Return to console ends the session.\n");
#elif defined(SRVROS_PRO112_APPS)
        console_write("60 seconds. Drag Text and Help, release each. Scroll Help, switch focus and repeat. No edits. Automatic return. Power off if halted.\n");
#elif defined(SRVROS_PRO112_FORCED)
        console_write("Pro11,2 automated cursor sweep, forced client exit and return. No input needed. Power off if halted.\n");
#elif defined(SRVROS_PRO112_LIVE)
        console_write("Pro11,2 live drag. Click and drag the title, then release on cue. Automatic return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_PRESENT)
        console_write("Pro11,2 queued desktop. Automatic return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_COMPOSITE)
        console_write("Pro11,2: automatic desktop drag, resize and scroll. Watch for trails or breaks. Automatic return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_STARTUP) && !defined(SRVROS_PRO112_IMMEDIATE)
        console_write("Pro11,2: bar stays still for 1.2 seconds, then moves. Watch for splits. Automatic return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_MOTION)
        console_write("Pro11,2 motion: watch the orange bar for breaks or trails. Automatic return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_FLIP)
        console_write("Pro11,2 five-second SRVROS test card and return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_DUAL)
        console_write("Pro11,2 idle blitter disable and two off-screen GGTT binds. Automatic USB save and return. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_REHEARSE)
        console_write("Pro11,2 idle blitter disable and off-screen GGTT bind/restore. Power off if halted. No retry.\n");
#elif defined(SRVROS_PRO112_PARK_ONCE)
        console_write("Pro11,2 one idle blitter disable until reset. Power off if halted. No retry.\n");
#else
        console_write("Pro11,2 one temporary forcewake and engine inspection. Automatic USB save and return. No input needed.\n");
#endif
#elif defined(SRVROS_PRO112_PAIR)
        console_write("Pro11,2 two-buffer RAM test. Saving to USB then returning to Ubuntu. No input needed.\n");
#else
        console_write("Pro11,2 automatic GT inspection. Saving to USB then returning to Ubuntu. No input needed.\n");
#endif
        console_sync();
        bool display_allowed=qualified;
#else
        bool display_allowed=true;
#endif
#if defined(SRVROS_PRO112_PRESENT) || defined(SRVROS_PRO112_LIVE)
        qualified112=display_allowed;
#else
        extern bool pro112_display_boot(const struct limine_framebuffer_response *,const struct limine_memmap_response *);
        if (display_allowed && !pro112_display_boot(framebuffer_request.response,memmap_request.response)) {
            boot_set_framebuffer_quiet(false);
            console_write("Pro11,2: display trial cleanup failed. Halted before USB.\n");
            console_sync();
            halt_forever();
        }
#endif
    }
#endif
    if(intel_display_capture_requested) {
        struct limine_framebuffer_response *r=framebuffer_request.response;
        intel_display_probe_cmdline(r && r->framebuffer_count && r->framebuffers?r->framebuffers[0]:NULL,cmdline);
        if(cmdline_has_token(cmdline,"srvros.intel-backing=read-only"))
            intel_display_backing_probe_boot(r && r->framebuffer_count && r->framebuffers?r->framebuffers[0]:NULL);
    }
    if(intel_display_capture_requested && cmdline_has_token(cmdline,"srvros.intel-dma=read-only")) intel_dma_probe_boot();
    if(intel_display_capture_requested && cmdline_has_token(cmdline,"srvros.intel-cache=read-only")) intel_cache_probe_boot();
#endif
#ifdef SRVROS_INTEL_PEER_DMA
    const bool peer_dma_preflight = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_PREFLIGHT);
    const bool peer_dma_identity = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_IDENTITY);
    const bool peer_dma_scanout = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SCANOUT);
    const bool peer_dma_graphics_drain = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_GRAPHICS_DRAIN);
    const bool peer_dma_rc6 = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_RC6);
    const bool peer_dma_display_bars = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_DISPLAY_BARS);
    const bool peer_dma_bars_drain = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_BARS_DRAIN);
    const bool peer_dma_io_decode = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_IO_DECODE);
    const bool peer_dma_frame = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_FRAME);
    const bool peer_dma_fresh_range = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_FRESH_RANGE);
    const bool peer_dma_rcs = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_RCS);
    const bool peer_dma_color = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_COLOR);
    const bool peer_dma_order = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_ORDER);
    const bool peer_dma_mask = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_MASK);
    const bool peer_dma_signals = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SIGNALS);
    const bool peer_dma_trace = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_TRACE);
    const bool peer_dma_watch = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_WATCH);
    const bool peer_dma_owner = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_OWNER);
    const bool peer_dma_bar = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_BAR);
    const bool peer_dma_plan = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_PLAN);
    const bool peer_dma_shadow = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SHADOW);
    const bool peer_dma_route = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_ROUTE);
    const bool peer_dma_retire = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_RETIRE);
    const bool peer_dma_isolate = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_ISOLATE);
    const bool peer_dma_split = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SPLIT);
    const bool peer_dma_mailbox = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_MAILBOX);
    const bool peer_dma_proxy = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_PROXY);
    const bool peer_dma_surface = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_SURFACE);
    const bool peer_dma_fenced = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_FENCED_DRAIN);
    const bool peer_dma_upper_drain = edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_UPPER_DRAIN);
    const bool peer_dma_capture = peer_dma_preflight || peer_dma_identity || peer_dma_scanout ||
        peer_dma_graphics_drain || peer_dma_rc6 || peer_dma_display_bars || peer_dma_bars_drain || peer_dma_io_decode ||
        peer_dma_rcs || peer_dma_color || peer_dma_order || peer_dma_mask || peer_dma_signals || peer_dma_trace || peer_dma_watch || peer_dma_owner || peer_dma_bar || peer_dma_plan || peer_dma_shadow || peer_dma_route || peer_dma_retire || peer_dma_isolate || peer_dma_split || peer_dma_mailbox || peer_dma_proxy || peer_dma_surface || peer_dma_fenced || peer_dma_frame || peer_dma_fresh_range || peer_dma_upper_drain || edp_peer_dma_recipe(cmdline, INTEL_PEER_BOOT_HOLD);
    int peer_dma_result = 0;
    if (peer_dma_capture) {
        /* Flush console damage before the trial pins out framebuffer writers. */
        boot_set_framebuffer_quiet(false);
        console_write(peer_dma_rcs ?
            "intel-peer-boot: staging render flush commands in protected RAM. No submission or panel change. No input.\n" :
            peer_dma_color ?
            "intel-peer-boot: automatic Pipe A calibration after PCI return. Two blue frames. No input.\n" :
            peer_dma_order ?
            "intel-peer-boot: checking PCIe ordering across frame rollback. No panel change. No input.\n" :
            peer_dma_mask ?
            "intel-peer-boot: checking forcewake requests and DMA through frame rollback. No panel change. No input.\n" :
            peer_dma_signals ?
            "intel-peer-boot: tracking GT activity and wake requests through frame rollback. No panel change. No input.\n" :
            peer_dma_trace ?
            "intel-peer-boot: capturing the first GT or SMI monitor failure. No panel change. No input.\n" :
            peer_dma_watch ?
            "intel-peer-boot: checking DMA completion and GT state through frame rollback. No panel change. No input.\n" :
            peer_dma_owner ?
            "intel-peer-boot: rendering a private frame under the boot GPU owner. No panel change. No input.\n" :
            peer_dma_bar ?
            "intel-peer-boot: checking CPU write exclusion across all graphics register and GGTT pages. No panel change. No input.\n" :
            peer_dma_plan ?
            "intel-peer-boot: checking locked memory routes and rehearsing GPU mappings in RAM. No panel change. No input.\n" :
            peer_dma_shadow ?
            "intel-peer-boot: checking private RAM image and DMA tables around both drains. No panel change. No input.\n" :
            peer_dma_route ?
            "intel-peer-boot: checking all GPU translation routes around paired drains. No panel change. No input.\n" :
            peer_dma_retire ?
            "intel-peer-boot: draining both DMA units for system memory and verifying candidate mappings. No panel change. No input.\n" :
            peer_dma_isolate ?
            "intel-peer-boot: testing peer DMA exclusion and graphics drain under CPU mailbox isolation. No panel change. No input.\n" :
            peer_dma_split ?
            "intel-peer-boot: testing reversible CPU mailbox isolation. No DMA switch or panel change. No input.\n" :
            peer_dma_mailbox ?
            "intel-peer-boot: guarding firmware mailbox pages and checking routing across the graphics drain. No input.\n" :
            peer_dma_proxy ?
            "intel-peer-boot: protecting display audio and sampling wireless controls across the graphics drain. No input.\n" :
            peer_dma_surface ?
            "intel-peer-boot: guarding both CPU ranges and checking display readers across the graphics drain. No input.\n" :
            peer_dma_fenced ?
            "intel-peer-boot: excluding graphics memory from peer DMA and checking the tiled surface across the PCI hold. No input.\n" :
            peer_dma_upper_drain ?
            "intel-peer-boot: automatic full GGTT census and upper slot samples across graphics-remapper drain. No GGTT writes. No input, volume 1%.\n" :
            peer_dma_frame ?
            "intel-peer-boot: private framebuffer copy and readback with peer remapping. No panel or GGTT writes. No input.\n" :
            peer_dma_fresh_range ?
            "intel-peer-boot: automatic full GGTT census with private RAM and peer isolation. No GGTT writes. No input, volume 1%.\n" :
            peer_dma_io_decode ?
            "intel-peer-boot: automatic graphics I/O decode hold, remapper drain and restoration. No GGTT writes. No input, volume 1%.\n" :
            peer_dma_bars_drain ?
            "intel-peer-boot: automatic graphics remapper drain with both graphics BARs excluded. No GGTT writes. No input, volume 1%.\n" :
            peer_dma_rc6 ?
            "intel-peer-boot: automatic no-forcewake status and upper GGTT reads under both remappers. No input, volume 1%.\n" :
            peer_dma_graphics_drain ?
            "intel-peer-boot: automatic peer isolation and separate graphics-remapper drain. No input, volume 1%.\n" :
            peer_dma_display_bars ?
            "intel-peer-boot: automatic peer remapping with graphics BARs excluded. No GGTT writes. No input, volume 1%.\n" :
            peer_dma_scanout ?
            "intel-peer-boot: automatic private scanout DMA isolation and read-only GGTT census. No input, volume 1%.\n" :
            peer_dma_identity ?
            "intel-peer-boot: automatic peer identity-root activation, drain and restoration. No input, volume 1%.\n" :
            peer_dma_preflight ?
            "intel-peer-boot: automatic unpublished identity-root preflight. No input, volume 1%.\n" :
            "intel-peer-boot: automatic pre-driver peer DMA isolation and restoration. No input, volume 1%.\n");
        console_write("intel-peer-boot: the original panel remains active. If unchanged after 60s, photograph and restart manually.\n");
        peer_dma_result = intel_peer_dma_probe_boot(peer_dma_rcs ? INTEL_PEER_BOOT_RCS :
            peer_dma_color ? INTEL_PEER_BOOT_COLOR :
            peer_dma_order ? INTEL_PEER_BOOT_ORDER :
            peer_dma_mask ? INTEL_PEER_BOOT_MASK :
            peer_dma_signals ? INTEL_PEER_BOOT_SIGNALS :
            peer_dma_trace ? INTEL_PEER_BOOT_TRACE :
            peer_dma_watch ? INTEL_PEER_BOOT_WATCH :
            peer_dma_owner ? INTEL_PEER_BOOT_OWNER :
            peer_dma_bar ? INTEL_PEER_BOOT_BAR :
            peer_dma_plan ? INTEL_PEER_BOOT_PLAN :
            peer_dma_shadow ? INTEL_PEER_BOOT_SHADOW :
            peer_dma_route ? INTEL_PEER_BOOT_ROUTE :
            peer_dma_retire ? INTEL_PEER_BOOT_RETIRE :
            peer_dma_isolate ? INTEL_PEER_BOOT_ISOLATE :
            peer_dma_split ? INTEL_PEER_BOOT_SPLIT :
            peer_dma_mailbox ? INTEL_PEER_BOOT_MAILBOX :
            peer_dma_proxy ? INTEL_PEER_BOOT_PROXY :
            peer_dma_surface ? INTEL_PEER_BOOT_SURFACE :
            peer_dma_fenced ? INTEL_PEER_BOOT_FENCED_DRAIN :
            peer_dma_upper_drain ? INTEL_PEER_BOOT_UPPER_DRAIN :
            peer_dma_frame ? INTEL_PEER_BOOT_FRAME :
            peer_dma_fresh_range ? INTEL_PEER_BOOT_FRESH_RANGE :
            peer_dma_io_decode ? INTEL_PEER_BOOT_IO_DECODE :
            peer_dma_bars_drain ? INTEL_PEER_BOOT_BARS_DRAIN :
            peer_dma_rc6 ? INTEL_PEER_BOOT_RC6 :
            peer_dma_graphics_drain ? INTEL_PEER_BOOT_GRAPHICS_DRAIN :
            peer_dma_display_bars ? INTEL_PEER_BOOT_DISPLAY_BARS :
            peer_dma_scanout ? INTEL_PEER_BOOT_SCANOUT :
            peer_dma_identity ? INTEL_PEER_BOOT_IDENTITY :
            peer_dma_preflight ? INTEL_PEER_BOOT_PREFLIGHT : INTEL_PEER_BOOT_HOLD);
        if (peer_dma_result < 0) {
            console_write("intel-peer-boot: HALTED retained state before USB initialization\n");
            __asm__ volatile("cli" ::: "memory");
            halt_forever();
        }
    }
#endif
    bool trial_flash=display_profile_is_pro81() && cmdline_has_token(cmdline,"srvros.ehci-root=trial");
    bool unified = pro81_profile.kind != PRO81_DESKTOP_NONE;
    bool profile_check = pro81_profile.kind == PRO81_DESKTOP_CHECK;
    if (pro81_profile.kind == PRO81_DESKTOP_RAM) ehci_regular_input = true;
    if (trial_flash || unified) ehci_desktop_input = true;
    bool regular_lid_profile = display_profile_is_pro81() &&
        cmdline_has_token(cmdline, "srvros.storage=ram") &&
        ((ehci_s3_regular && !wifi_resume_check) || (ehci_regular_input && cmdline_tokens_unique(cmdline) &&
            !startup_journal_requested && !cmdline_has_token(cmdline, "srvros.smc=read-only") &&
            !cmdline_has_token(cmdline, "srvros.audio=hda") &&
            !cmdline_has_token(cmdline, "srvros.virtio=on")));
    if (regular_lid_profile) desktop_lid_capture_pci();
    if (ehci_s3_regular) bootlog_extend_capture_to(BOOTLOG_FULL_CAPTURE_CAPACITY);
    if (cmdline_has_token(cmdline, "srvros.s3=q35-fixture")) {
        if (s3_q35_ready()) {
            xhci_init_workspace_only();
            bool mounted = workspace_mount("53525733");
            console_printf("q35-s3-usb: mounted=%u\n", (uint64_t)mounted);
            const char *release = "0000000000000033";
            bool owned = false, unowned = false;
            bool checkpoint = mounted && ehci_lid_desktop_report(release, &owned);
            bool rejected = checkpoint && !ehci_lid_desktop_report(release, &unowned) && !unowned;
            console_printf("q35-s3-usb: checkpoint=%u unowned_replace_refused=%u\n",
                (uint64_t)checkpoint, (uint64_t)rejected);
            uint64_t ticket = rejected && prepare_workspace_resume() && workspace_log_s3_prepare(true) ? workspace_sleep_park() : 0;
            bool revoked = workspace_sleep_parked(ticket);
            struct block_device *disk=revoked ? block_parent(workspace_parked_device()) : NULL;
            bool restarted = disk && xhci_sleep_q35(disk,
                q35_sleep_while_halted, (struct xhci_sleep_ops){q35_inspect_workspace,q35_record_workspace});
            if(!restarted)halt_forever();
            /* All platform restoration and polling-only I/O are complete.
             * The HID service sleeps on ordinary scheduler ticks. */
            __asm__ volatile ("sti" ::: "memory");
            bool reopened = finish_workspace_resume(ticket,q35_receipt_ticket);
            bool input = reopened && s3_attach_input(disk);
            console_printf("q35-s3-input: delivered=%u\n",(uint64_t)input);
            console_printf("q35-s3-usb: revoked=%u reopened=%u\n", (uint64_t)revoked, (uint64_t)reopened);
            bool saved = input && ehci_lid_desktop_report(release, &owned);
            bool retired = workspace_unmount() && xhci_stop();
            console_printf("q35-s3-usb: saved=%u retired=%u\n", (uint64_t)saved, (uint64_t)retired);
            if (saved && retired) arch_reboot_unattended();
        }
        halt_forever();
    }
#if SRVROS_PRO81_PRIVATE == 7
    /* Refuse foreign hardware using the same early report path as the
     * single-flip trial. The native desktop needs the scheduler and input. */
    if (!display_profile_is_pro81_board()) ehci_display_trial(trial_release, ehci_log_volume, false, false, false);
    ehci_desktop_input = true;
    ehci_desktop_trace = true;
    bootlog_extend_capture_to(BOOTLOG_FULL_CAPTURE_CAPACITY);
#else
    if (regular_test && display_profile_is_pro81_board()) {
        ehci_desktop_input = true;
        bootlog_extend_capture_to(BOOTLOG_FULL_CAPTURE_CAPACITY);
    } else if (ehci_display) ehci_display_trial(trial_release, ehci_log_volume, false, false, regular_test);
#endif
    if (ehci_wifi4331) ehci_bcm4331_trial(trial_release, ehci_log_volume, wifi4331_mode);
    if (ehci_ethernet) ehci_ethernet_trial(trial_release, ehci_log_volume, ehci_ethernet_dhcp);
    if (ehci_sdxc && !sdxc_auto_trial)
        ehci_sdxc_trial(trial_release, ehci_log_volume, sdxc_mode);
    if (sdxc_desktop_trial && !display_profile_is_pro81())
        ehci_sdxc_trial(trial_release, ehci_log_volume, PRO81_SDXC_PROBE);
    if (ehci_lid) ehci_lid_trial(trial_release, ehci_log_volume, ehci_s3_preflight, ehci_s3_sleep);
    if (ehci_s3_desktop) ehci_desktop_lid_trial(trial_release, ehci_log_volume);
    if (ehci_s3_regular && !display_profile_is_pro81()) ehci_lid_trial(trial_release, ehci_log_volume, false, true);
    if (cmdline_has_token(cmdline,"srvros.capture=air72-ssd-read-only") ||
        cmdline_has_token(cmdline,"srvros.capture=air72-ssd-write")) {
        air72_ssd_trial(cmdline);
        halt_forever();
    }
    bool ssd_work = cmdline_has_token(cmdline, "srvros.capture=air61-ssd-work");
    if (ssd_work || cmdline_has_token(cmdline, "srvros.capture=air61-ssd-scratch")) {
        air61_scratch_trial(cmdline, ssd_work);
        halt_forever();
    }
    bool ssd_discovery = cmdline_has_token(cmdline, "srvros.ssd-discovery=normal");
    bool ssd_capture = cmdline_has_token(cmdline, "srvros.capture=air61-ssd-read-only");
    if (ssd_discovery && (!ssd_capture || startup_journal_requested || !display_profile_is_air61() ||
        !cmdline_tokens_unique(cmdline) || !cmdline_has_token(cmdline, "srvros.storage=ram")))
        air61_ssd_refuse();
    if (ssd_capture && !ssd_discovery) {
        air61_ssd_trial(cmdline, false);
        halt_forever();
    }
    if (ehci_keyboard_monitor) {
        boot_set_framebuffer_quiet(false);
        console_clear();
        console_printf("SrvrOS MacBookPro8,1 keyboard monitor\nRelease %s\n", trial_release);
        console_write("1. With the built-in keyboard, type echo p P q Q g G y Y and press Return.\n"
                      "2. Press Up to recall it. Use Left and Delete to edit, then press Return.\n"
                      "3. Type reboot to return to Ubuntu. Photograph the EHCI release line.\n"
                      "   If stuck, photograph the screen and power off to return to Ubuntu.\n\n"
                      "Scanning for the built-in keyboard...\n");
        console_sync();
        arch_enable_interrupts();
        if (timer_wait_ticks_bounded(5, 100000000)) {
            scheduler_enable_io_services();
            /* The EHCI MMIO window requires the sole kernel root with IRQs masked. */
            __asm__ volatile ("cli" : : : "memory");
            ehci_monitor_start();
            __asm__ volatile ("sti" : : : "memory");
        } else {
            console_write("ehci-monitor: keyboard unavailable (scheduler timer)\n");
        }
        monitor_run();
        halt_forever();
    }
    if (ehci_trial) {
        if (ehci_trackpad_trial) {
            if (ehci_boot_trackpad_trial(trial_release, ehci_log_volume[0] ? ehci_log_volume : NULL)) {
                console_sync();
                arch_reboot_unattended();
            }
        } else ehci_boot_trial(trial_release, ehci_keyboard_trial);
        console_sync();
        __asm__ volatile("cli" ::: "memory");
        halt_forever();
    }
    bool ehci_split = cmdline_has_token(cmdline, "srvros.ehci=split");
    bool ehci_enumerate = cmdline_has_token(cmdline, "srvros.ehci=enumerate");
    bool ehci_probe = cmdline_has_token(cmdline, "srvros.ehci=probe");
    if (ehci_split || ehci_enumerate || ehci_probe) {
        if (!cmdline_has_token(cmdline, "srvros.storage=ram")) {
            console_write("ehci: probe requires RAM-only boot\n");
        } else if (ehci_split + ehci_enumerate + ehci_probe > 1) {
            console_write("ehci: conflicting boot options\n");
        } else if (ehci_split) {
            ehci_boot_probe(EHCI_BOOT_SPLIT);
        } else {
            ehci_boot_probe(ehci_enumerate ? EHCI_BOOT_ENUMERATE : EHCI_BOOT_PROBE);
        }
    }
    if(startup_journal_requested) {
        boot_set_framebuffer_quiet(false);
        if(cmdline_has_token(cmdline,"srvros.wifi-desktop-owner=1"))
            boot_status("Demers5 desktop trial: calibrating. The desktop will open Help when ready.\n");
        else if(rtl8188cu_desktop)
            boot_status("Demers2.4 desktop trial: checking the USB adapter. Help will open when ready.\n");
        else if(rtl8188cu_ip)
            boot_status("Realtek Wi-Fi trial: testing encrypted DHCP, DNS and HTTP. No input required.\n");
        else if(rtl8188cu_passive)
            boot_status("Realtek passive Wi-Fi trial: checking channel 10 for Demers2.4. No input required.\n");
        else if(rtl8188cu_firmware)
            boot_status("Realtek firmware trial: checking USB identity, starting the MCU, and saving results. No input required.\n");
        else if(netgear_auto)
            boot_status("Netgear Demers2.4 trial: two connection cycles. Results will save automatically. No input required.\n");
        else if(netgear_desktop)
            boot_status("Netgear Demers2.4 desktop trial: checking the adapter. Help will open when ready.\n");
        else if(netgear_wpa)
            boot_status("Netgear Wi-Fi trial: testing Demers2.4 association and WPA2. No input required.\n");
        else if(netgear_firmware)
            boot_status("Netgear Wi-Fi trial: starting firmware and saving results. No input required.\n");
        else if(netgear_capture)
            boot_status("Netgear Wi-Fi trial: reading USB identity and saving results. No input required.\n");
        else if(rtl8188cu_capture)
            boot_status("Realtek 2.4 GHz trial: reading USB identity and saving results. No input required.\n");
        else
            boot_status(reconnect_journal?
                "Wi-Fi calibration and two-connection trial: independent checkpoints; no input required\n":
                "Startup diagnostic: saving independent internal-disk checkpoints; no input required\n");
        startup_journal_admitted=ahci_init() && startup_journal_open();
        if(!startup_journal_admitted)
            console_write("Startup journal unavailable. Trying USB workspace logging to preserve the admission details.\n");
        startup_checkpoint(1,0);
    }
    bool virtio_baseline=cmdline_has_token(cmdline,"srvros.virtio=on");
    /* The gesture rehearsal needs a wheel-capable pointer on QEMU. */
    if(virtio_baseline || (ehci_desktop_gestures && !display_profile_is_pro81())) {
        bool input=virtio_input_init();
        bool rng=virtio_baseline && virtio_rng_init();
        console_printf("virtio: input=%s rng=%s\n",input?"ready":"unavailable",rng?"ready":"unavailable");
        if((input || rng) && !scheduler_spawn_io_service("virtio-input",virtio_service,0,virtio_service_ready)) {
            console_write("virtio: input/rng worker failed\n");
            virtio_input_stop();
            virtio_rng_stop();
        }
    }
    if (cmdline_has_token(cmdline, "srvros.virtio-gpu=extend")) {
        virtio_layout = VGPU_EXTENDED;
        static const char key[] = "srvros.virtio-layout=";
        for (const char *p = cmdline; *p;) {
            while (*p && char_is_separator(*p)) ++p;
            const char *start = p;
            while (!char_is_separator(*p)) ++p;
            size_t i = 0;
            while (i < sizeof(key) - 1 && start + i < p && start[i] == key[i]) ++i;
            if (i != sizeof(key) - 1) continue;
            if (!virtio_gpu_set_geometry(start + i, p))
                console_write("virtio-gpu: invalid layout, using device suggestions\n");
            break;
        }
    } else if (cmdline_has_token(cmdline, "srvros.virtio-gpu=mirror")) {
        virtio_layout = VGPU_MIRROR;
    }
    if (virtio_layout != VGPU_PRIMARY) virtio_present_backend.viewports = virtio_gpu_present_viewports;
    if (virtio_layout != VGPU_PRIMARY || cmdline_has_token(cmdline, "srvros.virtio-gpu=present")) {
        struct limine_framebuffer_response *r = framebuffer_request.response;
        bool ready = r && r->framebuffer_count && r->framebuffers &&
            display_present_prepare(r->framebuffers[0], &virtio_present_backend);
        console_printf("virtio-gpu-present: %s\n", ready ? "ready" : "unavailable");
    }
    if(cmdline_has_token(cmdline,"srvros.virtio-gpu=probe")) boot_virtio_gpu_probe();
    /* SPI transport is experimental; this laptop's active input is USB. */
    bool lpss_spi_ready = false;
    if (cmdline_has_token(cmdline, "srvros.spi=experimental")) {
        lpss_spi_ready = lpss_spi_init();
    } else {
        console_write("lpss-spi: disabled (experimental transport)\n");
    }
    xhci_set_storage_writable(cmdline_has_token(cmdline, "srvros.usb-storage=rw"));
    /* Preserve explicit raw and pointer-only diagnostic profiles. */
    bool air62_input=display_profile_is_air62_board() &&
        !cmdline_has_token(cmdline,"srvros.trackpad=capture") &&
        !cmdline_has_token(cmdline,"srvros.trackpad=pointer");
    bool gestures=air62_input || cmdline_has_token(cmdline,"srvros.trackpad=gestures");
    xhci_set_vertical_study(air62_input);
    xhci_set_trackpad_gestures(gestures);
    xhci_set_trackpad_pointer(netgear_desktop || rtl8188cu_desktop || gestures || cmdline_has_token(cmdline, "srvros.trackpad=pointer"));
    xhci_set_trackpad_capture(cmdline_has_token(cmdline, "srvros.trackpad=capture"));
    xhci_set_network_enabled(cmdline_has_token(cmdline,"srvros.usb-network=ecm"));
    bool air_wifi=false;
#ifdef SRVROS_AIR_DESKTOP
    bool surprise=cmdline_has_token(cmdline,"srvros.usb-network=edimax5-surprise");
    bool air_replug=surprise || cmdline_has_token(cmdline,"srvros.usb-network=edimax5-replug");
    bool air_auto=air_replug || cmdline_has_token(cmdline,"srvros.usb-network=edimax5-auto");
    air_wifi=(air_auto || cmdline_has_token(cmdline,"srvros.usb-network=edimax5")) &&
        intel_gt_boot_gt_bootstrap_recipe(cmdline) && initramfs_find("/firmware/mt7610e.bin") &&
        !initramfs_find("/cfg/wifi-wpa5.pmk");
    air_auto=air_auto && air_wifi;
    if(air_wifi) bootlog_extend_capture_to(BOOTLOG_CAL5_CAPTURE_CAPACITY);
#endif
    xhci_set_wifi_probe_enabled(air_wifi || cmdline_has_token(cmdline,"srvros.usb-wifi=probe"));
    xhci_set_wifi_mac_startup(air_wifi || (cmdline_has_token(cmdline,"srvros.capture=wifi-firmware") &&
        cmdline_has_token(cmdline,"srvros.wifi-mac-startup=1")));
    xhci_set_wifi_firmware_enabled(air_wifi || cmdline_has_token(cmdline,"srvros.capture=wifi-firmware"));
    if (cmdline_has_token(cmdline, "srvros.usb-camera=probe"))
        (void)xhci_uvc_probe_enable();
    bool storage_only=false;
#ifdef SRVROS_AIR72_S3_HOME
    const struct initramfs_file *usb_link=initramfs_find("/Air72-S3.xhci");
    const struct initramfs_file *state_only=initramfs_find("/Air72-S3.state");
    const struct initramfs_file *connect=initramfs_find("/Air72-S3.connect");
    const struct initramfs_file *wake_trial=initramfs_find("/Air72-S3.wake");
    const struct initramfs_file *reset_only=initramfs_find("/Air72-S3.reset");
    const struct initramfs_file *entry_trial=initramfs_find("/Air72-S3.entry");
    const struct initramfs_file *return_only=initramfs_find("/Air72-S3.return");
    const struct initramfs_file *return_trial=entry_trial ? entry_trial : return_only;
    const struct initramfs_file *controller_only=initramfs_find("/Air72-S3.controller");
    const struct initramfs_file *controller_trial=return_trial ? return_trial : controller_only;
    const struct initramfs_file *peers_only=initramfs_find("/Air72-S3.peers");
    const struct initramfs_file *peer_trial=controller_trial ? controller_trial : peers_only;
    const struct initramfs_file *usb_reset=peer_trial ? peer_trial : wake_trial ? wake_trial : reset_only;
    const struct initramfs_file *route_trial=initramfs_find("/Air72-S3.route");
    const struct initramfs_file *lid_only=initramfs_find("/Air72-S3.lid");
    const struct initramfs_file *lid_trial=route_trial ? route_trial : lid_only;
    const struct initramfs_file *usb_state=lid_trial ? lid_trial : usb_reset ? usb_reset : connect ? connect : state_only;
    unsigned usb_markers=!!usb_link + !!state_only + !!connect + !!reset_only + !!entry_trial + !!return_only + !!controller_only + !!peers_only + !!wake_trial + !!route_trial + !!lid_only;
    const struct initramfs_file *usb_sleep=usb_state ? usb_state : usb_link;
    storage_only=bcm_ordinary && !bcm_power && usb_markers==1 && usb_sleep->size==1 &&
        usb_sleep->data[0]=='1' && !initramfs_find("/Air72-S3.readonly") &&
        !initramfs_find("/Air72-S3.rehearse") && !initramfs_find("/Air72-S3.events") &&
        !initramfs_find("/Air72-S3.arm");
#endif
    if(storage_only)xhci_init_workspace_only();
    else xhci_init();
    if(air_wifi) {
        air_wifi=xhci_wifi_home_ready();
        console_printf("air-edimax: adapter=%s\n",air_wifi?"ready":"unavailable");
    }
    bool rtl8188cu_sampled=rtl8188cu_capture && xhci_rtl8188cu_capture_identity();
    bool netgear_sampled=netgear_capture && xhci_rtl8822bu_capture_identity();
    if(netgear_wpa && !startup_journal_admitted) {
        console_write("rtl8822bu-station-skipped: reason=journal-unavailable\n");
        netgear_sampled=false;
    } else if(netgear_firmware && !netgear_desktop) {
        const struct initramfs_file *image=initramfs_find("/firmware/rtw8822b_fw.bin");
        bool safe;
        if(netgear_phy) {
            const struct initramfs_file *profile=initramfs_find("/rtl8822bu-phy.bin");
            if(netgear_wpa) {
                const struct initramfs_file *record=initramfs_find("/cfg/rtl8822bu-wpa2.bin");
                netgear_sampled=xhci_rtl8822bu_capture_wpa2(image?image->data:NULL,image?image->size:0,
                    profile?profile->data:NULL,profile?profile->size:0,
                    record?record->data:NULL,record?record->size:0,&safe);
            } else {
                netgear_sampled=(netgear_rx?xhci_rtl8822bu_capture_passive:xhci_rtl8822bu_capture_phy)
                    (image?image->data:NULL,image?image->size:0,
                    profile?profile->data:NULL,profile?profile->size:0,&safe);
            }
        } else {
            netgear_sampled=(netgear_board?xhci_rtl8822bu_capture_board:xhci_rtl8822bu_capture_firmware)
                (image?image->data:NULL,image?image->size:0,&safe);
        }
        startup_checkpoint(2,0);
        if(!safe) {
            if(startup_journal_admitted)
                console_printf("Netgear capture stopped. EFI failure record saved=%u\n",
                    (uint64_t)startup_journal_checkpoint_held(0));
            console_write("Hold Power OFF, then Power ON for Ubuntu.\n");
            console_sync();
            halt_forever();
        }
    } else if(startup_journal_requested)startup_checkpoint(2,0);
    if(rtl8188cu_firmware && !rtl8188cu_desktop) {
        const struct initramfs_file *image=initramfs_find("/firmware/rtl8192cufw_TMSC.bin");
        if(rtl8188cu_passive) {
            const struct initramfs_file *profile=initramfs_find("/rtl8188cu-passive.bin");
            if(rtl8188cu_wpa2) {
                const struct initramfs_file *credential=initramfs_find("/cfg/rtl8188cu-wpa2.bin");
                rtl8188cu_sampled=(rtl8188cu_ip?xhci_rtl8188cu_capture_ip:xhci_rtl8188cu_capture_wpa2)(image?image->data:NULL,image?image->size:0,
                    profile?profile->data:NULL,profile?profile->size:0,
                    credential?credential->data:NULL,credential?credential->size:0);
            } else {
                rtl8188cu_sampled=xhci_rtl8188cu_capture_passive(image?image->data:NULL,image?image->size:0,
                    profile?profile->data:NULL,profile?profile->size:0);
            }
        } else {
            rtl8188cu_sampled=xhci_rtl8188cu_capture_firmware(image?image->data:NULL,image?image->size:0);
        }
    }
    console_printf("input: ps2_keyboard=%s ps2_mouse=%s usb_keyboards=%u usb_mice=%u usb_devices=%u usb_hubs=%u\n",
        keyboard_ready ? "yes" : "no",
        mouse_ready ? "yes" : "no",
        xhci_keyboard_count(),
        xhci_mouse_count(),
        xhci_device_count(),
        xhci_hub_count());
    keyboard_print_status();
    if (!storage_only && (xhci_device_count() == 0 || (!keyboard_ready && xhci_keyboard_count() == 0))) {
        console_write("input: no ps2/usb keyboard path; pci input/xhci diagnostics follow\n");
        console_write("input: lpss spi/topcase diagnostics follow\n");
        lpss_spi_print_status();
        acpi_print_input_diagnostics();
        pci_print_input_bus_candidates();
        pci_print_usb_controllers();
        xhci_print_status();
    }
    if(intel_boot_policy()==INTEL_BOOT_LEGACY && !intel_display_capture_requested && !cmdline_has_token(cmdline,"srvros.capture=haswell-backing") && !cmdline_has_token(cmdline,"srvros.capture=haswell-firmware")) intel_gfx_init();
    else if(intel_display_capture_requested) console_write("intel-display-observe: ordinary Intel initializer skipped; no capture PCI writes\n");
    console_printf("intel-boot-claim: v=1 policy=%u client=%u immutable=1 hardware_ownership=0 managed_pages=0\n",
        (uint64_t)intel_boot_policy(),(uint64_t)intel_boot_claimed_client());
    if(cmdline_has_token(cmdline,"srvros.sensors=cpu")) thermal_init();
    if(cmdline_has_token(cmdline,"srvros.power=read-only")) power_init();
    if (ssd_discovery) {
        air61_ssd_trial(cmdline, true);
        halt_forever();
    }
    if (trial_flash) {
        console_write("storage: EHCI system disk trial; AHCI disabled\n");
    } else if (cmdline_has_token(cmdline, "srvros.storage=ram")) {
        bool deferred=ssd_browse || monitor_air72_console(cmdline);
#ifdef SRVROS_AIR_DESKTOP
        deferred=deferred || home_ssd_requested(cmdline);
#endif
        console_write(deferred ? "storage: RAM system, SSD check deferred\n" : "storage: RAM-only mode; AHCI disabled\n");
    } else {
        ahci_init();
        if(virtio_baseline) {
            virtio_block_init();
            virtio_block_print_status();
        }
    }
    struct block_device *installed_volume = NULL;
    const char *installed_reason = NULL;
    enum local_auth_boot auth_mode = local_auth_boot_mode(cmdline);
    bool authenticated_boot = auth_mode == LOCAL_AUTH_SIGNIN || auth_mode == LOCAL_AUTH_DESKTOP;
    if (auth_mode == LOCAL_AUTH_INVALID) {
        boot_set_framebuffer_quiet(false);
        console_write("local-auth: invalid boot option. Restart in explicit recovery mode.\n");
        console_sync();
        halt_forever();
    }
    struct block_device *trial_disk = NULL;
    if (trial_flash) {
        if (auth_mode == LOCAL_AUTH_DESKTOP && cmdline_tokens_unique(cmdline))
            trial_disk = ehci_installed_flash_attach();
        if (!trial_disk) {
            boot_set_framebuffer_quiet(false);
            console_write("installed-root: trial flash unavailable. Check USB port and reboot.\n");
            halt_forever();
        }
    }
    const char *installed_driver = NULL;
    enum installed_root_result installed = installed_root_select(cmdline,
        &installed_volume, &installed_driver, &installed_reason);
    if(trial_flash && (installed!=INSTALLED_ROOT_SELECTED || block_parent(installed_volume)!=trial_disk ||
        !usb_storage_enable_volume_writes(installed_volume))) {
        installed=INSTALLED_ROOT_INVALID;
        installed_reason="trial-flash-selection";
    }
    if (installed == INSTALLED_ROOT_SELECTED) {
        bool mounted = fs_mount_block(fs_driver_named(installed_driver), "/fat", installed_volume,
            authenticated_boot ? FS_INSTALLED_AUTH : FS_INSTALLED);
        if (!mounted) {
            installed = INSTALLED_ROOT_INVALID;
            installed_reason = "filesystem-recovery";
        } else if (!fs_is_writable("/fat")) {
            installed = INSTALLED_ROOT_INVALID;
            installed_reason = "filesystem-recovery";
        } else {
            console_printf("installed-root: selected device=%s format=%s-v1 role=system\n",
                installed_volume->name, installed_driver);
        }
    }
    if (installed == INSTALLED_ROOT_INVALID) {
        /* Recovery is deliberately before boot logs, init, workspace services
         * or the general monitor (whose commands can mount and write disks). */
        boot_set_framebuffer_quiet(false);
        console_clear();
        console_printf("installed-root: recovery reason=%s\n", installed_reason);
        console_write("SrvrOS could not select the installed system.\n"
            "No applications were started. Automatic disk writes are stopped.\n"
            "Check the boot manifest and attached disks, then restart this VM.\n"
            "No fallback volume or repair was selected.\n");
        halt_forever();
    }
    if (installed == INSTALLED_ROOT_LEGACY) {
        bool ram_boot = cmdline_has_token(cmdline,"srvros.storage=ram");
        /* The USB metadata was saved without a writable system disk.
         * Keep /fat in the reserved boot inode range during this trial. */
        mount_exfat_volume(ram_boot && cmdline_has_token(cmdline,"srvros.capture=posix"),
            ram_boot && !ssd_browse && cmdline_has_token(cmdline,"srvros.ram-writable=on"), ssd_browse,
            cmdline_has_token(cmdline,"srvros.exfat=clean"),
            !ram_boot && cmdline_has_token(cmdline,"srvros.ram-fallback=on"));
    }
#ifdef SRVROS_SELFHOST
    if (cmdline_has_token(cmdline,"srvros.storage=ram") &&
        cmdline_has_token(cmdline,"srvros.build=ram")) {
        const struct vfs_node *sources = vfs_lookup("/build.exfat.prefix");
        const uint8_t *prefix;
        uint64_t length;
        struct block_device *work = NULL;
        if (sources && vfs_read_all(sources,&prefix,&length))
            work = block_register_build_ram(prefix,length);
        if (work && fs_mount_block(fs_driver_named("exfat"),"/build",work,FS_VOLATILE_BOOT))
            console_write("selfhost: volatile build workspace ready at /build\n");
        else
            console_write("selfhost: build workspace unavailable\n");
        /* An optional VirtIO volume may be mounted manually for export.
         * It never supplies the live system or the source workspace. */
        if (virtio_baseline) virtio_block_init();
    }
#endif
    persist_bootlog();
    console_write(vfs_namespace_system_activate()?
        "namespace: /bin /usr /var /home active; /fat /work retained\n":
        "namespace: activation refused; legacy storage paths retained\n");
#ifdef SRVROS_AIR61_WIFI
    bool air61_profiles_mode=cmdline_has_token(cmdline,"srvros.air61-wifi=profiles");
    bool air61_wifi=display_profile_is_air61_wifi_board() && !display_profile_is_air72_board() &&
        cmdline_tokens_unique(cmdline) && (air61_profiles_mode!=cmdline_has_token(cmdline,"srvros.air61-wifi=home"));
#else
    const bool air61_wifi=false;
#endif
    bool ordinary_bcm_wifi = !ehci_display && !ehci_trackpad_desktop_trial && (!ehci_s3_regular || wifi_resume_check) &&
        !cmdline_has_token(cmdline,"srvros.capture=wifi-firmware") && bcm4331_desktop_configured();
    bool bcm_wifi_desktop = ehci_s3_wifi || ehci_wifi_desktop || ordinary_bcm_wifi;
#ifdef SRVROS_PRO112_WIFI
    const bool defer_radio = display_profile_is_pro112_board() && (qualified112 || wifi_fb112) &&
        pro112_wake_recipe(cmdline) && cmdline_has_token(cmdline,"srvros.pro112-interactive=full");
#elif defined(SRVROS_AIR62_WIFI)
    const bool defer_radio = map62;
#else
    const bool defer_radio = air61_wifi;
#endif
    if (!defer_radio && !ehci_display && !ehci_ethernet_desktop && !bcm_wifi_desktop && !ehci_s3_regular) e1000_init();
    net_configure_links(cmdline,cmdline_has_token(cmdline,"srvros.mroute=dynamic"));
    net_ip6_mroute=cmdline_has_token(cmdline,"srvros.ip6-mroute=on");
    if(virtio_baseline) {
        virtio_net_init();
        virtio_net_print_status();
        virtio_rng_print_status();
    }
    if (e1000_available()) {
        uint8_t irq = e1000_irq_line();
        if (ioapic_route_pci_irq(irq, 32 + irq)) {
            e1000_enable_interrupts();
        }
    }
    bool wifi_provider_trial=cmdline_has_token(cmdline,"srvros.wifi-provider5=1") &&
        cmdline_has_token(cmdline,"srvros.wifi-data5=1") && cmdline_has_token(cmdline,"srvros.wifi-wpa5=1") &&
        cmdline_has_token(cmdline,"srvros.capture=wifi-firmware") && cmdline_has_token(cmdline,"srvros.capture-failure=reboot") &&
        !cmdline_has_token(cmdline,"srvros.wifi-desktop-trial=1");
    bool http_child_trial=cmdline_has_token(cmdline,"srvros.http-child-preflight=1") && !cmdline_has_token(cmdline,"srvros.wifi-reconnect5=1");
    bool wifi_stack5_trial=cmdline_has_token(cmdline,"srvros.wifi-stack5=1") &&
        cmdline_has_token(cmdline,"srvros.wifi-stream5=1") && cmdline_has_token(cmdline,"srvros.capture=wifi-firmware") &&
        cmdline_has_token(cmdline,"srvros.capture-failure=reboot") && !cmdline_has_token(cmdline,"srvros.wifi-desktop-trial=1") && cmdline_tokens_unique(cmdline);
    bool wifi_early5_requested=cmdline_has_token(cmdline,"srvros.wifi-early5=1");
    bool wifi_early5_trial=wifi_early5_requested && wifi_early5_recipe(cmdline);
    bool wifi_reconnect5_requested=cmdline_has_token(cmdline,"srvros.wifi-reconnect5=1");
    bool wifi_reconnect5_trial=wifi_reconnect5_requested && wifi_stack5_trial && wifi_reconnect5_recipe(cmdline);
    bool wifi_http_reconnect5_requested=cmdline_has_token(cmdline,"srvros.wifi-reconnect5-http=1");
    bool wifi_http_reconnect5_trial=wifi_http_reconnect5_requested && wifi_reconnect5_trial && cmdline_has_token(cmdline,"srvros.startup-journal=1");
    bool wifi_http5_requested=cmdline_has_token(cmdline,"srvros.wifi-http5=1");
    bool wifi_http5_trial=wifi_http5_requested && wifi_stack5_trial && !http_child_trial && !wifi_reconnect5_requested &&
        cmdline_has_token(cmdline,"srvros.wifi-cal5-cleanup=1") &&
        !cmdline_has_token(cmdline,"srvros.wifi-stream5-dhcp=1");
    bool wifi_desktop_owner_requested=cmdline_has_token(cmdline,"srvros.wifi-desktop-owner=1");
    bool wifi_desktop_owner_trial=wifi_desktop_owner_requested && wifi_stack5_trial &&
        wifi_connection5_recipe(cmdline,true);
    bool wifi_desktop_reconnect_trial=wifi_desktop_owner_trial &&
        cmdline_has_token(cmdline,"srvros.wifi-desktop-reconnect=1");
    bool wifi_desktop_reattach_trial=wifi_desktop_owner_trial &&
        cmdline_has_token(cmdline,"srvros.wifi-desktop-reattach=1");
    bool wifi_desktop_replug_trial=wifi_desktop_reattach_trial &&
        cmdline_has_token(cmdline,"srvros.wifi-desktop-replug=1");
    bool wifi_desktop_active_remove_trial=wifi_desktop_owner_trial &&
        cmdline_has_token(cmdline,"srvros.wifi-desktop-active-remove=1");
    struct wifi_desktop_capture wifi_desktop={
        .reconnect=wifi_desktop_reconnect_trial,.reattach=wifi_desktop_reattach_trial,
        .edimax_auto_http=wifi_desktop_reconnect_trial && cmdline_has_token(cmdline,"srvros.wifi-desktop-auto-http=1"),
        .replug=wifi_desktop_replug_trial,.active_remove=wifi_desktop_active_remove_trial,.realtek=rtl8188cu_desktop,.netgear=netgear_desktop,.netgear_auto=netgear_auto,.netgear_replug=netgear_replug,.netgear_replug_check=netgear_replug_check};
    if (ehci_s3_wired) {
        desktop_lid.wired = true;
        bool started = bcm57765_wired_start(BCM57765_WIRED_LID);
        console_printf("bcm57765-lid: provider_started=%u\n", (uint64_t)started);
    }
#ifdef SRVROS_AIR71_ATTACH
    else if(intel_gt_boot_gt_bootstrap_recipe(cmdline))
        console_write("air71-wifi: ordinary network worker deferred for private attach\n");
#elif defined(SRVROS_AIR_BCM4360)
    else if(bcm_proof)console_write("BCM4360  Network selection deferred until WPA2 completes.\n");
#endif
#ifdef SRVROS_PRO112_WIFI
    else if(defer_radio)console_write("pro112-wifi: network deferred to Home\n");
#elif defined(SRVROS_AIR62_WIFI)
    else if(defer_radio)console_write("air62-wifi: network deferred to Home\n");
#endif
    else if(air61_wifi)console_write("air61-wifi: network deferred to Home\n");
    else if(air_wifi)console_write("air-edimax: network selection deferred to Home\n");
    else if(bcm_wifi_desktop)console_write("bcm4331-desktop: network selection deferred to the Wi-Fi owner\n");
    else if(ehci_display)console_write("pro81-desktop: networking inactive\n");
    else if(ehci_s3_regular && !profile_check)console_write("pro81-desktop-lid: regular trial starts with networking inactive\n");
    else if(ehci_ethernet_desktop && !wired_trial)console_write("ehci-desktop-ethernet: network init deferred until after USB checkpoint\n");
    else if(http_child_trial)console_write("http-child-boot: isolated_init=1 net_init_deferred=1 worker_deferred=1\n");
    else if(wifi_http_reconnect5_requested)console_write("wifi-http-reconnect5-boot: isolated_init=1 net_init_deferred=1 worker_deferred=1\n");
    else if(wifi_early5_requested)console_write("wifi-early5-boot: calibration_only=1 net_init_deferred=1 worker_deferred=1\n");
    else if(wifi_reconnect5_requested)console_write("wifi-reconnect5-boot: net_init_deferred=1 worker_deferred=1\n");
    else if(wifi_stack5_trial)console_write("wifi-stack5-boot: net_init_deferred=1 worker_deferred=1\n");
    else if(netgear_desktop)console_write("rtl8822bu-desktop-boot: ordinary network worker deferred\n");
    else if(rtl8188cu_ip || rtl8188cu_desktop)console_write("rtl8188cu-ip-boot: private probe; ordinary network worker deferred\n");
    else if(wifi_provider_trial)console_write("wifi-provider5-boot: net_init_deferred=1 worker_deferred=1\n");
    else if (unified) {
        bool wired = bcm57765_wired_start(BCM57765_WIRED_NORMAL);
        pro81_profile.wired = wired;
        desktop_lid.wired = regular_lid_profile && wired;
        if (!wired) {
            net_init();
            (void)net_start_worker();
        }
    } else if (!bcm57765_wired_start(wired_trial) && !wired_trial) {
        net_init();
        if (!net_start_worker())console_write("net: worker not started\n");
    }
    test_vmm();
    arch_enable_interrupts();
    console_enable_deferred();
    if (lpss_spi_ready && !lpss_spi_start_worker()) {
        console_write("lpss-spi: polling worker not started\n");
    }
    bool timer_running = timer_wait_ticks_bounded(5, 100000000);
#ifdef SRVROS_AIR71_CPU_WAKE
    if (timer_running && cmdline_has_token(cmdline,"srvros.capture=cpu-load") && !air71_guarded_test()) {
        air71_delivery_report();
        console_write("timer: wake test cleanup or periodic progress unverified, returning to Ubuntu\n");
        arch_reboot_unattended();
    }
#endif
    bool sdxc_trial = sdxc_auto_trial || sdxc_desktop_trial;
    if (timer_running && (unified || sdxc_trial || (regular_lid_profile && ehci_regular_input))) {
        /* MMIO admission requires the sole kernel root with interrupts masked. */
        __asm__ volatile ("cli" : : : "memory");
        bool ready = pro81_sdxc_desktop_start(sdxc_trial);
        pro81_profile.sdxc = unified && ready;
        __asm__ volatile ("sti" : : : "memory");
        if (!ready) console_write("pro81-sdxc-files: reader unavailable\n");
    }
    if (timer_running) {
        scheduler_enable_io_services();
        console_printf("timer: observed ticks=%u\n", timer_ticks());
    } else {
        console_printf("timer: no ticks observed yet ticks=%u\n", timer_ticks());
    }
    if (sdxc_auto_trial) ehci_sdxc_auto_trial(trial_release, ehci_log_volume);
    if (bcm_wifi_desktop) {
        enum bcm4331_desktop_trial trial = wifi_lid_trial ? BCM4331_DESKTOP_LID : ehci_wifi_startup ? BCM4331_DESKTOP_STARTUP :
            ehci_wifi_range ? BCM4331_DESKTOP_RANGE : ehci_wifi_gap ? BCM4331_DESKTOP_LOCAL_GAP :
            ehci_wifi_loss ? BCM4331_DESKTOP_SIGNAL_LOSS :
            ehci_wifi_desktop ? BCM4331_DESKTOP_SETTINGS : BCM4331_DESKTOP_NORMAL;
        bool lid_resume = regular_lid_profile && (ordinary_bcm_wifi || ehci_s3_wifi);
        bool ready = timer_running && bcm4331_desktop_start(trial, lid_resume);
        pro81_profile.wifi = unified && ready;
        desktop_lid.wifi = lid_resume && (ready || wifi_lid_trial);
        if (lid_resume)
            console_printf("bcm4331-lid: desktop_owner=%u ready=%u\n", (uint64_t)ordinary_bcm_wifi, (uint64_t)ready);
        console_printf("bcm4331-desktop: ready=%u\n", (uint64_t)ready);
        if (!ehci_wifi_desktop && !wifi_lid_trial && !ready) {
            bool retired;
            (void)bcm4331_desktop_finish(&retired);
            bool wired = retired && bcm57765_wired_start(BCM57765_WIRED_NORMAL);
            pro81_profile.wired = unified && wired;
            desktop_lid.wired = wired && unified && regular_lid_profile;
            if (retired && !wired) {
                net_init();
                (void)net_start_worker();
            }
        }
    }
    bool ehci_trackpad_ready = false;
    if (ehci_desktop_input && timer_running) {
        __asm__ volatile ("cli" : : : "memory");
        ehci_trackpad_ready = ehci_desktop_trackpad_start(ehci_desktop_trace || ehci_s3_regular);
        __asm__ volatile ("sti" : : : "memory");
    }
    if (timer_running && regular_lid_profile)
        regular_desktop_lid_prepare(ehci_s3_regular ? trial_release : NULL,
            ehci_s3_regular ? ehci_log_volume : NULL, ehci_trackpad_ready);
    keyboard_print_status();
    xhci_print_input_summary();
    if (cmdline_has_token(cmdline, "srvros.inputprobe=1")) {
        xhci_probe_input(2000);
    }
    keyboard_print_status();
    xhci_print_input_summary();

    if (framebuffer_request.response != NULL &&
        framebuffer_request.response->framebuffer_count > 0) {
        struct limine_framebuffer *fb = framebuffer_request.response->framebuffers[0];
        console_printf("framebuffer: %ux%u pitch=%u bpp=%u\n",
            fb->width,
            fb->height,
            fb->pitch,
            (uint64_t)fb->bpp);
    } else {
        console_write("framebuffer: unavailable\n");
    }

    if (boot_verbose) {
        print_memmap();
    }

    console_write("srvros: kernel bootstrap complete\n");
#if SRVROS_PRO81_PRIVATE == 7
    ehci_display_trial(trial_release, ehci_log_volume, true, timer_running && ehci_trackpad_ready, false);
    halt_forever();
#elif defined(PRO81_REGULAR_DISPLAY)
    if (regular_test) {
        ehci_display_trial(trial_release, ehci_log_volume, true, timer_running && ehci_trackpad_ready, true);
        halt_forever();
    }
    if (regular_display && timer_running) {
        struct limine_framebuffer_response *r = framebuffer_request.response;
        __asm__ volatile ("cli" ::: "memory");
        if (unified) pro81_display_request_pwm(laptop_pro81_pwm_base());
        if (regular_display_init(r && r->framebuffer_count == 1 && r->framebuffers ?
                r->framebuffers[0] : NULL) == PRO81_MAPPING_FAULT) halt_forever();
        __asm__ volatile ("sti" ::: "memory");
    }
#endif
    if (unified && timer_running) {
        if (pro81_profile.kind == PRO81_DESKTOP_INSTALLED) {
            __asm__ volatile ("cli" ::: "memory");
            desktop_lid_sensor_ready = smc_lid_probe_start();
            __asm__ volatile ("sti" ::: "memory");
        }
        if (!pro81_display_resident) laptop_pro81_brightness_init();
        thermal_init();
        pro81_profile.telemetry = smc_desktop_start();
        audio_init_pro81();
        console_printf("pro81-profile: desktop=%s topcase=%u display=%u lid=%s smc=%u sdxc=%u network=%s\n",
            pro81_profile.kind == PRO81_DESKTOP_INSTALLED ? "installed" : "ram",
            (uint64_t)ehci_trackpad_ready, (uint64_t)pro81_display_resident,
            desktop_lid.enabled ? "sleep" : desktop_lid_sensor_ready ? "lock" : "off",
            (uint64_t)pro81_profile.telemetry, (uint64_t)pro81_profile.sdxc,
            pro81_profile.wifi ? "wifi" : pro81_profile.wired ? "ethernet" : "none");
    }
    if (ehci_workspace_mode)
        ehci_desktop_workspace_trial(trial_release, ehci_log_volume, ehci_trackpad_ready, timer_running,
            ehci_wifi_startup?EHCI_WORKSPACE_WIFI_STARTUP:ehci_wifi_range?EHCI_WORKSPACE_WIFI_RANGE:ehci_wifi_gap?EHCI_WORKSPACE_WIFI_GAP:
            ehci_wifi_loss?EHCI_WORKSPACE_WIFI_LOSS:ehci_wifi_desktop?EHCI_WORKSPACE_WIFI:
            ehci_ethernet_desktop?EHCI_WORKSPACE_ETHERNET:ehci_battery_trial?EHCI_WORKSPACE_BATTERY:
            ehci_telemetry_trial?EHCI_WORKSPACE_TELEMETRY:ehci_audio_trial?EHCI_WORKSPACE_AUDIO:
            sdxc_desktop_trial?EHCI_WORKSPACE_SDXC:ehci_cursor_trial?EHCI_WORKSPACE_CURSOR:ehci_brightness_trial?EHCI_WORKSPACE_BRIGHTNESS:EHCI_WORKSPACE_FILE,
            wired_trial);
    if (ehci_trackpad_desktop_trial)
        ehci_desktop_trial(trial_release, ehci_log_volume, ehci_trackpad_ready, timer_running,
            ehci_desktop_trace, ehci_desktop_gestures);
    if (authenticated_boot) {
        boot_set_framebuffer_quiet(false);
        console_clear();
        if (installed == INSTALLED_ROOT_SELECTED && timer_running && trusted_local_signin()) {
            if (auth_mode == LOCAL_AUTH_DESKTOP) {
                /* Installed storage has no S3 path. Arm only the read-only lid sensor. */
                if(display_profile_is_pro81() && !unified) {
                    __asm__ volatile ("cli" : : : "memory");
                    desktop_lid_sensor_ready=smc_lid_probe_start();
                    __asm__ volatile ("sti" : : : "memory");
                    console_printf("pro81-desktop-lid: lock sensor=%u\n",(uint64_t)desktop_lid_sensor_ready);
                }
                console_write("local-auth: desktop sign-in\n");
                /* The broker requests power transitions with nonzero exit codes.
                 * The runner returns false for those codes and sets status to 1 on launch failure. */
                unsigned status = 1;
                (void)process_run_elf_args_status("/fat/bin/local-signin", "--desktop", &status);
                if (trial_flash && (status == SRV_LOCAL_AUTH_SHUTDOWN || status == SRV_LOCAL_AUTH_RESTART)) {
                    if ((unified && (!ehci_desktop_trackpad_stop() || !pro81_profile_stop())) ||
                        process_file_sync_all() < 0 || !block_flush_all() || !fs_unmount("/fat") ||
                        !usb_storage_disable_volume_writes(installed_volume) || !ehci_desktop_workspace_stop()) {
                        boot_set_framebuffer_quiet(false);
                        console_write("installed-root: USB shutdown incomplete. Power transition stopped.\n");
                        halt_forever();
                    }
                }
                if (status == SRV_LOCAL_AUTH_RESTART) monitor_restart();
                if (status == SRV_LOCAL_AUTH_SHUTDOWN) monitor_poweroff();
            } else {
                console_write("local-auth: console sign-in\n");
                (void)process_run_elf("/fat/bin/local-signin");
            }
        }
        console_write("local-auth: sign-in unavailable. Restart in explicit recovery mode.\n");
        console_sync();
        halt_forever();
    }
    if (auth_mode == LOCAL_AUTH_RECOVERY)
        console_write("local-auth: recovery console\n");
#ifdef SRVROS_AP_PROBE
    if(timer_running && cmdline_has_token(cmdline,"srvros.capture=haswell-firmware") &&
       cmdline_has_token(cmdline,"srvros.hsw-cache=alias-nx-preinit"))
    {
        uint64_t window_irq=0;
        if(window_test || read_test){
#ifdef SRVROS_AIR61_REGISTER_SAMPLE
            boot_status("sample-progress: two bounded read-only register samples; no input needed\n");
#else
            boot_status("window-progress: fresh bounded mapping/retirement, zero target loads; no input needed\n");
#endif
            __asm__ volatile("pushfq; popq %0; cli":"=r"(window_irq)::"memory");
        }
        bool aliases_ready=haswell_alias_context_prepare();
        if(window_test || read_test){
#ifdef SRVROS_AIR61_READ_QUALIFICATION
#ifdef SRVROS_AIR61_REGISTER_SAMPLE
            if(read_test && aliases_ready)(void)haswell_air61_register_sample();
#else
            if(read_test && aliases_ready)(void)haswell_air61_read_qualify();
#endif
#endif
            if(window_test && aliases_ready)(void)haswell_air61_window_run();
            if(window_irq&512)__asm__ volatile("sti":::"memory");
            boot_status("window-progress: safe outcome recorded; saving results and returning to Ubuntu\n");
        }
    }
#endif
#ifdef SRVROS_AIR71_ATTACH
    /* Only the WPA2 image admits local input after the checkpoint. Keep the sole kernel root through detach. */
    workspace_boot(cmdline);
    console_set_framebuffer_muted(false);
    console_clear();
    console_write("BCM4360  0  Saving the startup log before checking the card.\n");
    console_sync();
    bool attach_log=timer_running && workspace_active() && workspace_log_start_cal5_capture() &&
        workspace_log_quiesce(5000);
    if(attach_log) {
        __asm__ volatile("cli" ::: "memory");
#ifdef SRVROS_AIR71_PREPARE
#ifdef SRVROS_AIR71_RECEIVE
#ifdef SRVROS_AIR71_WPA
        bool clean=air_bcm4360_probe(AIR_BCM_WPA);
        const char *checkpoint="BCM4360  20  Saving clean attach before local WPA2 input.\n";
#elif defined(SRVROS_AIR71_ASSOC)
        bool clean=air_bcm4360_probe(AIR_BCM_ASSOC);
        const enum sta_mode mode=STA_ASSOCIATE;
        const char *checkpoint="BCM4360  20  Saving attach before association and disconnect. No credentials or IP.\n";
#elif defined(SRVROS_AIR71_PROBE)
        bool clean=air_bcm4360_probe(AIR_BCM_PROBE);
        const enum sta_mode mode=STA_PROBE_ONCE;
        const char *checkpoint="BCM4360  20  Saving attach before one directed probe. No association or credentials.\n";
#elif defined(SRVROS_AIR71_HOLD)
        bool clean=air_bcm4360_probe(AIR_BCM_HOLD);
        const enum sta_mode mode=STA_TX_HOLD;
        const char *checkpoint="BCM4360  20  Saving clean attach before a held transmit request. No credentials.\n";
#else
        bool clean=air_bcm4360_probe(AIR_BCM_PASSIVE);
#ifdef SRVROS_AIR71_DISCOVER
        const enum sta_mode mode=STA_PASSIVE;
        const char *checkpoint="BCM4360  20  Saving clean attach before passive scan. No transmit or connection.\n";
#elif defined(SRVROS_AIR71_SUSTAIN)
        const enum sta_mode mode=STA_RECEIVE;
        const char *checkpoint="BCM4360  20  Saving clean attach before sustained receive. No transmit.\n";
#else
        const enum sta_mode mode=STA_RECEIVE;
        const char *checkpoint="BCM4360  20  Saving clean attach before one receive window. No transmit.\n";
#endif
#endif
#else
        bool clean=air_bcm4360_probe(AIR_BCM_PREPARE);
        const enum sta_mode mode=STA_PREPARE;
        const char *checkpoint="BCM4360  20  Saving clean attach before radio startup. No packet transfer.\n";
#endif
        __asm__ volatile("sti" ::: "memory");
        if(clean && air_bcm4360_retired()) {
            console_write(checkpoint);
            console_sync();
            if(workspace_log_pause()) {
#ifdef SRVROS_AIR71_WPA
                uint8_t pmk[32],nonce[32];
                if(bcm_local_prompt(pmk,nonce,true,false)) {
#ifdef SRVROS_AIR71_ENDURANCE
                    const bool request_address=true;
                    console_write("BCM4360  Two 60 s series with simulated link loss. Allow four minutes.\n");
#elif defined(SRVROS_AIR71_WORKER)
                    const bool request_address=true;
                    console_write("BCM4360  Three GETs, simulated link loss, reconnect and three more GETs.\n");
#elif defined(SRVROS_AIR71_HTTP)
                    const bool request_address=true;
                    console_write("BCM4360  Checking DHCP, gateway, DNS and HTTP, then disconnecting.\n");
#elif defined(SRVROS_AIR71_DHCP)
                    const bool request_address=true;
                    console_write("BCM4360  Checking encrypted DHCP, then disconnecting.\n");
#else
                    const bool request_address=false;
                    console_write("BCM4360  Checking WPA2 and protected reception, then disconnecting.\n");
#endif
                    console_sync();
                    __asm__ volatile("cli" ::: "memory");
#ifdef SRVROS_AIR71_WORKER
                    uint8_t next[32];
                    if(wpa2_nonce_generate(next))air_bcm4360_prove(pmk,nonce,request_address,next,false);
                    else {
                        bcm_forget(next,sizeof next);
                        bcm_forget(pmk,sizeof pmk);
                        bcm_forget(nonce,sizeof nonce);
                        console_write("BCM4360  Could not prepare a fresh reconnect. Skipping.\n");
                    }
#else
                    air_bcm4360_prove(pmk,nonce,request_address,NULL,false);
#endif
                    __asm__ volatile("sti" ::: "memory");
                } else console_write("BCM4360  WPA2 check skipped. Returning to Ubuntu.\n");
#else
                __asm__ volatile("cli" ::: "memory");
                air_bcm4360_prepare(mode);
                __asm__ volatile("sti" ::: "memory");
#endif
            } else console_write("BCM4360  Checkpoint failed. Radio skipped.\n");
        }
        air_bcm4360_result();
        console_write("BCM4360  Checking shutdown and saving results.\n");
#else
        bool clean=air_bcm4360_probe(AIR_BCM_ATTACH);
        __asm__ volatile("sti" ::: "memory");
        air_bcm4360_result();
        console_write(clean?"BCM4360  Driver detached. Saving results.\n":
                            "BCM4360  Check incomplete. Inspect the saved results.\n");
#endif
    }
    bool attach_saved=attach_log && air_bcm4360_retired() && workspace_log_stop();
    bool attach_unmounted=attach_saved && workspace_unmount();
    console_printf("air-bcm4360: saved=%u unmounted=%u\n",(uint64_t)attach_saved,(uint64_t)attach_unmounted);
    if(attach_unmounted) {
        console_write("Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("Wi-Fi test stopped. Photograph this screen and restart manually.\n");
    console_sync();
    __asm__ volatile("cli"::: "memory");
    halt_forever();
#elif defined(SRVROS_AIR_BCM4360)
    /* Dedicated image. Save boot.log before any STA calls, then persist
     * the complete attach before starting the radio. Start Home only inside the
     * proof path. Keep periodic logging paused during both PCI owners. */
    if(bcm_trial) {
        workspace_boot(cmdline);
#ifdef SRVROS_AIR72_S3_HOME
        const struct initramfs_file *survey=initramfs_find("/Air72-S3.readonly");
        const struct initramfs_file *trial=initramfs_find("/Air72-S3.rehearse");
        const struct initramfs_file *events=initramfs_find("/Air72-S3.events");
        const struct initramfs_file *arm=initramfs_find("/Air72-S3.arm");
        bool parking=arm || usb_sleep;
        if((survey || trial || events || parking) && bcm_ordinary && !bcm_power) {
            console_set_framebuffer_muted(false);
            console_clear();
            console_write("SrvrOS   |   Checking sleep resources. Keep AC and USB attached.\n");
            console_sync();
            bool prepared = !peer_trial || (storage_only && timer_running && workspace_active() &&
                (!entry_trial || cmdline_has_token(cmdline, "srvros.storage=ram")) &&
                s3_air72_prepare(rsdp_request.response ? rsdp_request.response->address : NULL,
                                 memmap_request.response, entry_trial != NULL));
            if (!prepared) console_write("air72-policy: preparation refused. USB will stay online.\n");
            bool logging=timer_running && workspace_active() && workspace_log_start_cal5_capture() &&
                workspace_log_quiesce(5000);
            const struct initramfs_file *marker=survey ? survey : trial ? trial : events ? events : arm ? arm : usb_sleep;
            if(logging && (!!survey + !!trial + !!events + !!arm + usb_markers)==1 && marker->size==1 && marker->data[0]=='1') {
                console_write(lid_trial ? "Checking lid wake. Wait for the close prompt. Keep AC and USB attached.\n" :
                    entry_trial && display_profile_is_air72_board() ? "S3 trial. Keep lid open. After 15 seconds of darkness tap power once unless the keyboard flashes or restart begins.\n" :
                    return_trial ? "Testing CPU wake return. Keep lid open, AC and USB attached. No system sleep.\n" :
                    controller_trial ? "Testing controller sleep preparation. Keep lid open, AC and USB attached. No system sleep.\n" :
                    peer_trial ? "Testing PCI devices and wake sources. Keep lid open, AC and USB attached. No buttons or sleep request.\n" :
                    wake_trial ? "Testing wake sources. Keep lid open, AC and USB attached. No buttons or sleep request.\n" :
                    usb_reset ? "Testing USB controller reset. Keep lid open and drive attached. No sleep request.\n" :
                    connect ? "Checking EC startup, lid wake, wake address and timer. Keep lid open. No sleep request.\n" :
                    usb_state ? "Testing USB, wake address and timer. Keep lid open. No sleep request.\n" :
                    usb_sleep ? "Testing USB halt and restart. Keep the lid open. No sleep request.\n" :
                    arm ? "Testing lid wake settings twice. Keep the lid open. No sleep request.\n" :
                    events ? "Checking ACPI mode and lid wake routing. Keep lid open. No sleep request.\n" :
                    trial ? "Testing a temporary wake page. No sleep request.\n" :
                    "Reading firmware tables and wake resources. No sleep request.\n");
                console_sync();
                if (!prepared) {
                    if (workspace_log_stop() && workspace_unmount()) arch_reboot_unattended();
                    console_write("Could not save refusal. Photograph the screen and restart manually.\n");
                    console_sync();
                    halt_forever();
                }
                if (entry_trial && display_profile_is_air72_board())
                    air72_home_trial();
                if (entry_trial && (!prepare_workspace_resume() || !workspace_log_s3_prepare(false))) {
                    console_write("S3 startup log ownership check failed. Keeping USB online.\n");
                    if (workspace_log_stop() && workspace_unmount()) arch_reboot_unattended();
                    halt_forever();
                }
                uint64_t ticket=parking ? workspace_sleep_park() : 0;
                __asm__ volatile("cli" ::: "memory");
                bool revoked=parking && workspace_sleep_parked(ticket);
                if(parking)console_printf("air72-s3-usb: revoked=%u generation=%u\n",(uint64_t)revoked,ticket);
                if (peer_trial && revoked) s3_air72_progress(1);
                if(usb_sleep) {
                    enum xhci_sleep_mode mode=(usb_reset || lid_trial) ? XHCI_SLEEP_RESET : !usb_state ? XHCI_SLEEP_LINK :
                        display_profile_is_air72_board() ? XHCI_SLEEP_AIR72 : XHCI_SLEEP_Q35;
                    if(!storage_only || !revoked || !xhci_sleep_rehearse(
                            block_parent(workspace_parked_device()),air72_arm_with_usb_halted,mode)) {
                        if (peer_trial) s3_air72_complete();
                        console_write("USB test incomplete. Photograph the screen and restart manually.\n");
                        console_sync();
                        halt_forever();
                    }
                } else if(!arm || revoked)
                    s3_air72_preflight(memmap_request.response,
                        arm ? AIR72_ARM : events ? AIR72_EVENTS : trial ? AIR72_REHEARSE : AIR72_INVENTORY);
                if (entry_trial && s3_air72_resume_ticket()) {
                    /* The sleeping call has returned. Keep the panel dark
                     * until its own resume driver owns the display. */
                    __asm__ volatile("sti" ::: "memory");
                    xhci_set_trackpad_pointer(true);
                    xhci_set_trackpad_gestures(true);
                    bool input=xhci_resume_input();
                    console_printf("air72-input: keyboard_trackpad=%u\n",(uint64_t)input);
                    if (!input && workspace_sleep_parked(s3_air72_resume_ticket())) s3_air72_finish_session();
                    if (!input || !finish_workspace_resume(ticket,s3_air72_resume_ticket())) halt_forever();
                    console_write("air72-s3: kernel_resumed=1 scheduler=1 workspace=1\n");
                    (void)workspace_log_stop();
                    if (!workspace_unmount()) halt_forever();
                    s3_air72_finish_session();
                }
                if (peer_trial) {
                    s3_air72_progress(9);
                    s3_air72_complete();
                }
                bool held=revoked && workspace_sleep_parked(ticket);
                __asm__ volatile("sti" ::: "memory");
                if(parking) {
                    bool reopened=held && workspace_sleep_reopen(ticket);
                    console_printf("air72-s3-usb: held=%u reopened=%u generation=%u\n",
                        (uint64_t)held,(uint64_t)reopened,ticket);
                    if(!reopened && !workspace_active()) {
                        console_write("Workspace unavailable. Photograph the screen and restart manually.\n");
                        console_sync();
                        halt_forever();
                    }
                }
                console_write("Saving the report.\n");
                console_sync();
                if(workspace_log_stop() && workspace_unmount()) {
                    console_write("air72-s3: saved=1 unmounted=1\nReturning to Ubuntu.\n");
                    console_sync();
                    arch_reboot_unattended();
                }
            }
            console_write("Sleep inventory incomplete. Photograph the screen and restart manually.\n");
            console_sync();
            halt_forever();
        }
#endif
        console_set_framebuffer_muted(false);
        console_clear();
        console_write(bcm_ordinary?"SrvrOS   |   Home\n":"SrvrOS   |   Internal Wi-Fi test. Leave the workspace attached.\n");
        if(bcm_ordinary)console_write("Starting built-in Wi-Fi.\n");
        else if(bcm_interactive)console_write("BCM4360  Interactive Home. Checking the adapter before opening Settings.\n");
        else if(bcm_proof)console_write("BCM4360  WPA2 trial. Checking the adapter before Wi-Fi setup.\n");
        else if(bcm_assoc)console_write("BCM4360  Association trial. Checking the Home link and disconnecting without keys.\n");
        else if(bcm_probe)console_write("BCM4360  Single probe trial. Checking for a reply from the Home access point.\n");
        else if(bcm_hold)console_write("BCM4360  Held TX trial. Checking the first Home packet without releasing the transmit queue.\n");
        else if(bcm_receive)console_write("BCM4360  Receive-only trial. Listening for networks on enabled channels for up to 15 seconds.\n");
        console_write("BCM4360  0  Saving the startup log before checking the card.\n");
        console_sync();
        bool logging=timer_running && workspace_active() && workspace_log_start_cal5_capture() &&
            workspace_log_quiesce(5000);
#ifdef SRVROS_AIR72_PARK
        if(logging && ap_probe_run(cmdline)) {
#else
        if(logging) {
#endif
            __asm__ volatile("cli" ::: "memory");
            bool handshake_only=bcm_proof && !bcm_check && !bcm_interactive;
            bool local_home=bcm_interactive && !bcm_ordinary && display_profile_is_air61_wifi_board();
            bool local_check=bcm_check && display_profile_is_air61_wifi_board();
#ifdef SRVROS_AIR71_WIFI_HOME
            local_home=true;
#endif
            bool clean=air_bcm4360_probe(local_home ? AIR_BCM_HOME :
                local_check ? AIR_BCM_CHECK : handshake_only ? AIR_BCM_WPA :
                bcm_proof ? AIR_BCM_TRANSFER :
                bcm_assoc ? AIR_BCM_ASSOC :
                bcm_probe ? AIR_BCM_PROBE :
                bcm_hold ? AIR_BCM_HOLD :
                bcm_receive ? AIR_BCM_PASSIVE :
                bcm_prepare ? AIR_BCM_PREPARE : AIR_BCM_ATTACH);
            __asm__ volatile("sti" ::: "memory");
            if(clean && bcm_prepare) {
                console_write("BCM4360  20  Saving clean attach before radio startup.\n");
                console_sync();
#ifdef SRVROS_AIR71_CONNECTED
                logging=workspace_log_connected_home();
#else
                logging=workspace_log_pause();
#endif
                if(logging && bcm_ordinary) {
                    if(bcm_power)power_init();
                    bcm_controller_run(NULL,NULL,NULL,true);
                    if(!bcm_power && !bcm_battery_finish())bcm_home_safe=false;
                    if(bcm_discharge && !discharge_finish())bcm_home_safe=false;
                    if(bcm_power)connected_report();
                } else if(logging && handshake_only && display_profile_is_air61_wifi_board()) {
                    uint8_t pmk[32],nonce[32];
                    if(bcm_local_prompt(pmk,nonce,true,false)) {
                        console_write("BCM4360  Checking WPA2 and disconnecting. No IP traffic.\n");
                        console_sync();
                        __asm__ volatile("cli" ::: "memory");
                        air_bcm4360_prove(pmk,nonce,false,NULL,false);
                        __asm__ volatile("sti" ::: "memory");
                    } else console_write("BCM4360  WPA2 check skipped. Returning to Ubuntu.\n");
                } else if(logging && bcm_proof) {
                    uint8_t pmk[32],nonce[32];
                    enum bcm_input input=(local_check || local_home) ? BCM_MANUAL : bcm_auto_input(cmdline,pmk,nonce);
                    if(input==BCM_AUTOMATIC)
                        console_write(bcm_interactive?"BCM4360  Automatic Wi-Fi input consumed. Opening interactive Home.\n":
                            "BCM4360  Automatic Wi-Fi input consumed. Testing WPA2, DHCP, DNS and scheduled HTTP.\n");
                    if(input==BCM_AUTOMATIC || (input==BCM_MANUAL && bcm_local_prompt(pmk,nonce,false,local_home))) {
                        uint8_t next_nonce[32];
                        if(wpa2_nonce_generate(next_nonce)) {
                            console_printf("air-bcm4360: interactive=%u\n",(uint64_t)bcm_interactive);
                            if(bcm_check && !local_check)air_bcm4360_personal(true);
                            bcm_controller_run(pmk,nonce,next_nonce,true);
                        } else {
                            bcm_forget(pmk,sizeof pmk);
                            bcm_forget(nonce,sizeof nonce);
                            bcm_forget(next_nonce,sizeof next_nonce);
                            console_write("BCM4360  Reconnect challenge unavailable. Returning to Ubuntu.\n");
                        }
                    } else if(input==BCM_BAD_INPUT)console_write("BCM4360  Automatic Wi-Fi input refused. Returning to Ubuntu.\n");
                    else console_write("BCM4360  WPA2 check skipped. Returning to Ubuntu.\n");
                } else if(logging) {
                    __asm__ volatile("cli" ::: "memory");
                    air_bcm4360_prepare(bcm_assoc?STA_ASSOCIATE:bcm_probe?STA_PROBE_ONCE:bcm_hold?STA_TX_HOLD:bcm_receive?STA_PASSIVE:STA_PREPARE);
                    __asm__ volatile("sti" ::: "memory");
                }
            }
            air_bcm4360_result();
        }
#ifdef SRVROS_AIR72_PARK
        if(logging)air72_park_stop();
#endif
        bool safe=air_bcm4360_retired() && bcm_home_safe;
        bool saved=logging && safe && workspace_log_stop();
        bool unmounted=saved && workspace_unmount();
        console_printf("air-bcm4360: saved=%u unmounted=%u\n",(uint64_t)saved,(uint64_t)unmounted);
        if(unmounted) {
            console_write("Returning to Ubuntu.\n");
            console_sync();
            arch_reboot_unattended();
        }
#ifndef SRVROS_AIR71_WIFI_HOME
        if(home_services) {
            console_printf("Home shutdown: logging=%u safe=%u media=%u audio=%u display=%u battery=%u\n",
                (uint64_t)logging,(uint64_t)safe,(uint64_t)home_media_ok,(uint64_t)home_audio_ok,
                (uint64_t)home_display_ok,(uint64_t)home_battery_ok);
            if(home_hotplug)usb_media_report();
        }
#endif
        console_write("Shutdown stopped. Photograph this screen and restart manually.\n");
        console_sync();
        __asm__ volatile("cli"::: "memory");
        halt_forever();
    }
#endif
    /* The normal reaper keeps its own CR3 until reboot. This terminal
     * capture must have no other roots before and after the sole client. */
#ifdef SRVROS_AIR61_DESKTOP
    bool air61_preinit=cmdline_tokens_unique(cmdline) &&
        cmdline_has_token(cmdline,"srvros.storage=ram") &&
        cmdline_has_token(cmdline,"srvros.capture=haswell-backing") &&
        cmdline_has_token(cmdline,"srvros.hsw-bind=two-private") &&
        cmdline_has_token(cmdline,"srvros.hsw-flip=desktop-and-return") &&
        cmdline_has_token(cmdline,"srvros.capture-failure=reboot");
    air61_session=air61_preinit && cmdline_has_token(cmdline,"srvros.desktop=session") &&
        cmdline_has_token(cmdline,"srvros.trackpad=gestures") &&
        cmdline_has_token(cmdline,"srvros.hsw-services=system") &&
        !cmdline_has_token(cmdline,"srvros.hsw-client=drag") &&
        !cmdline_has_token(cmdline,"srvros.hsw-session=home");
    air61_drag_trial=air61_preinit && (air61_session || cmdline_has_token(cmdline,"srvros.hsw-client=drag")) &&
        cmdline_has_token(cmdline,"srvros.trackpad=gestures");
    air61_sustained=air61_drag_trial && cmdline_has_token(cmdline,"srvros.hsw-services=system");
    air61_home=air61_session || (air61_sustained && cmdline_has_token(cmdline,"srvros.hsw-session=home"));
#ifdef SRVROS_AIR61_SERVICES
    air61_laptop_services=air61_session && cmdline_has_token(cmdline,"srvros.air61-services=home");
#endif
    if(air61_preinit)console_write("init: deferred=air61-desktop; automatic capture before user services\n");
#else
    const bool air61_preinit=false;
#endif
#ifdef SRVROS_PRO112_LIVE
#ifdef SRVROS_PRO112_INTERACTIVE
    /* The reaper owns another address space. Keep the Home client inside
     * the existing pre-init lifetime. Save the final log after teardown. */
    extern bool xhci_pro112_trial_input_ready(void);
    bool full112=cmdline_has_token(cmdline,"srvros.pro112-interactive=full");
    bool home112=pro112_wake_recipe(cmdline) &&
        (full112 || cmdline_has_token(cmdline,"srvros.pro112-interactive=home"));
    if (home112) {
#ifdef SRVROS_PRO112_WIFI
        if (!pro112_peers_rehearse()) {
            console_write("Pro11,2 peer rehearsal failed\n");
            halt_forever();
        }
#endif
        if (timer_running && !workspace_active()) {
            workspace_boot(cmdline);
            if (workspace_active()) home112_hold=workspace_mount_hold_acquire();
        }
        if (!home112_hold) {
            console_write("pro112-home: refused before display entry\n");
        } else {
            console_write("pro112-home: v=1 mounted=1 held=1\n");
            unified112=full112 && display_profile_is_pro112_board() && qualified112 &&
                xhci_pro112_trial_input_ready() && workspace_mount_hold_valid(home112_hold);
            if (unified112) {
                /* Preserve the release and device checks even on a hard
                 * reset. Reuse this session at exit. Keep periodic USB
                 * writes out of the live display and radio lifetime. */
                home112_logged=workspace_log_start_pro112_home();
                /* Existing gated, read-only package energy and CPU0 counters. */
                power_init();
#ifdef SRVROS_PRO112_WIFI
                if (home112_logged && !wifi_fb112)
                    pro112_cpu_arm();
#endif
                thermal_init();
                smc_init();
                audio_init_pro112_home();
                gui_light_pro112();
            }
#ifdef SRVROS_PRO112_WIFI
            if (wifi_fb112 && defer_radio && xhci_pro112_trial_input_ready() &&
                workspace_mount_hold_valid(home112_hold) && display_present_handoff_idle() &&
                display_access_allowed() && !display_present_available()) {
                console_write("pro112-wifi: using the boot framebuffer for Wi-Fi Settings\n");
                console_sync();
                if (!pro112_wifi_run(b112_launch_desktop)) halt_forever();
            } else
#endif
            live112_run();
            bool quiet112=true;
            if (unified112) {
#ifdef SRVROS_PRO112_WIFI
                pro112_cpu_report();
                if (!pro112_peers_end()) {
                    console_write("Unconfirmed peer retirement. Power off.\n");
                    console_sync();
                    halt_forever();
                }
#endif
                sleep112_report();
                struct gui_light_stats keys=gui_light_stop();
                bool muted=audio_home_finish();
                bool stopped=smc_quiesce();
                thermal_print_status();
                smc_print_status();
                audio_print_status();
                console_printf("pro112-unified: v=1 lowered=%u raised=%u muted=%u stopped=%u\n",
                    (uint64_t)keys.lowered,(uint64_t)keys.raised,(uint64_t)muted,(uint64_t)stopped);
                quiet112=muted && stopped;
                unified112=false;
            }
            /* Sole-root observation requires IRQ exclusion. Restore the
             * caller's flags before entering the workspace I/O gate. */
            uint64_t home_flags;
            __asm__ volatile("pushfq; popq %0; cli":"=r"(home_flags)::"memory");
            bool idle=vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space()) &&
                display_present_handoff_idle() && display_access_allowed();
            __asm__ volatile("pushq %0; popfq"::"r"(home_flags):"memory","cc");
            if (!idle || !workspace_mount_hold_valid(home112_hold) || !workspace_sync() ||
                !workspace_mount_hold_release(home112_hold) || !quiet112) {
                console_write("Home retirement or USB sync failed. Photograph screen and power off.\n");
                console_sync();
                halt_forever();
            }
            home112_hold=0;
            console_write("pro112-home-end: v=1 idle=1 synced=1 released=1\n");
        }
    } else
#endif
    if (timer_running && pro112_wake_recipe(cmdline)) live112_run();
#elif defined(SRVROS_PRO112_PRESENT)
    if (timer_running && pro112_wake_recipe(cmdline)) present112_run();
#elif defined(SRVROS_PRO112_BROKER)
    if (timer_running && pro112_wake_recipe(cmdline))
        broker112_run();
#endif
    bool panel62=false;
#ifdef SRVROS_AIR62_REHEARSE
    /* Bind and restore before ordinary services, with sole-root checks at both boundaries. */
    if(!timer_running || !timer_reference_ready() || intel_boot_policy()!=INTEL_BOOT_BLOCKED ||
       intel_boot_claimed_client())halt_forever();
    boot_set_framebuffer_quiet(false);
    workspace_boot(cmdline);
    panel62=laptop_air62_brightness_start().bound;
#ifndef SRVROS_AIR62_PRESENT
    if(!air62_scanout_observe(ssd_release,panel62,true,true)) {
        console_write("Air6,2 mapping or USB retirement uncertain. Power cycle required.\n");
        console_sync();
        halt_forever();
    }
#endif
#endif
    /* Synchronized Air6,2 sessions own init through a scoped lifetime. A
     * permanent user root would prevent the next guarded GGTT bind. */
#ifdef SRVROS_AIR62_PRESENT
    const bool scoped_init62=map62;
#else
    const bool scoped_init62=false;
#endif
    bool init_ready = !air61_preinit && !scoped_init62 && boot_system_init_mode(cmdline, timer_running,
        http_child_trial || wifi_http5_trial || wifi_http_reconnect5_trial || wifi_desktop_owner_trial || netgear_auto);
    http_child_preflight_enable(http_child_trial && init_ready && timer_running);
    http_network_vm_enable(http_child_trial && init_ready && timer_running && cmdline_tokens_unique(cmdline) &&
        cmdline_has_token(cmdline,"srvros.http-network-vm=1") && cmdline_has_token(cmdline,"srvros.storage=ram"),
        cmdline_has_token(cmdline,"srvros.http-network-vm-dns=1"));
    keyboard_print_status();
    xhci_print_input_summary();
    if (!boot_verbose) {
        boot_set_framebuffer_quiet(false);
        console_clear();
        console_write("srvros: boot complete\n");
        if (a1466_capture) {
            console_write("diagnostics: running automatic A1466 capture\n");
        } else {
            console_write("diagnostics: use dmesg, bootinfo, or reboot with srvros.log=debug\n\n");
        }
    }
    if (a1466_capture) {
        monitor_run_a1466_capture();
        persist_bootlog();
        console_write("\n");
    }
    if (cmdline_has_token(cmdline, "srvros.inputdiag=1")) {
        console_clear();
        xhci_print_boot_diagnostic();
    }
    bool guided_battery=cmdline_has_token(cmdline,"srvros.capture=battery-transitions");
    bool home_transitions_battery=cmdline_has_token(cmdline,"srvros.capture=battery-home-transitions");
    bool home_work_battery=cmdline_has_token(cmdline,"srvros.capture=battery-home-work");
    bool home_desktop_battery=home_work_battery || home_transitions_battery || cmdline_has_token(cmdline,"srvros.capture=battery-home-desktop");
    bool home_session_battery=cmdline_has_token(cmdline,"srvros.capture=battery-home-session");
    bool home_battery=home_desktop_battery || home_session_battery || cmdline_has_token(cmdline,"srvros.capture=battery-home");
    bool smbus_files_battery=cmdline_has_token(cmdline,"srvros.capture=battery-smbus-files");
    bool smbus_transitions_battery=cmdline_has_token(cmdline,"srvros.capture=battery-smbus-transitions");
    bool smbus_battery=smbus_transitions_battery || cmdline_has_token(cmdline,"srvros.capture=battery-smbus");
    bool query_battery=cmdline_has_token(cmdline,"srvros.capture=battery-query");
    bool controls_battery=cmdline_has_token(cmdline,"srvros.capture=battery-controls");
    bool app_files_battery=cmdline_has_token(cmdline,"srvros.capture=battery-app-files");
    bool load_battery=cmdline_has_token(cmdline,"srvros.capture=battery-load");
    bool text_battery=cmdline_has_token(cmdline,"srvros.capture=battery-text");
    bool desktop_battery=cmdline_has_token(cmdline,"srvros.capture=battery-desktop");
    bool filesystem_battery=smbus_files_battery||app_files_battery||load_battery||cmdline_has_token(cmdline,"srvros.capture=battery-filesystem");
    bool usb_write_battery=cmdline_has_token(cmdline,"srvros.capture=battery-usb-write");
    bool usb_read_battery=cmdline_has_token(cmdline,"srvros.capture=battery-usb-read");
    bool service_battery=filesystem_battery||usb_write_battery||usb_read_battery||cmdline_has_token(cmdline,"srvros.capture=battery-service");
    bool automatic_battery=home_battery||smbus_battery||query_battery||controls_battery||text_battery||desktop_battery||service_battery||guided_battery||cmdline_has_token(cmdline,"srvros.capture=battery");
    bool automatic_audio_listen=cmdline_has_token(cmdline,"srvros.capture=audio-listen-30");
    bool automatic_posix=cmdline_has_token(cmdline,"srvros.capture=posix");
    bool automatic_storage_only=cmdline_has_token(cmdline,"srvros.capture=storage-only");
    bool automatic_storage_wait=cmdline_has_token(cmdline,"srvros.capture=storage-wait");
    bool automatic_hfw=cmdline_has_token(cmdline,"srvros.capture=haswell-firmware");
    bool automatic_hsw=cmdline_has_token(cmdline,"srvros.capture=haswell-backing");
    bool automatic_ap=cmdline_has_token(cmdline,"srvros.capture=ap-ownership");
    bool automatic_load=cmdline_has_token(cmdline,"srvros.capture=cpu-load");
    bool automatic_aml=cmdline_has_token(cmdline,"srvros.capture=aml");
    bool automatic_desktop_idle=cmdline_has_token(cmdline,"srvros.capture=desktop-idle");
    bool automatic_idle=cmdline_has_token(cmdline,"srvros.capture=idle");
    bool automatic_wifi_firmware=cmdline_has_token(cmdline,"srvros.capture=wifi-firmware");
    bool automatic_wifi_calibration=cmdline_has_token(cmdline,"srvros.capture=wifi-calibration");
    bool wifi_capture_band_ok=!cmdline_has_token(cmdline,"srvros.wifi-band2g=1") ||
        (mt76_probe_bands(0x7392,0xa711,0x0100)&MT76_BAND_2GHZ);
    bool wifi_5ghz_prereq=cmdline_has_token(cmdline,"srvros.wifi-5ghz-prereq=1");
    bool wifi_channel_diagnosis=cmdline_has_token(cmdline,"srvros.wifi-channel-diagnosis=1");
    bool wifi_desktop_trial=cmdline_has_token(cmdline,"srvros.wifi-desktop-trial=1");
    bool automatic_wifi=automatic_wifi_firmware || automatic_wifi_calibration || cmdline_has_token(cmdline,"srvros.capture=wifi");
    bool automatic_probe=cmdline_has_token(cmdline,"srvros.laptop-services=probe-autoreboot");
    bool return_on_failure=cmdline_has_token(cmdline,"srvros.capture-failure=reboot");
    bool preflight61=cmdline_has_token(cmdline,"srvros.battery-preflight=air61");
    bool preflight71=cmdline_has_token(cmdline,"srvros.battery-preflight=air71");
    if(automatic_probe && (preflight61 || preflight71)) {
        if(preflight61!=preflight71) laptop_battery_preflight(preflight71);
    } else if(automatic_probe || cmdline_has_token(cmdline,"srvros.laptop-services=probe")) laptop_probe();
#ifdef SRVROS_AIR61_SERVICES
    if(air61_laptop_services && display_profile_is_air61_board()) {
        thermal_init();
        laptop_brightness_init();
        audio_init();
        power_init();
        smc_air61_keys_init();
    }
#endif
#ifndef SRVROS_AIR71_SERVICES
    if(cmdline_has_token(cmdline,"srvros.laptop-services=brightness")) laptop_brightness_init();
#endif
    if(pro_native && !bcm43602_engine_fenced())pro_native=false;
    if(cmdline_has_token(cmdline,"srvros.audio=pro121") &&
       (pro_native || cmdline_has_token(cmdline,"srvros.desktop=trial")))
        audio_init_pro121();
    else if(cmdline_has_token(cmdline,"srvros.audio=hda")) {
#ifdef SRVROS_AIR71_SERVICES
        audio_init_air71();
#else
        audio_init();
#endif
    }
    if((!pro_home || pro_native) && (cmdline_has_token(cmdline,"srvros.bcm43602-dma=requesters") ||
       cmdline_has_token(cmdline,"srvros.bcm43602-dma=engines"))) bcm43602_requesters_after_drivers();
    if(pro_native && !bcm43602_exit_fenced())pro_native=false;
    if(!automatic_aml && cmdline_has_token(cmdline,"srvros.aml=probe")) aml_probe_run(rsdp_request.response?rsdp_request.response->address:NULL,memmap_request.response);
    bool pro121_keys=cmdline_has_token(cmdline,"srvros.smc=pro121-keys") &&
        !cmdline_has_token(cmdline,"srvros.smc=read-only") &&
        cmdline_has_token(cmdline,"srvros.pro121-illumination=read-only");
    bool pro121_power=(pro121_keys || cmdline_has_token(cmdline,"srvros.smc=read-only")) &&
        (pro_native || cmdline_has_token(cmdline,"srvros.desktop=trial")) &&
        cmdline_has_token(cmdline,"srvros.pro121-power=read-only");
    bool pro121_brightness=pro121_power && cmdline_has_token(cmdline,"srvros.pro121-brightness=trial") &&
        !cmdline_has_token(cmdline,"srvros.laptop-services=brightness");
    if(pro121_brightness) laptop_pro121_brightness_init();
    bool pro121_controls=false;
    if(pro121_power) {
        pro121_controls=smc_pro121_power_init(cmdline_has_token(cmdline,"srvros.pro121-illumination=read-only"),pro121_keys);
        if(pro121_controls) gui_light_pro121();
    }
    else if(cmdline_has_token(cmdline,"srvros.smc=read-only")) smc_init();
#ifdef SRVROS_AIR71_SERVICES
    else if((cmdline_has_token(cmdline,"srvros.smc=air71-keys") ||
             cmdline_has_token(cmdline,"srvros.smc=air71-range")) &&
            intel_gt_boot_gt_bootstrap_recipe(cmdline))
        smc_air71_keys_init(cmdline_has_token(cmdline,"srvros.smc=air71-range"));
#endif
    if(cmdline_has_token(cmdline,"srvros.capture-write-timing=on")) {
        console_printf("capture-write-timing: enabled=%s capacity=8\n",process_capture_write_timing_enable()?"yes":"NO");
        console_printf("launch-trace: enabled=%s\n",scheduler_launch_trace_enable()?"yes":"NO");
        console_printf("sync-timing: enabled=%s capacity=8\n",sync_timing_enable()?"yes":"NO");
    }
    if(startup_journal_requested)startup_checkpoint(3,(init_ready?4u:0u)|(timer_running?8u:0u));
#ifdef SRVROS_PRO112_INTERACTIVE
    if (!home112)
#endif
        if(!map62)workspace_boot(cmdline);
    if(timer_running && !automatic_probe && !automatic_wifi && !usb_radio_capture &&
       !automatic_storage_only && !automatic_storage_wait &&
       !cmdline_has_token(cmdline,"srvros.usb-hotplug=off"))xhci_hotplug_start();
#ifdef SRVROS_INTEL_EDP_BASELINE
    bool edp_retained = false;
#endif
    if(startup_journal_requested)startup_checkpoint(4,(workspace_active()?1u:0u)|(init_ready?4u:0u)|(timer_running?8u:0u));
    if (automatic_probe || automatic_wifi || usb_radio_capture) {
        /* Capture enumeration/setup failures even if firmware left a misleading
         * PS/2-ready flag. This unattended profile must not require typing. */
        xhci_print_boot_diagnostic();
        xhci_print_status();
        xhci_print_input_summary();
    }
    if(intel_display_capture_requested || usb_radio_capture || automatic_audio_listen || automatic_probe || automatic_idle || automatic_aml || automatic_desktop_idle || automatic_battery || automatic_load || automatic_wifi || automatic_storage_only || automatic_storage_wait || automatic_posix || automatic_ap || automatic_hsw || automatic_hfw) {
#if defined(SRVROS_INTEL_GT_HANDOFF_ONLY) || defined(SRVROS_INTEL_GT_PRESENT)
        intel_observation_report(early_stop);
#endif
#ifdef SRVROS_INTEL_GT_DESKTOP
        console_printf("laptop-capture: desktop startup=%s\n",cmdline);
#else
        console_printf("laptop-capture: boot options=%s\n",cmdline);
#endif
        if(wifi_5ghz_prereq)console_write("wifi-5ghz-prereq-progress: common init then read-only MAC/PA/RF selectors; no band/tune/RX/network OUT; warm-state inventory\n");
        bool started=false;
        if(workspace_active()) {
#ifdef SRVROS_AIR61_DESKTOP
            if(air61_session)started=workspace_log_start_present_home(air61_recent);
            else if(air61_home)started=workspace_log_start_present_capture(air61_recent);
            else if(air61_sustained)started=workspace_log_start_large_capture();
            else
#endif
            /* Preserve startup and mount receipts through three minutes idle
             * or three guided phases of up to two minutes each. */
            if(!automatic_wifi_firmware && home_desktop_battery && !home_work_battery)
                started=home_transitions_battery ? workspace_log_start_full_capture() : workspace_log_start_large_capture();
            else if(!automatic_wifi_firmware)started=workspace_log_start();
            else if((wifi_stack5_trial || wifi_early5_trial) && wifi_5ghz_prereq && cmdline_has_token(cmdline,"srvros.wifi-held-channel=1") && (wifi_early5_trial || cmdline_has_token(cmdline,"srvros.wifi-cal5-cleanup=1")))started=workspace_log_start_cal5_capture();
            else if(wifi_5ghz_prereq && cmdline_has_token(cmdline,"srvros.wifi-held-channel=1"))started=workspace_log_start_radio_capture();
            else if(wifi_5ghz_prereq || cmdline_has_token(cmdline,"srvros.wifi-channel-bbp=1"))started=workspace_log_start_extended_capture();
            else if(cmdline_has_token(cmdline,"srvros.wifi-channel-probe=1"))started=workspace_log_start_full_capture();
            else if(cmdline_has_token(cmdline,"srvros.wifi-rf-bank5=1") || cmdline_has_token(cmdline,"srvros.wifi-rf-bank6=1") || cmdline_has_token(cmdline,"srvros.wifi-rf-vga=1") || cmdline_has_token(cmdline,"srvros.wifi-rf-g20=1") || cmdline_has_token(cmdline,"srvros.wifi-rf-trim=1") || cmdline_has_token(cmdline,"srvros.wifi-rf-cal=1") || cmdline_has_token(cmdline,"srvros.wifi-rf-wait=1") || cmdline_has_token(cmdline,"srvros.wifi-path=1") || cmdline_has_token(cmdline,"srvros.wifi-channel-state=1") || cmdline_has_token(cmdline,"srvros.wifi-channel-observe=1"))started=workspace_log_start_large_capture();
            else if(intel_display_capture_requested) started=workspace_log_start();
            else started=workspace_log_start_capture();
        }
        if(started) console_write("laptop-capture: diagnostics collected; physical input acceptance remains pending\n");
        uint64_t startup_flags=0;
        if(startup_journal_requested) {
            startup_flags=(workspace_active()?1u:0u)|(started?2u:0u)|(init_ready?4u:0u)|(timer_running?8u:0u);
            startup_checkpoint(5,startup_flags);
            if(!startup_journal_admitted && !started) {
                console_write("Startup diagnostic: neither persistent destination admitted. Return to Ubuntu manually; the armed empty file records this incomplete attempt.\n");
                console_sync();halt_forever();
            }
        }
        if(startup_diagnostic) {
            uint64_t flags=startup_flags;
            bool saved=started && workspace_log_stop();
            bool unmounted=workspace_active() && workspace_unmount();
            flags|=(saved?16u:0u)|(unmounted?32u:0u);
            console_printf("startup-diagnostic: independent=%u workspace=%u logger=%u saved=%u unmounted=%u firmware_attempted=0\n",
                (uint64_t)startup_journal_admitted,flags&1u,(flags>>1)&1u,(uint64_t)saved,(uint64_t)unmounted);
            if(!startup_journal_admitted && !(saved && unmounted)) {
                console_write("Startup diagnostic: USB save or unmount failed. Return to Ubuntu manually; available files will be collected.\n");
                console_sync();halt_forever();
            }
            startup_checkpoint(6,flags);
            console_write("Startup diagnostic complete. Persistent results saved. Returning to Ubuntu.\n");
            startup_checkpoint(7,flags);
            if(startup_journal_admitted && !startup_journal_close()){console_sync();halt_forever();}
            console_sync();timer_delay_us(250000);arch_reboot_unattended();arch_reboot();
            halt_forever();
        }
        bool sampled=!automatic_audio_listen && !automatic_idle && !automatic_aml && !automatic_desktop_idle && !automatic_battery && !automatic_load && !automatic_storage_wait && !automatic_storage_only && !automatic_posix && !automatic_ap && !automatic_hsw && !automatic_hfw;
#ifdef SRVROS_INTEL_GT_EARLY
        /* The observer records a clean release even for a refused seed.
         * Only the scanout receipt can attest to a completed flip. */
        sampled=started && early_returned;
#ifdef SRVROS_AIR71_RC6_IDLE
        if(paired_ready)sampled=sampled && paired_pass;
#endif
#if defined(SRVROS_INTEL_GT_DESKTOP) && !defined(SRVROS_AIR_DESKTOP)
        /* A normal desktop process, with the capture profile's USB save
         * and automatic return. Never start it on an unqualified fallback. */
        if (sampled && desktop_reserved) {
            boot_set_framebuffer_quiet(false);
            bool input_ready=desktop_input_ready();
            uint64_t motion_before=desktop_pad.pointer_motion;
            console_write(input_ready ?
                "Air desktop: move a window. Control + Option + Escape also exits.\n" :
                "Air desktop: trackpad unavailable. Saving diagnostics and returning to Ubuntu.\n");
            console_sync();
            sampled=intel_air_desktop_open(framebuffer_request.response->framebuffers[0]);
            if (sampled) {
                bool exited=input_ready && process_run_elf_args("/fat/bin/deskd","--presentation-trial");
                sampled=intel_air_desktop_close() && exited;
                bool input_after=desktop_input_ready();
                xhci_print_input_summary();
                intel_observation_report(early_stop);
                console_printf("intel-desktop-input: ready=%u after=%u slot=%u motion_before=%u motion_after=%u errors=%u malformed=%u\n",
                    (uint64_t)input_ready,(uint64_t)input_after,(uint64_t)desktop_pad.slot,motion_before,
                    desktop_pad.pointer_motion,desktop_pad.errors,desktop_pad.malformed);
                console_printf("intel-desktop-process: process_exited=%u\n",(uint64_t)exited);
            }
        } else sampled=false;
        /* Keep the release identity in the exit log even after a long session. */
        console_printf("laptop-capture: boot options=%s\n",cmdline);
        intel_air_desktop_report();
#endif
#else
        if(intel_display_capture_requested) {
            sampled=intel_display_probe_report();
            bool backing_ok=intel_display_backing_probe_report();sampled=sampled && backing_ok;
            if(cmdline_has_token(cmdline,"srvros.intel-memory=backing") || cmdline_has_token(cmdline,"srvros.intel-memory=fixture")) {
                struct limine_framebuffer_response *r=framebuffer_request.response;
                console_write("intel-memory: saving prerequisite checkpoint before private allocation\n");
                bool checkpoint=started && workspace_log_pause();
                if(checkpoint)console_write("intel-memory: preflight checkpoint saved\n");
                else console_write("intel-memory: checkpoint failed; allocation refused\n");
                bool memory_ok=checkpoint && intel_memory_trial(r && r->framebuffer_count && r->framebuffers?r->framebuffers[0]:NULL,cmdline);
                /* Fixture identity refusal is expected; native keeps its full
                 * actual display/backing observation prerequisites. */
                sampled=cmdline_has_token(cmdline,"srvros.intel-memory=fixture")?memory_ok:(sampled && memory_ok);
            }
            bool dma_ok=intel_dma_probe_report();sampled=sampled && dma_ok;
            bool cache_ok=intel_cache_probe_report();sampled=sampled && cache_ok;
#ifdef SRVROS_INTEL_EDP_BASELINE
            const bool span_drain = cmdline_has_token(cmdline, "srvros.intel-edp-handoff=drain");
#ifdef SRVROS_INTEL_EDP_ALIAS_FLIP
            if (cmdline_has_token(cmdline, "srvros.intel-edp-handoff=flip")) {
                console_write("intel-edp-alias-flip: four automatic vblank round trips. No input, volume 1%.\n"
                              "intel-edp-alias-flip: first checking the lower aperture for aliases to an unused RAM extent.\n"
                              "intel-edp-alias-flip: existing upper-GGTT framebuffer aliases, no GGTT or pixel writes.\n"
                              "intel-edp-alias-flip: saved safe outcomes return to Ubuntu. If unchanged 60s, photograph and restart manually.\n");
                if (edp_alias_flip_recipe(cmdline) && started && workspace_log_pause()) {
                    bool flip_ok = intel_edp_alias_flip_probe(&edp_retained);
                    sampled = sampled && cache_ok && flip_ok;
                } else {
                    console_write("intel-edp-baseline: checkpoint unavailable; no trial\n");
                    sampled = false;
                }
            } else
#endif
#ifdef SRVROS_INTEL_PEER_DMA
            if (peer_dma_capture) {
                bool checkpoint = started && workspace_log_pause();
                console_write(checkpoint ? "intel-peer-boot: pre-driver checkpoint saved\n" :
                    "intel-peer-boot: checkpoint unavailable; automatic return withheld\n");
                sampled = sampled && checkpoint && cache_ok && peer_dma_result > 0;
                if (peer_dma_color && sampled) {
                    console_write("intel-peer-boot: measuring blue twice on the original screen. Automatic return.\n");
                    sampled = intel_peer_color_probe(&edp_retained);
                }
            } else
#endif
            if (span_drain || cmdline_has_token(cmdline, "srvros.intel-edp-handoff=one")) {
                console_write("intel-edp-span-handoff: checking one existing 6 MiB mapping while the original panel stays on. No GPU writes. Automatic, volume 1%.\n"
                              "intel-edp-span-handoff: saved outcomes return to Ubuntu. If unchanged 60s, photograph and restart manually.\n");
                if (span_drain)
                    console_write("intel-edp-span-drain: holding PCI bus mastering off for a graphics-remapper drain while Pipe A stays live. No input needed.\n");
                if (edp_span_handoff_recipe(cmdline,span_drain) && started && workspace_log_pause()) {
                    bool handoff_ok = intel_edp_span_handoff_probe(&edp_retained,span_drain);
                    sampled = sampled && cache_ok && handoff_ok;
                } else {
                    console_write("intel-edp-baseline: checkpoint unavailable; no trial\n");
                    sampled = false;
                }
            } else if (cmdline_has_token(cmdline, "srvros.intel-edp-baseline=on")) {
                bool display_cycle = cmdline_has_token(cmdline, "srvros.intel-edp-cycle=on");
                bool dark_well = display_cycle && cmdline_has_token(cmdline, "srvros.intel-edp-flr=dark-well");
                bool pci_hold = display_cycle && cmdline_has_token(cmdline, "srvros.intel-edp-flr=pci-hold");
                bool dark_pwm = display_cycle && cmdline_has_token(cmdline, "srvros.intel-edp-flr=dark-pwm");
                bool dark_pps = display_cycle && cmdline_has_token(cmdline, "srvros.intel-edp-flr=dark-pps");
                bool live_ggtt = edp_live_ggtt_recipe(cmdline);
                bool flr_preflight = dark_well || pci_hold || dark_pwm || dark_pps ||
                    (display_cycle && cmdline_has_token(cmdline, "srvros.intel-edp-flr=preflight"));
                if (flr_preflight)
                    console_write("intel-edp-flr: checking copied framebuffer and PCI state through a display-only cycle. No PCI reset.\n");
                if (dark_well)
                    console_write("intel-edp-dark-well: release/reclaim driver well request while the panel is off.\n");
                if (pci_hold)
                    console_write("intel-edp-pci-hold: census GGTT while the panel is dark and PCI bus mastering is off. No reset or PTE writes. Automatic, volume 1%.\n");
                if (dark_pwm)
                    console_write("intel-edp-pwm: restore the captured backlight PWM with the panel off.\n");
                if (dark_pps)
                    console_write("intel-edp-pps: wait for the off-cycle timer and restore the panel timing words.\n");
                if (live_ggtt)
                    console_write("intel-edp-live-ggtt: checking render mappings and display readers with candidate memory guarded. Original panel stays on. No reset or PTE writes. Automatic, volume 1%.\n");
                console_write(display_cycle
                    ? "intel-edp-cycle: automatic display shutdown and restore, silent, volume 1%, no input.\n"
                      "intel-edp-cycle: the screen goes dark. If still dark or unchanged after 60s, restart manually.\n"
                    : "intel-edp-baseline: automatic PHY/backing/CRC trial, silent, no input.\n"
                      "intel-edp-baseline: saved outcomes return to Ubuntu. If unchanged 60s, photograph and restart manually.\n");
                if (started && workspace_log_pause()) {
                    bool baseline_ok = intel_edp_baseline_probe(&edp_retained, display_cycle, flr_preflight,
                                                                dark_well, pci_hold, dark_pwm, dark_pps, live_ggtt);
                    sampled = sampled && cache_ok && baseline_ok;
                } else {
                    console_write("intel-edp-baseline: checkpoint unavailable; no trial\n");
                    sampled = false;
                }
            }
#endif
            if(cmdline_has_token(cmdline,"srvros.intel-window=read-only")){bool window_ok=intel_ggtt_window_probe_report();sampled=sampled && window_ok;}
            if(cmdline_has_token(cmdline,"srvros.intel-stolen=read-only")) {
                console_write("intel-stolen: automatic read-only layout census; silent, no input. Saved/unmounted outcomes return to Ubuntu.\n"
                    "intel-stolen: unchanged60s means photograph and restart manually; no GPU write or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-scanout=range-observation"))
                    console_write("intel-scanout: checking CPU aperture exclusion during active scanout. No GPU mapping change.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-scanout=submission-guard"))
                    console_write("intel-scanout: sampling wireless capture before and after the slot loan. Seven programming pages blocked during the loan. Panel stays active. No input.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-scanout=firmware-import"))
                    console_write("intel-scanout: reserving firmware spans and borrowing one page. Panel stays active. No input.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-scanout=private-range"))
                    console_write("intel-scanout: checking framebuffer space inside and above the CPU aperture. Panel stays on. No input needed.\n");
                bool checkpoint=started && workspace_log_pause();
                bool stolen_ok=checkpoint && intel_stolen_probe_report(cmdline);sampled=sampled && stolen_ok;
                if(!checkpoint)console_write("intel-stolen: checkpoint failed; census refused\n");
                if(intel_stolen_probe_retained()) {
                    console_write("intel-stolen: HALTED retained CPU alias/exclusion; restart manually\n");
                    halt_forever();
                }
            }
            if(cmdline_has_token(cmdline,"srvros.intel-handoff=qualify")){bool handoff_ok=started && intel_handoff_probe_report();sampled=sampled && handoff_ok;}
            if(cmdline_has_token(cmdline,"srvros.intel-gt-preflight=read-only")){bool gt_ok=started && intel_gt_preflight_probe_report();sampled=sampled && gt_ok;}
            if(cmdline_has_token(cmdline,"srvros.intel-firmware=read-only")){bool fw_ok=started && intel_gt_firmware_probe_report();sampled=sampled && fw_ok;}
            if(cmdline_has_token(cmdline,"srvros.intel-wake=trial")) {
                bool held_reset=cmdline_has_token(cmdline,"srvros.intel-bcs-reset=held-blitter-only");
#if defined(SRVROS_INTEL_GPU_HOLD) && !defined(SRVROS_INTEL_ENTRY_REQUESTER)
                if(cmdline_has_token(cmdline,"srvros.intel-gpu-requester=hold"))console_write("intel-gpu-hold: automatic original-source PCI requester inhibit, pending-drain and exact restoration. No input needed. Saved safe outcomes return to Ubuntu; uncertainty halts.\n");
#endif
#ifdef SRVROS_INTEL_GT_BOOTSTRAP_NATIVE
                console_write("intel-bootstrap: automatic full-GT reset/fence restore/new epoch; no input. Volume1%. Safe saved completion returns to Ubuntu; retained failure halts. If this screen stops, photograph and restart manually.\n");
#elif defined(SRVROS_INTEL_VTD_DRAIN)
#ifdef SRVROS_INTEL_GGTT_NATIVE
#ifdef SRVROS_INTEL_COMMAND_OWNERSHIP
                console_write("intel-provider-trial: automatic paired native DMA/cache/display/PTE admission dry run under original hold. No GPU grant or input. Safe saved completion returns to Ubuntu; uncertainty halts. Volume1%.\n");
#endif
                console_write("intel-ggtt: automatic original-held remapper drain and System Agent invalidation/verified return; no PTE stores. Budget150/300/400/500ms. No input. Safe saved outcomes return; uncertainty halts.\n");
#else
                console_write("intel-vtd: automatic full audit and one disabled-state memory drain; preparation/return budget=150ms. No input. Safe saved outcomes return; uncertainty halts.\n");
#endif
#elif defined(SRVROS_INTEL_SOURCE_AUDIT)
                console_write("intel-source-audit: automatic; no input; saved return; unsafe halt.\n");
#elif defined(SRVROS_INTEL_SOURCE_ENGINES)
                console_write("intel-engines-hold: automatic original-source five-engine ready hold inside inhibited requester; no input. Original deadlines; no GPU memory grant. Safe saved outcomes return; uncertainty halts.\n");
#elif defined(SRVROS_INTEL_SOURCE_REQUESTER)
                console_write("intel-requester: automatic original-source PCI hold with inhibited child; no input. Same deadlines; no GPU mapping. Safe saved outcomes return; uncertainty halts.\n");
#elif defined(SRVROS_INTEL_SOURCE_TRANSFER)
                console_write("intel-transfer: automatic original-source address-owner lifetime; no input. Missing hardware assurances refuse transfer. Same deadlines; safe saved outcomes return; uncertainty halts.\n");
#elif defined(SRVROS_INTEL_STARTUP_BUFFERS)
                console_write("intel-source: automatic original live post-reset GGTT binding; no input. Same deadlines; no new stores or memory grant. Safe saved outcomes return; uncertainty halts.\n");
#elif defined(SRVROS_INTEL_STARTUP_SOURCE)
                console_write("intel-source: automatic original live post-reset GGTT binding; no input. Same deadlines; no new stores or memory grant. Safe saved outcomes return; uncertainty halts.\n");
#elif defined(SRVROS_INTEL_NONZERO_SOURCE)
                console_write("intel-source: automatic original live post-reset GGTT binding; no input. Same deadlines; no new stores or memory grant. Safe saved outcomes return; uncertainty halts.\n");
#elif defined(SRVROS_INTEL_NONZERO_RESET)
                console_write("intel-nonzero: automatic original nonzero entry/reset/preservation; no input. Safe saved outcomes return; uncertainty halts. No memory grant.\n");
#elif defined(SRVROS_INTEL_ENTRY_REQUESTER)
                console_write("intel-entry-requester: automatic same-owner entry/reset and Command7->3->7 restoration; no input. Safe saved outcomes return; uncertainty halts. No memory grant.\n");
#endif
#ifndef SRVROS_INTEL_ENTRY_REQUESTER
                if(cmdline_has_token(cmdline,"srvros.intel-ring=reset-v1"))console_write("intel-reset: automatic original-owner entry/reset; no input needed. Only zero geometry may reset. Safe saved outcomes return; uncertainty halts. No memory grant.\n");
#endif
                if(cmdline_has_token(cmdline,"srvros.intel-ring=entry-v1"))console_write("intel-ring-entry: automatic state-aware original-owner entry; no input needed. Enabled shutdown and already-disabled observation are reported separately. Safe saved outcomes return; uncertainty halts. No reset or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-ring=handoff-v1"))console_write("intel-ring: automatic original-owner enabled-ring transition; no input needed. Safe saved outcomes return; retained uncertainty halts. No reset or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-admission=disabled-bcs-v1"))console_write("intel-compose: automatic original-owner disabled BCS observation, then existing reset admission. No input needed; safe saved outcomes return; retained uncertainty halts. No enabled shutdown or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-joint=hda-claim"))console_write("intel-joint: automatic HDA inhibit, original GPU claim and restoration. No input needed. Safe saved outcomes return to Ubuntu; retained uncertainty halts visibly.\n");
                else if(cmdline_has_token(cmdline,"srvros.intel-rehold=request-cancel"))console_write("intel-rehold: automatic post-reset BCS re-arm, original-entry child, restore and preservation. No input needed, no PTE write or memory grant. Safe saved outcomes return to Ubuntu; retained uncertainty halts visibly.\n");
                else if(cmdline_has_token(cmdline,"srvros.intel-interval=read-only"))console_write("intel-interval: automatic original GGTT entry capture inside held reset, then preservation. No input needed, no PTE writes or memory grant. Safe saved outcomes return to Ubuntu; uncertainty halts visibly.\n");
                else if(held_reset)console_write("intel-held-reset: automatic five-engine hold, PCI capture, BCS8 reset and preservation; no input needed. Safe saved outcomes return to Ubuntu; uncertain state halts visibly.\n");
                if(!held_reset && cmdline_has_token(cmdline,"srvros.intel-held-requester=read-only"))console_write("intel-held-requester: automatic PCI AF capture under maintained five-engine preparation; no input needed, no reset or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-requester=read-only"))console_write("intel-requester: automatic read-only PCI AF requester capture; no input needed, no BME/FLR/reset or memory grant.\n");
                if(!held_reset && cmdline_has_token(cmdline,"srvros.intel-engines-prepare=request-cancel"))console_write("intel-prepare: automatic five-engine prepare, hold and cancellation; no input needed, no reset or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-takeover=preflight"))console_write("intel-takeover: automatic read-only reset-control prerequisites; no input needed, no reset or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-hda-bcs=joint-owner-v1"))console_write("intel-hda-bcs: automatic original-owner HDA inhibit, BCS shutdown and preservation, then HDA restore. No input needed. Safe saved outcomes return to Ubuntu; retained uncertainty halts visibly.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-shutdown=qualify"))console_write("intel-shutdown: automatic idle blitter shutdown and fresh engine/reader checks; no input needed, no reset or memory grant. Unsafe state requires manual restart.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-bcs-reset=blitter-only"))console_write("intel-bcs: automatic BCS-only reset with preservation; no input needed. Unsafe state halts here; photograph then restart manually.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-reset-ready=request-cancel"))console_write("intel-reset-ready: automatic bounded BCS request/ready/cancel; no input needed; no actual reset or memory grant.\n");
                if(cmdline_has_token(cmdline,"srvros.intel-completion=read-only"))console_write("intel-completion: automatic engine/flip-wait/cache prerequisites; no input required, no invalidation/reset or memory grant.\n");
                console_write("intel-wake: saving preflight checkpoint; no input needed. If this screen stops, photograph it and restart manually.\n");
                bool checkpoint=started && workspace_log_pause();
                if(checkpoint)console_write("intel-wake: preflight checkpoint saved\n");
                else console_write("intel-wake: checkpoint failed; wake refused\n");
                enum intel_gt_park_mode park_mode=INTEL_GT_PARK_DEFAULT;
                if (cmdline_has_token(cmdline,"srvros.intel-park=rc6-drain-v1"))
                    park_mode=INTEL_GT_PARK_DRAIN;
                else if (cmdline_has_token(cmdline,"srvros.intel-park=rc6-ggtt-v1"))
                    park_mode=INTEL_GT_PARK_UPPER;
                if (park_mode==INTEL_GT_PARK_DRAIN && checkpoint)
                    console_write("intel-wake: checking the RC6 remapper drain and early engine/L3 status with the original panel active. No input or GGTT writes.\n");
                else if (park_mode==INTEL_GT_PARK_UPPER && checkpoint)
                    console_write("intel-wake: sampling an upper GGTT entry during bounded software park with the original panel active. No GGTT writes.\n");
                bool wake_ok=checkpoint && intel_gt_wake_probe_report(park_mode);sampled=sampled && wake_ok;
            }
            if(cmdline_has_token(cmdline,"srvros.intel-hda=read-only")) {
                console_write("intel-hda: saving preflight checkpoint; automatic read-only census, no input needed. Photograph any halt.\n");
                bool checkpoint=started && workspace_log_pause();
                if(checkpoint)console_write("intel-hda: preflight checkpoint saved\n");
                bool hda_ok=checkpoint && intel_display_hda_probe_report();sampled=sampled && hda_ok;
            }
            if(cmdline_has_token(cmdline,"srvros.intel-hda=owner-trial") || cmdline_has_token(cmdline,"srvros.intel-hda=lease-trial")) {
                bool lease=cmdline_has_token(cmdline,"srvros.intel-hda=lease-trial");
                if(cmdline_has_token(cmdline,"srvros.intel-readers=read-only"))console_write("intel-pinned: automatic TXP and three-pipe/stereo audit while HDA inhibited; no input required. Saving results before return.\n");
                console_printf("%s: saving preflight; automatic requester inhibit/restore, no input needed. Uncertain state halts on this screen; photograph it.\n",lease?"intel-hda-lease":"intel-hda-owner");
                bool checkpoint=started && workspace_log_pause();
                if(checkpoint)console_printf("%s: preflight checkpoint saved\n",lease?"intel-hda-lease":"intel-hda-owner");
                bool hda_ok=checkpoint && intel_display_hda_owner_report();sampled=sampled && hda_ok;
            }
            bool fixture=cmdline_has_token(cmdline,"srvros.intel-lifetime=fixture");
            if(fixture || cmdline_has_token(cmdline,"srvros.intel-lifetime=shadow")) {
                struct limine_framebuffer_response *r=framebuffer_request.response;
                bool lifetime=started && init_ready && timer_running && intel_scanout_lifetime_trial(r && r->framebuffer_count && r->framebuffers?r->framebuffers[0]:NULL,fixture);
                sampled=fixture?lifetime:(sampled && lifetime);
            }
        }
#endif
        bool nop_logger_parked=false;
        if(cmdline_has_token(cmdline,"srvros.wifi-nop5=1")) {
            nop_logger_parked=started && return_on_failure && !wifi_desktop_trial && workspace_log_quiesce(5000);
            console_printf("wifi-nop5-log: parked=%u periodic=0\n",(uint64_t)nop_logger_parked);
        }
        bool stream_logger_parked=false;
        if(cmdline_has_token(cmdline,"srvros.wifi-stream5=1")) {
            stream_logger_parked=started && return_on_failure && !wifi_desktop_trial && workspace_log_quiesce(5000);
            console_printf("wifi-stream5-log: parked=%u periodic=0\n",(uint64_t)stream_logger_parked);
        }
        bool wifi_rx_compare5_requested=cmdline_has_token(cmdline,"srvros.wifi-early5-timing=early") ||
            cmdline_has_token(cmdline,"srvros.wifi-early5-timing=late");
        bool wifi_rx_compare5_parked=false;
        if(wifi_rx_compare5_requested) {
            wifi_rx_compare5_parked=wifi_early5_trial && started && return_on_failure &&
                !wifi_desktop_trial && workspace_log_quiesce(5000);
            console_printf("wifi-rx-compare5-log: version=1 parked=%u periodic=0 before_mac=%u\n",
                (uint64_t)wifi_rx_compare5_parked,
                (uint64_t)cmdline_has_token(cmdline,"srvros.wifi-early5-timing=early"));
        }
        bool wifi_log_isolation=cmdline_has_token(cmdline,"srvros.wifi-log-isolation=1");
        bool wifi_log_parked=false;
        if(wifi_log_isolation) {
            wifi_log_parked=wifi_desktop_trial && automatic_wifi_firmware &&
                cmdline_has_token(cmdline,"srvros.wifi-scan-batch=1") && return_on_failure &&
                started && init_ready && timer_running && workspace_log_begin_wifi_capture();
            console_printf("wifi-ui-log: isolation_required=1 parked=%u\n",(uint64_t)wifi_log_parked);
        }
        if(automatic_wifi) {
            xhci_print_status();
            bool wifi_reconnect5_capture_attempted=false;
            bool http_prepared=!wifi_http5_requested && !wifi_http_reconnect5_requested;
            if(wifi_http5_requested)http_prepared=wifi_http5_trial && started && init_ready && timer_running &&
                stream_logger_parked && xhci_wifi_http5_prepare();
            if(wifi_http_reconnect5_requested)http_prepared=wifi_http_reconnect5_trial && started && init_ready && timer_running &&
                stream_logger_parked && xhci_wifi_http_reconnect5_prepare();
            sampled=http_prepared && (!wifi_reconnect5_requested || wifi_reconnect5_trial) &&
                (!wifi_desktop_owner_requested || wifi_desktop_owner_trial) && xhci_wifi_identity_ready();
            if(automatic_wifi_firmware) {
                const struct initramfs_file *firmware=initramfs_find("/firmware/mt7610e.bin");
                if(!wifi_capture_band_ok)console_write("wifi-band-policy: profile=7392:a711 supported=5GHz requested=2.4GHz result=refused\n");
                sampled=(!wifi_early5_requested || wifi_early5_trial) &&
                    (!wifi_rx_compare5_requested || wifi_rx_compare5_parked) && wifi_capture_band_ok && started && init_ready && timer_running && sampled &&
                    (!wifi_log_isolation || wifi_log_parked) && xhci_wifi_capture_firmware(firmware?firmware->data:0,firmware?firmware->size:0);
                if(sampled && cmdline_has_token(cmdline,"srvros.wifi-cal5-cleanup=1"))
                    sampled=wifi_stack5_trial && return_on_failure && !wifi_desktop_trial &&
                        cmdline_has_token(cmdline,"srvros.wifi-cal5=1") && xhci_wifi_cal5_cleanup_enable();
                if(sampled && cmdline_has_token(cmdline,"srvros.wifi-cal5-prime=1"))
                    sampled=(wifi_http_reconnect5_trial || wifi_desktop_owner_trial) &&
                        stream_logger_parked && xhci_wifi_cal5_prime_enable();
                if(sampled && cmdline_has_token(cmdline,"srvros.wifi-survey5=1"))
                    sampled=(wifi_http_reconnect5_trial || wifi_desktop_owner_trial) && stream_logger_parked &&
                        cmdline_has_token(cmdline,"srvros.wifi-cal5-prime=1") && xhci_wifi_cal5_survey_enable();
                if(sampled && cmdline_has_token(cmdline,"srvros.wifi-first-auth5=1"))
                    sampled=(wifi_http_reconnect5_trial || wifi_desktop_owner_trial) && stream_logger_parked &&
                        cmdline_has_token(cmdline,"srvros.wifi-survey5=1") && xhci_wifi_join5_radio_enable();
                if(sampled && cmdline_has_token(cmdline,"srvros.wifi-bbp-table=1"))
                    sampled=(!wifi_desktop_owner_requested || wifi_desktop_owner_trial) && (!wifi_early5_requested || wifi_early5_trial) && (!wifi_rx_compare5_requested || wifi_rx_compare5_parked) && (!wifi_http_reconnect5_requested || wifi_http_reconnect5_trial) && (!cmdline_has_token(cmdline,"srvros.wifi-stack5=1") || (wifi_stack5_trial && !cmdline_has_token(cmdline,"srvros.wifi-stream5-dhcp=1"))) && (!wifi_reconnect5_requested || wifi_reconnect5_trial) && (!cmdline_has_token(cmdline,"srvros.wifi-nop5=1") || (nop_logger_parked && cmdline_has_token(cmdline,"srvros.wifi-tx5-owner=1") && return_on_failure && !wifi_desktop_trial && !cmdline_has_token(cmdline,"srvros.wifi-join5=1") && !cmdline_has_token(cmdline,"srvros.wifi-eapol5=1") && !cmdline_has_token(cmdline,"srvros.wifi-wpa5=1") && !cmdline_has_token(cmdline,"srvros.wifi-data5=1") && !cmdline_has_token(cmdline,"srvros.wifi-provider5=1") && !cmdline_has_token(cmdline,"srvros.wifi-reuse5=1"))) && (!cmdline_has_token(cmdline,"srvros.wifi-stream5-dhcp=1") || cmdline_has_token(cmdline,"srvros.wifi-stream5=1")) && (!cmdline_has_token(cmdline,"srvros.wifi-stream5=1") || (stream_logger_parked && return_on_failure && !wifi_desktop_trial && cmdline_has_token(cmdline,"srvros.wifi-eapol5=1") && !cmdline_has_token(cmdline,"srvros.wifi-wpa5=1") && !cmdline_has_token(cmdline,"srvros.wifi-data5=1") && !cmdline_has_token(cmdline,"srvros.wifi-provider5=1") && !cmdline_has_token(cmdline,"srvros.wifi-reuse5=1") && !cmdline_has_token(cmdline,"srvros.wifi-nop5=1"))) && (!cmdline_has_token(cmdline,"srvros.wifi-reuse5=1") || (wifi_provider_trial && cmdline_has_token(cmdline,"srvros.wifi-provider5=1"))) && (!cmdline_has_token(cmdline,"srvros.wifi-provider5=1") || wifi_provider_trial) && (!cmdline_has_token(cmdline,"srvros.wifi-data5=1") || (cmdline_has_token(cmdline,"srvros.wifi-wpa5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-wpa5=1") || (cmdline_has_token(cmdline,"srvros.wifi-eapol5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-eapol5=1") || (cmdline_has_token(cmdline,"srvros.wifi-join5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-join5=1") || (cmdline_has_token(cmdline,"srvros.wifi-tx5-owner=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-tx5-owner=1") || (cmdline_has_token(cmdline,"srvros.wifi-peer5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-peer5=1") || (cmdline_has_token(cmdline,"srvros.wifi-handoff5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-handoff5=1") || (cmdline_has_token(cmdline,"srvros.wifi-power5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-power5=1") || (cmdline_has_token(cmdline,"srvros.wifi-discovery5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-discovery5=1") || (cmdline_has_token(cmdline,"srvros.wifi-cal5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-cal5=1") || (cmdline_has_token(cmdline,"srvros.wifi-channel-vco5=1") && return_on_failure && !wifi_desktop_trial)) && (!cmdline_has_token(cmdline,"srvros.wifi-channel-vco5=1") || cmdline_has_token(cmdline,"srvros.wifi-vco5=1")) && (!cmdline_has_token(cmdline,"srvros.wifi-vco5=1") || cmdline_has_token(cmdline,"srvros.wifi-dac5=1")) && (!cmdline_has_token(cmdline,"srvros.wifi-dac5=1") || cmdline_has_token(cmdline,"srvros.wifi-trim5-channel=1")) && (!cmdline_has_token(cmdline,"srvros.wifi-trim5-channel=1") || cmdline_has_token(cmdline,"srvros.wifi-held-channel=1")) && (!cmdline_has_token(cmdline,"srvros.wifi-held-channel=1") || (wifi_5ghz_prereq && cmdline_has_token(cmdline,"srvros.wifi-5ghz-band=1") && cmdline_has_token(cmdline,"srvros.wifi-5ghz-channel=1") && cmdline_has_token(cmdline,"srvros.wifi-a20-cycle=1") && cmdline_has_token(cmdline,"srvros.wifi-frontend=1") && cmdline_has_token(cmdline,"srvros.wifi-pa5-cycle=1") && cmdline_has_token(cmdline,"srvros.wifi-bbp5-cycle=1"))) && (wifi_5ghz_prereq?(return_on_failure && !wifi_desktop_trial && (cmdline_has_token(cmdline,"srvros.wifi-5ghz-channel=1")?(cmdline_has_token(cmdline,"srvros.wifi-5ghz-band=1") && (cmdline_has_token(cmdline,"srvros.wifi-a20-cycle=1")?(!cmdline_has_token(cmdline,"srvros.wifi-a20-inventory=1") && (cmdline_has_token(cmdline,"srvros.wifi-frontend=1")?(cmdline_has_token(cmdline,"srvros.wifi-pa5-cycle=1")?(cmdline_has_token(cmdline,"srvros.wifi-bbp5-cycle=1")?(cmdline_has_token(cmdline,"srvros.wifi-held-channel=1")?(cmdline_has_token(cmdline,"srvros.wifi-trim5-channel=1")?(cmdline_has_token(cmdline,"srvros.wifi-dac5=1")?(cmdline_has_token(cmdline,"srvros.wifi-vco5=1")?(cmdline_has_token(cmdline,"srvros.wifi-channel-vco5=1")?(cmdline_has_token(cmdline,"srvros.wifi-cal5=1")?(cmdline_has_token(cmdline,"srvros.wifi-discovery5=1")?(cmdline_has_token(cmdline,"srvros.wifi-power5=1")?(cmdline_has_token(cmdline,"srvros.wifi-handoff5=1")?(cmdline_has_token(cmdline,"srvros.wifi-peer5=1")?(cmdline_has_token(cmdline,"srvros.wifi-data5=1")?(wifi_provider_trial?(cmdline_has_token(cmdline,"srvros.wifi-reuse5=1")?xhci_wifi_capture_reuse5():xhci_wifi_capture_provider5()):xhci_wifi_capture_data5()):cmdline_has_token(cmdline,"srvros.wifi-stream5=1")?(cmdline_has_token(cmdline,"srvros.wifi-stack5=1")?(wifi_reconnect5_trial?(wifi_reconnect5_capture_attempted=true,wifi_http_reconnect5_trial?xhci_wifi_capture_http_reconnect5():xhci_wifi_capture_reconnect5_probe()):wifi_http5_trial?xhci_wifi_capture_http5():(wifi_desktop_owner_trial?(wifi_desktop_active_remove_trial?xhci_wifi_capture_desktop_active_remove5(&wifi_desktop,wifi_desktop_launch,wifi_desktop_running):wifi_desktop_replug_trial?xhci_wifi_capture_desktop_replug5(&wifi_desktop,wifi_desktop_launch,wifi_desktop_running,workspace_log_wifi_replug_checkpoint):wifi_desktop_reattach_trial?xhci_wifi_capture_desktop_reattach5(&wifi_desktop,wifi_desktop_launch,wifi_desktop_running):wifi_desktop_reconnect_trial?xhci_wifi_capture_desktop_reconnect5(&wifi_desktop,wifi_desktop_launch,wifi_desktop_running):xhci_wifi_capture_desktop5(&wifi_desktop,wifi_desktop_launch,wifi_desktop_running)):xhci_wifi_capture_stack5_probe())):cmdline_has_token(cmdline,"srvros.wifi-stream5-dhcp=1")?xhci_wifi_capture_stream5_dhcp():xhci_wifi_capture_stream5()):cmdline_has_token(cmdline,"srvros.wifi-wpa5=1")?xhci_wifi_capture_wpa5():cmdline_has_token(cmdline,"srvros.wifi-eapol5=1")?xhci_wifi_capture_eapol5():cmdline_has_token(cmdline,"srvros.wifi-join5=1")?xhci_wifi_capture_join5():cmdline_has_token(cmdline,"srvros.wifi-tx5-owner=1")?(cmdline_has_token(cmdline,"srvros.wifi-nop5=1")?xhci_wifi_capture_nop5():xhci_wifi_capture_tx5()):xhci_wifi_capture_peer5()):xhci_wifi_capture_handoff5()):xhci_wifi_capture_power5()):xhci_wifi_capture_discovery5()):(wifi_early5_trial?(cmdline_has_token(cmdline,"srvros.wifi-early5-timing=early")?xhci_wifi_capture_rx_compare5_early():cmdline_has_token(cmdline,"srvros.wifi-early5-timing=late")?xhci_wifi_capture_rx_compare5_late():xhci_wifi_capture_early5()):xhci_wifi_capture_cal5())):xhci_wifi_capture_channel_vco5()):xhci_wifi_capture_vco5()):xhci_wifi_capture_dac5()):xhci_wifi_capture_trim5_channel()):xhci_wifi_capture_held_channel()):xhci_wifi_capture_bbp5_cycle()):xhci_wifi_capture_pa5_cycle()):xhci_wifi_capture_frontend()):xhci_wifi_capture_a20_cycle())):cmdline_has_token(cmdline,"srvros.wifi-a20-inventory=1")?xhci_wifi_capture_a20_inventory():xhci_wifi_capture_5ghz_channel())):cmdline_has_token(cmdline,"srvros.wifi-5ghz-band=1")?xhci_wifi_capture_5ghz_band():xhci_wifi_capture_5ghz_prereq())):wifi_channel_diagnosis?(wifi_desktop_trial && wifi_log_isolation && return_on_failure && cmdline_has_token(cmdline,"srvros.wifi-desktop-empty=1") && cmdline_has_token(cmdline,"srvros.trackpad=gestures") && cmdline_has_token(cmdline,"srvros.wifi-scan-batch=1") && xhci_wifi_capture_scan_channel_diagnosis()):cmdline_has_token(cmdline,"srvros.wifi-scan-batch=1")?xhci_wifi_capture_scan_batch():cmdline_has_token(cmdline,"srvros.wifi-scan-retry=1")?xhci_wifi_capture_scan_retry():cmdline_has_token(cmdline,"srvros.wifi-scan=1")?xhci_wifi_capture_scan():cmdline_has_token(cmdline,"srvros.wifi-channel-receive=1")?xhci_wifi_capture_channel_receive():cmdline_has_token(cmdline,"srvros.wifi-channel-tune=1")?xhci_wifi_capture_channel_tune():cmdline_has_token(cmdline,"srvros.wifi-channel-preview=1")?xhci_wifi_capture_channel_preview():cmdline_has_token(cmdline,"srvros.wifi-discovery=1")?xhci_wifi_capture_discovery():cmdline_has_token(cmdline,"srvros.wifi-window-long=1")?xhci_wifi_capture_window_long():cmdline_has_token(cmdline,"srvros.wifi-window=1")?xhci_wifi_capture_window():cmdline_has_token(cmdline,"srvros.wifi-passive=1")?xhci_wifi_capture_passive():cmdline_has_token(cmdline,"srvros.wifi-poweron=1")?xhci_wifi_capture_poweron():cmdline_has_token(cmdline,"srvros.wifi-cal-probe=1")?xhci_wifi_capture_cal_probe():cmdline_has_token(cmdline,"srvros.wifi-mac-cycle=1")?xhci_wifi_capture_mac_cycle():cmdline_has_token(cmdline,"srvros.wifi-rx-lifecycle=1")?xhci_wifi_capture_rx_lifecycle():cmdline_has_token(cmdline,"srvros.wifi-agc-state=1")?xhci_wifi_capture_agc_state():cmdline_has_token(cmdline,"srvros.wifi-post-vco=1")?xhci_wifi_capture_post_vco():cmdline_has_token(cmdline,"srvros.wifi-channel-bbp=1")?xhci_wifi_capture_channel_bbp():cmdline_has_token(cmdline,"srvros.wifi-gain=1")?xhci_wifi_capture_gain():cmdline_has_token(cmdline,"srvros.wifi-post=1")?xhci_wifi_capture_post():cmdline_has_token(cmdline,"srvros.wifi-synth1=1")?xhci_wifi_capture_synth1():cmdline_has_token(cmdline,"srvros.wifi-band2g=1")?xhci_wifi_capture_band2g():cmdline_has_token(cmdline,"srvros.wifi-channel-probe=1")?xhci_wifi_capture_channel_probe():cmdline_has_token(cmdline,"srvros.wifi-bbp20=1")?xhci_wifi_capture_bbp20():cmdline_has_token(cmdline,"srvros.wifi-bw-observe=1")?xhci_wifi_capture_bw_observe():cmdline_has_token(cmdline,"srvros.wifi-usb-cycle=1")?xhci_wifi_capture_usb_cycle():cmdline_has_token(cmdline,"srvros.wifi-vco-ready=1")?xhci_wifi_capture_vco_ready():cmdline_has_token(cmdline,"srvros.wifi-channel-observe=1")?xhci_wifi_capture_channel_observe():cmdline_has_token(cmdline,"srvros.wifi-channel-state=1")?xhci_wifi_capture_channel_state():cmdline_has_token(cmdline,"srvros.wifi-path=1")?xhci_wifi_capture_path():cmdline_has_token(cmdline,"srvros.wifi-rf-wait=1")?xhci_wifi_capture_rf_wait():cmdline_has_token(cmdline,"srvros.wifi-rf-cal=1")?xhci_wifi_capture_rf_cal():cmdline_has_token(cmdline,"srvros.wifi-rf-trim=1")?xhci_wifi_capture_rf_trim():cmdline_has_token(cmdline,"srvros.wifi-rf-g20=1")?xhci_wifi_capture_rf_g20():cmdline_has_token(cmdline,"srvros.wifi-rf-vga=1")?xhci_wifi_capture_rf_vga():cmdline_has_token(cmdline,"srvros.wifi-rf-bank6=1")?xhci_wifi_capture_rf_bank6():cmdline_has_token(cmdline,"srvros.wifi-rf-bank5=1")?xhci_wifi_capture_rf_bank5():cmdline_has_token(cmdline,"srvros.wifi-rf-table=1")?xhci_wifi_capture_rf_table():cmdline_has_token(cmdline,"srvros.wifi-rf-state=1")?xhci_wifi_capture_rf_state():cmdline_has_token(cmdline,"srvros.wifi-rf-write=1")?xhci_wifi_capture_rf_write():cmdline_has_token(cmdline,"srvros.wifi-rf-csr=1")?xhci_wifi_capture_rf_csr():cmdline_has_token(cmdline,"srvros.wifi-rf-six=1")?xhci_wifi_capture_rf_six():cmdline_has_token(cmdline,"srvros.wifi-rf-central=1")?xhci_wifi_capture_rf_central():cmdline_has_token(cmdline,"srvros.wifi-rf-probe=1")?xhci_wifi_capture_rf_probe():cmdline_has_token(cmdline,"srvros.wifi-ant-init=1")?xhci_wifi_capture_ant_init():cmdline_has_token(cmdline,"srvros.wifi-ant-snapshot=1")?xhci_wifi_capture_ant_snapshot():cmdline_has_token(cmdline,"srvros.wifi-mac-board=1")?xhci_wifi_capture_mac_board():cmdline_has_token(cmdline,"srvros.wifi-mac-address-validate=1")?xhci_wifi_capture_mac_address_validate():cmdline_has_token(cmdline,"srvros.wifi-mac-address=1")?xhci_wifi_capture_mac_address():cmdline_has_token(cmdline,"srvros.wifi-efuse-map=1")?xhci_wifi_capture_efuse_map():cmdline_has_token(cmdline,"srvros.wifi-mac-fixed=1")?xhci_wifi_capture_mac_fixed():cmdline_has_token(cmdline,"srvros.wifi-mac-tail=1")?xhci_wifi_capture_mac_tail():cmdline_has_token(cmdline,"srvros.wifi-wcid=1")?xhci_wifi_capture_wcid():cmdline_has_token(cmdline,"srvros.wifi-skey=1")?xhci_wifi_capture_skey():cmdline_has_token(cmdline,"srvros.wifi-dcoc=1")?xhci_wifi_capture_dcoc():cmdline_has_token(cmdline,"srvros.wifi-bbp-switch=1")?xhci_wifi_capture_bbp_switch():cmdline_has_token(cmdline,"srvros.wifi-bbp-after-mac=1")?xhci_wifi_capture_bbp_after_mac():cmdline_has_token(cmdline,"srvros.wifi-mac-ampdu=1")?xhci_wifi_capture_mac_ampdu():cmdline_has_token(cmdline,"srvros.wifi-mac-fce-validate=1")?xhci_wifi_capture_mac_fce_validate():cmdline_has_token(cmdline,"srvros.wifi-mac-fce-observe=1")?xhci_wifi_capture_mac_fce():cmdline_has_token(cmdline,"srvros.wifi-mac-buffer=1")?xhci_wifi_capture_mac_buffer():cmdline_has_token(cmdline,"srvros.wifi-mac-vht=1")?xhci_wifi_capture_mac_vht():cmdline_has_token(cmdline,"srvros.wifi-mac-beacon=1")?xhci_wifi_capture_mac_beacon():cmdline_has_token(cmdline,"srvros.wifi-mac-txsw=1")?xhci_wifi_capture_mac_txsw():cmdline_has_token(cmdline,"srvros.wifi-mac-contention=1")?xhci_wifi_capture_mac_contention():cmdline_has_token(cmdline,"srvros.wifi-mac-protect=1")?xhci_wifi_capture_mac_protect():cmdline_has_token(cmdline,"srvros.wifi-mac-policy-validate=1")?xhci_wifi_capture_mac_policy_validate():cmdline_has_token(cmdline,"srvros.wifi-mac-policy-observe=1")?xhci_wifi_capture_mac_policy_observe():cmdline_has_token(cmdline,"srvros.wifi-mac-policy=1")?xhci_wifi_capture_mac_policy():cmdline_has_token(cmdline,"srvros.wifi-mac-route=1")?xhci_wifi_capture_mac_route():cmdline_has_token(cmdline,"srvros.wifi-mac-raw=1")?xhci_wifi_capture_mac_raw():cmdline_has_token(cmdline,"srvros.wifi-mac-snapshot=1")?xhci_wifi_capture_mac_snapshot():xhci_wifi_capture_bbp_table());
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-clock-pair=1"))
                    sampled=xhci_wifi_capture_clock_pair();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-clock-direct=1"))
                    sampled=xhci_wifi_capture_clock_direct();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-clock=1"))
                    sampled=xhci_wifi_capture_clock();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-direct=1"))
                    sampled=xhci_wifi_capture_txbe_direct();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-access=1"))
                    sampled=xhci_wifi_capture_txbe_access();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-second=1"))
                    sampled=xhci_wifi_capture_txbe_second();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-first=1"))
                    sampled=xhci_wifi_capture_txbe_first();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-observe=1"))
                    sampled=xhci_wifi_capture_txbe_observe();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-next=1"))
                    sampled=xhci_wifi_capture_txbe_next();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-txbe-start=1"))
                    sampled=xhci_wifi_capture_txbe_start();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-rxc-tail=1"))
                    sampled=xhci_wifi_capture_rxc_tail();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-rxc-start=1"))
                    sampled=xhci_wifi_capture_rxc_start();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-agc-tail=1"))
                    sampled=xhci_wifi_capture_agc_tail();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-agc-next=1"))
                    sampled=xhci_wifi_capture_agc_next();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-agc-more=1"))
                    sampled=xhci_wifi_capture_agc_more();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-compact=1"))
                    sampled=xhci_wifi_capture_compact();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-bbp-batch=1"))
                    sampled=xhci_wifi_capture_bbp_batch();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-bbp-agc=1"))
                    sampled=xhci_wifi_capture_bbp_agc();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-bbp-front=1"))
                    sampled=xhci_wifi_capture_bbp_front();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-bbp-core=1"))
                    sampled=xhci_wifi_capture_bbp_core();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-bbp-ready=1"))
                    sampled=xhci_wifi_capture_bbp_ready();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-mac-format=1"))
                    sampled=xhci_wifi_capture_mac_format();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-mac-basics=1"))
                    sampled=xhci_wifi_capture_mac_basics();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-timing-probe=1"))
                    sampled=xhci_wifi_capture_timing_probe();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-pair-probe=1"))
                    sampled=xhci_wifi_capture_pair_probe();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-write-probe=1"))
                    sampled=xhci_wifi_capture_write_probe();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-radio-reset=1"))
                    sampled=xhci_wifi_capture_radio_reset();
                else if(sampled && cmdline_has_token(cmdline,"srvros.wifi-mcu-probe=1"))
                    sampled=xhci_wifi_capture_mcu();
                if(wifi_desktop.pid>0) {
                    if(!xhci_wifi_desktop5_return_safe()) {
                        __asm__ volatile("cli":::"memory");
                        console_set_framebuffer_muted(false);
                        console_clear();
                        console_write("Wi-Fi desktop stopped. USB ownership retained.\n");
                        xhci_wifi_desktop5_print_hold();
                        if(startup_journal_admitted)
                            console_printf("Wi-Fi failure journal saved=%u\n",
                                (uint64_t)startup_journal_checkpoint_held(startup_flags));
                        console_write("Hold Power OFF, then Power ON for Ubuntu.\n");
                        console_sync();
                        halt_forever();
                    }
                    uint64_t status=0;
                    if(process_wait((uint64_t)wifi_desktop.pid,&status,false)!=wifi_desktop.pid || status)sampled=false;
                    console_printf("wifi-desktop5-exit: status=%u complete=%u\n",status,(uint64_t)sampled);
                }
                if(wifi_http5_requested)sampled=xhci_wifi_http5_finish_capture(sampled);
                if(wifi_http_reconnect5_requested)sampled=xhci_wifi_http_reconnect5_finish_capture(sampled);
                if(wifi_reconnect5_trial && !wifi_http_reconnect5_requested && !wifi_reconnect5_capture_attempted)
                    console_write("wifi-reconnect5-final: version=1 complete=0 connections=0 parent_restored=0 provider_retired=0 retained_contexts=2 backend_retired=0\n");
                if(!wifi_desktop_owner_trial)
                    console_printf("wifi-firmware-capture: completed=%s; RF and connectivity NOT_TESTED\n",sampled?"yes":"NO");
                else
                    console_printf("wifi-desktop5-capture: complete=%u launched=%u\n",(uint64_t)sampled,
                        (uint64_t)(wifi_desktop.pid>0));
            }
            if(automatic_wifi_calibration) {
                sampled=started && init_ready && timer_running && sampled && xhci_wifi_capture_calibration();
                console_printf("wifi-calibration-capture: completed=%s; calibration validity and connectivity NOT_TESTED\n",sampled?"yes":"NO");
            }
            console_printf("wifi-capture: identity=%s; connectivity NOT_TESTED\n",xhci_wifi_identity_ready()?"read":"unavailable");
        }
        if(wifi_desktop_trial) {
            uint64_t wifi_ui_run=timer_monotonic_us();
            bool admitted=automatic_wifi_firmware && cmdline_has_token(cmdline,"srvros.wifi-scan-batch=1") &&
                return_on_failure && started && init_ready && timer_running && sampled &&
                (!wifi_log_isolation || wifi_log_parked);
            if(admitted)admitted=wifi_ui_cache_report("before",wifi_log_isolation &&
                cmdline_has_token(cmdline,"srvros.trackpad=gestures") && cmdline_has_token(cmdline,"srvros.wifi-desktop-empty=1"));
            if(admitted){
                console_printf("wifi-ui-run: id=%u stage=scan identifiers_logged=0\n",wifi_ui_run);
                console_write("wifi-ui-scan: completed=yes; capture cleanup/cache verified; no network data OUT\n");
                admitted=workspace_log_begin_wifi_desktop();
            }
            if(wifi_channel_diagnosis){
                sampled=admitted;
                console_printf("wifi-channel-diagnosis: completed=%s run=%u desktop_opened=0 network_data_out=0\n",sampled?"yes":"NO",wifi_ui_run);
            }else{
            console_printf("wifi-ui-capture: admitted=%u run=%u checklist=wifi-trial timed_exit=0 credentials=0 identifiers_logged=0\n",(uint64_t)admitted,wifi_ui_run);
            if(admitted){
                console_write("wifi-ui-capture: opening Help checklist; exit desktop when finished to save and return\n");
                sampled=process_run_elf_args("/fat/bin/deskd","--wifi-trial");
                (void)wifi_ui_cache_report("after",false);
                console_printf("wifi-ui-capture: desktop_returned=%s run=%u manual_acceptance=PENDING\n",sampled?"yes":"NO",wifi_ui_run);
            } else sampled=false;
            }
        }
        bool battery_prepared=true,workspace_parked=false;
        if(automatic_battery && !home_battery && return_on_failure && started) {
            console_write("laptop-capture: preparing unattended battery probe; missing final report means failure\n");
            battery_prepared=workspace_log_pause() && (filesystem_battery?workspace_image_open():usb_write_battery?workspace_scratch_prepare():workspace_unmount());
            workspace_parked=workspace_parked_device()!=NULL;
            battery_prepared=battery_prepared && battery_diagnostic_auto_return(true);
            console_printf("laptop-capture: battery media parked=%s fault-reset=%s\n",
                workspace_parked?"yes":"NO",battery_prepared?"armed":"NO");
        }
        if(home_battery && !home_desktop_battery && started) {
            battery_prepared=workspace_log_pause() && battery_diagnostic_auto_return(false);
            console_printf("laptop-capture: battery Home mounted=%s logging-paused=%s fault-reset=disabled\n",
                workspace_active()?"yes":"NO",battery_prepared?"yes":"NO");
        }
        if(automatic_battery && battery_prepared && started && init_ready && timer_running) {
            sampled=(smbus_transitions_battery?battery_smbus_transition_diagnostic_run:home_work_battery?battery_home_work_diagnostic_run:home_transitions_battery?battery_home_transitions_diagnostic_run:home_desktop_battery?battery_home_desktop_diagnostic_run:home_session_battery?battery_home_session_diagnostic_run:home_battery?battery_home_diagnostic_run:smbus_files_battery?battery_smbus_files_diagnostic_run:smbus_battery?battery_smbus_diagnostic_run:query_battery?battery_query_diagnostic_run:controls_battery?battery_controls_diagnostic_run:app_files_battery?battery_app_files_diagnostic_run:load_battery?battery_load_diagnostic_run:text_battery?battery_text_diagnostic_run:desktop_battery?battery_desktop_diagnostic_run:filesystem_battery?battery_filesystem_diagnostic_run:usb_write_battery?battery_usb_write_diagnostic_run:usb_read_battery?battery_usb_read_diagnostic_run:service_battery?battery_service_diagnostic_run:guided_battery?battery_transition_diagnostic_run:battery_diagnostic_run)(rsdp_request.response?rsdp_request.response->address:NULL,memmap_request.response);
            console_printf("%s: returned=yes clean=%s; physical accuracy NOT_TESTED\n",smbus_transitions_battery?"battery-smbus-transitions-capture":home_work_battery?"battery-home-work-capture":home_transitions_battery?"battery-home-transitions-capture":home_desktop_battery?"battery-home-desktop-capture":home_session_battery?"battery-home-session-capture":home_battery?"battery-home-capture":smbus_files_battery?"battery-smbus-files-capture":smbus_battery?"battery-smbus-capture":query_battery?"battery-query-capture":controls_battery?"battery-controls-capture":app_files_battery?"battery-app-files-capture":load_battery?"battery-load-capture":text_battery?"battery-text-capture":desktop_battery?"battery-desktop-capture":service_battery?"battery-service-capture":guided_battery?"battery-transition-capture":"battery-capture",sampled?"yes":"NO");
        }
        if(automatic_battery && return_on_failure) {
            if(filesystem_battery&&workspace_image_busy())(void)workspace_image_close();
            (void)battery_diagnostic_auto_return(false);
            if(workspace_parked&&!workspace_active())workspace_boot(cmdline);
        }
        if(automatic_audio_listen && started && init_ready && timer_running)sampled=audio_listen_capture();
        if(automatic_posix && started && init_ready && timer_running) sampled=posix_capture_run();
        if(automatic_storage_wait && started && init_ready && timer_running) {
            sampled=workspace_storage_wait_capture();
            console_printf("storage-wait-capture: returned=yes clean=%s\n",sampled?"yes":"NO");
        }
        if(automatic_hfw && started && init_ready && timer_running) {
#ifdef SRVROS_AP_PROBE
            if(ecam_test) {
                bool quiet=workspace_log_quiesce(5000);
                const char *directory=workspace_log_directory();
                bool proof=quiet && haswell_ecam_boot_report(directory);
                console_printf("laptop-capture: boot options=%s\n",cmdline);
                bool saved=quiet && workspace_log_ecam_snapshot();
                bool window_proof=true,window_saved=true;
                if(window_test){window_proof=haswell_air61_window_report(directory);window_saved=workspace_log_window_snapshot();}
#ifdef SRVROS_AIR61_READ_QUALIFICATION
                if(read_test){window_proof=haswell_air61_read_report(directory);window_saved=workspace_log_window_snapshot();}
#endif
                bool aliases=haswell_alias_context_report();
                if(window_test)haswell_air61_window_reference(directory,window_saved);
#ifdef SRVROS_AIR61_READ_QUALIFICATION
                if(read_test)haswell_air61_read_reference(directory,window_saved);
#endif
                haswell_ecam_boot_reference(directory,saved);
                console_printf("laptop-capture: boot options=%s\n",cmdline);
                sampled=proof && saved && aliases && window_proof && window_saved;
            } else sampled=cmdline_has_token(cmdline,"srvros.hsw-cache=alias-nx-preinit")?haswell_alias_context_report():cmdline_has_token(cmdline,"srvros.hsw-cache=alias-nx")?haswell_alias_context_run():cmdline_has_token(cmdline,"srvros.hsw-cache=context-only")?haswell_cache_context_run():haswell_firmware_run();
#else
            console_write("hsw-firmware: ordinary-kernel refused\n");sampled=false;
#endif
        }
        bool hsw_ready=init_ready;
#ifdef SRVROS_AIR61_DESKTOP
        hsw_ready=false;
        if(air61_preinit && started && timer_running) {
            uint64_t flags;
            __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
            hsw_ready=vmm_diagnostic_sole_kernel_root(vmm_kernel_address_space());
            __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
            console_printf("air61-client: preinit=1 sole_root=%u\n",(uint64_t)hsw_ready);
        }
#endif
        if(automatic_hsw && started && hsw_ready && timer_running) {
#ifdef SRVROS_AP_PROBE
#ifdef SRVROS_AIR61_WIFI
            if(air61_wifi && air61_laptop_services && cmdline_has_token(cmdline,"srvros.hsw-wake=home-adaptive"))
                air61_wifi_prepare(air61_profiles_mode);
#endif
            sampled=platform_haswell_backing_run(cmdline_has_token(cmdline,"srvros.hsw-cpu-control=read-only"),cmdline_has_token(cmdline,"srvros.hsw-fences=linux-model-32"),
                cmdline_has_token(cmdline,"srvros.hsw-slots=observe"),
                cmdline_has_token(cmdline,"srvros.hsw-table=observe"),cmdline_has_token(cmdline,"srvros.hsw-route=observe"),
                cmdline_has_token(cmdline,"srvros.hsw-physical=observe"),cmdline_has_token(cmdline,"srvros.hsw-ram=observe"),
                cmdline_has_token(cmdline,"srvros.hsw-copy=cpu-only"),cmdline_has_token(cmdline,"srvros.hsw-flush=cpu-only"),
                cmdline_has_token(cmdline,"srvros.hsw-gt=observe"),cmdline_has_token(cmdline,"srvros.hsw-opregion=observe"));
#ifdef SRVROS_AIR61_WAKE_ONCE
#ifdef SRVROS_AIR61_DESKTOP
            if(!sampled)air61_client_fixture();
            if(sampled && air61_drag_trial) {
                struct xhci_trackpad_capture pad;
                xhci_trackpad_snapshot(&pad);
                sampled=pad.found && pad.ready && pad.pointer_enabled && pad.gestures_enabled &&
                    (!air61_session || xhci_keyboard_count());
                console_printf("air61-input: ready=%u slot=%u\n",(uint64_t)sampled,(uint64_t)pad.slot);
                /* Keep periodic USB log writes outside the measured drag.
                 * Save a checkpoint before GPU wake. The normal exit snapshot
                 * still runs after handback, including on trial failure. */
                if(sampled && !air61_sustained) {
                    sampled=workspace_log_quiesce(1000) && workspace_log_pause();
                    console_printf("air61-log: checkpoint=%u periodic=paused\n",(uint64_t)sampled);
                }
                if(sampled) {
                    if(air61_session)console_write("Home desktop. Keep AC and USB connected. Move a window, release, then idle.\n"
                        "Save work and press Ctrl+Alt+Esc to return to Ubuntu. No time limit.\n");
                    else if(air61_home)console_write("Home desktop in 5 seconds. Drag Text for about 6 seconds, then release.\n"
                        "Leave the desktop idle until automatic return. Keep AC and USB connected.\n");
                    else {
                        if(air61_sustained)console_write("After release the window will move automatically. Watch for pauses.\n");
                        console_write("Trackpad test starts in 5 seconds. Keep AC and USB connected.\n"
                            "When Type study appears, the pointer starts on its title bar.\n"
                            "Click and drag. Lift your finger when the title says Release now.\n"
                            "Watch for tearing or pauses. Ubuntu returns automatically.\n");
                    }
                    console_sync();
                    /* Only timed trials need a lead-in for operator input.
                     * Normal Home already checked the keyboard and trackpad. */
#ifdef SRVROS_AIR61_HOME_DEFAULT
                    if(!air61_session)
#endif
                    {
                        uint64_t start=timer_monotonic_us();
                        while(timer_monotonic_us()-start<5000000)scheduler_yield();
                    }
                }
            }
#endif
            extern bool air61_wake_once(void);
#ifdef SRVROS_AIR61_HOME_IDLE
#ifdef SRVROS_AIR61_HOME_DEFAULT
            air61_adaptive_home=cmdline_has_token(cmdline,"srvros.hsw-wake=home-adaptive");
#else
            air61_adaptive_trial=cmdline_has_token(cmdline,"srvros.hsw-wake=home-adaptive-trial");
#endif
#endif
#ifdef SRVROS_AIR61_STATIONARY
            extern bool air61_stationary_three;
            air61_stationary_three=cmdline_has_token(cmdline,"srvros.hsw-wake=stationary-three");
#endif
            sampled=sampled && cmdline_has_token(cmdline,"srvros.hsw-opregion=observe") &&
#ifdef SRVROS_AIR61_PARK_ONCE
#ifdef SRVROS_AIR61_REHEARSE
#ifdef SRVROS_AIR61_FLIP_ONCE
#ifdef SRVROS_AIR61_DESKTOP
                cmdline_has_token(cmdline,"srvros.hsw-flip=desktop-and-return") &&
#elif defined(SRVROS_AIR61_MOTION)
                cmdline_has_token(cmdline,"srvros.hsw-flip=motion-and-return") &&
#else
                cmdline_has_token(cmdline,"srvros.hsw-flip=pattern-and-return") &&
#endif
#endif
#ifdef SRVROS_AIR61_MOTION
                cmdline_has_token(cmdline,"srvros.hsw-bind=two-private") &&
#else
                cmdline_has_token(cmdline,"srvros.hsw-bind=rehearse-one") &&
#endif
#endif
                cmdline_has_token(cmdline,"srvros.hsw-bcs=disable-idle-once") &&
#endif
#ifdef SRVROS_AIR61_STATIONARY
                (air61_stationary_three!=cmdline_has_token(cmdline,"srvros.hsw-wake=stationary-cycle")) &&
#elif defined(SRVROS_AIR61_HOME_IDLE)
                air61_laptop_services && air61_sustained && air61_home &&
#ifdef SRVROS_AIR61_HOME_DEFAULT
                air61_adaptive_home &&
#else
                (air61_adaptive_trial!=cmdline_has_token(cmdline,"srvros.hsw-wake=home-idle-trial")) &&
#endif
#else
                cmdline_has_token(cmdline,"srvros.hsw-wake=kernel-bit-once") &&
#endif
                cmdline_has_token(cmdline,"srvros.capture-failure=reboot") && air61_wake_once();
#ifdef SRVROS_AIR61_WIFI
            bcm_forget(&air61_radio,sizeof air61_radio);
#endif
#ifdef SRVROS_AIR61_DESKTOP
            if(air61_drag_trial && display_profile_is_air61_board()) {
                struct xhci_trackpad_capture pad;
                xhci_trackpad_snapshot(&pad);
                console_printf("air61-input-end: ready=%u slot=%u motion=%u buttons=%u errors=%u malformed=%u overflows=%u\n",
                    (uint64_t)pad.ready,(uint64_t)pad.slot,pad.pointer_motion,pad.pointer_buttons,
                    pad.errors,pad.malformed,pad.pointer_queue_overflows);
                xhci_print_input_summary();
            }
#endif
#endif
#else
            console_write("hsw-backing: ordinary-kernel refused\n");sampled=false;
#endif
        }
        if(automatic_ap && started && init_ready && timer_running) {
#ifdef SRVROS_AIR71_AP_TIMER
            sampled=early_timer_ok;
#elif defined(SRVROS_AP_PROBE)
            sampled=ap_probe_run(cmdline);
#else
            console_write("ap-owner: v=1 admitted=0 reason=ordinary-kernel\n");
            sampled=false;
#endif
        }
        if(automatic_load && started && init_ready && timer_running) {
            bool deep=cmdline_has_token(cmdline,"srvros.idle=mwait-c3-test");
            bool mwait=deep || cmdline_has_token(cmdline,"srvros.idle=mwait-wakeup-test");
            bool coord=cmdline_has_token(cmdline,"srvros.ap=c3-test");
            bool owned=!coord;
#ifdef SRVROS_AP_PROBE
            if(coord)owned=deep && ap_probe_run(cmdline);
#endif
            bool captured=owned && (deep?power_capture_deep_start():mwait?power_capture_mwait_start():power_capture_start());
            if(mwait && !captured) console_printf("cpu-mwait: v=%u admitted=0 fallback=hlt\n",(uint64_t)(deep?2:1));
#ifdef SRVROS_AIR71_CPU_WAKE
            sampled=process_run_elf_args("/fat/bin/threadstress","--air71-idle-waits");
#else
            sampled=process_run_elf_args("/fat/bin/threadstress","--cpu-load-capture");
#endif
            power_capture_stop();
#ifdef SRVROS_AP_PROBE
            if(coord){bool retired=ap_c3_stop();sampled=sampled && retired;}
#endif
            if(mwait) sampled=sampled && captured && power_capture_mwait_passed();
            console_printf("cpu-load-capture: returned=yes process_ok=%s\n",sampled?"yes":"NO");
            thermal_print_status();smc_print_status();
        }
        if(automatic_storage_only && started && init_ready && timer_running)sampled=storage_only_capture(cmdline_has_token(cmdline,"srvros.storage-metadata=on")?3:cmdline_has_token(cmdline,"srvros.storage-roles=on")?2:1);
        if (started && cmdline_has_token(cmdline,"srvros.capture=keyboard")) keyboard_capture();
        if(automatic_desktop_idle && started && init_ready && timer_running) {
            sampled=process_run_elf_args("/fat/bin/deskd","--idle-capture");
            console_printf("desktop-idle-capture: returned=yes clean=%s\n",sampled?"yes":"NO");
            thermal_print_status();smc_print_status();audio_print_status();
        }
        if(automatic_aml && started && init_ready && timer_running) {
            sampled=aml_probe_run(rsdp_request.response?rsdp_request.response->address:NULL,memmap_request.response);
            console_printf("aml-capture: returned=yes clean=%s; isolated snapshot probe only\n",sampled?"yes":"NO");
        }
        if(automatic_idle && started && init_ready && timer_running) {
            struct scheduler_stats before,after;
            static struct scheduler_wait_queue idle_capture_wait;
            scheduler_snapshot(&before);
            uint64_t start=timer_monotonic_us(),deadline=timer_ticks()+6000;
            console_write("idle-capture: measuring 60 seconds; no user input required\n");
            /* Block the bootstrap thread; yielding here would measure our own
             * busy loop instead of the otherwise idle system. */
            bool waited=true;
            while(timer_ticks()<deadline) {
                if(!scheduler_wait_timeout(&idle_capture_wait,idle_capture_due,&deadline,deadline)) {
                    waited=false;break;
                }
            }
            uint64_t elapsed=timer_monotonic_us()-start;
            scheduler_snapshot(&after);
            sampled=waited && elapsed>=59000000 && after.sampled_ticks>before.sampled_ticks;
            console_printf("idle-capture: elapsed_us=%u sampled_ticks=%u idle_ticks=%u switches=%u preemptions=%u completed=%s\n",
                elapsed,after.sampled_ticks-before.sampled_ticks,after.idle_ticks-before.idle_ticks,
                after.switches-before.switches,after.preemptions-before.preemptions,sampled?"yes":"NO");
            thermal_print_status();smc_print_status();audio_print_status();
        }
        if(rtl8188cu_desktop) {
            sampled=false;
            if(started && init_ready && timer_running && rtl8188cu_sampled) {
                const struct initramfs_file *image=initramfs_find("/firmware/rtl8192cufw_TMSC.bin");
                const struct initramfs_file *profile=initramfs_find("/rtl8188cu-passive.bin");
                const struct initramfs_file *credential=initramfs_find("/cfg/rtl8188cu-wpa2.bin");
                sampled=xhci_rtl8188cu_run_desktop(image?image->data:NULL,image?image->size:0,
                    profile?profile->data:NULL,profile?profile->size:0,credential?credential->data:NULL,
                    credential?credential->size:0,&wifi_desktop,wifi_desktop_launch,wifi_desktop_running);
                if(!xhci_rtl8188cu_desktop_return_safe()) {
                    __asm__ volatile("cli":::"memory");
                    console_set_framebuffer_muted(false);
                    console_clear();
                    console_write("Realtek desktop stopped. USB ownership retained.\n");
                    if(startup_journal_admitted)
                        console_printf("Wi-Fi failure journal saved=%u\n",
                            (uint64_t)startup_journal_checkpoint_held(startup_flags));
                    console_write("Hold Power OFF, then Power ON for Ubuntu.\n");
                    console_sync();
                    halt_forever();
                }
                uint64_t status=0;
                if(wifi_desktop.pid<=0 || process_wait((uint64_t)wifi_desktop.pid,&status,false)!=wifi_desktop.pid || status)
                    sampled=false;
            } else console_write("rtl8188cu-desktop-final: connections=0 disconnects=0 return_safe=1 complete=0\n");
        } else if(netgear_desktop) {
            sampled=false;
            bool safe=true;
            if(started && init_ready && timer_running && netgear_sampled && startup_journal_admitted) {
                const struct initramfs_file *image=initramfs_find("/firmware/rtw8822b_fw.bin");
                const struct initramfs_file *profile=initramfs_find("/rtl8822bu-phy.bin");
                const struct initramfs_file *credential=initramfs_find("/cfg/rtl8822bu-wpa2.bin");
                sampled=xhci_rtl8822bu_run_desktop(image?image->data:NULL,image?image->size:0,
                    profile?profile->data:NULL,profile?profile->size:0,credential?credential->data:NULL,
                    credential?credential->size:0,&wifi_desktop,wifi_desktop_launch,wifi_desktop_running,
                    netgear_replug,netgear_replug_check?wifi_desktop_check_replug:NULL,&safe);
                if(!safe) {
                    __asm__ volatile("cli":::"memory");
                    console_set_framebuffer_muted(false);
                    console_clear();
                    console_write("Netgear desktop stopped. USB ownership retained.\n");
                    console_printf("Wi-Fi failure journal saved=%u\n",
                        (uint64_t)startup_journal_checkpoint_held(startup_flags));
                    console_write("Hold Power OFF, then Power ON for Ubuntu.\n");
                    console_sync();
                    halt_forever();
                }
                uint64_t status=0;
                if(wifi_desktop.pid<=0 || process_wait((uint64_t)wifi_desktop.pid,&status,false)!=wifi_desktop.pid || status)
                    sampled=false;
            } else console_write("rtl8822bu-desktop-final: connections=0 disconnects=0 return_safe=1 complete=0\n");
        } else if(rtl8188cu_capture)sampled=rtl8188cu_sampled;
        else if(netgear_capture)sampled=netgear_sampled;
        console_printf("laptop-capture: completed=%s\n",sampled?"yes":"NO");
        bool park_saved=true;
        if(started && cmdline_has_token(cmdline,"srvros.intel-ring=gt-bootstrap-flush-v1")) {
            park_saved=workspace_log_park_timing_snapshot();
            console_printf("laptop-capture: park-timing.log %s\n",park_saved?"saved and verified":"SAVE FAILED");
        }
#ifdef SRVROS_INTEL_EDP_BASELINE
        if (cmdline_has_token(cmdline, "srvros.intel-edp-baseline=on"))
            console_printf("intel-edp-disposition: %s\n",
                edp_retained ? "halt-retained-state" : "return-if-logs-saved-and-unmounted");
#endif
        bool saved=started && workspace_log_stop() && park_saved;
        bool unmounted=workspace_active() && workspace_unmount();
        console_printf("laptop-capture: saved=%s unmounted=%s\n",saved?"yes":"NO",unmounted?"yes":"NO");
        if(reconnect_journal) {
            startup_flags|=(saved?16u:0u)|(unmounted?32u:0u);
            console_printf("wifi-journal-summary: version=1 sampled=%u saved=%u unmounted=%u independent=%u\n",
                (uint64_t)sampled,(uint64_t)saved,(uint64_t)unmounted,(uint64_t)startup_journal_admitted);
            startup_checkpoint(6,startup_flags);
            if(!startup_journal_admitted && !(saved && unmounted)) {
                console_write("Wi-Fi capture persistence incomplete. Return to Ubuntu manually; available files will be collected.\n");
                console_sync();halt_forever();
            }
        }
        bool return_safe=(!netgear_desktop && !wifi_desktop_trial && !cmdline_has_token(cmdline,"srvros.wifi-nop5=1") && !cmdline_has_token(cmdline,"srvros.wifi-stream5=1")) || unmounted || !workspace_active();
        /* The new read-only observation may save a handled refusal and return,
         * but never resets past a failed log save or workspace unmount. */
#ifdef SRVROS_AIR61_DESKTOP
        if(air61_session && started && (!saved || !unmounted))return_safe=false;
#endif
        if(return_safe && !intel_gt_wake_retained() && !intel_display_hda_owner_retained() && !intel_memory_retained() &&
#ifdef SRVROS_INTEL_EDP_BASELINE
           !edp_retained &&
#endif
           (!intel_display_capture_requested || (saved && unmounted)) &&
           (return_on_failure || (saved && (sampled || automatic_load) && unmounted))) {
            console_write("laptop-capture: returning to Ubuntu through normal firmware/GRUB boot\n");
            if(reconnect_journal) {
                startup_checkpoint(7,startup_flags);
                if(startup_journal_admitted && !startup_journal_close()){console_sync();halt_forever();}
            }
            console_sync();timer_delay_us(250000);
            if(return_on_failure)arch_reboot_unattended();
            arch_reboot();
        }
        if(wifi_desktop_trial) {
            console_write("wifi-ui-capture: HALTED persistence/return incomplete; keep the workspace connected and return to Ubuntu manually. No photo needed.\n");
        } else if (cmdline_has_token(cmdline,"srvros.wifi-stream5=1")) {
            console_printf("wifi-stream5-held: saved=%u unmounted=%u sampled=%u retained=1\n",(uint64_t)saved,(uint64_t)unmounted,(uint64_t)sampled);
            console_write("Encrypted stream incomplete; keep workspace connected. Results are checked in Ubuntu; no photo needed.\n");
        } else if (cmdline_has_token(cmdline,"srvros.wifi-nop5=1")) {
            console_printf("wifi-nop5-held: saved=%u unmounted=%u sampled=%u retained=1\n",(uint64_t)saved,(uint64_t)unmounted,(uint64_t)sampled);
            console_write("Controller-only test incomplete; keep workspace connected. Results are checked in Ubuntu; no photo needed.\n");
        } else if (automatic_wifi_firmware) {
            console_printf("wifi-held: logging=%u init=%u timer=%u sampled=%u saved=%u unmounted=%u\n",
                (uint64_t)started,(uint64_t)init_ready,(uint64_t)timer_running,
                (uint64_t)sampled,(uint64_t)saved,(uint64_t)unmounted);
            console_write("Wi-Fi diagnostic stopped. Photograph this screen, including USB errors above.\n");
            console_write("Hold the power button until off, then power on for Ubuntu. No commands needed.\n");
        }
        console_write(cmdline_has_token(cmdline,"srvros.wifi-stream5=1")?"laptop-capture: HALTED - incomplete encrypted stream evidence; restart manually\n":cmdline_has_token(cmdline,"srvros.wifi-nop5=1")?"laptop-capture: HALTED - incomplete No-Op evidence; restart manually\n":wifi_desktop_trial?"laptop-capture: HALTED - saved evidence will be checked in Ubuntu; restart manually\n":"laptop-capture: HALTED - photograph this screen; restart manually\n");
        console_sync();__asm__ volatile("cli":::"memory");halt_forever();
    }
    trackpad_test_boot(cmdline);
    autotest_run(cmdline, init_ready && timer_running);
    /* The ordinary Air desktop keeps its verified brightness until shutdown.
     * Capture sessions own their mappings and finish before reaching here. */
    if(display_profile_is_air62_board() && !cmdline_has_token(cmdline,"srvros.laptop-services=probe")) {
        if(!map62)panel62 = laptop_air62_brightness_start().bound;
        /* These kernel workers persist across scoped userspace lifetimes.
         * They must start once, before the first synchronized Home. */
        bool smc62=false;
        if(timer_running && (init_ready || scoped_init62)) {
            thermal_init();
            smc62=smc_air62_range_init(false);
            audio_init_air62(false);
        }
        if(scoped_init62 && panel62)gui_light_air62_present();
        else if(panel62 || smc62)gui_light_desktop(false);
    }
    if (ehci_s3_regular) {
        const char *args = wifi_resume_check ? "--apps --pro81-lid-wifi-settings" :
            ehci_s3_wifi ? "--apps --pro81-lid-wifi-checklist" : "--apps --pro81-lid-checklist";
        if (ehci_s3_wifi && desktop_lid.enabled) bcm4331_desktop_begin_automatic_trial();
        bool check_present = cmdline_has_token(cmdline, "srvros.ehci=s3-regular");
        bool providers = !profile_check || pro81_profile_check("startup");
        bool passed = desktop_lid.enabled && (!check_present || pro81_display_resident) &&
            process_run_elf_args("/fat/bin/deskd", args);
#ifdef PRO81_REGULAR_DISPLAY
        if (check_present) passed = passed && pro81_display_session_restored(1);
#endif
        desktop_lid.enabled = false;
        bool retired = ehci_desktop_trackpad_stop();
        if (profile_check) {
            bool final = pro81_profile_check("final");
            passed = passed && providers && final;
            retired = pro81_profile_stop() && retired;
        }
        if (ehci_s3_wired) {
            bool network_retired;
            passed = passed && bcm57765_wired_s3_verified(desktop_lid.cycles);
            (void)bcm57765_wired_finish(&network_retired);
            retired = retired && network_retired;
        }
        if (wifi_lid_trial) {
            bool radio_retired;
            passed = passed && bcm4331_desktop_s3_verified(desktop_lid.cycles);
            (void)bcm4331_desktop_finish(&radio_retired);
            retired = retired && radio_retired;
        }
        __asm__ volatile ("cli" : : : "memory");
        desktop_lid_finish(passed, retired);
    }
    if(pro_home) {
        if(!pro_native || !bcm43602_exit_fenced()) {
            console_write("pro121-home: refused identity or DMA fence\n");
        } else {
            console_write("pro121-home: offline, inherited display, Ctrl+Alt+Esc exits Home\n");
#ifdef SRVROS_PRO121_HOME_SCAN
            static const struct desktop_display scan_display={
                .open=pro121_home_open,.close=pro121_home_close
            };
            desktop_session_set_display(&scan_display,false);
#endif
            bool returned=desktop_home_session_run();
#ifdef SRVROS_PRO121_HOME_SCAN
            desktop_session_set_display(NULL,false);
#endif
            console_printf("pro121-home: returned=%u\n",(uint64_t)returned);
        }
        if(pro121_brightness) {
            struct backlight_trial light=backlight_pro121_finish();
            console_printf("pro121-home: panel writes=%u restored=%u\n",
                (uint64_t)light.writes,(uint64_t)light.restored);
        }
        if(pro121_power) {
            bool quiet=smc_quiesce();
            if(pro121_controls)gui_light_stop();
            console_printf("pro121-home: SMC quiet=%u\n",(uint64_t)quiet);
        }
        if(pro_native)console_printf("pro121-home: audio idle=%u fenced=%u\n",
            (uint64_t)audio_home_finish(),(uint64_t)bcm43602_exit_fenced());
        if(workspace_active() && workspace_unmount())
            console_write("pro121-home: USB unmounted, type reboot for Ubuntu\n");
    } else if (home62) {
        /* The SSD mount spans desktop exits and reopens. The monitor owns
         * retirement and the USB report for every power transition. */
        boot_set_framebuffer_quiet(false);
        if ((!scoped_init62 && !init_ready) || !timer_running) {
            console_write("Air6,2 Home requires init and timer. Restart manually.\n");
            console_sync();
            halt_forever();
        }
        if (observe62 && (!map62 || scoped_init62) && !air62_scanout_observe(ssd_release, panel62, backing62, ggtt62)) {
            console_write("Display mapping retirement or USB report failed. Restart manually.\n");
            console_sync();
            halt_forever();
        }
        monitor_air62_home(cmdline, ssd_release, home_trial);
    } else if (ssd_browse) {
        boot_set_framebuffer_quiet(false);
        if (!init_ready || !timer_running ||
            !monitor_air62_ssd(cmdline, ssd_release, ssd_auto, ssd_general, ssd_desktop,
                standard_desktop ? (cmdline_has_token(cmdline,"srvros.ssd-health=read") ? AIR62_HEALTH : AIR62_STANDARD)
                                 : ssd_session ? AIR62_SESSION : AIR62_CAPTURE)) {
            console_write("SSD startup refused. Photograph screen and restart manually.\n");
            console_sync();
            halt_forever();
        }
    }
    if (home62) {
        console_write("Air6,2 Home. Internal SSD inactive. Keep the workspace USB connected.\n");
    } else if (ssd_session) {
        console_write("desktop-session: Internal SSD mounted read-only at /ssd. Keep the workspace USB connected.\n");
    } else if (cmdline_has_token(cmdline, "srvros.desktop=session")) {
        console_printf("desktop-session: providers brightness=%u audio=%u thermal=%u smc=%u ethernet=%u; kernel services persist across desktop exit\n",
            (uint64_t)cmdline_has_token(cmdline,"srvros.laptop-services=brightness"),
            (uint64_t)cmdline_has_token(cmdline,"srvros.audio=hda"),
            (uint64_t)cmdline_has_token(cmdline,"srvros.sensors=cpu"),
            (uint64_t)(cmdline_has_token(cmdline,"srvros.smc=read-only") ||
                       cmdline_has_token(cmdline,"srvros.smc=air71-keys") ||
                       cmdline_has_token(cmdline,"srvros.smc=air71-range")),
            (uint64_t)cmdline_has_token(cmdline,"srvros.usb-network=ecm"));
        if(cmdline_has_token(cmdline,"srvros.battery=on") && cmdline_has_token(cmdline,"srvros.desktop-power=on")) {
            bool ok=desktop_battery_power_session_run();
            bool unmounted=workspace_active() && workspace_unmount();
            console_printf("desktop-power: result=%s unmounted=%s; returning to Ubuntu\n",ok?"PASS":"FAIL",unmounted?"yes":"NO");
            if(unmounted){console_sync();arch_reboot_unattended();}
            console_write("desktop-power: HALTED unmount failed; restart manually\n");
            console_sync();__asm__ volatile("cli":::"memory");halt_forever();
        }
        if(cmdline_has_token(cmdline,"srvros.battery=on") &&
           (cmdline_has_token(cmdline,"srvros.desktop-audio-io=on") || cmdline_has_token(cmdline,"srvros.desktop-audio-io=smoke"))) {
            bool ok=desktop_battery_audio_io_session_run(cmdline_has_token(cmdline,"srvros.desktop-audio-io=smoke"));
            bool unmounted=workspace_active() && workspace_unmount();
            console_printf("desktop-audio-io: result=%s unmounted=%s; returning to Ubuntu\n",ok?"PASS":"FAIL",unmounted?"yes":"NO");
            if(unmounted){console_sync();arch_reboot_unattended();}
            console_write("desktop-audio-io: HALTED unmount failed; restart manually\n");
            console_sync();__asm__ volatile("cli":::"memory");halt_forever();
        }
        bool capacity_test=cmdline_has_token(cmdline,"srvros.desktop-capacity-test=on");
        if(cmdline_has_token(cmdline,"srvros.battery=on") && (capacity_test || cmdline_has_token(cmdline,"srvros.desktop-reopen-test=on"))) {
            bool ok=true;
            for(unsigned round=1;round<=2;round++) {
                console_printf("desktop-reopen-test: round=%u begin\n",(uint64_t)round);
                bool complete=capacity_test?desktop_battery_capacity_session_run():desktop_battery_reopen_session_run();
                console_printf("desktop-reopen-test: round=%u complete=%s\n",(uint64_t)round,complete?"yes":"NO");
                ok=ok&&complete;
            }
            bool unmounted=workspace_active() && workspace_unmount();
            console_printf("desktop-reopen-test: result=%s unmounted=%s; returning to Ubuntu\n",ok?"PASS":"FAIL",unmounted?"yes":"NO");
            if(unmounted){console_sync();arch_reboot_unattended();}
            console_write("desktop-reopen-test: HALTED unmount failed; restart manually\n");
            console_sync();__asm__ volatile("cli":::"memory");halt_forever();
        }
        else if(cmdline_has_token(cmdline,"srvros.battery=on")) {
            if(cmdline_has_token(cmdline,"srvros.desktop-audio-io=attended") || cmdline_has_token(cmdline,"srvros.desktop-audio-io=attended-smoke"))
                desktop_battery_audio_io_attended_run(cmdline_has_token(cmdline,"srvros.desktop-audio-io=attended-smoke"));
            else if(cmdline_has_token(cmdline,"srvros.desktop-guide=window-navigation"))desktop_battery_navigation_session_run();
            else if(cmdline_has_token(cmdline,"srvros.desktop-guide=application-lifecycle"))desktop_battery_lifecycle_session_run();
            else desktop_battery_session_run();
        }
#ifdef SRVROS_AIR_DESKTOP
        else if(air_auto) {
            bool available=air_wifi && timer_running && init_ready;
            bool done=air_replug && available && xhci_keyboard_count()?air_http_trial(surprise):
                air_wifi_auto(available && !air_replug);
            if(done) {
                console_sync();
                arch_reboot_unattended();
            }
            console_write("Edimax test stopped. Photograph this screen and restart manually.\n");
            console_sync();
            __asm__ volatile("cli":::"memory");
            halt_forever();
        }
        else if(air_wifi && timer_running && init_ready && workspace_active() && xhci_keyboard_count()) air_wifi_session();
        else desktop_home_session_run();
#else
        else console_write("desktop-session: REFUSED explicit srvros.battery=on required\n");
#endif
    } else if (cmdline_has_token(cmdline, "srvros.desktop=retina-trial")) {
        retina_desktop_trial(cmdline);
    } else if (cmdline_has_token(cmdline, "srvros.desktop=trial")) {
        if (!workspace_active()) {
            console_write("desktop-trial: USB workspace unavailable; trial not started. Photograph this screen.\n");
        } else {
#ifdef SRVROS_PRO121_AUTO
            console_write("pro121-cycle: starting desktop, automatic return after Help\n");
#else
            console_write("desktop-trial: opening the native desktop checklist; no timed exit.\n");
#endif
            console_printf("desktop-trial: boot options=%s\n",cmdline);
            bool event_trial=pro121_power && pro121_keys &&
                cmdline_has_token(cmdline,"srvros.pro121-wait=events");
#ifdef SRVROS_PRO121_AUTO
            /* Keep the complete diagnostic prefix even after the timing dump. */
            if(!(event_trial ? workspace_log_start_pro121_events() : workspace_log_start_capture())) {
#else
            if(!(event_trial ? workspace_log_start_pro121_events() : workspace_log_start())) {
#endif
                console_write("desktop-trial: NOT STARTED; diagnostics unavailable. Archive old logs in Ubuntu and retry.\n");
                bool unmounted=workspace_unmount();
                console_printf("desktop-trial: USB unmounted=%s\n",unmounted?"yes":"NO");
                if(unmounted) console_write("Type reboot to return to Ubuntu.\n");
                else console_write("USB sync/unmount failed. Photograph this screen before restarting.\n");
            } else {
#ifdef SRVROS_PRO121_AUTO
                unsigned cycle_status=1;
#ifdef SRVROS_PRO121_UPLOAD
                if(cycle_pro && bcm43602_exit_fenced())pro121_upload_open();
#endif
                pro121_tick_open();
                bool exited=process_run_elf_args_status("/fat/bin/deskd","--pro121-cycle",&cycle_status);
                pro121_tick_close();
                bool cycle_safe=(!cycle_pro && !laptop_pro121_identity()) || bcm43602_exit_fenced();
#ifdef SRVROS_PRO121_UPLOAD
                if(cycle_pro && !pro121_upload_close())cycle_safe=false;
#endif
                console_printf("pro121-cycle: desktop_returned=%u status=%u safe=%u\n",
                    (uint64_t)exited,(uint64_t)cycle_status,(uint64_t)cycle_safe);
#else
                /* Device checks retain ECM but start Help; legacy network trials keep their script. */
                bool network_trial=cmdline_has_token(cmdline,"srvros.usb-network=ecm") &&
                    !cmdline_has_token(cmdline,"srvros.desktop-check=devices");
                bool scaled=cmdline_has_token(cmdline,"srvros.desktop-scale=2");
                if(pro121_controls) xhci_pro121_poll_audit(true);
                bool exited = process_run_elf_args("/fat/bin/deskd", network_trial ?
                    (scaled?"--network-trial --scale=2":"--network-trial") :
                    event_trial ? (scaled?"--pro121-events --scale=2":"--pro121-events") :
                    (scaled?"--hardware-trial --scale=2":"--hardware-trial"));
#endif
                audio_print_status();
                thermal_print_status();
                if(pro121_brightness) {
                    struct backlight_trial light=backlight_pro121_finish();
                    console_printf("pro121-backlight: initial_duty=%u last_duty=%u writes=%u low=%u high=%u restored=%u\n",
                        (uint64_t)light.initial_duty,(uint64_t)light.final_duty,(uint64_t)light.writes,
                        (uint64_t)light.low,(uint64_t)light.high,(uint64_t)light.restored);
                }
                if(pro121_power) {
                    bool quiet=smc_quiesce();
                    console_printf("pro121-power: quiesced=%u\n",(uint64_t)quiet);
#ifdef SRVROS_PRO121_AUTO
                    cycle_safe=cycle_safe && quiet;
#endif
                }
                if(pro121_controls) {
                    gui_light_stop();
                    struct smc_power_trace t;
                    smc_power_trace_read(&t);
                    console_printf("pro121-keys: matched=%u baseline=%u up=%u down=%u peak=%u level=%u off=%u auto_off=%u errors=%u refused=%u\n",
                        (uint64_t)t.keyboard_match,(uint64_t)t.light_baseline,(uint64_t)t.light_up,
                        (uint64_t)t.light_down,(uint64_t)t.light_peak,(uint64_t)t.light_level,(uint64_t)t.light_off,
                        (uint64_t)t.light_auto_off,(uint64_t)t.light_errors,(uint64_t)t.light_refused);
                    xhci_pro121_poll_audit(false);
                }
                smc_print_status();
                xhci_print_input_summary(); /* Include gesture counters in the saved exit snapshot. */
#ifdef SRVROS_PRO121_AUTO
                console_printf("pro121-cycle: saving diagnostics desktop_ok=%u cleanup_ok=%u\n",
                    (uint64_t)(exited && !cycle_status),(uint64_t)cycle_safe);
#endif
                bool logs_saved=workspace_log_stop();
                console_printf("desktop-trial: diagnostics saved=%s\n",logs_saved?"yes":"NO");
                bool unmounted = workspace_unmount();
                console_printf("desktop-trial: desktop returned=%s USB unmounted=%s\n", exited?"yes":"NO", unmounted?"yes":"NO");
#ifdef SRVROS_PRO121_AUTO
                if(logs_saved && unmounted && cycle_safe &&
                   ((!cycle_pro && !laptop_pro121_identity()) || bcm43602_exit_fenced())) {
                    console_write("pro121-cycle: USB clean, returning to Ubuntu\n");
                    console_sync();
                    arch_reboot_unattended();
                }
                console_write("pro121-cycle: automatic return blocked, inspect cleanup\n");
#else
                console_write("This is a manual trial, not an automated pass. Photograph any failure.\n");
                if (unmounted) console_write("When finished, type reboot to return to Ubuntu.\n");
                else console_write("USB sync/unmount failed. Photograph this screen before restarting.\n");
#endif
            }
        }
    }
    monitor_run();
}
