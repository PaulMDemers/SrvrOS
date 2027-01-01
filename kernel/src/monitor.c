#include <srvros/initramfs.h>
#ifdef SRVROS_AIR62_PRESENT
#include "air62_scanout.h"
#endif
#include <srvros/filesystem.h>
#include <srvros/ahci.h>
#include <srvros/sha256.h>
#include <srvros/air62_ext4.h>
#include <srvros/ext4_inspect.h>
#include <srvros/audio.h>
#include <srvros/thermal.h>
#include <srvros/power.h>
#include <srvros/smc.h>
#include <srvros/charger_policy.h>
#include <srvros/camera_export.h>
#include <srvros/sdhci_qemu.h>
#include <srvros/audio_abi.h>
#include <srvros/arch.h>
#include <srvros/latency.h>
#include <srvros/fpu.h>
#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/bootlog.h>
#include <srvros/block.h>
#include <srvros/e1000.h>
#include <srvros/ehci.h>
#include <srvros/elf.h>
#include <srvros/fs_driver.h>
#include <srvros/heap.h>
#include <srvros/semaphore.h>
#include <srvros/acpi_work_test.h>
#include <srvros/acpi_runtime_test.h>
#include <srvros/intel_gfx.h>
#include <srvros/keyboard.h>
#include <srvros/lpss_spi.h>
#include <srvros/monitor.h>
#include "machine_boot.h"
#include <srvros/syscall_numbers.h>
#include <srvros/desktop_session.h>
#include <srvros/net.h>
#include <srvros/pci.h>
#include <srvros/pmm.h>
#include <srvros/path_limits.h>
#include <srvros/process.h>
#include <srvros/process_lifetime_test.h>
#include <srvros/http_child_preflight.h>
#include <srvros/http_network_vm.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>
#include <srvros/vfs.h>
#include <srvros/vfs_namespace.h>
#include <srvros/workqueue.h>
#include <srvros/workspace.h>
#include <srvros/xhci.h>
#include <srvros/usb_media.h>
#ifdef SRVROS_SELFHOST
#include <srvros/usb_storage.h>
#endif
#include <srvros/virtio_input.h>
#include <srvros/virtio_rng.h>
#include <srvros/virtio_block.h>
#include <srvros/virtio_net.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINE_MAX 128
#define LS_CHILD_NAME_MAX 64
#define LS_CHILDREN_MAX 64
#define MONITOR_HISTORY_MAX 16

static char monitor_history[MONITOR_HISTORY_MAX][LINE_MAX];
static uint64_t monitor_history_count;
static bool poweroff_pending;
static bool monitor_running;
/* Only the exact board-gated profile can pin the boot workspace. Never
 * acquire a replacement volume after a failed or missing boot mount. */
static struct {
    const char *cmdline;
    char release[16];
    uint64_t hold;
    bool trial, attempted;
} home62;

static const char *air72_path = "/ssd";
static bool air72_console, air72_mounted, air72_unsafe, air72_fault;
static bool ssd_session, ssd_auto, ssd_general, ssd_regular, ssd_integrated;
static uint64_t ssd_doc_entries;
static uint64_t ssd_desktop_us, ssd_listing_files;
static uint64_t ssd_console_bytes, ssd_desktop_bytes;
static bool ssd_desktop_exit, ssd_standard, ssd_health;
static uint64_t ssd_launches, ssd_exits;

int64_t monitor_poweroff_control(uint64_t operation) {
    if (operation != SRV_POWEROFF_QUERY && operation != SRV_POWEROFF_REQUEST) return SRV_ERR_INVAL;
    if (!arch_poweroff_available()) return SRV_ERR_NOTSUP;
    if (operation == SRV_POWEROFF_QUERY) return 0;
    if (!__atomic_load_n(&monitor_running, __ATOMIC_ACQUIRE) ||
        __atomic_exchange_n(&poweroff_pending, true, __ATOMIC_ACQ_REL)) return SRV_ERR_BUSY;
    keyboard_wake_waiters();
    return 0;
}

static bool streq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return false;
        }
        a++;
        b++;
    }

    return *a == *b;
}

static uint64_t cstrlen(const char *text) {
    uint64_t length = 0;
    if (text == NULL) {
        return 0;
    }
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static uint64_t parse_decimal(const char *text) {
    uint64_t value = 0;
    if (text == NULL) {
        return 0;
    }
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    while (*text >= '0' && *text <= '9') {
        value = value * 10 + (uint64_t)(*text - '0');
        text++;
    }
    return value;
}

static bool starts_with(const char *text, const char *prefix) {
    if (text == NULL || prefix == NULL) {
        return false;
    }
    while (*prefix != '\0') {
        if (*text++ != *prefix++) {
            return false;
        }
    }
    return true;
}

static bool is_space(char c) {
    return c == ' ' || c == '\t';
}

static bool read_number(const char **argument, unsigned limit, unsigned *number) {
    const char *scan = *argument;
    if (*scan < '0' || *scan > '9')
        return false;
    unsigned value = 0;
    do {
        unsigned digit = (unsigned)(*scan++ - '0');
        if (value > limit / 10 || (value == limit / 10 && digit > limit % 10))
            return false;
        value = value * 10 + digit;
    } while (*scan >= '0' && *scan <= '9');
    *argument = scan;
    *number = value;
    return true;
}

static void command_charger_policy(const char *args) {
    static const char *const reasons[] = {
        "off", "no-fresh-battery-sample", "ac-absent", "resume-limit",
        "hold-limit", "between-limits",
    };
    if (streq(args, "off")) {
        charger_policy_live_off();
    } else if (*args) {
        unsigned resume, hold;
        bool valid = read_number(&args, 100, &resume) && is_space(*args);
        while (is_space(*args))
            args++;
        if (!valid || !read_number(&args, 100, &hold) || *args ||
            !charger_policy_live_configure(resume, hold)) {
            console_write("usage: charger-policy [off|<resume-percent> <hold-percent>]\n");
            return;
        }
    }
    struct charger_policy_live live;
    charger_policy_live_snapshot(&live);
    console_printf("charger-policy: preview=1 action=%s reason=%s resume=%u hold=%u state=%u epoch=%u generation=%u transitions=%u\n",
        live.policy.hold ? "inhibit-charge" : "firmware", reasons[live.reason],
        (uint64_t)live.policy.resume_percent, (uint64_t)live.policy.hold_percent,
        (uint64_t)live.state,live.epoch,live.generation,live.transitions);
}

static char *trim(char *line) {
    while (is_space(*line)) {
        line++;
    }

    char *end = line;
    while (*end != '\0') {
        end++;
    }

    while (end > line && is_space(end[-1])) {
        end--;
    }
    *end = '\0';

    return line;
}

static char *next_token(char **cursor) {
    if (cursor == NULL || *cursor == NULL) {
        return NULL;
    }

    char *token = trim(*cursor);
    if (*token == '\0') {
        *cursor = token;
        return NULL;
    }

    char *end = token;
    while (*end != '\0' && !is_space(*end)) {
        end++;
    }
    if (*end != '\0') {
        *end++ = '\0';
    }
    *cursor = end;
    return token;
}

static void line_copy(char *destination, size_t capacity, const char *source) {
    size_t i = 0;
    if (capacity == 0) {
        return;
    }
    while (source[i] != '\0' && i + 1 < capacity) {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static bool line_empty(const char *line) {
    return line == NULL || line[0] == '\0';
}

static void monitor_history_add(const char *line) {
    if (line_empty(line)) {
        return;
    }
    if (monitor_history_count > 0 &&
        streq(monitor_history[monitor_history_count - 1], line)) {
        return;
    }
    if (monitor_history_count == MONITOR_HISTORY_MAX) {
        for (uint64_t i = 1; i < MONITOR_HISTORY_MAX; i++) {
            line_copy(monitor_history[i - 1], sizeof(monitor_history[i - 1]), monitor_history[i]);
        }
        monitor_history_count--;
    }
    line_copy(monitor_history[monitor_history_count], sizeof(monitor_history[0]), line);
    monitor_history_count++;
}

static bool read_scan_timeout(char *out) {
    uint64_t deadline = timer_ticks() + 2;
    do {
        if (keyboard_scan_char(out)) {
            return true;
        }
        scheduler_yield();
    } while (timer_ticks() <= deadline);
    return false;
}

static int monitor_input_interrupt(void *context) {
    (void)context;
    return __atomic_load_n(&poweroff_pending, __ATOMIC_ACQUIRE) ? -1 : 0;
}

static bool read_pending_or_keyboard(int *pending, char *out) {
    if (*pending >= 0) {
        *out = (char)*pending;
        *pending = -1;
        return true;
    }
    return keyboard_read_char_checked(out, true, monitor_input_interrupt, NULL) > 0;
}

static bool read_pending_or_scan(int *pending, char *out) {
    if (*pending >= 0) {
        *out = (char)*pending;
        *pending = -1;
        return true;
    }
    return read_scan_timeout(out);
}

static void refresh_monitor_line(const char *prompt,
    const char *line,
    size_t length,
    size_t position) {
    console_putc('\r');
    console_write(prompt);
    console_write(line);
    console_write("\x1b[K\r");
    console_write(prompt);
    for (size_t i = 0; i < position && i < length; i++) {
        console_putc(line[i]);
    }
}

static void line_replace(char *line,
    size_t capacity,
    size_t *length,
    size_t *position,
    const char *source) {
    line_copy(line, capacity, source);
    *length = cstrlen(line);
    *position = *length;
}

static void line_insert(char *line,
    size_t capacity,
    size_t *length,
    size_t *position,
    char c) {
    if (*length + 1 >= capacity) {
        return;
    }
    for (size_t i = *length + 1; i > *position; i--) {
        line[i] = line[i - 1];
    }
    line[*position] = c;
    (*length)++;
    (*position)++;
}

static void line_delete_previous(char *line, size_t *length, size_t *position) {
    if (*position == 0) {
        return;
    }
    (*position)--;
    for (size_t i = *position; i < *length; i++) {
        line[i] = line[i + 1];
    }
    (*length)--;
}

static bool handle_monitor_arrow(char code,
    char *line,
    size_t capacity,
    size_t *length,
    size_t *position,
    uint64_t *history_index,
    char *draft,
    bool *draft_saved) {
    if (code == 'A') {
        if (monitor_history_count == 0 || *history_index == 0) {
            return true;
        }
        if (!*draft_saved && *history_index == monitor_history_count) {
            line_copy(draft, capacity, line);
            *draft_saved = true;
        }
        (*history_index)--;
        line_replace(line, capacity, length, position, monitor_history[*history_index]);
        return true;
    }
    if (code == 'B') {
        if (*history_index >= monitor_history_count) {
            return true;
        }
        (*history_index)++;
        if (*history_index < monitor_history_count) {
            line_replace(line, capacity, length, position, monitor_history[*history_index]);
        } else {
            line_replace(line, capacity, length, position, *draft_saved ? draft : "");
        }
        return true;
    }
    if (code == 'C') {
        if (*position < *length) {
            (*position)++;
        }
        return true;
    }
    if (code == 'D') {
        if (*position > 0) {
            (*position)--;
        }
        return true;
    }
    return false;
}

static bool consume_monitor_escape(int *pending,
    char *line,
    size_t capacity,
    size_t *length,
    size_t *position,
    uint64_t *history_index,
    char *draft,
    bool *draft_saved) {
    char first = 0;
    char code = 0;
    if (!read_pending_or_scan(pending, &first)) {
        return true;
    }
    if (first != '[' && first != 'O') {
        *pending = (unsigned char)first;
        return true;
    }
    if (!read_pending_or_scan(pending, &code)) {
        *pending = (unsigned char)first;
        return true;
    }
    if (!handle_monitor_arrow(code,
            line,
            capacity,
            length,
            position,
            history_index,
            draft,
            draft_saved)) {
        *pending = (unsigned char)code;
    }
    return true;
}

static void read_line(const char *prompt, char *line, size_t capacity) {
    size_t length = 0;
    size_t position = 0;
    uint64_t history_index = monitor_history_count;
    char draft[LINE_MAX];
    int pending = -1;
    bool draft_saved = false;

    if (capacity == 0) {
        return;
    }
    line[0] = '\0';
    draft[0] = '\0';

    for (;;) {
        char c;
        if (!read_pending_or_keyboard(&pending, &c)) {
            line[0] = '\0';
            return;
        }

        if (c == '\n') {
            console_putc('\n');
            line[length] = '\0';
            monitor_history_add(line);
            return;
        }

        if (c == 27) {
            (void)consume_monitor_escape(&pending,
                line,
                capacity,
                &length,
                &position,
                &history_index,
                draft,
                &draft_saved);
            refresh_monitor_line(prompt, line, length, position);
            continue;
        }

        if (c == '[') {
            char code = 0;
            if (read_pending_or_scan(&pending, &code) &&
                handle_monitor_arrow(code,
                    line,
                    capacity,
                    &length,
                    &position,
                    &history_index,
                    draft,
                    &draft_saved)) {
                refresh_monitor_line(prompt, line, length, position);
                continue;
            }
            if (code != 0) {
                pending = (unsigned char)code;
            }
        }

        if (c == '\b' || c == 127) {
            line_delete_previous(line, &length, &position);
            refresh_monitor_line(prompt, line, length, position);
            continue;
        }

        if (c == 1) {
            position = 0;
            refresh_monitor_line(prompt, line, length, position);
            continue;
        }

        if (c == 5) {
            position = length;
            refresh_monitor_line(prompt, line, length, position);
            continue;
        }

        if (c >= 32 && c < 127 && length + 1 < capacity) {
            line_insert(line, capacity, &length, &position, c);
            refresh_monitor_line(prompt, line, length, position);
        }
    }
}

static void print_render_stats(void) {
    struct console_stats stats;
    console_get_stats(&stats);
    console_printf("render: bytes=%u scrolls=%u presents=%u cells=%u fb_write_bytes=%u fb_read_bytes=0\n",
        stats.bytes_received, stats.scrolls, stats.presents, stats.cells_painted,
        stats.framebuffer_bytes_written);
}

static void render_benchmark(bool serial) {
    if (!timer_reference_ready()) {
        console_write("renderbench: calibrated reference unavailable\n");
        return;
    }
    if (!console_sync()) { console_write("renderbench: presenter busy\n"); return; }
    uint64_t width = 0, height = 0, pitch = 0;
    (void)console_framebuffer_info(&width, &height, &pitch);
    bool saved_serial = console_set_serial_output(serial);
    struct console_stats before, after;
    console_get_stats(&before);
    uint64_t start = timer_monotonic_us();
    static const char line[] =
        "AaZz 0123456789 []{} !@#$%^&*() The quick brown fox jumps over the lazy dog. 123\n";
    _Static_assert(sizeof(line) == 82, "benchmark must contain 80 columns plus newline");
    for (unsigned i = 0; i < 1000; i++) console_write_n(line, sizeof(line) - 1);
    bool drained = console_sync();
    uint64_t elapsed = timer_monotonic_us() - start;
    console_get_stats(&after);
    console_set_serial_output(saved_serial);
    console_printf("renderbench: lines=1000 columns=80 serial=%s complete=%s us=%u\n",
        serial ? "on" : "off", drained ? "yes" : "no", elapsed);
    console_printf("renderbench: mode=%ux%u pitch=%u scrolls=%u presents=%u fb_write_bytes=%u fb_read_bytes=0\n",
        width, height, pitch, after.scrolls - before.scrolls, after.presents - before.presents,
        after.framebuffer_bytes_written - before.framebuffer_bytes_written);
}

static void print_latency_sample(const char *name, const struct latency_sample *s) {
    console_printf("latency: %s count=%u max_us=%u total_us=%u over_1ms=%u over_10ms=%u\n",
        name, s->count, s->max_us, s->total_us, s->over_1ms, s->over_10ms);
}

static void command_latency(const char *args) {
    if (streq(args, "reset")) {
        console_printf("latency: reset active=%s\n", latency_reset() ? "yes" : "no");
        return;
    }
    if (streq(args, "off")) latency_stop();
    else if (*args) { console_write("usage: latency [reset|off]\n"); return; }
    struct latency_stats snapshot;
    latency_snapshot(&snapshot);
    console_printf("latency: active=%s reference=%s (sampled sections; gaps include scheduling)\n",
        snapshot.enabled ? "yes" : "no", timer_reference_ready() ? "acpi-pm" : "unavailable");
    static const char *names[] = {"console", "heap", "ahci", "serial", "pmm"};
    for (unsigned i = 0; i < LATENCY_SITE_COUNT; i++) print_latency_sample(names[i], &snapshot.critical[i]);
    static const char *work_names[]={"process-record","process-image","process-memory","process-exit","process-mapping","process-refresh"};
    for(unsigned i=0;i<LATENCY_WORK_COUNT;i++) {
        print_latency_sample(work_names[i],&snapshot.work[i]);
        console_printf("latency: %s entry_if_off=%u (whole operation, includes scheduling)\n",work_names[i],snapshot.work_entry_masked[i]);
    }
    print_latency_sample("timer-gap", &snapshot.tick_gap);
    print_latency_sample("usb-poll-gap", &snapshot.input_poll_gap);
    keyboard_print_status();
}

static void render_stress(void) {
    if (!timer_reference_ready()) { console_write("renderstress: calibrated reference unavailable\n"); return; }
    console_write("renderstress: running for 3 seconds; type letters, Esc stops\n");
    if (!console_sync()) { console_write("renderstress: presenter busy\n"); return; }
    bool serial = console_set_serial_output(false);
    uint64_t start = timer_monotonic_us(), ticks = timer_ticks();
    uint64_t dropped = keyboard_dropped_count(), keys = 0, lines = 0;
    char input[65];
    unsigned captured = 0;
    bool stopped = false;
    static const char line[] = "AaZz sustained output: type while scrolling; Escape ends the test.\n";
    /* A finite iteration guard also stops the test if the reference stalls. */
    for (unsigned batch = 0; batch < 100000 && timer_monotonic_us() - start < 3000000; batch++) {
        for (unsigned i = 0; i < 32; i++) { console_write(line); lines++; }
        char c;
        while (keyboard_try_read_char(&c)) {
            if (c == 27) { stopped = true; break; }
            keys++;
            if (c >= 32 && c <= 126 && captured < sizeof(input) - 1) input[captured++] = c;
        }
        if (stopped) break;
        scheduler_yield();
    }
    bool drained = console_sync();
    uint64_t elapsed = timer_monotonic_us() - start;
    ticks = timer_ticks() - ticks;
    dropped = keyboard_dropped_count() - dropped;
    console_set_serial_output(serial);
    input[captured] = 0;
    console_printf("renderstress: lines=%u us=%u ticks=%u keys=%u dropped=%u complete=%s stopped=%s\n",
        lines, elapsed, ticks, keys, dropped, drained ? "yes" : "no", stopped ? "yes" : "no");
    console_printf("renderstress: input=%s\n", input);
}

static void print_help(void) {
#ifdef SRVROS_SELFHOST
    console_write("developer workspace: workspace install | workspace commit (both unmount)\n");
    console_write("usbwrite <usbN> <512-byte sector count> ERASE  (blank removable drive only, see block)\n");
#endif
    console_write("commands: help clear bootinfo machine hwdiag dmesg mem memstat ticks renderstat renderbench [serial] renderstress fpustress latency [reset|off] heap workers semaphoretest acpiworktest scitest [arm|status|stop] block filesystems mount unmount df sync usbmedia eject workspace fsck pci gpu spi spiregs acpiinput xhci xhcireset <slot> <dci> xhciintrcheck <1..255> xhciep0check <1..255> xhciep0 <1..255> xhcislot <1..255> xhcistop xhcireclaim audio [test|stop|speakers|headphones] thermal smc smc-probe smc-keyboard-trial smc-fan-trial power charger-policy sdhci camera net ps bg kill echo ls [dir] cat write elf run [args]\n");
    console_write("storage: mount [[type|auto] device /path] | mount -w type device /path | unmount /path | df [path] | fsck [/path] | sync\n");
    console_write("workspace: status | mount <UUID> | shell | sync | unmount\n");
    console_write("desktop home: open the desktop on mounted Home; Ctrl+Alt+Esc exits\n");
    console_write("desktop battery: ordinary Home session with opt-in battery monitoring; Ctrl+Alt+Esc exits\n");
    console_write("reboot: flush storage and return through the normal boot entry\n");
    console_write("poweroff: flush storage and turn off the machine\n");
}

static void command_pci(void);
static void command_ps(void);

void machine_report(void) {
    struct machine_detection detected = machine_current();
    const struct machine_profile *p = detected.profile;
    const char *hex = "0123456789abcdef";
    unsigned product = p ? p->topcase : 0;
    char topcase[5] = {0};
    for (unsigned i = 0; i < 4; i++) topcase[i] = hex[(product >> (12 - 4 * i)) & 15];
    console_printf("machine-profile: v=1 source=smbios status=%s model=%s input=%s topcase=%s scale_hint=%u mode=observe\n",
        machine_status_name(detected.status), p ? p->model : "none", p ? machine_input_name(p->input) : "none",
        topcase, (uint64_t)(p ? p->scale : 1));
}

static void command_bootinfo(void) {
    struct console_display_info display;
    if (console_display_info(&display)) {
        console_printf("display: %ux%u pitch=%u bpp=%u model=%u rgb=%u:%u %u:%u %u:%u\n",
            display.width,
            display.height,
            display.pitch,
            (uint64_t)display.bpp,
            (uint64_t)display.memory_model,
            (uint64_t)display.red_mask_size,
            (uint64_t)display.red_mask_shift,
            (uint64_t)display.green_mask_size,
            (uint64_t)display.green_mask_shift,
            (uint64_t)display.blue_mask_size,
            (uint64_t)display.blue_mask_shift);
    } else {
        console_write("display: unavailable\n");
    }

    console_printf("timer: ticks=%u\n", timer_ticks());
    console_printf("pci: devices=%u config=%s\n", pci_device_count(), pci_config_backend_name());
    acpi_print_status();
    acpi_print_input_diagnostics();
    intel_gfx_print_status();
    lpss_spi_print_status();
    pci_print_input_bus_candidates();
    xhci_print_status();
    block_print_status();
}

static void storage_command(const char *command,char *args);

static void command_hwdiag(void) {
    console_write("hwdiag: begin\n");
    console_write("== bootinfo ==\n");
    command_bootinfo();
    console_write("== pci ==\n");
    command_pci();
    console_write("== memory ==\n");
    pmm_print_status();
    console_printf("heap: total=%u free=%u used=%u bytes\n",
        heap_total_bytes(),
        heap_free_bytes(),
        heap_used_bytes());
    console_write("== scheduler ==\n");
    scheduler_print_status();
    workqueue_print_status();
    console_write("== network ==\n");
    e1000_print_status();
    net_print_status();
    console_write("== mounts ==\n");
    storage_command("mount",NULL);
    console_write("== fsck ==\n");
    char root[]="/fat";
    storage_command("fsck",root);
    console_write("== processes ==\n");
    command_ps();
    console_write("== dmesg tail ==\n");
    bootlog_dump(4096);
    console_write("hwdiag: end\n");
}

static bool child_seen(char children[LS_CHILDREN_MAX][LS_CHILD_NAME_MAX], uint64_t count, const char *name) {
    for (uint64_t i = 0; i < count; i++) {
        if (streq(children[i], name)) {
            return true;
        }
    }
    return false;
}

static void remember_child(char children[LS_CHILDREN_MAX][LS_CHILD_NAME_MAX], uint64_t *count, const char *name) {
    if (*count >= LS_CHILDREN_MAX || child_seen(children, *count, name)) {
        return;
    }

    uint64_t i = 0;
    while (name[i] != '\0' && i + 1 < LS_CHILD_NAME_MAX) {
        children[*count][i] = name[i];
        i++;
    }
    children[*count][i] = '\0';
    (*count)++;
}

static uint64_t command_ls(const char *args) {
    uint64_t count = vfs_count();
    char directory[160];
    char prefix[160];
    char children[LS_CHILDREN_MAX][LS_CHILD_NAME_MAX];
    uint64_t child_count = 0;
    bool found = false;
    uint64_t files = 0;

    if (count == 0) {
        console_write("vfs is empty\n");
        return 0;
    }

    char *trimmed_args = args != NULL ? trim((char *)args) : NULL;
    if (trimmed_args == NULL || trimmed_args[0] == '\0') {
        trimmed_args = "/";
    }

    uint64_t directory_length = 0;
    while (trimmed_args[directory_length] != '\0' && directory_length + 1 < sizeof(directory)) {
        directory[directory_length] = trimmed_args[directory_length];
        directory_length++;
    }
    directory[directory_length] = '\0';
    while (directory_length > 1 && directory[directory_length - 1] == '/') {
        directory[--directory_length] = '\0';
    }

    const char *target=vfs_follow_links(directory);
    if(!target || cstrlen(target)>=sizeof(directory)) {
        console_write("ls: not found\n");
        return 0;
    }
    if(target!=directory) for(unsigned i=0;(directory[i]=target[i]);i++) {}
    if (!vfs_prepare_directory(directory)) {
        console_write("ls: cannot enumerate directory\n");
        return 0;
    }
    if (streq(directory, "/")) {
        prefix[0] = '/';
        prefix[1] = '\0';
    } else {
        uint64_t i = 0;
        while (directory[i] != '\0' && i + 2 < sizeof(prefix)) {
            prefix[i] = directory[i];
            i++;
        }
        if (i == 0 || i + 2 >= sizeof(prefix)) {
            console_write("ls: path too long\n");
            return 0;
        }
        prefix[i++] = '/';
        prefix[i] = '\0';
    }

    for (uint64_t i = 0;; i++) {
        const struct vfs_node *node;
        char view_path[SRV_PATH_MAX];
        int status=vfs_namespace_system_list(i,view_path,sizeof(view_path),&node);
        if(status==0) break;
        if(status<0) { console_write("ls: namespace enumeration failed\n");return 0; }

        if (streq(view_path, directory)) {
            console_printf("%s %u bytes\n", view_path, node->size);
            found = true;
            continue;
        }

        if (!starts_with(view_path, prefix)) {
            continue;
        }

        const char *rest = view_path + cstrlen(prefix);
        if (rest[0] == '\0') {
            continue;
        }

        char child[LS_CHILD_NAME_MAX];
        uint64_t child_length = 0;
        while (rest[child_length] != '\0' &&
            rest[child_length] != '/' &&
            child_length + 1 < sizeof(child)) {
            child[child_length] = rest[child_length];
            child_length++;
        }
        child[child_length] = '\0';

        if (child[0] == '\0') {
            continue;
        }

        if (rest[child_length] == '/') {
            if (!child_seen(children, child_count, child)) {
                console_printf("%s/\n", child);
                remember_child(children, &child_count, child);
            }
            found = true;
        } else if(node->type==VFS_NODE_SYMLINK) {
            console_printf("%s@\n",child);
            found=true;
        } else if(node->type==VFS_NODE_DIRECTORY) {
            if(!child_seen(children,child_count,child)) {
                console_printf("%s/\n",child);
                remember_child(children,&child_count,child);
            }
            found=true;
        } else {
            files++;
            console_printf("%s %u bytes\n", child, node->size);
            found = true;
        }
    }

    if (!found) {
        console_write("ls: not found\n");
    }
    return files;
}

static void command_cat(const char *path) {
    if (path == NULL || path[0] == '\0') {
        console_write("usage: cat /path\n");
        return;
    }

    const struct vfs_node *node = vfs_namespace_system_lookup(path);
    const uint8_t *data;
    uint64_t size;

    if (node == NULL || !vfs_read_all(node, &data, &size)) {
        console_printf("cat: not found: %s\n", path);
        return;
    }

    for (uint64_t i = 0; i < size; i++) {
        console_putc((char)data[i]);
    }

    if (size == 0 || data[size - 1] != '\n') {
        console_putc('\n');
    }
    vfs_release_data(node, data);
}

static void command_write(char *args) {
    if (args == NULL || args[0] == '\0') {
        console_write("usage: write /fat/name text\n");
        return;
    }

    char *path = args;
    while (*args != '\0' && !is_space(*args)) {
        args++;
    }
    if (*args == '\0') {
        console_write("usage: write /fat/name text\n");
        return;
    }
    *args++ = '\0';
    args = trim(args);
    if (*args == '\0') {
        console_write("usage: write /fat/name text\n");
        return;
    }

    uint64_t length = 0;
    while (args[length] != '\0') {
        length++;
    }

    char storage[SRV_PATH_MAX];
    if (!vfs_namespace_system_resolve(path,storage,sizeof(storage)) ||
        process_has_open_vfs_prefix(storage) ||
        !fs_write_file(storage, (const uint8_t *)args, length)) {
        console_write("write: failed\n");
        return;
    }
    console_printf("write: %s %u bytes\n", path, length);
}

static void command_elf(const char *path) {
    if (path == NULL || path[0] == '\0') {
        console_write("usage: elf /path\n");
        return;
    }

    const struct vfs_node *node = vfs_namespace_system_lookup(path);
    const uint8_t *data;
    uint64_t size;
    struct elf64_info info;

    if (node == NULL || !vfs_read_all(node, &data, &size)) {
        console_printf("elf: not found: %s\n", path);
        return;
    }

    if (!elf64_probe(data, size, &info)) {
        console_printf("elf: invalid elf64: %s\n", path);
        vfs_release_data(node, data);
        return;
    }

    console_printf("elf: type=%u machine=%u entry=%x phoff=%u phnum=%u\n",
        (uint64_t)info.type,
        (uint64_t)info.machine,
        info.entry,
        info.program_header_offset,
        (uint64_t)info.program_header_count);
    vfs_release_data(node, data);
}

static void command_pci(void) {
    uint64_t count = pci_device_count();
    console_printf("pci: devices=%u\n", count);

    for (uint64_t i = 0; i < count; i++) {
        const struct pci_device *dev = pci_device_at(i);
        console_printf("bus=%u dev=%u fn=%u vendor=%x device=%x class=%x subclass=%x if=%x %s irq=%u bar0=%x\n",
            (uint64_t)dev->bus,
            (uint64_t)dev->device,
            (uint64_t)dev->function,
            (uint64_t)dev->vendor_id,
            (uint64_t)dev->device_id,
            (uint64_t)dev->class_code,
            (uint64_t)dev->subclass,
            (uint64_t)dev->prog_if,
            pci_class_name(dev->class_code, dev->subclass),
            (uint64_t)dev->interrupt_line,
            (uint64_t)dev->bar[0]);
    }
}

static void command_unmount(const char *mountpoint) {
    if (mountpoint == NULL || mountpoint[0] == '\0') {
        console_write("usage: unmount /mountpoint\n");
        return;
    }

    if (air72_mounted && streq(mountpoint,air72_path)) {
        console_write("Use ssd close to unmount and stop the controller.\n");
        return;
    }
    if (ssd_session && (streq(mountpoint, "/ssd") || streq(mountpoint, "/work"))) {
        console_write("SSD trial owns this mount. Type reboot to finish.\n");
        return;
    }
    if (usb_media_managed(mountpoint)) {
        console_write(usb_media_eject(mountpoint)?"eject: queued\n":"eject: device unavailable\n");
        return;
    }
    if (streq(mountpoint, workspace_mountpoint()) && workspace_active()) {
        workspace_unmount();
        return;
    }
    if (process_has_open_vfs_prefix(mountpoint)) {
        console_printf("unmount: busy: %s\n", mountpoint);
        return;
    }

    if (!fs_unmount(mountpoint)) {
        console_printf("unmount: busy or not mounted: %s\n", mountpoint);
        return;
    }
}

static void command_workspace(char *args) {
    char *cursor = args;
    char *action = args ? next_token(&cursor) : NULL;
    char *uuid = action ? next_token(&cursor) : NULL;
    if (!action || (streq(action, "status") && !uuid)) workspace_status();
    else if (streq(action, "mount") && uuid && !next_token(&cursor)) workspace_mount(uuid);
#ifdef SRVROS_SELFHOST
    else if (streq(action, "install") && !uuid) {
        console_write(workspace_deploy(false) ? "developer: trial ready, reboot to test\n" :
            "developer: installation failed or refused, check workspace status\n");
    } else if (streq(action, "commit") && !uuid) {
        console_write(workspace_deploy(true) ? "developer: trial committed\n" :
            "developer: commit failed or refused, check workspace status\n");
    }
#endif
    else if (streq(action, "shell") && !uuid) {
        if (!workspace_active() || !fs_is_writable(workspace_mountpoint()))
            console_write("workspace: mount a writable workspace first\n");
        else process_run_elf_args("/fat/bin/sh", streq(workspace_mountpoint(), "/out") ?
            "--workspace /out/srvros-work" : "--workspace /work/srvros-work");
    }
    else if (streq(action, "sync") && !uuid) {
        if (!workspace_sync()) console_write("workspace: sync failed\n");
    } else if (streq(action, "unmount") && !uuid) {
        if (ssd_session) command_unmount("/work");
        else workspace_unmount();
    }
    else console_write("usage: workspace [status|mount UUID|shell|sync|unmount]\n");
}

static void command_net(const char *args) {
    if (args == NULL || args[0] == '\0') {
        e1000_print_status();
        net_print_status();
        return;
    }

    if (streq(args, "poll")) {
        uint64_t count = e1000_poll(16, true);
        console_printf("net: poll received=%u\n", count);
    } else if (streq(args, "pollq")) {
        uint64_t count = e1000_poll(16, false);
        console_printf("net: poll received=%u\n", count);
    } else if (streq(args, "tx")) {
        e1000_send_test_frame();
    } else if (streq(args, "stack")) {
        net_print_status();
    } else {
        console_write("usage: net [poll|pollq|tx|stack]\n");
    }
}

static void command_ps(void) {
    console_write("pid name status\n");
    uint64_t cursor = 0;
    bool any = false;
    for (;;) {
        uint64_t pid = 0;
        const char *name = "";
        const char *state = "";
        cursor = process_list(cursor, &pid, &name, &state);
        if (cursor == 0) {
            break;
        }
        any = true;
        console_printf("%u %s %s\n", pid, name, state);
    }
    if (!any) {
        console_write("no userspace processes\n");
    }
}

void monitor_run_a1466_capture(void) {
    console_write("\n");
    console_write("a1466-capture: begin\n");
    console_write("a1466-capture: automatic post-boot diagnostics; keyboard input not required\n");

    console_write("== hwdiag ==\n");
    command_hwdiag();

    console_write("== dmesg 8192 ==\n");
    bootlog_dump(8192);

    console_write("== spi ==\n");
    lpss_spi_print_status();

    console_write("== spiregs ==\n");
    lpss_spi_print_registers();

    console_write("== acpiinput ==\n");
    acpi_print_input_diagnostics();

    console_write("== pci ==\n");
    command_pci();

    console_write("== xhci ==\n");
    xhci_print_status();

    console_write("== block ==\n");
    block_print_status();

    console_write("== final spi/input summary ==\n");
    lpss_spi_print_status();
    lpss_spi_print_registers();
    keyboard_print_status();
    xhci_print_input_summary();

    console_write("a1466-capture: end\n");
    console_write("a1466-capture: persisted in /fat/var/log/boot.log when /fat is writable\n");
}

static void command_bg(const char *path) {
    if (path == NULL || path[0] == '\0') {
        console_write("usage: bg /path\n");
        return;
    }

    if (!process_start_background(path)) {
        console_write("bg: failed\n");
    }
}

static void command_run(char *args) {
    if (args == NULL || args[0] == '\0') {
        console_write("usage: run /path [args]\n");
        return;
    }

    char *path = args;
    while (*args != '\0' && !is_space(*args)) {
        args++;
    }
    if (*args != '\0') {
        *args++ = '\0';
        args = trim(args);
    }

    process_run_elf_args(path, args);
}

static void command_kill(const char *target) {
    if (target != NULL && target[0] != '\0') {
        uint64_t pid = 0;
        for (uint64_t i = 0; target[i] >= '0' && target[i] <= '9'; i++) {
            pid = pid * 10 + (uint64_t)(target[i] - '0');
        }
        if (pid == 0 || !process_kill_pid(pid)) {
            console_write("kill: no such process\n");
            return;
        }
        console_write("kill: requested process stop\n");
        return;
    }

    if (!process_kill_background()) {
        console_write("kill: no background process\n");
        return;
    }

    console_write("kill: requested background stop\n");
}

/* Monitor file commands share the same owner as syscall pathname operations.
 * Keep it until the VFS snapshot is released or the mutation is published. */
struct monitor_fs_scope { uint64_t flags; bool held; };
static struct monitor_fs_scope monitor_fs_begin(void) {
    struct monitor_fs_scope scope;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(scope.flags) : : "memory");
    scheduler_io_wait();
    scope.held=scheduler_io_begin();
    return scope;
}
static void monitor_fs_end(struct monitor_fs_scope scope) {
    if(scope.held) scheduler_io_end();
    if(scope.flags & (1ull<<9)) __asm__ volatile("sti" : : : "memory");
}
/* The storage owner pins the enumerated mount and its borrowed strings
 * through printing, checking and any intervening device service windows. */
static void storage_list(const char *command,const char *path) {
    bool check=streq(command,"fsck"), space=streq(command,"df");
    char resolved[SRV_PATH_MAX];
    if(space && path && !vfs_namespace_system_resolve(path,resolved,sizeof resolved)) {
        console_write("df: invalid path\n");
        return;
    }
    if(space && path) path=resolved;
    unsigned shown=0;
    for(unsigned i=0;;i++) {
        struct fs_volume v;
        const struct fs_driver *d=fs_mount_at(i,&v);
        if(!d) break;
        if(path && !(space ? fs_same_mount(path,v.path) : streq(path,v.path))) continue;
        shown++;
        if(check) {
            console_printf("fsck: %s type=%s\n",v.path,d->name);
            if(d->check_print) d->check_print(v.path);
            else console_printf("fsck: unsupported for %s\n",d->name);
        } else if(space) {
            struct fs_info info;
            if(!fs_statfs(v.path,&info)) {
                console_printf("df: statistics unavailable for %s\n",v.path);
                continue;
            }
            console_printf("df: %s type=%s device=%s mode=%s blocks=%u available=%u block_size=%u\n",
                v.path,d->name,v.source,v.writable?"rw":"ro",info.blocks,info.blocks_available,info.block_size);
        } else {
            console_printf("%s: %s device=%s",d->name,v.path,v.source);
            if(v.allocation_unit) console_printf(" files=%u cluster=%u",v.files,v.allocation_unit);
            console_printf(" write=%s\n",v.writable?"yes":"no");
        }
    }
    if(!shown) console_printf("%s: %s\n",command,path?"not mounted":"no mounts");
}

static void command_mount(char *args) {
    char *first=next_token(&args);
    if(!first) { storage_list("mount",NULL);return; }
    bool require_write=streq(first,"-w");
    if(require_write) first=next_token(&args);
    char *second=next_token(&args), *third=next_token(&args);
    const char *type=third && !streq(first,"auto") ? first : NULL;
    const char *name=third ? second : first;
    const char *path=third ? third : second;
    if((require_write && !type) || !path || path[0]!='/' || next_token(&args)) {
        console_write("usage: mount [type|auto] <block-device> /mountpoint | mount -w type <block-device> /mountpoint\n");
        return;
    }
    if(type && !fs_driver_named(type)) {
        console_printf("mount: unknown filesystem: %s\n",type);
        return;
    }
    struct block_device *device=block_find(name);
    if(!device) {
        console_printf("mount: no such block device: %s\n",name);
        return;
    }
    char resolved[SRV_PATH_MAX];
    if(!vfs_namespace_system_resolve(path,resolved,sizeof resolved) || !streq(path,resolved)) {
        console_write("mount: failed: invalid or projected path\n");
        return;
    }
    const struct fs_driver *d=require_write?fs_driver_named(type):fs_mount_request(type,path,device);
    if(require_write && !fs_mount_block(d,path,device,FS_REQUIRE_WRITE)) d=NULL;
    if(!d) { console_write("mount: failed\n");return; }
    console_printf("mount: %s on %s type=%s mode=%s\n",name,path,d->name,fs_is_writable(path)?"rw":"ro");
}

static void storage_command(const char *command,char *args) {
    struct monitor_fs_scope scope=monitor_fs_begin();
    if(!scope.held) console_write("filesystem: storage admission failed\n");
#ifdef SRVROS_SELFHOST
    else if(streq(command,"usbwrite")) {
        char *name=next_token(&args);
        const char *size=next_token(&args);
        char *confirm=next_token(&args);
        unsigned sectors;
        if(!name || !size || !read_number(&size,UINT32_MAX,&sectors) || *size ||
           !confirm || !streq(confirm,"ERASE") || next_token(&args))
            console_write("usage: usbwrite <usbN> <512-byte sector count> ERASE\n");
        else usb_storage_install(block_find(name),sectors);
    }
#endif
    else if(streq(command,"mount")) command_mount(args);
    else {
        char *path=next_token(&args);
        if(next_token(&args) || (path && (streq(command,"filesystems") || streq(command,"sync"))))
            console_printf("%s: unexpected argument\n",command);
        else if(streq(command,"filesystems")) {
            for(unsigned i=0;fs_drivers[i];i++) {
                const struct fs_driver *d=fs_drivers[i];
                console_printf("filesystem: %s probe=%s check=%s\n",d->name,d->probe?"yes":"no",d->check_print?"yes":"no");
            }
        } else if(streq(command,"sync")) {
            int64_t files=process_file_sync_all();
            bool devices=block_flush_all();
            console_write(files>=0 && devices?"sync: complete\n":"sync: failed\n");
        } else if(streq(command,"unmount")) command_unmount(path);
        else storage_list(command,path);
    }
    monitor_fs_end(scope);
}

static uint64_t monitor_file_command(const char *command,char *args) {
    uint64_t files = 0;
    struct monitor_fs_scope scope=monitor_fs_begin();
    if(!scope.held) console_write("filesystem: storage admission failed\n");
    else if(streq(command,"ls")) files = command_ls(args);
    else if(streq(command,"cat")) {
        uint64_t before = ssd_session ? ext4_selected_bytes("/ssd") : 0;
        command_cat(args);
        if (ssd_session && ext4_selected_bytes("/ssd") > before)
            ssd_console_bytes += ext4_selected_bytes("/ssd") - before;
    }
    else if(streq(command,"write")) command_write(args);
    else command_elf(args);
    monitor_fs_end(scope);
    return files;
}

static void command_smc_probe(char *args) {
    if (!*args) {
        struct smc_probe_result result;
        smc_probe_status(&result);
        console_printf("smc-probe: kind=%u state=%u fan=%u length=%u error=%x",
            (uint64_t)result.kind, (uint64_t)result.state, (uint64_t)result.fan,
            (uint64_t)result.length, (uint64_t)result.error);
        if (result.state == SMC_PROBE_DONE) {
            console_write(" metadata=");
            for (unsigned i = 0; i < sizeof(result.metadata); ++i)
                console_printf(" %x", (uint64_t)result.metadata[i]);
            if (result.kind == SMC_PROBE_KEYBOARD) {
                console_write(" evidence=metadata-only");
            } else {
                console_write(" data=");
                for (unsigned i = 0; i < result.length && i < sizeof(result.value); ++i)
                    console_printf(" %x", (uint64_t)result.value[i]);
                if (result.kind == SMC_PROBE_ALS && result.als_valid)
                    console_printf(" alv0_raw_level=%u sampled_us=%u",
                        (uint64_t)result.alv0_raw_level,result.sampled_us);
            }
        }
        console_write("\n");
        return;
    }
    char *argument = args;
    while (*argument && !is_space(*argument))
        argument++;
    if (*argument)
        *argument++ = '\0';
    argument = trim(argument);
    enum smc_probe_kind kind = 0;
    if (streq(args, "als")) kind = SMC_PROBE_ALS;
    else if (streq(args, "keyboard")) kind = SMC_PROBE_KEYBOARD;
    else if (streq(args, "fan-mode")) kind = SMC_PROBE_FAN_MODE;
    else if (streq(args, "fan-target")) kind = SMC_PROBE_FAN_TARGET;
    else if (streq(args, "fan-min")) kind = SMC_PROBE_FAN_MIN;
    else if (streq(args, "fan-max")) kind = SMC_PROBE_FAN_MAX;
    unsigned fan = 0;
    const char *scan = argument;
    if (!kind || (kind >= SMC_PROBE_FAN_TARGET && !read_number(&scan, 1, &fan)) || *scan) {
        console_write("usage: smc-probe [als|keyboard|fan-mode|fan-target <0..1>|fan-min <0..1>|fan-max <0..1>]\n");
        return;
    }
    console_write(smc_probe_request(kind, fan) ? "smc-probe: queued\n" : "smc-probe: unavailable or busy\n");
}

static void command_smc_keyboard_trial(char *args) {
    if (!*args) {
        struct smc_keyboard_trial_status status;
        smc_keyboard_trial_status(&status);
        console_printf("smc-keyboard-trial: state=%u outcome=%u writes=%u errors=%u restored=%u\n",
            (uint64_t)status.state,(uint64_t)status.result.outcome,(uint64_t)status.result.writes,
            (uint64_t)status.result.errors,(uint64_t)status.result.restore_transaction_completed);
        return;
    }
    const char *scan=args;unsigned level;
    if (!read_number(&scan,255,&level) || *scan) {
        console_write("usage: smc-keyboard-trial [0..255]\n");return;
    }
    console_write(smc_keyboard_trial_request(level) ? "smc-keyboard-trial: queued\n" :
        "smc-keyboard-trial: unavailable or busy\n");
}

static void command_smc_fan_trial(char *args) {
    char *cursor=args,*fan_text=next_token(&cursor);
    if(!fan_text) {
        struct smc_fan_trial_status status;smc_fan_trial_status(&status);
        const struct smc_fan_trial_result *r=&status.result;
        console_printf("smc-fan-trial: state=%u outcome=%u mode=%u target=%u min=%u max=%u reads=%u writes=%u errors=%u captured=%u restored=%u\n",
            (uint64_t)status.state,(uint64_t)r->outcome,(uint64_t)r->original_mode,
            (uint64_t)r->original_target,(uint64_t)r->minimum,(uint64_t)r->maximum,
            (uint64_t)r->reads,(uint64_t)r->writes,(uint64_t)r->errors,
            (uint64_t)r->captured,(uint64_t)r->restoration_verified);
        return;
    }
    char *target_text=next_token(&cursor);const char *a=fan_text,*b=target_text;
    unsigned fan,target;
    if(!target_text || next_token(&cursor) || !read_number(&a,1,&fan) || *a ||
       !read_number(&b,65535,&target) || *b) {
        console_write("usage: smc-fan-trial [<fan> <raw-target>]\n");return;
    }
    console_write(smc_fan_trial_request(fan,target)?"smc-fan-trial: queued\n":
        "smc-fan-trial: unavailable or busy\n");
}

static bool camera_export_read(void *context,uint8_t *frame,size_t capacity,size_t *length) {
    (void)context;return xhci_uvc_capture_once(frame,capacity,32,length);
}
static bool camera_export_retired(void *context) {
    (void)context;return xhci_uvc_status()==XHCI_UVC_FINISHED;
}
static bool camera_export_write(void *context,const char *path,const uint8_t *frame,size_t length) {
    (void)context;
    struct monitor_fs_scope scope=monitor_fs_begin();
    char storage[SRV_PATH_MAX];
    bool ok=scope.held && vfs_namespace_system_resolve(path,storage,sizeof(storage)) &&
        !process_has_open_vfs_prefix(storage) && fs_write_file(storage,frame,length);
    monitor_fs_end(scope);return ok;
}
static void command_camera(char *args) {
    static const char *const states[] = {"absent", "ready", "ambiguous", "finished", "held"};
    enum xhci_uvc_status state = xhci_uvc_status();
    char *cursor=args;
    char *action=next_token(&cursor);
    if (!action) {
        console_printf("camera: %s\n", states[state]);
        return;
    }
    char *path=next_token(&cursor);
    if (!streq(action,"capture") || (path && path[0]!='/') || next_token(&cursor)) {
        console_write("usage: camera [capture [<absolute-path>]]\n");
        return;
    }
    if (state != XHCI_UVC_READY) {
        console_printf("camera: capture unavailable state=%s\n", states[state]);
        return;
    }
    const size_t capacity = 1024 * 1024;
    uint8_t *frame = kmalloc(capacity);
    if (!frame) {
        console_write("camera: frame buffer unavailable\n");
        return;
    }
    size_t length = 0;
    if (path) {
        const struct camera_export_ops ops={camera_export_read,camera_export_retired,camera_export_write};
        enum camera_export_result result=camera_export_capture(&ops,NULL,path,frame,capacity,&length);
        if (result==CAMERA_EXPORT_OK)
            console_printf("camera: saved %s frame_bytes=%u slot_retired=1\n",path,(uint64_t)length);
        else console_printf("camera: save failed result=%u state=%s\n",
            (uint64_t)result,states[xhci_uvc_status()]);
    } else if (xhci_uvc_capture_once(frame, capacity, 32, &length)) {
        bool markers = length >= 4 && frame[0] == 0xff && frame[1] == 0xd8 &&
            frame[length - 2] == 0xff && frame[length - 1] == 0xd9;
        console_printf("camera: frame_bytes=%u jpeg_markers=%u slot_retired=1\n",
            (uint64_t)length, (uint64_t)markers);
    } else {
        console_printf("camera: capture failed state=%s\n", states[xhci_uvc_status()]);
    }
    /* The capture adapter DMAs only into its retained controller pages. */
    kfree(frame);
}

static char ssd_receipt[] = "/work/srvros-work/air62-ssd-browse-0000000000000000.log";
static char ssd_report[32768];
static const char *ssd_output = ssd_receipt;

/* A regular desktop may be reopened on another boot of the same
 * release. Automated trials always require the exact unused receipt. */
static void ssd_set_release(const char release[16]) {
    char *digits = ssd_receipt + sizeof(ssd_receipt) - sizeof("0000000000000000.log");
    for (unsigned i = 0; i < 16; ++i) digits[i] = release[i];
}

static bool ssd_select_output(bool attended) {
    static char next[sizeof(ssd_receipt) + 3];
    ssd_output = ssd_receipt;
    if (!vfs_lookup(ssd_receipt)) return true;
    if (!attended) return false;
    const unsigned prefix = sizeof(ssd_receipt) - sizeof(".log");
    for (unsigned i = 0; i < prefix; i++) next[i] = ssd_receipt[i];
    next[prefix] = '-';
    for (unsigned i = 0; i < sizeof(".log"); i++) next[prefix+3+i] = ".log"[i];
    for (unsigned n = 1; n <= 99; n++) {
        next[prefix+1] = '0' + n/10;
        next[prefix+2] = '0' + n%10;
        if (!vfs_lookup(next)) {
            ssd_output = next;
            return true;
        }
    }
    return false;
}
static uint64_t ssd_used;
static bool ssd_retired;

/* Copy only the controlled probe and retirement sections. Never save
 * interactive command lines or the contents displayed by cat. */
static bool ssd_append(uint64_t start) {
    uint64_t length = bootlog_total() - start;
    if (!length || length > sizeof(ssd_report) - ssd_used ||
        bootlog_snapshot(ssd_report + ssd_used, length, NULL) != length) return false;
    ssd_used += length;
    return true;
}

static bool ssd_finish(bool verified) {
    if (!ssd_retired) {
        uint64_t start = bootlog_total();
        if (ahci_air62_browsing()) {
            if (process_has_open_vfs_prefix("/ssd") || !fs_unmount("/ssd")) {
                console_write("SSD busy. Close files and retry.\n");
                return false;
            }
            enum ahci_probe_result stop = ahci_air62_stop();
            if (stop == AHCI_PROBE_UNSAFE) {
                console_write("SSD stop unproved. Photograph screen and restart manually.\n");
                return false;
            }
            if (stop != AHCI_PROBE_PASS) {
                verified = false;
                console_write("SSD stopped with a fault. Saving failure report to USB.\n");
            }
        }
        if (ssd_auto) {
            console_printf("air62-ssd-auto: listed=%u desktop_us=%u\n", ssd_listing_files, ssd_desktop_us);
            verified = verified && ssd_desktop_us >= 60000000 &&
                (ssd_regular ? (ssd_listing_files == 18 && ssd_console_bytes == 410 &&
                                ssd_desktop_bytes == 7652 && ssd_doc_entries > 256) :
                 ssd_general ? (ssd_listing_files == 18 && ssd_console_bytes == 468 && ssd_desktop_bytes == 6111)
                             : (ssd_listing_files == 6 && ssd_console_bytes == 1499 && ssd_desktop_bytes >= 1499));
        }
        if (ssd_regular && ssd_auto)
            console_printf("air62-ssd-desktop: doc_entries=%u\n",ssd_doc_entries);
        if (ssd_health) ahci_ssd_health();
        if (ssd_standard) {
            console_printf("air62-ssd-standard: launches=%u exits=%u desktop_us=%u\n",
                ssd_launches, ssd_exits, ssd_desktop_us);
            verified = verified && ssd_launches && ssd_launches == ssd_exits;
        }
        console_printf("air62-ssd-session: console_bytes=%u desktop_bytes=%u desktop_exit=%s commands=%u\n",
            ssd_console_bytes, ssd_desktop_bytes, ssd_desktop_exit ? "yes" : "no", ahci_air62_reads());
        bool complete = verified && ssd_console_bytes && ssd_desktop_bytes && ssd_desktop_exit;
        /* Ordinary use need not include the diagnostic cat and Text reads.
         * Never count that as trial acceptance or hide a failed stop. */
        bool closed = ssd_integrated && !ssd_auto && verified && ssd_desktop_exit;
        console_printf("air62-ssd: result=%s internal_mounted=no ata_writes=0\n",
            complete ? "PASS" : closed ? "CLOSED" : "FAIL");
        if (!ssd_append(start)) return false;
        ssd_retired = true;
    }
    if (!workspace_active() || vfs_lookup(ssd_output) ||
        !fs_write_file(ssd_output, (const uint8_t *)ssd_report, ssd_used)) {
        console_write("Unable to save SSD report. Check USB workspace.\n");
        return false;
    }
    if (ssd_integrated && !ssd_auto) console_printf("SSD diagnostics saved to %s\n", ssd_output);
    ssd_session = false;
    return true;
}

bool monitor_air62_ssd(const char *cmdline, const char release[16], bool automatic, bool general, bool desktop, enum air62_desktop_mode mode) {
    bool integrated = mode != AIR62_CAPTURE;
    if ((mode == AIR62_STANDARD || mode == AIR62_HEALTH) && automatic) return false;
    if (integrated && (!desktop || !general)) return false;
    ssd_set_release(release);
    if (!workspace_active() || !fs_is_writable("/work") || !ssd_select_output(integrated && !automatic)) return false;
    uint64_t start = bootlog_total();
    console_printf("air62-ssd: profile %s\n", cmdline);
    ssd_health = mode == AIR62_HEALTH;
    enum ahci_probe_result result = ssd_health ?
        ahci_air62_probe(true, AIR62_EXT4_LAZY, air62_ext4_lazy) :
        ahci_air62_probe(true, AIR62_EXT4_BROWSE, air62_ext4_mount);
    if (result == AHCI_PROBE_UNSAFE) return false;
    bool verified = result == AHCI_PROBE_PASS;
    if (ssd_health && verified) {
        verified = ext4_enable_desktop("/ssd") && vfs_lookup("/ssd") && !fs_is_writable("/ssd");
        if (verified) console_write("air62-ssd-mounted: path=/ssd type=ext4 lazy=yes writable=no replay=no\n"
                                    "air62-ssd-general: public=yes writable=no links=confined replay=no\n");
    } else if (!ssd_health) {
        verified = verified && air62_ext4_verify_mount();
        if (verified) console_write("air62-ssd-mounted: path=/ssd type=ext4 files=6 writable=no replay=no\n");
        if (verified && general) {
            verified = ahci_air62_enable_partition_reads() &&
                       (desktop ? ext4_enable_desktop("/ssd") : ext4_enable_browsing("/ssd")) &&
                       air62_ext4_verify_general() && (!desktop || air62_ext4_verify_links());
            if (verified) console_printf("air62-ssd-general: public=yes writable=no links=%s replay=no\n",
                desktop ? "confined" : "no");
        }
    }
    if (verified && integrated) {
        verified = ahci_air62_browsing() && vfs_lookup("/ssd") && !fs_is_writable("/ssd");
        if (verified) console_write("air62-ssd-volume: desktop=session path=/ssd mode=ro places=yes\n");
    }
    if (!ssd_append(start) || !verified) {
        if (ssd_finish(false)) {
            if (home62.hold && workspace_mount_hold_release(home62.hold)) home62.hold=0;
            workspace_unmount();
        }
        return false;
    }
    ssd_auto = automatic;
    ssd_regular = desktop;
    ssd_integrated = integrated;
    ssd_standard = mode == AIR62_STANDARD || ssd_health;
    ssd_general = general;
    ssd_session = true;
    return true;
}

static void ssd_checklist(void) {
    if (ssd_integrated) {
        if (ssd_health) console_write("Type ssd health for SMART at boot and current read statistics.\n");
        console_write("Internal SSD is read-only at /ssd. Type desktop to return to Files.\n"
                      "Keep USB connected. Type reboot to save diagnostics and return to Ubuntu.\n");
        return;
    }
    if (ssd_regular) {
        console_write("Use Files > Internal SSD. Return to Console, cat /ssd/etc/os-release and reboot to save.\n"
                      "Type ssd desktop to reopen the desktop. Keep USB connected.\n");
        return;
    }
    if (ssd_general) {
        console_write("Read-only public files under /ssd. Leave USB connected.\n"
            "ls /ssd/usr/share/distro-info\ncat /ssd/usr/share/distro-info/devuan.csv\n"
            "ssd desktop   Browse /ssd and open Artistic in common-licenses with Text.\n"
            "Top menu > Console, then reboot to save the report.\n");
        return;
    }
    console_write("\nAir6,2 SSD trial. Six read-only files. Leave USB connected.\n"
        "1. ls /ssd/usr/share/common-licenses\n"
        "2. cat /ssd/usr/share/common-licenses/BSD\n"
        "3. ssd desktop\n"
        "4. Files > System root > ssd > usr > share > common-licenses. Open BSD with Text.\n"
        "5. Browse /ssd/var/tmp/srvros-air62-ranges. Check sizes only.\n"
        "6. Top menu > Console, then type reboot to save the report and return.\n"
        "Type ssd to repeat this list. Photograph any error.\n");
}

#ifdef SRVROS_AIR62_PRESENT
static bool home62_present(bool temporary) {
    bool closed=false;
    if(!air62_scanout_reopen(home62.release,home62.hold,temporary,&closed)) {
        console_write("Air6,2 display or USB retirement uncertain. Photograph and power off fully.\n");
        console_sync();
        for(;;)__asm__ volatile("cli; hlt");
    }
    if(!closed)console_write("Air6,2 presentation refused. Keep USB attached and use reboot.\n");
    return closed;
}
#endif

static bool ssd_open_desktop(bool automatic) {
    if (!ssd_session || ssd_retired || !ahci_air62_browsing() ||
        !workspace_active() || !vfs_lookup("/ssd") || fs_is_writable("/ssd")) return false;
    const char *args = ssd_regular ? "--apps" : "--apps-trace";
    if (home62.cmdline) {
        if (automatic || !workspace_mount_hold_valid(home62.hold)) return false;
        args = "--air62-home";
    } else if (automatic)
        args = ssd_integrated ? "--ssd-places" : ssd_regular ? "--ssd-files" :
               ssd_general ? "--ssd-explore" : "--ssd-auto";
    uint64_t before = ext4_selected_bytes("/ssd");
    uint64_t start = timer_monotonic_us();
    unsigned status = 1;
    bool ok =
#ifdef SRVROS_AIR62_PRESENT
        home62.cmdline ? home62_present(false) :
#endif
        process_run_elf_args_status("/fat/bin/deskd", args, &status) && !status;
    ssd_desktop_us += timer_monotonic_us() - start;
    uint64_t after = ext4_selected_bytes("/ssd");
    if (after > before) ssd_desktop_bytes += after - before;
    return ok && ahci_air62_browsing() && workspace_active() && vfs_lookup("/ssd") && !fs_is_writable("/ssd");
}

static void ssd_command(const char *args) {
    if (ssd_health && streq(args,"health")) {
        ahci_ssd_health();
        return;
    }
    if (streq(args, "desktop") && ahci_air62_browsing()) {
        ssd_launches++;
        ssd_desktop_exit = ssd_open_desktop(false);
        if (ssd_desktop_exit) ssd_exits++;
        console_printf("SSD bytes read by cat=%u desktop=%u returned=%s\n",
            ssd_console_bytes, ssd_desktop_bytes, ssd_desktop_exit ? "yes" : "no");
    }
    ssd_checklist();
}

void monitor_air62_home(const char *cmdline, const char release[16], bool trial) {
    home62.cmdline = cmdline;
    home62.trial = trial;
    for (unsigned i=0; i<16; i++) home62.release[i]=release[i];
    home62.hold = workspace_mount_hold_acquire();
}

static void home62_desktop(const char *mode) {
    bool temporary = streq(mode, "ram");
    bool attach = streq(mode, "ssd");
    if (*mode && !temporary && !attach) {
        console_write("Usage: desktop | desktop ram | desktop ssd\n");
        return;
    }
    if (temporary && home62.attempted) {
        console_write("SSD session owns storage. Reboot before temporary recovery.\n");
        return;
    }
    if (!temporary && (!home62.hold || !workspace_mount_hold_valid(home62.hold) ||
                       !fs_is_writable("/work"))) {
#ifdef SRVROS_AIR62_PRESENT
        console_write("Synchronized sessions require the prepared USB. Keep it attached and use reboot.\n");
#else
        console_write("Persistent Home unavailable. Type desktop ram for a temporary session or reboot.\n");
#endif
        return;
    }
#ifdef SRVROS_AIR62_PRESENT
    if (!air62_scanout_can_reopen()) {
        console_write("Display checks blocked another desktop. Keep USB attached and type reboot.\n");
        return;
    }
#endif
    if (attach && !home62.attempted) {
        /* No AHCI access until the operator opts in and the receipt has
         * a destination. Refuse retries once controller ownership changes. */
        struct fs_info space;
        ssd_set_release(home62.release);
        if (!ssd_select_output(true) || !workspace_sync() || vfs_lookup("/ssd") ||
            !fs_statfs("/work",&space) || !space.block_size ||
            space.blocks_available <= sizeof(ssd_report)/space.block_size) {
            console_write("SSD unavailable. Check USB space, reports and mounts. Controller untouched.\n");
            return;
        }
        home62.attempted = true;
        if (!monitor_air62_ssd(home62.cmdline, home62.release, false, true, true, AIR62_HEALTH)) {
            console_write("SSD startup refused. Photograph screen and restart manually.\n");
            console_sync();
            for (;;) __asm__ volatile("cli; hlt");
        }
    }
    if (ssd_session) {
        ssd_command("desktop");
    } else {
        uint64_t start=timer_monotonic_us();
#ifdef SRVROS_AIR62_PRESENT
        bool ok=home62_present(temporary);
#else
        unsigned status=1;
        const char *args = temporary ? "--air62-ram" :
            home62.trial ? "--air62-home-trial" : "--air62-home";
        bool ok=process_run_elf_args_status("/fat/bin/deskd",args,&status) && !status;
#endif
        console_printf("air62-home: desktop=%s storage=%s elapsed_us=%u\n",
            ok?"closed":"FAILED",temporary?"temporary":"workspace",timer_monotonic_us()-start);
        if (ok && !temporary) home62.trial=false;
    }
    if (!temporary && !workspace_sync()) console_write("Home sync failed. Keep USB attached.\n");
#ifdef SRVROS_AIR62_PRESENT
    if (!air62_scanout_can_reopen()) return;
#endif
    console_write("desktop to reopen Home, desktop ssd for read-only Internal SSD, reboot to return to Ubuntu.\n");
}

/* The regular RAM console stays disk-free until explicitly requested. */
bool monitor_air72_console(const char *cmdline) {
    air72_console = cmdline &&
        (streq(cmdline,"srvros.storage=ram") ||
         streq(cmdline,"srvros.log=debug srvros.storage=ram")) &&
        ahci_air72_platform();
    return air72_console;
}

static bool air72_close(void) {
    if (air72_unsafe) {
        console_write("air72-ssd: DMA ownership uncertain. Power transition blocked.\n");
        return false;
    }
    if (!air72_mounted) return true;
    if (process_has_open_vfs_prefix(air72_path) || !fs_unmount(air72_path)) {
        console_write("air72-ssd: busy, close applications first\n");
        return false;
    }
    air72_mounted = false;
    enum ahci_probe_result result = ahci_air72_stop();
    air72_fault = result != AHCI_PROBE_PASS;
    air72_unsafe = result == AHCI_PROBE_UNSAFE;
    if (air72_unsafe) console_write("air72-ssd: unsafe stop, power transition blocked\n");
    else console_write(result == AHCI_PROBE_PASS ? "air72-ssd: stopped\n" :
                       "air72-ssd: stopped after I/O failure\n");
    return !air72_unsafe;
}

static bool air72_mount(bool data) {
    const char *path=data ? "/internal" : "/ssd";
    if (air72_mounted) {
        if (!streq(air72_path,path)) {
            console_write("air72-ssd: restart before changing mount mode\n");
            return false;
        }
        return vfs_lookup(path) && fs_is_writable(path)==data;
    }
    if (air72_unsafe || vfs_lookup("/ssd") || vfs_lookup("/internal")) return false;
    struct block_device *root = NULL;
    enum ahci_probe_result result = ahci_air72_open(&root);
    if (result != AHCI_PROBE_PASS) {
        air72_unsafe = result == AHCI_PROBE_UNSAFE;
        console_write(air72_unsafe ? "air72-ssd: unsafe probe, power transition blocked\n" :
                      "air72-ssd: unavailable, one session per RAM boot\n");
        return false;
    }
    air72_path=path;
    if (data) {
        console_write("air72-ssd: checking Ubuntu ownership before enabling writes\n");
        air72_mounted=ahci_air72_mount_rw(root,path);
    } else air72_mounted=ext4_mount_root(path,root);
    if (!air72_mounted || (!data && !ext4_enable_desktop(path)) || !vfs_lookup(path) ||
        fs_is_writable(path)!=data) {
        console_write("air72-ssd: ext4 refused\n");
        if (air72_mounted) air72_close();
        else air72_unsafe = ahci_air72_stop() == AHCI_PROBE_UNSAFE;
        return false;
    }
    console_write(data ? "air72-ssd: mounted /internal type=ext4 mode=rw\n" :
                  "air72-ssd: mounted /ssd type=ext4 mode=ro\n");
    return true;
}

/* Optional storage. A clean refusal must not strand the USB desktop. */
bool monitor_air72_home_open(void) {
    const struct initramfs_file *request=initramfs_find("/Home-ssd-rw");
    if (request) {
        static const char expected[]="Ubuntu ext4 rw\n";
        if (request->size!=sizeof(expected)-1) return false;
        for (unsigned i=0;i<request->size;i++) if (request->data[i]!=expected[i]) return false;
    }
    if (air72_mount(request!=NULL)) return true;
    if (air72_unsafe || air72_mounted) return false;
    console_write("air72-ssd: continuing Home without internal storage\n");
    return true;
}

bool monitor_air72_home_close(void) {
    if (air72_mounted) {
        if (streq(air72_path,"/ssd")) console_printf("air72-ssd: Home selected_bytes=%u\n",ext4_selected_bytes("/ssd"));
        ahci_ssd_health();
    }
    return air72_close();
}

/* Both unattended checks use the console mount and close paths. */
static bool air72_check_file(const char *path, uint64_t bytes, const char *expected) {
    const struct vfs_node *node = vfs_lookup(path);
    const uint8_t *data = NULL;
    uint64_t size = 0;
    if (!node || node->size != bytes || !vfs_read_all(node,&data,&size)) {
        console_printf("air72-check: read failed path=%s\n",path);
        return false;
    }
    uint8_t digest[32];
    char hash[65];
    static const char hex[] = "0123456789abcdef";
    sha256_digest(data,size,digest);
    vfs_release_data(node,data);
    for (unsigned i=0; i<32; i++) {
        hash[2*i] = hex[digest[i] >> 4];
        hash[2*i+1] = hex[digest[i] & 15];
    }
    hash[64] = 0;
    console_printf("air72-check: path=%s bytes=%u sha256=%s\n",path,size,hash);
    return size == bytes && streq(hash,expected);
}

static bool air72_matches(const char *path,const char *expected,uint64_t bytes) {
    const struct vfs_node *node=vfs_lookup(path);
    const uint8_t *data=NULL;
    uint64_t size=0;
    if (!node || node->type!=VFS_NODE_FILE || !streq(node->path,path) ||
        node->size!=bytes || !vfs_read_all(node,&data,&size)) return false;
    bool ok=size==bytes;
    for (unsigned i=0;ok && i<bytes;i++) ok=data[i]==(uint8_t)expected[i];
    vfs_release_data(node,data);
    return ok;
}

/* No path comes from the boot arguments. The only variable portion is
 * the parser's 16 hex digits. Exclusive creation must succeed before any
 * replacement, even when a conflicting name is hidden from the VFS. */
static bool air72_write_proof(const char *release) {
    char marker[]="/internal/home/paul/srvros-ssd-0000000000000000/allow.txt";
    char proof[]="/internal/home/paul/srvros-ssd-0000000000000000/proof.txt";
    char result[]="SrvrOS verified 0000000000000000\n";
    for (unsigned i=0;i<16;i++) {
        unsigned pos=sizeof("/internal/home/paul/srvros-ssd-")-1+i;
        marker[pos]=proof[pos]=result[sizeof("SrvrOS verified ")-1+i]=release[i];
    }
    if (!fs_is_writable("/internal") || !air72_matches(marker,release,16) || vfs_lookup(proof)) {
        console_write("air72-check: missing marker or existing target, no write requested\n");
        return false;
    }
    const struct fs_stream_ops *ops=fs_stream_for(proof);
    if (!ops || !ops->create || !ops->append || !ops->close) return false;
    console_printf("air72-check: creating %s\n",proof);
    int64_t token=ops->create(proof,0644,0,0);
    if (token<0) return false;
    bool ok=ops->append(token,release,16)==16;
    if (ops->close(token) || !ok || !block_flush_all() || !air72_matches(proof,release,16))
        return false;
    console_write("air72-check: created and read back, replacing proof\n");
    if (!fs_write_file(proof,(const uint8_t *)result,sizeof(result)-1) || !block_flush_all() ||
        !air72_matches(proof,result,sizeof(result)-1) || !air72_matches(marker,release,16)) return false;
    console_write("air72-check: replacement and marker verified\n");
    return true;
}

bool monitor_air72_check(bool *passed,const char *write_release) {
    *passed = false;
    if (write_release) {
        if (!air72_mount(true)) return !air72_unsafe && !air72_mounted;
        struct block_device *root=block_find("airssd");
        bool ok=root && !root->write && !root->flush && !block_find("ahci0") &&
            air72_check_file("/internal/usr/share/common-licenses/GPL-3",35149,
                "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986") &&
            air72_write_proof(write_release);
        ahci_ssd_health();
        if (!air72_close()) return false;
        *passed=ok && !air72_fault && !vfs_lookup("/internal") && !block_device_online(root);
        return true;
    }
    if (!air72_mount(false)) return !air72_unsafe && !air72_mounted;
    struct block_device *view = block_find("airssd");
    bool ro = view && block_device_online(view) && !view->write && !view->flush &&
              !fs_is_writable("/ssd") && !block_find("ahci0");
    console_printf("air72-check: readonly=%s\n",ro ? "yes" : "no");
    bool files = ro && air72_check_file("/ssd/usr/share/common-licenses/GPL-3",35149,
        "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986") &&
        air72_check_file("/ssd/usr/share/common-licenses/LGPL",7652,
        "e3a994d82e644b03a792a930f574002658412f62407f5fee083f2555c5f23118");
    ahci_ssd_health();
    if (!air72_close()) return false;
    *passed = files && !air72_fault && !vfs_lookup("/ssd") && !block_device_online(view);
    return true;
}

static void air72_command(const char *args) {
    if (streq(args,"close")) air72_close();
    else if (streq(args,"mount")) air72_mount(false);
    else if (streq(args,"mount rw")) air72_mount(true);
    else if (air72_mounted && streq(args,"health")) ahci_ssd_health();
    else if (streq(args,"desktop")) {
        unsigned status = 1;
        if ((air72_mounted || air72_mount(false)) && (!process_run_elf_args_status("/fat/bin/deskd","--apps",&status) || status))
            console_write("air72-ssd: desktop failed\n");
    } else console_write("Use ssd mount, ssd mount rw, ssd health, desktop ssd or ssd close.\n");
}

static bool prepare_power_transition(const char *action) {
    if (!air72_close()) return false;
    if (ssd_session && !ssd_finish(true)) return false;
#ifdef SRVROS_AIR62_PRESENT
    if(home62.cmdline) {
        bool quiet=audio_home_finish();
        bool stopped=smc_quiesce();
        if(!quiet || !stopped) {
            console_write("Audio or keyboard light shutdown unverified. Keep USB attached.\n");
            return false;
        }
    }
#endif
    if (home62.hold) {
        if (!workspace_sync() || !workspace_mount_hold_release(home62.hold)) {
            console_write("Home flush or release failed. Keep USB attached.\n");
            return false;
        }
        home62.hold=0;
    }
    if (workspace_active() && !workspace_unmount()) {
        console_printf("%s: workspace could not be unmounted\n", action);
        return false;
    }
    if (process_file_sync_all() < 0 || !block_flush_all()) {
        console_printf("%s: storage flush failed\n", action);
        return false;
    }
    return ehci_desktop_trackpad_stop() && ehci_monitor_stop();
}

static void ssd_automatic_run(void) {
    char licenses[] = "/ssd/usr/share/common-licenses";
    char ranges[] = "/ssd/var/tmp/srvros-air62-ranges";
    char bsd[] = "/ssd/usr/share/common-licenses/BSD";
    console_write("Automatic SSD trial. Leave USB connected. No input required.\n");
    uint64_t first = monitor_file_command("ls", licenses);
    char distro[] = "/ssd/usr/share/distro-info";
    char csv[] = "/ssd/usr/share/distro-info/devuan.csv";
    uint64_t second = monitor_file_command("ls", ssd_general ? distro : ranges);
    if (ssd_general ? (first == 14 && second == 4) : (first == 3 && second == 3))
        ssd_listing_files = first + second;
    char os[] = "/ssd/etc/os-release";
    monitor_file_command("cat", ssd_regular ? os : ssd_general ? csv : bsd);
    console_write("Opening Files and Text. Returning to Ubuntu after one minute idle.\n");
    ssd_desktop_exit = ssd_open_desktop(true);
    if (ssd_regular) {
        /* Inspect only the names already discovered by Files. */
        static const char prefix[]="/ssd/usr/share/doc/";
        for (uint64_t i=0;i<vfs_count();i++) {
            const char *name=vfs_node_at(i)->path;
            if (!starts_with(name,prefix)) continue;
            name+=sizeof(prefix)-1;
            while (*name && *name!='/') name++;
            if (!*name) ssd_doc_entries++;
        }
    }
    if (prepare_power_transition("reboot")) {
        console_write("SSD trial saved. USB unmounted. Returning to Ubuntu.\n");
        console_sync();
        arch_reboot_unattended();
    }
    console_write("Automatic restart blocked. Photograph this screen.\n");
    console_sync();
}

void monitor_restart(void) {
    if (prepare_power_transition("reboot")) arch_reboot();
}

void monitor_poweroff(void) {
    if (!arch_poweroff_available()) {
        console_write("poweroff: ACPI S5 is unavailable\n");
        return;
    }
    if (!prepare_power_transition("poweroff")) return;
    if (xhci_is_present() && !xhci_stop()) console_write("poweroff: xHCI retirement unverified\n");
    else arch_poweroff();
}

static void run_command(char *line) {
    char *command = trim(line);

    if (*command == '\0') {
        return;
    }

    char *args = command;
    while (*args != '\0' && !is_space(*args)) {
        args++;
    }
    if (*args != '\0') {
        *args++ = '\0';
        args = trim(args);
    }

    if (air72_console && streq(command,"ssd")) {
        air72_command(args);
    } else if (home62.cmdline && ssd_session && streq(command,"ssd") && streq(args,"desktop")) {
        home62_desktop("");
    } else if (ssd_session && streq(command, "ssd")) {
        ssd_command(args);
    } else if (streq(command, "help")) {
        print_help();
    } else if (streq(command, "bootinfo")) {
        command_bootinfo();
    } else if (streq(command, "machine")) {
        machine_report();
    } else if (streq(command, "hwdiag")) {
        command_hwdiag();
    } else if (streq(command, "dmesg")) {
        uint64_t max = parse_decimal(args);
        bootlog_dump(max);
    } else if (streq(command, "clear")) {
        console_clear();
    } else if (streq(command, "mem")) {
        console_printf("pmm: total=%u free=%u used=%u frames\n",
            pmm_total_frames(),
            pmm_free_frames(),
            pmm_used_frames());
    } else if (streq(command, "memstat")) {
        process_executable_status();
        pmm_print_status();
        console_printf("heap: total=%u free=%u used=%u bytes\n",
            heap_total_bytes(),
            heap_free_bytes(),
            heap_used_bytes());
    } else if (streq(command, "heap")) {
        console_printf("heap: total=%u free=%u used=%u bytes\n",
            heap_total_bytes(),
            heap_free_bytes(),
            heap_used_bytes());
    } else if (streq(command, "ticks")) {
        console_printf("ticks: %u\n", timer_ticks());
    } else if (streq(command, "httpnetworktest")) {
        (void)http_network_vm_run();
    } else if (streq(command, "httpchildtest")) {
        (void)http_child_preflight_run();
    } else if (streq(command, "lifetimetest")) {
        process_lifetime_test_run();
    } else if (streq(command, "semaphoretest")) {
        semaphore_test_run();
    } else if (streq(command, "acpiworktest")) {
        acpi_work_test_run();
    } else if (streq(command, "scitest")) {
        acpi_sci_test_command(args);
    } else if (streq(command, "acpiruntime")) {
        acpi_runtime_test_command(args);
    } else if (streq(command, "workers")) {
        scheduler_print_status();
        workqueue_print_status();
    } else if (streq(command, "block")) {
        block_print_status();
        ahci_print_status();
    } else if (streq(command, "sdhci")) {
        unsigned lba = 0;
        const char *scan = args;
        if (streq(args, "attach"))
            console_write(sdhci_qemu_attach() ? "sdhci: sd0 read-only ready\n" : "sdhci: attach refused\n");
        else if (streq(args, "detach"))
            console_write(sdhci_qemu_detach() ? "sdhci: sd0 offline retired=1\n" : "sdhci: detach refused\n");
        else if (*scan && (!read_number(&scan, UINT32_MAX, &lba) || *scan))
            console_write("usage: sdhci [sector|attach|detach]\n");
        else
            sdhci_qemu_read(lba);
    } else if (streq(command, "camera")) {
        command_camera(args);
#ifdef SRVROS_SELFHOST
    } else if (streq(command,"usbwrite")) {
        storage_command(command,args);
#endif
    } else if (streq(command,"usbmedia")) {
        usb_media_print();
    } else if (streq(command,"eject")) {
        console_write(args && usb_media_eject(args)?"eject: queued\n":"eject: unknown USB volume\n");
    } else if (streq(command,"mount") || streq(command,"unmount") || streq(command,"filesystems") ||
               streq(command,"df") || streq(command,"sync") || streq(command,"fsck")) {
        storage_command(command,args);
    } else if (streq(command, "workspace")) {
        command_workspace(args);
    } else if (streq(command, "desktop")) {
        if (air72_console && streq(args,"ssd")) air72_command("desktop");
        else if (home62.cmdline) home62_desktop(args);
        else if (ssd_session && ssd_integrated && (!args || !*args)) ssd_command("desktop");
        else if(args && streq(args,"battery"))desktop_battery_session_run();
        else if(args && streq(args,"home"))desktop_home_session_run();
        else console_write("usage: desktop home | desktop battery (requires mounted Home and battery runtime kernel)\n");
    } else if (streq(command, "poweroff")) {
        monitor_poweroff();
    } else if (streq(command, "reboot")) {
        monitor_restart();
    } else if (streq(command, "pci")) {
        command_pci();
    } else if (streq(command, "virtio")) {
        struct virtio_input_stats stats;
        virtio_input_get_stats(&stats);
        console_printf("virtio-input: devices=%u keyboards=%u mice=%u failed=%u quarantined=%u events=%u reports=%u tablets=%u\n",
            (uint64_t)stats.devices,(uint64_t)stats.keyboards,(uint64_t)stats.mice,
            (uint64_t)stats.failed,(uint64_t)stats.quarantined,stats.events,stats.reports,(uint64_t)stats.tablets);
        virtio_rng_print_status();
        virtio_block_print_status();
        virtio_net_print_status();
    } else if (streq(command, "gpu")) {
        intel_gfx_print_status();
    } else if (streq(command, "spi")) {
        lpss_spi_print_status();
    } else if (streq(command, "spiregs")) {
        lpss_spi_print_registers();
    } else if (streq(command, "acpiinput")) {
        acpi_print_input_diagnostics();
    } else if (streq(command, "renderstat")) {
        print_render_stats();
    } else if (streq(command, "latency")) {
        command_latency(args);
    } else if (streq(command, "fpustress")) {
        fpu_selftest();
    } else if (streq(command, "renderstress")) {
        render_stress();
    } else if (streq(command, "renderbench")) {
        render_benchmark(streq(args, "serial"));
    } else if(streq(command,"xhcireset")) {
        uint64_t slot=0,dci=0;const char *p=args;
        while(*p>='0' && *p<='9' && slot<=255)slot=slot*10+(*p++-'0');
        bool separated=*p==' ';while(*p==' ')p++;
        while(*p>='0' && *p<='9' && dci<=31)dci=dci*10+(*p++-'0');
        if(!separated || *p || !slot || slot>255 || !dci || dci>31)
            console_write("usage: xhcireset <1..255> <1..31>\n");
        else console_write(xhci_recover_endpoint((uint8_t)slot,(uint8_t)dci)?
            "xhci-endpoint: recovered\n":"xhci-endpoint: refused\n");
    } else if (streq(command, "xhcislot") || streq(command, "xhciep0") || streq(command,"xhciep0check") || streq(command,"xhciintrcheck")) {
        uint64_t slot=0;
        const char *p=args;
        while(*p>='0' && *p<='9' && slot<=255)slot=slot*10+(*p++-'0');
        if(*p || !slot || slot>255)console_write("usage: xhcislot <1..255>\n");
        else if(streq(command,"xhciintrcheck"))console_write(xhci_test_endpoint_recovery((uint8_t)slot)?"xhci-intr-check: ok\n":"xhci-intr-check: failed\n");
        else if(streq(command,"xhciep0check"))console_write(xhci_test_control_recovery((uint8_t)slot)?"xhci-ep0-check: ok\n":"xhci-ep0-check: failed\n");
        else if(streq(command,"xhciep0"))console_write(xhci_recover_control((uint8_t)slot)?"xhci-ep0: recovered\n":"xhci-ep0: refused\n");
        else console_write(xhci_retire_slot((uint8_t)slot)?"xhci-slot: disabled-retained\n":"xhci-slot: pending-or-unproven\n");
    } else if (streq(command, "xhcireclaim")) {
        console_write(xhci_reclaim()?"xhci-reclaim: reclaimed-tombstones\n":"xhci-reclaim: pending-or-unproven\n");
    } else if (streq(command, "xhcistop")) {
        console_write(xhci_stop()?"xhci-stop: stopped-retained\n":"xhci-stop: unproven-or-busy\n");
    } else if (streq(command, "xhci") || streq(command, "usb")) {
        xhci_print_status();
    } else if (streq(command, "smc")) {
        smc_print_status();
    } else if (streq(command, "smc-probe")) {
        command_smc_probe(args);
    } else if (streq(command, "smc-keyboard-trial")) {
        command_smc_keyboard_trial(args);
    } else if (streq(command, "smc-fan-trial")) {
        command_smc_fan_trial(args);
    } else if (streq(command, "thermal")) {
        thermal_print_status();
    } else if (streq(command, "power")) {
        power_print_status();
    } else if (streq(command, "charger-policy")) {
        command_charger_policy(args);
    } else if (streq(command, "audio")) {
        unsigned op=0,value=0;
        if(streq(args,"test")) op=SRV_AUDIO_TEST;
        else if(streq(args,"stop")) op=SRV_AUDIO_STOP;
        else if(streq(args,"headphones")) { op=SRV_AUDIO_OUTPUT;value=1; }
        else if(streq(args,"speakers")) op=SRV_AUDIO_OUTPUT;
        if(op) console_printf("audio: request %s\n",audio_request(op,value)?"rejected (unavailable or busy)":"queued");
        else if(*args) console_write("audio: usage: audio [test|stop|speakers|headphones]\n");
        audio_print_status();
    } else if (streq(command, "net")) {
        command_net(args);
    } else if (streq(command, "ps")) {
        command_ps();
    } else if (streq(command, "bg")) {
        command_bg(args);
    } else if (streq(command, "kill")) {
        command_kill(args);
    } else if (streq(command, "echo")) {
        console_write(args);
        console_putc('\n');
    } else if (streq(command, "ls") || streq(command, "cat") ||
        streq(command, "write") || streq(command, "elf")) {
        monitor_file_command(command,args);
    } else if (streq(command, "run")) {
        command_run(args);
    } else {
        console_printf("unknown command: %s\n", command);
    }
}

void monitor_run(void) {
    char line[LINE_MAX];

    __atomic_store_n(&monitor_running, true, __ATOMIC_RELEASE);
    console_write("\nsrvros monitor ready. Type 'help'.\n");
    if (home62.cmdline) {
#ifdef SRVROS_AIR62_PRESENT
        /* Synchronized Home already ran with the hardware providers. */
        if(air62_scanout_can_reopen())
            console_write("Type desktop for Home, desktop ssd for read-only SSD, or reboot.\n");
        else console_write("Display checks blocked another desktop. Keep USB attached and type reboot.\n");
#else
        home62_desktop("");
#endif
    }
    else if (ssd_session && ssd_auto) ssd_automatic_run();
    else if (ssd_session && ssd_regular) ssd_command("desktop");
    else if (ssd_session) ssd_checklist();
    else if (air72_console) console_write("Ubuntu SSD available on request. Type ssd for commands.\n");
    for (;;) {
        console_write("srv> ");
        read_line("srv> ", line, sizeof(line));
        if (__atomic_load_n(&poweroff_pending, __ATOMIC_ACQUIRE)) {
            console_putc('\n');
            monitor_poweroff();
            __atomic_store_n(&poweroff_pending, false, __ATOMIC_RELEASE);
        } else run_command(line);
    }
}
