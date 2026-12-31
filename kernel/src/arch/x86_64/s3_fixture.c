#include <limine.h>
#include <stddef.h>
#include <srvros/acpi.h>
#include <srvros/arch.h>
#include <srvros/console.h>
#include <srvros/block.h>
#include <srvros/display_profile.h>
#include <srvros/display_present.h>
#include <srvros/gui.h>
#include <srvros/fpu.h>
#include <srvros/laptop_probe.h>
#include <srvros/pci.h>
#include <srvros/xhci.h>
#include <srvros/workspace.h>
#include <srvros/workspace_log.h>
#include <srvros/pmm.h>
#include <srvros/pro81_sleep_aml.h>
#include <srvros/s3_interrupts.h>
#include <srvros/scheduler.h>
#include <srvros/smc.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "air72_events.h"
#include "descriptor_tables.h"
#include "air72_peers.inc"
#include "air72_pci_wake.inc"
#include "air72_dma.h"
#include "io.h"
#include "ioapic.h"
#include "lapic.h"
#include "s3_rtc_trace.h"
#include "s3_vector.h"
#include "s3_status.h"

extern const uint8_t s3_wake_start[], s3_wake_end[], s3_wake_segment[];
extern const uint8_t s3_wake_cr3[], s3_wake_efer[], s3_wake_cr0[];
extern const uint8_t s3_wake_pat[];
extern const uint8_t s3_wake_gdt[], s3_wake_gdt_base[], s3_wake_flat[], s3_wake_long[], s3_wake_return[];
extern const uint8_t s3_wake_pm32[], s3_wake_pm32_target[];
extern const uint8_t s3_wake_rtc_base[];
extern volatile uint16_t s3_resume_pm1_status;
extern volatile uint8_t s3_resume_lid_status;
extern volatile uint64_t s3_resume_firmware_pat;
extern bool s3_fixture_enter(uint16_t port, uint16_t value, bool native, uint8_t rtc_base, uint32_t ports);
extern void s3_fixture_resume(void);
extern void s3_private_resume(void);
extern const uint8_t s3_wake_dispatch[];
extern bool s3_test_dispatch(uint64_t root, uint64_t target, uint32_t ports);
extern volatile uint64_t s3_resume_wake_cr3;
void gdt_resume_tss(void);

static uint64_t load_le(const uint8_t *ptr, unsigned bytes) {
    uint64_t value = 0;
    for (unsigned i = 0; i < bytes; i++) value |= (uint64_t)ptr[i] << (8 * i);
    return value;
}

static uintptr_t wake_size(void) {
    return (uintptr_t)s3_wake_end - (uintptr_t)s3_wake_start;
}

static bool wake_patch(uint8_t *page, const uint8_t *field, uint64_t value, unsigned bytes) {
    uintptr_t offset = (uintptr_t)field - (uintptr_t)s3_wake_start;
    if (bytes > 8 || offset > wake_size() || bytes > wake_size() - offset) return false;
    for (unsigned i = 0; i < bytes; i++) page[offset + i] = (uint8_t)(value >> (8 * i));
    return true;
}

/* Borrow only one writable alarm byte while both wake enables are off.
 * The seconds, minutes and hours timekeeping registers are never written. */
struct s3_rtc_trace {
    uint8_t second, minute, hour, base, post_base, wak_base, access_base, gnvs_base;
    unsigned wak_checkpoint;
    bool owned;
};

static struct s3_rtc_trace native_rtc_trace;

static uint8_t rtc_alarm_read(uint8_t index) {
    outb(0x70, index | 0x80);
    uint8_t value = inb(0x71);
    outb(0x70, 0x0d);
    return value;
}

static void rtc_alarm_write_second(uint8_t second) {
    outb(0x70, 0x81);
    outb(0x71, second);
    outb(0x70, 0x0d);
}

#include "s3_alarm.h"

static uint8_t rtc_trace_value(const struct s3_rtc_trace *trace, unsigned stage) {
    const uint8_t bases[] = {trace->base, trace->post_base, trace->wak_base, trace->access_base, trace->gnvs_base};
    _Static_assert(S3_RTC_USB < 10 * sizeof bases, "S3 RTC checkpoints fit the alarm byte");
    return bases[stage / 10] | (stage % 10);
}

static bool rtc_trace_plan(struct s3_rtc_trace *trace, uint8_t salt) {
    if (!rtc_alarm_inactive()) return false;
    trace->second = rtc_alarm_read(1);
    trace->minute = rtc_alarm_read(3);
    trace->hour = rtc_alarm_read(5);
    if (!rtc_bcd(trace->second, 0x59) || !rtc_bcd(trace->minute, 0x59) ||
        !rtc_bcd(trace->hour, 0x23)) return false;
    trace->base = (1 + salt % 5) << 4;
    uint8_t original_base = trace->second & 0xf0;
    if (original_base == trace->base) trace->base = rtc_next_base(trace->base);
    trace->post_base = rtc_next_base(trace->base);
    if (original_base == trace->post_base) trace->post_base = rtc_next_base(trace->post_base);
    trace->wak_base = rtc_next_base(trace->post_base);
    if (original_base == trace->wak_base) trace->wak_base = rtc_next_base(trace->wak_base);
    trace->access_base = rtc_next_base(trace->wak_base);
    if (original_base == trace->access_base) trace->access_base = rtc_next_base(trace->access_base);
    /* Reuse zero only for the fifth group, which the wake assembly never writes. */
    trace->gnvs_base = original_base == 0 ? rtc_next_base(trace->access_base) : 0;
    console_printf("s3-rtc: original_second=%x original_minute=%x original_hour=%x tag_base=%x post_tag_base=%x wak_tag_base=%x access_tag_base=%x gnvs_tag_base=%x layout=pnot-tcnt\n",
        (uint64_t)trace->second, (uint64_t)trace->minute, (uint64_t)trace->hour, (uint64_t)trace->base,
        (uint64_t)trace->post_base, (uint64_t)trace->wak_base, (uint64_t)trace->access_base,
        (uint64_t)trace->gnvs_base);
    return true;
}

static bool rtc_trace_idle(const struct s3_rtc_trace *trace) {
    return rtc_alarm_inactive() && rtc_alarm_read(3) == trace->minute && rtc_alarm_read(5) == trace->hour;
}

static bool rtc_trace_begin(struct s3_rtc_trace *trace) {
    if (!trace->base || !rtc_trace_idle(trace) || rtc_alarm_read(1) != trace->second) return false;
    trace->owned = true;
    rtc_alarm_write_second(trace->base | S3_RTC_QUIESCED);
    return rtc_alarm_read(1) == (trace->base | S3_RTC_QUIESCED);
}

static bool rtc_trace_replace(struct s3_rtc_trace *trace, unsigned previous, unsigned stage) {
    if (!trace->owned || previous > S3_RTC_USB || stage > S3_RTC_USB || !rtc_trace_idle(trace) ||
        rtc_alarm_read(1) != rtc_trace_value(trace, previous)) return false;
    if (previous == stage) return true;
    uint8_t value = rtc_trace_value(trace, stage);
    rtc_alarm_write_second(value);
    return rtc_alarm_read(1) == value;
}

static bool rtc_trace_step(struct s3_rtc_trace *trace, unsigned previous, unsigned stage) {
    return previous < stage && rtc_trace_replace(trace, previous, stage);
}

static bool rtc_trace_restore(struct s3_rtc_trace *trace) {
    if (!trace->owned) return true;
    if (!rtc_trace_idle(trace)) return false;
    uint8_t second = rtc_alarm_read(1);
    if (second != trace->second) {
        uint8_t group = second & 0xf0;
        if ((group != trace->base && group != trace->post_base && group != trace->wak_base &&
             group != trace->access_base && group != trace->gnvs_base) ||
            (second & 15u) > (group == trace->gnvs_base ? S3_RTC_USB % 10 : 9u)) return false;
        rtc_alarm_write_second(trace->second);
        if (rtc_alarm_read(1) != trace->second) return false;
    }
    trace->owned = false;
    return true;
}

_Static_assert(S3_RTC_WAK_DETAIL + PRO81_WAK_PNOT_NOTIFY_81_RETURN + 1 == S3_RTC_WAK_RETURN,
    "Apple wake checkpoints fit the RTC trace");

static void rtc_trace_apple_wake(enum pro81_wake_checkpoint checkpoint) {
    unsigned stage = S3_RTC_WAK_DETAIL + checkpoint;
    /* AML can read, write and re-read the same field or register.
     * Keep the exact last access without imposing numeric stage order. */
    if (rtc_trace_replace(&native_rtc_trace, native_rtc_trace.wak_checkpoint, stage))
        native_rtc_trace.wak_checkpoint = stage;
}

static bool pch_is(uint16_t id) {
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *device = pci_device_at(i);
        if (device->bus == 0 && device->device == 31 && device->function == 0 &&
            device->vendor_id == 0x8086 && device->device_id == id) return true;
    }
    return false;
}

static bool q35_tcg(void) {
    uint32_t eax = 0x40000000, ebx, ecx = 0, edx;
    __asm__ volatile ("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
    return eax >= 0x40000000 && ebx == 0x54474354 && ecx == 0x43544743 && edx == 0x47435447 &&
        pch_is(0x2918);
}

static const struct pci_device *q35_xhci(void) {
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *device = pci_device_at(i);
        if (!device->bus && device->device == 2 && !device->function &&
            device->vendor_id == 0x1b36 && device->device_id == 0x000d &&
            device->class_code == 0x0c && device->subclass == 3 && device->prog_if == 0x30)
            return device;
    }
    return NULL;
}

static bool restore_q35_xhci_bar(const struct pci_device *device) {
    if (pci_read_config32(device, 0) != 0x000d1b36) return false;
    uint16_t command = pci_read_config16(device, 4);
    if (command == UINT16_MAX) return false;
    /* Firmware wake leaves this endpoint's BAR unassigned. Restore the
     * enumerated window with memory decode and bus mastering fenced. */
    uint16_t fenced = command & ~6u;
    pci_write_config16(device, 4, fenced);
    if (pci_read_config16(device, 4) != fenced) return false;
    pci_write_config32(device, 0x10, device->bar[0]);
    pci_write_config32(device, 0x14, device->bar[1]);
    return pci_read_config32(device, 0x10) == device->bar[0] &&
        pci_read_config32(device, 0x14) == device->bar[1];
}

static bool contains_nvs(const struct limine_memmap_response *map, uint64_t address) {
    for (uint64_t i = 0; map && i < map->entry_count; i++) {
        const struct limine_memmap_entry *entry = map->entries[i];
        if (entry->type == LIMINE_MEMMAP_ACPI_NVS && address >= entry->base && entry->length >= 64 &&
            address - entry->base <= entry->length - 64) return true;
    }
    return false;
}

static const uint8_t *find_fadt(uint32_t *length) {
    for (uint64_t i = 0; i < acpi_table_count(); i++) {
        const struct acpi_table_info *table = acpi_table_at(i);
        if (table->signature[0] != 'F' || table->signature[1] != 'A' ||
            table->signature[2] != 'C' || table->signature[3] != 'P') continue;
        *length = table->length;
        return pmm_phys_to_virt(table->physical_address);
    }
    return NULL;
}

static uint64_t fadt_facs(const uint8_t *data, uint32_t length, uint64_t oem, uint16_t port) {
    if (!data || length < 116 || load_le(data + 10, 6) != oem ||
        load_le(data + 64, 4) != port || data[89] != 2 || (load_le(data + 112, 4) & (1u << 20))) return 0;
    uint64_t legacy = load_le(data + 36, 4);
    uint64_t extended = length >= 140 ? load_le(data + 132, 8) : 0;
    if (legacy && extended && legacy != extended) return 0;
    return legacy ? legacy : extended;
}

static bool hhdm_matches(uint64_t physical) {
    uint64_t mapped;
    return vmm_virt_to_phys((uintptr_t)pmm_phys_to_virt(physical), &mapped) && mapped == physical;
}

static bool apple_s3_table(void) {
    /* Exact 14-byte AML object from this unit's 50-byte APPLE/SsdtS3. */
    static const uint8_t s3[] = {0x08, '_', 'S', '3', '_', 0x12, 8, 3, 0x0a, 5, 0x0a, 5, 0x0a, 0};
    for (uint64_t i = 0; i < acpi_table_count(); i++) {
        const struct acpi_table_info *table = acpi_table_at(i);
        if (table->length != 36 + sizeof s3) continue;
        const uint8_t *data = pmm_phys_to_virt(table->physical_address);
        if (load_le(data, 4) != 0x54445353 || load_le(data + 10, 6) != 0x20454c505041ull ||
            load_le(data + 16, 8) != 0x0000335374647353ull) continue;
        for (unsigned j = 0; j < sizeof s3; j++) if (data[36 + j] != s3[j]) return false;
        return true;
    }
    return false;
}

static uint64_t apple_s3_fadt(void) {
    uint32_t length = 0;
    const uint8_t *data = find_fadt(&length);
    uint64_t facs = fadt_facs(data, length, 0x20454c505041ull, 0x404); /* APPLE */
    if (!facs || length < 232 || load_le(data + 46, 2) != 9 ||
        load_le(data + 48, 4) != 0xb2 || data[52] != 0xf0 || data[53] != 0xf1 ||
        load_le(data + 56, 4) != 0x400 || load_le(data + 60, 4) || load_le(data + 68, 4) ||
        load_le(data + 80, 4) != 0x420 || load_le(data + 84, 4) || data[88] != 4 || data[92] != 16 ||
        data[172] != 1 || load_le(data + 176, 8) != 0x404 ||
        data[220] != 1 || load_le(data + 224, 8) != 0x420) return 0;
    return facs;
}

bool s3_pro81_preflight(const struct limine_memmap_response *map) {
    if (!display_profile_is_pro81() || !pch_is(0x1c49)) return false;
    uint64_t root = vmm_kernel_address_space();
    uint64_t facs = apple_s3_fadt();
    bool nvs = facs && !(facs & 63) && contains_nvs(map, facs) && hhdm_matches(facs);
    const uint8_t *table = nvs ? pmm_phys_to_virt(facs) : NULL;
    bool valid = table && load_le(table, 4) == 0x53434146 && load_le(table + 4, 4) == 64;
    uint64_t low = 0, alias;
    for (uint64_t page = PMM_FRAME_SIZE; page < 0xa0000; page += PMM_FRAME_SIZE) {
        if (pmm_frame_has_tag(page, PMM_FRAME_FREE) && hhdm_matches(page) && !vmm_virt_to_phys(page, &alias)) {
            low = page;
            break;
        }
    }
    console_printf("pro81-s3: fadt=%u ssdt_s3=%u facs=%x facs_nvs=%u facs_valid=%u low_page=%x cr3=%x sole_root=%u\n",
        (uint64_t)(facs != 0), (uint64_t)apple_s3_table(), facs, (uint64_t)nvs, (uint64_t)valid, low,
        root, (uint64_t)vmm_diagnostic_sole_kernel_root(root));
    if (valid) console_printf("pro81-s3: legacy_vector=%x extended_vector=%x global_lock=%x\n",
        load_le(table + 12, 4), load_le(table + 24, 8), load_le(table + 16, 4));
    if (facs) console_printf("pro81-s3: pm1_control=%x lid_gpe_enable_byte=%x lid_gpe_status_byte=%x\n",
        (uint64_t)inw(0x404), (uint64_t)inb(0x42c), (uint64_t)inb(0x424));
    return true;
}

static uint64_t apple_gpe_enables(void) {
    uint64_t enables = 0;
    for (unsigned index = 0; index < 8; index++) enables |= (uint64_t)inb(0x428 + index) << (8 * index);
    return enables;
}

static bool wait_for_sci(bool enabled) {
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        uint16_t control = inw(0x404);
        if (control == UINT16_MAX || (control & (1u << 13))) return false;
        if ((bool)(control & 1) == enabled) return true;
        if (!timer_delay_us(100)) return false;
    }
    return false;
}

struct apple_mode {
    uint16_t control, fixed, active_control, active_fixed;
    uint64_t gpe, active_gpe;
    unsigned gsi;
    uint32_t route_low, route_high;
    bool requested, entered;
};

static bool s3_root_admitted(uint64_t root, bool desktop) {
    return desktop ? scheduler_s3_parked() && vmm_kernel_root_current(root) :
        vmm_diagnostic_sole_kernel_root(root);
}

static bool apple_mode_enter(struct apple_mode *mode, bool desktop) {
    if (!s3_root_admitted(vmm_kernel_address_space(), desktop)) {
        console_printf("pro81-s3-mode: refused processor context desktop=%u\n", (uint64_t)desktop);
        return false;
    }
    if (!display_profile_is_pro81() || !pch_is(0x1c49) || !apple_s3_fadt() ||
        !apple_s3_table() || !timer_reference_ready()) return false;
    const struct acpi_interrupt_source_override *override = acpi_irq_override(9);
    mode->gsi = override ? override->gsi : 9;
    mode->control = inw(0x404);
    mode->fixed = inw(0x402);
    mode->gpe = apple_gpe_enables();
    /* The MacBook firmware can leave GPE 6 enabled in legacy mode. Leave
     * its enable and status alone and keep SCI delivery masked throughout. */
    if (mode->control || mode->fixed || (mode->gpe & ~(1ull << 6)) ||
        !ioapic_read_gsi(mode->gsi, &mode->route_low, &mode->route_high) ||
        !(mode->route_low & (1u << 16)) || (mode->route_low & ((1u << 12) | (1u << 14)))) {
        console_printf("pro81-s3-mode: refused control=%x fixed_enable=%x gpe_enable=%x gsi=%u\n",
            (uint64_t)mode->control, (uint64_t)mode->fixed, mode->gpe, (uint64_t)mode->gsi);
        return false;
    }
    mode->requested = true;
    outb(0xb2, 0xf0);
    mode->entered = wait_for_sci(true);
    mode->active_control = inw(0x404);
    mode->active_fixed = inw(0x402);
    mode->active_gpe = apple_gpe_enables();
    return mode->entered;
}

static bool apple_mode_leave(const struct apple_mode *mode) {
    if (!mode->requested) return true;
    outb(0xb2, 0xf1);
    bool exited = wait_for_sci(false);
    uint16_t final_control = inw(0x404), final_fixed = inw(0x402);
    uint64_t final_gpe = apple_gpe_enables();
    uint32_t final_low, final_high;
    bool route_restored = ioapic_read_gsi(mode->gsi, &final_low, &final_high) &&
        mode->route_low == final_low && mode->route_high == final_high;
    bool fixed_repaired = false;
    /* The firmware sets PWRBTN_EN on entry and leaves it set on exit. */
    if (mode->entered && exited && final_control == mode->control && final_gpe == mode->gpe &&
        route_restored && !mode->fixed && final_fixed == (1u << 8)) {
        outw(0x402, mode->fixed);
        final_fixed = inw(0x402);
        fixed_repaired = final_fixed == mode->fixed;
    }
    bool restored = exited && final_control == mode->control && final_fixed == mode->fixed &&
        final_gpe == mode->gpe && route_restored;
    console_printf("pro81-s3-mode: entered=%u restored=%u active_control=%x active_fixed=%x active_gpe=%x initial_gpe=%x\n",
        (uint64_t)mode->entered, (uint64_t)restored, (uint64_t)mode->active_control,
        (uint64_t)mode->active_fixed, mode->active_gpe, mode->gpe);
    console_printf("pro81-s3-mode: final_control=%x final_fixed=%x final_gpe=%x route_restored=%u fixed_repaired=%u\n",
        (uint64_t)final_control, (uint64_t)final_fixed, final_gpe, (uint64_t)route_restored, (uint64_t)fixed_repaired);
    return restored;
}

/* Awake firmware transition with delivery masked and no EC transactions. */
bool s3_pro81_mode_roundtrip(void) {
    struct apple_mode mode = {0};
    bool entered = apple_mode_enter(&mode, false);
    return apple_mode_leave(&mode) && entered;
}

enum s3_transition { S3_NOT_REQUESTED, S3_RETURNED_IN_PLACE, S3_RETURNED_VIA_VECTOR };

static bool s3_cpu_has_pat(void) {
    uint32_t eax = 1, ebx, ecx, edx;
    __asm__ volatile ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return (edx & ((1u << 16) | (1u << 5))) == ((1u << 16) | (1u << 5));
}

/* This inventory never installs a wake vector, allocates a frame, executes
 * AML, switches ACPI mode or changes an event mask. It runs before Home. */
static const struct acpi_table_info *air72_single_table(uint32_t signature) {
    const struct acpi_table_info *found = NULL;
    for (uint64_t i = 0; i < acpi_table_count(); ++i) {
        const struct acpi_table_info *t = acpi_table_at(i);
        if (load_le((const uint8_t *)t->signature, 4) != signature) continue;
        if (found) return NULL;
        found = t;
    }
    return found;
}

static bool s3_rehearse(uint64_t facs, uint64_t candidate, uint16_t vector_port);

/* Apple declares GPBS=0x800. Read only the two ByteAcc fields after
 * checking the PCH decode. Never enable a missing resource. */
static bool air72_gpio_fields(struct air72_aml_seed *seed) {
    const struct pci_device *lpc = pci_find_by_class(6, 1);
    bool known = lpc && !lpc->bus && lpc->device == 31 && !lpc->function &&
        lpc->vendor_id == 0x8086 && lpc->device_id == 0x9cc3;
    uint32_t base = known ? pci_read_config32(lpc, 0x48) : 0;
    uint8_t control = known ? pci_read_config8(lpc, 0x4c) : 0;
    bool enabled = base == 0x801 && control != 0xff && (control & 0x10);
    uint8_t a = enabled ? inb(0x9e4) : 0;
    uint8_t b = enabled ? inb(0xa74) : 0;
    bool stable = enabled && pci_read_config32(lpc, 0x48) == base &&
        pci_read_config8(lpc, 0x4c) == control && inb(0x9e4) == a && inb(0xa74) == b;
    if (seed) {
        seed->pad28 = a;
        seed->pad46 = b;
        return stable;
    }
    console_printf("air72-gpio: base=%x control=%x enabled=%u stable=%u pad28=%x pad46=%x\n",
        (uint64_t)base, (uint64_t)control, (uint64_t)enabled, (uint64_t)stable, (uint64_t)a, (uint64_t)b);
    return stable;
}

/* Sample only the fields used by the modeled Air methods. Both ranges
 * lie within a single page each. Never follow an arbitrary AML pointer. */
static void air72_sleep_fields(const struct limine_memmap_response *map,const struct pci_device *gpu) {
    air72_gpio_fields(NULL);
    const uint64_t gnvs = 0x8ad28a90, igdm = 0x8ad03190;
    if (!contains_nvs(map, gnvs) || !contains_nvs(map, gnvs+0x130) ||
        !hhdm_matches(gnvs) || !hhdm_matches(gnvs+0x133)) {
        console_write("air72-fields: gnvs=0\n");
        return;
    }
    const uint8_t *fields = pmm_phys_to_virt(gnvs);
    uint64_t aslb = load_le(fields+0x130, 4);
    /* IGDP starts at PCI offset 0x40. ASLS is at +0xbc in that region. */
    uint32_t asls = pci_read_config32(gpu, 0xfc);
    bool matched = aslb == igdm && asls == igdm &&
        contains_nvs(map, igdm) && contains_nvs(map, igdm+0x1ac) &&
        hhdm_matches(igdm) && hhdm_matches(igdm+0x1af);
    console_printf("air72-igdm: aslb=%x asls=%x mapped=%u\n", aslb, (uint64_t)asls, (uint64_t)matched);
    uint64_t clid = matched ? load_le(pmm_phys_to_virt(igdm+0x1ac), 4) : 0;
    console_printf("air72-fields: gnvs=1 osys=%x p80d=%x lids=%u pwrs=%u tcnt=%u igdm=%u clid=%x\n",
        load_le(fields, 2), load_le(fields+11, 4), (uint64_t)fields[15], (uint64_t)fields[16],
        (uint64_t)fields[0x29], (uint64_t)matched, clid);
}

/* Read only enumerated functions, with xHCI still halted. Command bit
 * 2 indicates permission to bus-master, not outstanding transactions. */
struct air_pci_sample {
    uint32_t id;
    uint16_t command;
};

static void air72_pci_sample(struct air_pci_sample *samples, bool report) {
    uint64_t count=pci_device_count();
    if(!count || count>PCI_MAX_DEVICES)return;
    for(uint64_t i=0;i<count;i++) {
        const struct pci_device *p=pci_device_at(i);
        if(!p)return;
        uint32_t id=pci_read_config32(p,0);
        uint16_t command=pci_read_config16(p,4);
        if(!report) {
            samples[i]=(struct air_pci_sample){id,command};
            continue;
        }
        uint32_t expected=((uint32_t)p->device_id<<16)|p->vendor_id;
        bool valid=id==expected && samples[i].id==expected && samples[i].command!=UINT16_MAX &&
            command!=UINT16_MAX;
        console_printf("air72-pci: index=%u bdf=%x id=%x class=%x before=%x after=%x valid=%u\n",
            i,(uint64_t)((p->bus<<8)|(p->device<<3)|p->function),(uint64_t)expected,
            (uint64_t)((p->class_code<<8)|p->subclass),(uint64_t)samples[i].command,
            (uint64_t)command,(uint64_t)valid);
    }
    if(report)console_printf("air72-pci: count=%u sleep=0\n",count);
}

static bool air72_gpio_decoded(void) {
    const struct pci_device *p = pci_find_by_class(6, 1);
    return p && !p->bus && p->device == 31 && !p->function &&
        pci_read_config32(p, 0) == 0x9cc38086 &&
        pci_read_config32(p, 0x48) == 0x801 && pci_read_config8(p, 0x4c) == 0x10;
}

struct air72_interval {
    uint64_t facs, low;
    struct air_peer_hold *peers;
    const struct air72_sources *sources;
    struct s3_timer_window timer;
    struct air_routes routes;
    bool entry, execute, route_fault, visited, before, live, retired, passed, resumed;
};

static bool rehearse_vector(uint64_t facs, uint64_t candidate, uint16_t port, struct air72_interval *interval);

/* A transient mismatch must not be erased by a later successful read. */
static bool air72_routes_intact(struct air72_interval *interval) {
    if (!air_routes_check(&interval->routes, false)) interval->route_fault = true;
    return !interval->route_fault;
}

static bool air72_interval_ready(const struct air72_interval *interval) {
    return scheduler_s3_parked() && lapic_periodic_timer_paused() &&
        air72_sources_ready(interval->sources) && air_peers_check(interval->peers, false) &&
        air72_sources_ready(interval->sources) && lapic_periodic_timer_paused();
}

/* The second EWLO arm owns the callback. Withdraw the vector and release
 * its private mapping before the EC owner can send another command. */
static bool air72_armed_vector(void *context, const struct air72_sources *sources) {
    struct air72_interval *interval = context;
    if (interval->visited || interval->peers->checked != 2) return false;
    interval->visited = true;
    s3_air72_progress(4);
    if (!s3_interrupts_pause(&interval->timer)) return false;
    s3_air72_progress(5);
    interval->sources = sources;
    interval->retired = rehearse_vector(interval->facs, interval->low, 0x1804, interval);
    interval->sources = NULL;
    if (interval->resumed) return interval->retired;
    s3_air72_progress(6);
    console_printf("air72-interval: before=%u live=%u checks=%u vector_ok=%u sleep=0\n",
        (uint64_t)interval->before, (uint64_t)interval->live, (uint64_t)interval->peers->checked,
        (uint64_t)interval->retired);
    return interval->retired && interval->live && interval->peers->checked == 4;
}

/* The workspace log is sealed before USB parks. Keep the five actual
 * firmware window sets in that receipt and bind them to the later
 * capture made under the peer hold. */
static uint32_t air_boot_window[AIR_ROOT_BRIDGES][7];

static bool air_bus_stop(unsigned fn,unsigned offset,const char *reason,uint32_t first,uint32_t last) {
    console_printf("air72-window-stop: fn=%u offset=%x reason=%s first=%x last=%x sleep=0\n",
                   (uint64_t)fn,(uint64_t)offset,reason,(uint64_t)first,(uint64_t)last);
    return false;
}

static bool air_bus_baseline(void) {
    uint32_t buses[AIR_ROOT_BRIDGES];
    if (pci_device_count()!=AIR_FUNCTIONS) return air_bus_stop(0,0,"count",AIR_FUNCTIONS,pci_device_count());
    for (unsigned n=0;n<AIR_ROOT_BRIDGES;n++) {
        unsigned i=AIR_FIRST_BRIDGE+n,fn=air_root[i].devfn&7;
        const struct pci_device *p=pci_device_at(i);
        if (!air_bridge_identity(p,i)) return air_bus_stop(fn,0,"identity",air_root[i].id,p?p->device_id:0);
        uint16_t command=pci_read_config16(p,4);
        uint32_t *w=air_boot_window[n];
        for (unsigned pass=0;pass<2;pass++) {
            for (unsigned k=0;k<7;k++) {
                uint32_t value=k==1 ? pci_read_config16(p,0x1c) : pci_read_config32(p,0x18+4*k);
                if (pass && value!=w[k]) return air_bus_stop(fn,0x18+4*k,"unstable",w[k],value);
                w[k]=value;
            }
        }
        uint16_t last=pci_read_config16(p,4);
        if (command==UINT16_MAX || command!=last) return air_bus_stop(fn,4,"command",command,last);
        if (!air_bridge_identity(p,i)) return air_bus_stop(fn,0,"changed",air_root[i].id,pci_read_config32(p,0));
        unsigned off=air_window_error(w);
        if (off) return air_bus_stop(fn,off,"invalid",w[(off-0x18)/4],w[(off-0x18)/4]);
        buses[n]=w[0];
        console_printf("air72-root-bus: fn=%u route=%x command=%x io=%x mem=%x pref=%x"
                       " pref_base_hi=%x pref_limit_hi=%x io_hi=%x\n",
            (uint64_t)fn,(uint64_t)w[0],(uint64_t)command,
            (uint64_t)w[1],(uint64_t)w[2],(uint64_t)w[3],
            (uint64_t)w[4],(uint64_t)w[5],(uint64_t)w[6]);
    }
    return air_bus_ranges(buses,true) || air_bus_stop(0,0x18,"ranges",0,0);
}

static bool air_nhi_baseline(void) {
    struct air_nhi_sample sample;
    bool ready=air_nhi_ready(&sample);
    console_printf("air72-thunderbolt: switch=%x command=%x polls=%u ready=%u sleep=0\n",
        (uint64_t)sample.bridge,(uint64_t)sample.command,(uint64_t)sample.polls,(uint64_t)ready);
    if (!ready) console_write("Thunderbolt unavailable. USB stays online. Returning without sleep.\n");
    return ready;
}

static bool air_bus_unchanged(const struct air_routes *routes) {
    for (unsigned i=0;i<AIR_ROOT_BRIDGES;i++)
        for (unsigned k=0;k<7;k++)
            if (air_boot_window[i][k]!=routes->window[i][k]) return false;
    return true;
}

static __attribute__((noreturn)) void air_entry_halt(void);

static void air72_run_interval(struct air72_interval *interval, bool controller) {
    s3_air72_progress(3);
    if (interval->execute && (!air_routes_check(&interval->routes, true) ||
        (interval->entry && !air_bus_unchanged(&interval->routes)))) {
        interval->route_fault = true;
        console_write("air72-resources: refused=capture sleep=0\n");
        return;
    }
    struct air72_controller owner = {.decoded=air72_gpio_decoded,
        .desktop=interval->entry && scheduler_home_held(), .retained=interval->peers->retained};
    const struct air72_checkpoint checkpoint = {air72_armed_vector, interval, controller ? &owner : NULL};
    interval->passed = air72_event_checkpoint(pmm_phys_to_virt(interval->facs), &checkpoint);
    if (interval->resumed) {
        if (!owner.resumed || owner.unsafe || !interval->passed) air_entry_halt();
        return;
    }
    /* A failed observation can still leave a clean handback. Do not
     * enable interrupts with ACPI mode or a wake source left armed. */
    s3_air72_progress(7);
    bool safe = !owner.unsafe && inw(0x1804)==(owner.retained?1:0) && !inw(0x1802) && !(inb(0x189e)&1) && !(inb(0x1899)&0x40);
    if (interval->execute) {
        bool stable = air72_routes_intact(interval);
        console_printf("air72-resources: functions=%u bridges=%u stable=%u sleep=0\n",
            (uint64_t)AIR_FUNCTIONS, (uint64_t)AIR_BRIDGES, (uint64_t)stable);
        safe = safe && stable;
    }
    bool timer = s3_interrupts_finish(&interval->timer, safe);
    interval->passed = timer && interval->passed;
}

#include "air72_progress.inc"

static uint64_t air72_resources(const struct pci_device **found) {
    const struct pci_device *gpu = NULL;
    for (uint64_t i = 0; i < pci_device_count(); ++i) {
        const struct pci_device *dev = pci_device_at(i);
        if (!dev->bus && dev->device == 2 && !dev->function && dev->vendor_id == 0x8086)
            gpu = dev;
    }
    const struct acpi_table_info *d = air72_single_table(0x54445344); /* DSDT */
    const struct acpi_table_info *e = air72_single_table(0x54444345); /* ECDT */
    const struct acpi_table_info *f = air72_single_table(0x50434146); /* FACP */
    uint64_t facs = 0;
    if (gpu && d && e && f && apple_s3_table() && hhdm_matches(f->physical_address)) {
        const uint8_t *fa = pmm_phys_to_virt(f->physical_address);
        if (f->length == 244 && load_le(fa + 40, 4) == d->physical_address)
            facs = laptop_air72_sleep_resources(gpu->device_id, 0x9cc3, pci_read_config32(gpu, 0x2c),
                pmm_phys_to_virt(d->physical_address), d->length,
                pmm_phys_to_virt(e->physical_address), e->length, fa, f->length);
    }
    *found = gpu;
    if (!facs) {
        console_printf("air72-s3: refused=tables gpu=%u dsdt=%u ecdt=%u fadt=%u s3=%u sleep=0\n",
            (uint64_t)!!gpu, (uint64_t)!!d, (uint64_t)!!e, (uint64_t)!!f, (uint64_t)apple_s3_table());
        return 0;
    }
    return facs;
}

/* Run the namespace with normal interrupts before parking the USB disk.
 * A rejected policy leaves the return path intact and skips all arming. */
/* Keep physical entry and the private-root VM exercise outside the
 * first 64 KiB. Still require an owned conventional page. */
enum { S3_WAKE_FLOOR = 0x10000 };
static bool air_prepared, air_entry_ready;
static bool air_entry_resources(const uint8_t *fadt, unsigned size);
#include "air72_home_display.inc"
#include "air72_usb_command.inc"
#include "air72_command_probe.inc"
#include "air72_devices.inc"

bool s3_air72_prepare(void *rsdp, struct limine_memmap_response *map, bool entry) {
    if (!display_profile_is_air72_board() || !pch_is(0x9cc3)) return true;
    const struct pci_device *gpu;
    const uint64_t gnvs = 0x8ad28a90;
    const volatile uint8_t *bytes = pmm_phys_to_virt(gnvs);
    if (air_prepared || !map || air72_resources(&gpu) != 0x8ad06000 ||
        !contains_nvs(map, gnvs) || !contains_nvs(map, gnvs + 0x281) ||
        !hhdm_matches(gnvs) || !hhdm_matches(gnvs + 0x281)) return false;
    /* These fixed, single-page windows are the only firmware data
     * sources. Never follow an address supplied by the interpreter. */
    const uint64_t pnvs = 0x8ad2af90, clid = 0x8ad03190 + 0x1ac;
    const struct pci_device *smbus = pci_find_by_class(0x0c, 5);
    struct air72_aml_seed seed = { .gnvs=bytes, .pnvs=pmm_phys_to_virt(pnvs), .clid=pmm_phys_to_virt(clid) };
    if (!contains_nvs(map, pnvs) || !contains_nvs(map, pnvs+82) || !hhdm_matches(pnvs) ||
        !contains_nvs(map, clid) || !hhdm_matches(clid) ||
        load_le(pmm_phys_to_virt(gnvs+0x130), 4) != 0x8ad03190 ||
        pci_read_config32(gpu, 0xfc) != 0x8ad03190 ||
        !smbus || smbus->bus || smbus->device != 31 || smbus->function != 3 ||
        smbus->vendor_id != 0x8086 || smbus->device_id != 0x9ca2 || !air72_gpio_fields(&seed)) {
        console_write("air72-policy: refused=seed\n");
        return false;
    }
    seed.smbus = pci_read_config32(smbus, 0x20);
    if (seed.smbus == UINT32_MAX) return false;
    uint8_t lo = bytes[0], hi = bytes[1], mirrors[10];
    for (unsigned i=0; i<6; ++i) mirrors[i] = bytes[11+i];
    for (unsigned i=0; i<4; ++i) mirrors[6+i] = seed.clid[i];
    bool methods = air72_snapshot_policy(rsdp, map, &seed);
    struct air72_aml_seed after = {0};
    bool pads = air72_gpio_fields(&after) && seed.pad28 == after.pad28 && seed.pad46 == after.pad46;
    bool nvs = true, graphics = true;
    for (unsigned i=0; i<6; ++i) nvs &= mirrors[i] == bytes[11+i];
    for (unsigned i=0; i<4; ++i) graphics &= mirrors[6+i] == seed.clid[i];
    console_printf("air72-mirrors: methods=%u gpio_same=%u nvs_same=%u clid_same=%u\n",
        (uint64_t)methods, (uint64_t)pads, (uint64_t)nvs, (uint64_t)graphics);
    if (!methods || !pads || !nvs || !graphics) return false;
    air_prepared = air_trace_plan(bytes[0] == lo && bytes[1] == hi, inw(0x1802));
    if (entry && air_prepared) {
        const struct acpi_table_info *fadt = air72_single_table(0x50434146);
        bool reset = fadt && air_entry_resources(pmm_phys_to_virt(fadt->physical_address), fadt->length);
        console_write("\nPHYSICAL S3 TEST   |   Keep AC and workspace USB attached. Leave the lid open.\n"
                      "Home will sleep TWICE after Wi-Fi connects. Keep AC and USB attached.\n"
                      "Leave SD empty. Before sleep two the test may clear the reader port's change flags.\n"
                      "Wake two may disable the same MEI and SMBus access as wake one.\n"
                      "One long keyboard light now. After the SCREEN goes dark, wait 15 seconds.\n"
                      "If still dark, tap power ONCE unless the keyboard flashes or restart begins.\n"
                      "If flashing, skip the tap. Video all flashes until the restart.\n"
                      "Count shorts before each long light. A count can reach six.\n"
                      "After 5, 6 or the pair 2,1 record FOUR counts total, then the repeat.\n"
                      "Two or four counts repeat once. Wait through the whole sequence.\n"
                      "After BOTH wakes leave Home alone. Wait for automatic return to Ubuntu.\n"
                      "If still dark 60 seconds after the tap or last flash, power off and restart.\n");
        air_entry_ready = reset && xhci_air72_baseline() && air_bus_baseline() && air_nhi_baseline() &&
            air_command_reserve() && console_sync() && smc_air72_signal_start();
        console_write("air72-withdraw-policy: roots=0x4040\n"
                      "air72-reader-policy: port=14 csc=1 prc=1\n"
                      "air72-signal: pci-detail=4\n");
        console_printf("air72-entry: reset=%u signal=%u attended=1 revision=47 sleep=0\n",
            (uint64_t)reset, (uint64_t)air_entry_ready);
        air_prepared = air_entry_ready;
    }
    return air_prepared;
}

/* The first wake retained ACPI ownership, the DMA unit mapping and
 * the same Home lease. Do not rerun AML, issue an SMI or re-enable
 * downstream PCI functions. Consume only a completed first return. */
extern bool xhci_air72_rearm(void);
bool s3_air72_rearm(uint64_t pid) {
    if (!air_online || air_saved_ticket!=2 || air_entry_ready || air_prepared ||
        air_home_routes.captured || !air_trace.planned || air_trace.failed ||
        air_trace.stage!=5 || !workspace_active() || !s3_air72_hold_display(pid)) return false;
    bool dma=air_dma_ready();
    bool acpi=inw(0x1804)==1 && !inw(0x1802);
    /* Sample the retained topology while we can still report a refusal.
     * The entry path repeats these checks with USB bus mastering off. */
    struct air_peer_hold h={.retained=true,.wlan_parked=true};
    struct air_routes routes={.retained=true};
    bool peers=air_peer_devices(&h,true);
    bool windows=peers && air_routes_check(&routes,true) && air_bus_unchanged(&routes);
    bool paths=windows && air_routes_check(&routes,false) && air_peer_devices(&h,false);
    console_printf("air72-repeat: peers=%u windows=%u checked=%u bus=%u pm=%x ec=%x\n",
        (uint64_t)peers,(uint64_t)windows,(uint64_t)h.checked,(uint64_t)h.failed_bus,
        (uint64_t)s3_read_status(S3_STATUS_AIR72),(uint64_t)inb(0x66));
    bool usb=dma && acpi && paths && xhci_air72_rearm();
    console_printf("air72-retained: dma=%u acpi=%u paths=%u usb=%u\n",
        (uint64_t)dma,(uint64_t)acpi,(uint64_t)paths,(uint64_t)usb);
    if (!usb) return false;
    air_saved_ticket=0;
    air_trace.stage=0;
    air_entry_ready=air_prepared=true;
    return true;
}

void s3_air72_preflight(const struct limine_memmap_response *map, enum air72_s3_check check) {
    if (!display_profile_is_air72_board() || !pch_is(0x9cc3)) {
        console_write("air72-s3: refused=board sleep=0\n");
        return;
    }
    bool entry = check == AIR72_ENTRY;
    if (entry != air_entry_ready) return;
    air_entry_ready = false;
    bool execute = entry || check == AIR72_RETURN;
    bool controller = execute || check == AIR72_CONTROLLER;
    bool peers = controller || check == AIR72_PEERS;
    if (peers && !air_prepared) return;
    if (peers) air_prepared = false;
    const struct pci_device *gpu;
    uint64_t facs = air72_resources(&gpu);
    if (!facs) return;
    bool nvs = contains_nvs(map, facs), mapped = nvs && hhdm_matches(facs);
    const uint8_t *data = mapped ? pmm_phys_to_virt(facs) : NULL;
    bool layout = data && load_le(data, 4) == 0x53434146 && load_le(data + 4, 4) == 64 && data[32] == 1;
    bool clear = layout && !load_le(data + 12, 4) && !(load_le(data + 16, 4) & 3) &&
        !load_le(data + 24, 8) && !load_le(data + 36, 4);
    uint64_t root = vmm_kernel_address_space(), cr4, low = 0, alias;
    __asm__ volatile ("mov %%cr4,%0" : "=r"(cr4));
    for (uint64_t page = entry ? S3_WAKE_FLOOR : PMM_FRAME_SIZE; page < 0xa0000; page += PMM_FRAME_SIZE) {
        if (pmm_frame_has_tag(page, PMM_FRAME_FREE) && hhdm_matches(page) && !vmm_virt_to_phys(page, &alias)) {
            low = page;
            break;
        }
    }
    bool cpu = s3_cpu_has_pat() && !(cr4 & ((1u << 12) | (1u << 17)));
    bool desktop = entry && s3_air72_hold_display(air_display_pid);
    bool retained=desktop && air_online;
    if (air_online && (!retained || air_saved_ticket)) return;
    bool sole = desktop ? vmm_kernel_root_current(root) : s3_root_admitted(root, false);
    /* LID0._PRW returns GPE 0x70 under both OS branches. GPE0 has
     * 16 status and 16 enable bytes. EC query delivery uses 0x4e. */
    uint16_t pm1 = inw(0x1804);
    uint8_t lid_status = inb(0x188e), lid_enable = inb(0x189e), ec_enable = inb(0x1899);
    console_printf("air72-s3-memory: facs=%x nvs=%u mapped=%u layout=%u clear=%u low=%x root=%x sole=%u cpu=%u\n",
        facs, (uint64_t)nvs, (uint64_t)mapped, (uint64_t)layout, (uint64_t)clear, low, root,
        (uint64_t)sole, (uint64_t)cpu);
    console_printf("air72-s3-events: pm1=%x lid_status=%u lid_enable=%u ec_enable=%u\n",
        (uint64_t)pm1, (uint64_t)(lid_status & 1), (uint64_t)(lid_enable & 1), (uint64_t)((ec_enable >> 6) & 1));
    bool ready = clear && low && cpu && sole && root && root <= UINT32_MAX;
    console_printf("air72-s3: inventory=1 context=%u sleep=0\n", (uint64_t)ready);
    if (check == AIR72_INVENTORY) return;
    if (!ready || (pm1 & (1u << 13)) || !s3_rehearse(facs, low, 0)) {
        console_write("air72-s3: refused=rehearsal sleep=0\n");
        return;
    }
    if (peers) check = AIR72_WAKE;
    bool timer_check = check == AIR72_IRQ || check == AIR72_CONNECT || check == AIR72_LID || check == AIR72_ROUTE || check == AIR72_WAKE;
    if (check == AIR72_EVENTS || check == AIR72_ARM || timer_check) {
        if (facs != 0x8ad06000 || pm1!=(retained?1:0) || (lid_status & 1) || (lid_enable & 1) || (ec_enable & 0x40) ||
            !(desktop ? scheduler_home_held() && vmm_kernel_root_current(root) :
              s3_root_admitted(root, false)) || !timer_reference_ready()) {
            console_write("air72-events: refused=initial sleep=0\n");
            return;
        }
        struct air_pci_sample samples[PCI_MAX_DEVICES]={0};
        if(check==AIR72_WAKE)air72_pci_sample(samples,false);
        struct air_peer_hold hold = {.wlan_parked=desktop,.retained=retained};
        bool acquired = !peers || air_peers_begin(&hold);
        if (peers)
            console_printf("air72-peers: acquired=%u checked=%u attempted=%x verified=%x bus=%u\n",
                (uint64_t)acquired, (uint64_t)hold.checked, (uint64_t)hold.attempted,
                (uint64_t)hold.verified, (uint64_t)hold.failed_bus);
        struct air72_interval interval = {.facs=facs, .low=low, .peers=&hold, .entry=entry, .execute=execute,
                                          .routes={.retained=retained}};
        if (peers && acquired) {
            air72_sleep_fields(map, gpu);
            air72_run_interval(&interval, controller);
            /* Old peer controls belong to the lost hardware generation.
             * Keep downstream DMA fenced until its own driver resumes. */
            if (interval.resumed) {
                air_online=true;
                return;
            }
        } else if (!peers && air72_event_check(data, check) && timer_check && s3_root_admitted(root, false)) {
            air72_sleep_fields(map, gpu);
            /* A freshly observed lid event may still be latched. Its
             * enable must be off. This image never requests sleep. */
            if (data[32] == 1 && !inw(0x1804) && (check == AIR72_LID || check == AIR72_ROUTE || !(inb(0x188e)&1)) &&
                !(inb(0x189e)&1) && !(inb(0x1899)&0x40) && s3_rehearse(facs, low, 0x1804))
                s3_interrupts_rehearse();
        }
        if (peers) {
            bool held = acquired && air_peers_check(&hold, false) && interval.passed &&
                interval.visited && interval.retired && hold.checked == 5;
            /* Do not restore bus mastering through a changed bridge.
             * Check once more after the timer has delivered interrupts. */
            bool resources = !execute || !acquired || air72_routes_intact(&interval);
            bool restored = resources && air_peers_restore(&hold);
            for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
                const struct air_peer_spec *s = &air_peers[i];
                console_printf("air72-peer: bus=%u cap=%x status=%x expected=%x\n",
                    (uint64_t)s->bus, (uint64_t)hold.express[i], (uint64_t)hold.status[i], (uint64_t)s->held);
            }
            console_printf("air72-peers: held=%u checked=%u restored=%u bus=%u sleep=0\n",
                (uint64_t)held, (uint64_t)hold.checked, (uint64_t)restored, (uint64_t)hold.failed_bus);
            if (!restored) {
                console_write("PCI restore incomplete. Workspace parked. Photograph the screen and restart manually.\n");
                console_sync();
                for (;;) __asm__ volatile ("cli; hlt");
            }
        }
        if(check==AIR72_WAKE)air72_pci_sample(samples,true);
        if (peers) s3_air72_progress(8);
    }
}

static uint64_t s3_read_pat(void) {
    uint32_t low, high;
    __asm__ volatile ("rdmsr" : "=a"(low), "=d"(high) : "c"(0x277u));
    return ((uint64_t)high << 32) | low;
}

static bool wake_image(uint8_t *page, uint64_t low, uint64_t root, uint64_t cr0, uint64_t pat,
    uint8_t rtc_base, bool private_root) {
    uintptr_t size = wake_size();
    uintptr_t gdt = (uintptr_t)s3_wake_gdt - (uintptr_t)s3_wake_start;
    uintptr_t pm32 = (uintptr_t)s3_wake_pm32_target - (uintptr_t)s3_wake_start;
    uintptr_t entry = (uintptr_t)s3_wake_long - (uintptr_t)s3_wake_start;
    if (!size || size > PMM_FRAME_SIZE || gdt >= size || pm32 >= size || entry >= size ||
        !low || low >= 0xa0000 || !root || root > UINT32_MAX || ((root | low) & (PMM_FRAME_SIZE - 1)))
        return false;
    for (uintptr_t i = 0; i < size; i++) page[i] = s3_wake_start[i];
    uint32_t efer, efer_hi;
    __asm__ volatile ("rdmsr" : "=a"(efer), "=d"(efer_hi) : "c"(0xc0000080u));
    return wake_patch(page, s3_wake_segment, low >> 4, 2) &&
        wake_patch(page, s3_wake_cr3, root, 4) &&
        wake_patch(page, s3_wake_cr0, cr0, 4) &&
        wake_patch(page, s3_wake_pat, pat, 8) &&
        wake_patch(page, s3_wake_efer, efer & 0x901, 4) && /* LMA is read-only. */
        wake_patch(page, s3_wake_gdt_base, low + gdt, 4) &&
        wake_patch(page, s3_wake_pm32, low + pm32, 4) &&
        wake_patch(page, s3_wake_rtc_base, rtc_base, 1) &&
        wake_patch(page, s3_wake_flat, low + entry, 4) &&
        wake_patch(page, s3_wake_return, (uintptr_t)(private_root ? s3_private_resume : s3_fixture_resume), 8);
}

/* Single CPU, interrupts masked. Keep both copies off the boot stack.
 * Only the temporary root can fetch instructions at the physical address. */
struct wake_page {
    uint64_t kernel, low, root, free_before, tables_before;
    bool mapped, saved;
};

static volatile uint8_t wake_saved[PMM_FRAME_SIZE];
static uint8_t wake_expected[PMM_FRAME_SIZE];

static bool same_translation(uint64_t root, uintptr_t address) {
    uint64_t kernel, temporary;
    return vmm_virt_to_phys(address, &kernel) &&
        vmm_virt_to_phys_in_space(root, address, &temporary) && temporary == kernel;
}

static bool image_matches(const volatile uint8_t *page) {
    for (unsigned i = 0; i < PMM_FRAME_SIZE; ++i)
        if (page[i] != wake_expected[i]) return false;
    return true;
}

/* Always call release, including after partial construction. */
static bool wake_page_prepare(struct wake_page *w, uint64_t candidate, uint64_t cr0,
    uint64_t pat, uint8_t rtc_base) {
    w->kernel = vmm_kernel_address_space();
    w->free_before = pmm_free_frames();
    w->tables_before = pmm_tagged_frames(PMM_FRAME_PAGE_TABLE);
    /* A zero candidate selects the private-root VM path. For the Air,
     * allocate exactly the previously inspected page. */
    uint64_t low = w->low = pmm_alloc_frames_above(1, candidate ? candidate : S3_WAKE_FLOOR);
    uint64_t pa, end = low + PMM_FRAME_SIZE - 1;
    if (!low || low >= 0xa0000 || (candidate && low != candidate) ||
        !pmm_frame_has_tag(low, PMM_FRAME_GENERAL) || !hhdm_matches(low) || vmm_virt_to_phys(low, &pa) ||
        !vmm_create_address_space(&w->root) || w->root > UINT32_MAX ||
        !vmm_map_page_in_space(w->root, low, low, 0)) return false;
    w->mapped = true;
    volatile uint8_t *page = pmm_phys_to_virt(low);
    if (!vmm_virt_to_phys_in_space(w->root, low, &pa) || pa != low ||
        !vmm_virt_to_phys_in_space(w->root, end, &pa) || pa != end || vmm_virt_to_phys(low, &pa) ||
        !same_translation(w->root, (uintptr_t)page) || !same_translation(w->root, (uintptr_t)&pa) ||
        !same_translation(w->root, (uintptr_t)s3_private_resume) ||
        !same_translation(w->root, (uintptr_t)s3_fixture_resume) ||
        !same_translation(w->root, (uintptr_t)&s3_resume_wake_cr3) ||
        !wake_image(wake_expected, low, w->root, cr0, pat, rtc_base, true)) return false;
    for (unsigned i = 0; i < PMM_FRAME_SIZE; ++i) wake_saved[i] = page[i];
    w->saved = true;
    for (unsigned i = 0; i < PMM_FRAME_SIZE; ++i) page[i] = wake_expected[i];
    return image_matches(page);
}

static bool wake_page_release(const struct wake_page *w) {
    uint64_t pa;
    if (!vmm_kernel_root_current(w->kernel)) __builtin_trap();
    bool ok = !w->mapped || (vmm_unmap_page_in_space(w->root, w->low, &pa) && pa == w->low &&
        !vmm_virt_to_phys_in_space(w->root, w->low, &pa));
    if (w->root) vmm_destroy_address_space(w->root);
    if (w->saved) {
        /* Check the original bytes while the frame is still ours. The PMM
         * subsequently fills every released frame with its free pattern. */
        volatile uint8_t *page = pmm_phys_to_virt(w->low);
        for (unsigned i = 0; i < PMM_FRAME_SIZE; ++i) page[i] = wake_saved[i];
        for (unsigned i = 0; i < PMM_FRAME_SIZE; ++i) {
            if (page[i] != wake_saved[i]) ok = false;
            wake_saved[i] = 0;
        }
    }
    for (unsigned i = 0; i < PMM_FRAME_SIZE; ++i) wake_expected[i] = 0;
    if (w->low) pmm_free_frame(w->low);
    return ok && (!w->low || (pmm_frame_has_tag(w->low, PMM_FRAME_FREE) && !vmm_virt_to_phys(w->low, &pa))) &&
        (!w->root || pmm_frame_has_tag(w->root, PMM_FRAME_FREE)) &&
        pmm_free_frames() == w->free_before && pmm_tagged_frames(PMM_FRAME_PAGE_TABLE) == w->tables_before;
}

static bool wake_page_readback(const struct wake_page *w) {
    vmm_switch_address_space(w->root);
    bool matches = vmm_current_address_space() == w->root &&
        image_matches((const volatile uint8_t *)w->low);
    vmm_switch_address_space(w->kernel);
    return matches;
}

/* Execute the final branch of the copied image in long mode. The shared
 * resume entry must observe the private root, restore the saved kernel
 * root and stack and sample the platform's wake status before returning.
 * The Q35 fixture runs this before its separate firmware transition. */
static bool test_wake_dispatch(const struct wake_page *page, uint32_t ports) {
    uintptr_t offset = (uintptr_t)s3_wake_dispatch - (uintptr_t)s3_wake_start;
    if (offset >= wake_size() || !vmm_kernel_root_current(page->kernel) ||
        !image_matches(pmm_phys_to_virt(page->low))) return false;
    uint64_t pat = s3_read_pat();
    s3_resume_pm1_status = UINT16_MAX;
    s3_resume_lid_status = UINT8_MAX;
    s3_resume_firmware_pat = ~pat;
    s3_resume_wake_cr3 = 0;
    bool returned = s3_test_dispatch(page->root, page->low + offset, ports);
    uint32_t status = s3_resume_pm1_status | ((uint32_t)s3_resume_lid_status << 16);
    return returned && vmm_kernel_root_current(page->kernel) && s3_resume_wake_cr3 == page->root &&
        s3_resume_firmware_pat == pat && s3_read_pat() == pat &&
        (ports == S3_STATUS_AIR72 ? status == 1 : ports == S3_STATUS_Q35 && status < UINT16_MAX) &&
        image_matches(pmm_phys_to_virt(page->low));
}

static __attribute__((noreturn)) void air_entry_halt(void) {
    for (;;) __asm__ volatile ("cli; hlt");
}

static bool air_retire_context(const struct wake_page *page) {
    if (!image_matches(pmm_phys_to_virt(page->low))) return false;
    /* The shared wake stub has already reloaded GDTR and IDTR. */
    gdt_resume_tss();
    uint16_t selector;
    __asm__ volatile ("str %0" : "=r"(selector));
    return selector==GDT_TSS && wake_page_release(page);
}

/* Last resort after a firmware return only. The normal reboot path
 * fences devices and uses the console, neither of which is available. */
static __attribute__((noreturn)) void air_cpu_reset(void) {
    struct __attribute__((packed)) { uint16_t limit; uint64_t base; } empty = {0, 0};
    __asm__ volatile ("cli; lidt %0; int3" :: "m"(empty) : "memory");
    air_entry_halt();
}

/* Resume the CPU that parked the scheduler. Keep IF clear except for
 * the bounded delivery check, which cannot dispatch another task. */
struct suspended_cpu {
    struct fpu_state fpu;
    uint64_t fs, gs, time;
};

static uint64_t segment_base(uint32_t index) {
    uint32_t lo,hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(index));
    return ((uint64_t)hi<<32)|lo;
}

static void suspend_cpu(struct suspended_cpu *cpu) {
    cpu->fs=segment_base(0xc0000100u);
    cpu->gs=segment_base(0xc0000101u);
    fpu_save(&cpu->fpu);
    cpu->time=timer_monotonic_us();
}

static bool resume_cpu(struct suspended_cpu *cpu,const struct s3_interrupt_state *irq) {
    if (!scheduler_s3_parked() || !lapic_periodic_timer_paused() || !cpu->fpu.initialized)
        return false;
    for (unsigned i=0;i<2;i++) {
        uint64_t base=i ? cpu->gs : cpu->fs;
        uint32_t index=0xc0000100u+i;
        __asm__ volatile ("wrmsr" : : "a"((uint32_t)base), "d"((uint32_t)(base>>32)), "c"(index) : "memory");
        if (segment_base(index)!=base) return false;
    }
    fpu_restore(&cpu->fpu);
    uint64_t now=timer_monotonic_us();
    /* The isolated probe already reanchored the original PM clock.
     * Keep that counter live instead of resetting it from firmware tables. */
    bool clock=now>=cpu->time && timer_reference_ready() && timer_delay_us(1) &&
        timer_monotonic_us()>now;
    bool irq_ready=clock && s3_interrupts_restore(irq);
    bool ticks=irq_ready && s3_interrupts_check_timer() && scheduler_s3_parked();
    console_printf("s3-runtime: clock=%u interrupts=%u ticks=%u\n",
        (uint64_t)clock,(uint64_t)irq_ready,(uint64_t)ticks);
    return ticks;
}

/* As on Pro8,1, recover the normal interrupt path before storage.
 * Stop the periodic source again for the polled xHCI handoff. No
 * worker may run until the new disk generation passes readback. */
static bool resume_parked_cpu(struct suspended_cpu *cpu,const struct s3_interrupt_state *irq) {
    bool restored=resume_cpu(cpu,irq);
    bool changed=false;
    bool stopped=lapic_periodic_timer_paused() ||
        (lapic_pause_periodic_timer(&changed) && changed && lapic_periodic_timer_paused());
    return restored && stopped && scheduler_s3_parked();
}

static bool resume_dispatch_timer(void) {
    return scheduler_s3_parked() && lapic_periodic_timer_paused() && lapic_resume_timer() &&
        s3_interrupts_check_timer() && scheduler_s3_parked();
}

static bool air_prepare_dispatch(struct air72_interval *interval,struct suspended_cpu *cpu) {
    console_set_serial_output(false);
    if (!scheduler_s3_parked() || !lapic_periodic_timer_paused() || !air_dma_ready() ||
        !console_framebuffer_muted() || !s3_air72_hold_display(air_display_pid)) return false;
    bool sources=air72_resume_sources(interval->sources);
    bool ready=sources && resume_parked_cpu(cpu,&interval->timer.saved);
    console_printf("air72-dispatch: sources=%u cpu=%u paused=%u parked=%u\n",
        (uint64_t)sources,(uint64_t)ready,(uint64_t)lapic_periodic_timer_paused(),
        (uint64_t)scheduler_s3_parked());
    return ready;
}

static bool air_resume_dispatch(struct air72_interval *interval) {
    if (!air_dma_ready() || !workspace_sleep_parked(air_saved_ticket) ||
        !s3_air72_hold_display(air_display_pid) || !resume_dispatch_timer() ||
        !air_dma_ready() || !workspace_sleep_parked(air_saved_ticket)) return false;
    if (interval->peers->wlan_parked) air_home_routes=interval->routes;
    scheduler_s3_unpark();
    return !scheduler_s3_parked();
}

#include "air72_mtrr.inc"
#include "air72_entry.inc"

/* Called inside the halted USB callback, IRQs masked. A failed rebuild
 * is terminal. In particular, never fall through to a second HCRST. */
void s3_air72_abort_repeat(uint64_t ticket) {
    struct air_peer_hold hold={.retained=true,.wlan_parked=true};
    struct air_routes routes={.retained=true};
    struct s3_timer_window timer={0};
    bool safe=air_online && !air_saved_ticket && !air_abort_ticket && ticket==3 &&
        !workspace_active() && workspace_sleep_parked(ticket) && !scheduler_s3_parked() &&
        !air_home_routes.captured && s3_air72_hold_display(air_display_pid) &&
        inw(AIR_PM1)==1 && !inw(0x1802) && !(inb(0x189e)&1) && !(inb(0x1899)&0x40) &&
        air_dma_ready() && air_peers_begin(&hold) && air_routes_check(&routes,true) &&
        air_bus_unchanged(&routes);
    console_printf("air72-abort: stage=%u safe=%u sleep=0\n",(uint64_t)air_trace.stage,(uint64_t)safe);
    if (safe && s3_interrupts_pause(&timer)) {
        air_abort_ticket=ticket;
        bool rebuilt=air_abort_rebuild(&routes,&hold);
        air_abort_ticket=0;
        if (rebuilt && workspace_sleep_parked(ticket) && s3_interrupts_finish(&timer,true) &&
            air_dma_ready() && air_usb_recheck(&routes,6)) return;
    }
    (void)smc_air72_signal_finish(11);
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (air_online && !workspace_active() && workspace_sleep_parked(ticket) && air_abort_fenced(p))
        air_full_reset();
    air_entry_halt();
}

/* The diagnostic session ends here, separately from the sleep return.
 * Require the same controller and a successful halt before fencing its
 * new generation. Both DMA arenas remain pinned through platform reset. */
_Noreturn void s3_air72_finish_session(void) {
    __asm__ volatile ("cli" ::: "memory");
    const struct pci_device *p=pci_device_at(AIR_USB_INDEX);
    if (!air_online || workspace_active() || !air_dma_ready() || !air_usb_identity(p))
        air_entry_halt();
    uint16_t live=pci_read_config16(p,4);
    if (live==2 && !air_saved_ticket && workspace_sleep_parked(3)) {
        (void)smc_air72_signal_finish(12);
        if (air_abort_fenced(p)) air_full_reset();
        air_entry_halt();
    }
    if ((live&~0x400u)!=6 || !air_usb_selected(p,live,AIR_USB_BAR) ||
        !xhci_stop() || !air_usb_selected(p,live,AIR_USB_BAR)) air_entry_halt();
    pci_write_config16(p,4,live&~4u);
    if (!air_usb_selected(p,live&~4u,AIR_USB_BAR)) air_entry_halt();
    air_full_reset();
}

static bool s3_rehearse(uint64_t facs, uint64_t candidate, uint16_t vector_port) {
    return rehearse_vector(facs, candidate, vector_port, NULL);
}

static bool rehearse_vector(uint64_t facs, uint64_t candidate, uint16_t vector_port, struct air72_interval *interval) {
    if (interval && (vector_port != 0x1804 || facs != interval->facs || candidate != interval->low)) return false;
    uint64_t cr0, cr4, flags;
    __asm__ volatile ("mov %%cr0,%0; mov %%cr4,%1; pushfq; popq %2" : "=r"(cr0), "=r"(cr4), "=r"(flags));
    bool desktop = s3_air72_hold_display(air_display_pid) &&
        ((!interval && !vector_port) || (interval && interval->entry && scheduler_s3_parked()));
    uint64_t root=vmm_kernel_address_space();
    if (!(desktop ? vmm_kernel_root_current(root) : s3_root_admitted(root, false)) || !s3_cpu_has_pat() ||
        (cr4 & ((1u << 12) | (1u << 17))) || (flags & (1u << 9))) return false;
    const volatile uint8_t *data = pmm_phys_to_virt(facs);
    uint8_t before[64];
    for (unsigned i = 0; i < sizeof before; ++i) before[i] = data[i];
    if (load_le(before, 4) != 0x53434146 || load_le(before + 4, 4) != sizeof before ||
        load_le(before + 12, 4) || (load_le(before + 16, 4) & 3) ||
        load_le(before + 24, 8) || load_le(before + 36, 4)) return false;
    if (vector_port) {
        /* Check effective write permission while this is still the only root. */
        uint32_t eax=0x80000008u, ebx, ecx=0, edx;
        __asm__ volatile ("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
        struct vmm_alias_observation alias;
        uint64_t frame = facs & ~4095ull;
        uint64_t va=(uintptr_t)pmm_phys_to_virt(frame);
        bool mapped=desktop ? vmm_kernel_dma_alias(root,va,frame,1,eax&255,&alias) :
            vmm_diagnostic_kernel_alias(root,va,frame,1,eax&255,&alias,NULL);
        if ((facs & 63) || !mapped ||
            !alias.writable || alias.user) {
            console_write("s3-vector: refused=mapping sleep=0\n");
            return false;
        }
    }
    struct wake_page w = {0};
    bool readback = false;
    if (wake_page_prepare(&w, candidate, cr0, s3_read_pat(), 0))
        readback = wake_page_readback(&w);
    bool published = false, checked = false, withdrawn = false;
    bool execute = interval ? interval->execute : vector_port == 0x604;
    bool dispatched = false;
    if (vector_port && readback) {
        struct s3_vector v = {pmm_phys_to_virt(facs), before, (uint32_t)w.low, false};
        uint16_t control = inw(vector_port);
        if (interval) interval->before = control == 1 && air72_interval_ready(interval);
        bool allowed = interval ? interval->before : !(control & ~1u) && (vector_port != 0x1804 || !control);
        published = allowed && s3_vector_publish(&v);
        /* No console or interrupts. Only the physical entry owner may request sleep. */
        checked = published && s3_vector_matches(&v) && wake_page_readback(&w) &&
            inw(vector_port)==control && s3_vector_matches(&v);
        if (interval) {
            interval->live = checked && air72_interval_ready(interval) && s3_vector_matches(&v);
            checked = interval->live;
        }
        if (execute && checked) {
            dispatched = (!interval || air72_routes_intact(interval)) &&
                test_wake_dispatch(&w, interval ? S3_STATUS_AIR72 : S3_STATUS_Q35);
            checked = dispatched && s3_vector_matches(&v) && inw(vector_port) == control &&
                (!interval || (air72_sources_ready(interval->sources) &&
                 lapic_periodic_timer_paused() && scheduler_s3_parked() &&
                 air72_routes_intact(interval)));
        }
        if (checked && interval && interval->entry) {
            if (air_sleep_entry(interval, &w, &v)) {
                interval->resumed=true;
                return true; /* vector, low memory and interrupt state already retired */
            }
            checked = false; /* Refused before the sleep-enable write. */
        }
        withdrawn = published && s3_vector_withdraw(&v);
        if (!withdrawn && (published || !s3_vector_matches(&v))) {
            console_write("s3-vector: ownership changed. Wake page retained. Photograph and restart manually.\n");
            console_sync();
            for (;;) __asm__ volatile ("cli; hlt");
        }
    }
    if (execute)
        console_printf("s3-dispatch: private=%x observed=%x kernel=%x pm1=%x lid=%x returned=%u sleep=0\n",
            w.root, s3_resume_wake_cr3, w.kernel, (uint64_t)s3_resume_pm1_status,
            (uint64_t)s3_resume_lid_status, (uint64_t)dispatched);
    bool retired = wake_page_release(&w) && (desktop ? scheduler_home_held() &&
        vmm_kernel_root_current(w.kernel) : s3_root_admitted(w.kernel, false));
    bool same = true;
    for (unsigned i = 0; i < sizeof before; ++i) if (before[i] != data[i]) same = false;
    if (vector_port) {
        console_printf("s3-vector: low=%x published=%u checked=%u withdrawn=%u retired=%u facs_same=%u sleep=0\n",
            w.low, (uint64_t)published, (uint64_t)checked, (uint64_t)withdrawn, (uint64_t)retired, (uint64_t)same);
        return checked && withdrawn && retired && same;
    }
    console_printf("s3-rehearsal: low=%x private=%x kernel=%x bytes=%u readback=%u retired=%u facs_same=%u sleep=0\n",
        w.low, w.root, w.kernel, (uint64_t)wake_size(), (uint64_t)readback, (uint64_t)retired, (uint64_t)same);
    return readback && retired && same;
}

static bool s3_wake_context(const struct limine_memmap_response *map, uint64_t facs,
    uint16_t port, unsigned type, bool native, uint8_t rtc_base, enum s3_transition *transition) {
    *transition = S3_NOT_REQUESTED;
    uint32_t ports = native ? S3_STATUS_PRO81 : S3_STATUS_Q35;
    if (port != (uint16_t)ports + 4 || type != (native ? 5u : 1u)) return false;
    uint64_t root = vmm_kernel_address_space(), cr0, cr4, flags;
    __asm__ volatile ("mov %%cr0,%0; mov %%cr4,%1; pushfq; popq %2" : "=r"(cr0), "=r"(cr4), "=r"(flags));
    bool desktop = scheduler_s3_parked();
    if (!s3_root_admitted(root, desktop) || !s3_cpu_has_pat() || root > UINT32_MAX ||
        (cr4 & ((1u << 12) | (1u << 17))) || (flags & (1u << 9))) {
        console_write("s3-fixture: refused processor context\n");
        return false;
    }
    uint64_t mapped;
    if (!facs || (facs & 63) || !contains_nvs(map, facs) || !hhdm_matches(facs)) {
        console_printf("s3-fixture: refused FACS range address=%x\n", facs);
        return false;
    }
    uint8_t *facs_data = pmm_phys_to_virt(facs);
    if (load_le(facs_data, 4) != 0x53434146 || load_le(facs_data + 4, 4) != 64 ||
        load_le(facs_data + 12, 4) || (load_le(facs_data + 16, 4) & 3) ||
        load_le(facs_data + 24, 8) || load_le(facs_data + 36, 4)) {
        console_write("s3-fixture: refused FACS layout or ownership\n");
        return false;
    }
    struct wake_page w = {0};
    uint64_t low, pat = s3_read_pat();
    if (native) {
        /* Preserve the existing Pro8,1 identity mapping and return path. */
        low = pmm_alloc_frames_above(1, PMM_FRAME_SIZE);
        if (!low || low >= 0xa0000 || !hhdm_matches(low) || vmm_virt_to_phys(low, &mapped) ||
            !vmm_map_page(low, low, 0)) {
            if (low) pmm_free_frame(low);
            console_write("s3-fixture: refused low-memory wake page\n");
            return false;
        }
        if (!wake_image(pmm_phys_to_virt(low), low, root, cr0, pat, rtc_base, false)) {
            if (vmm_unmap_page(low, &mapped) && mapped == low) pmm_free_frame(low);
            return false;
        }
    } else {
        s3_resume_wake_cr3 = 0;
        if (!wake_page_prepare(&w, 0, cr0, pat, rtc_base)) {
            (void)wake_page_release(&w);
            console_write("s3-fixture: refused private wake page\n");
            return false;
        }
        low = w.low;
    }

    volatile uint32_t *vector = (volatile uint32_t *)(facs_data + 12);
    uint16_t control = inw(port);
    bool returned = false;
    if (control != UINT16_MAX && !(control & (1u << 13))) {
        *vector = (uint32_t)low;
        if (*vector == low) {
            console_printf("s3-fixture: enter vector=%x root=%x\n", low, native ? root : w.root);
            uint16_t sleep = (uint16_t)((control & ~(7u << 10)) | (type << 10));
            if (native) outw(port, sleep);
            s3_resume_pm1_status = UINT16_MAX;
            s3_resume_lid_status = UINT8_MAX;
            returned = s3_fixture_enter(port, sleep | (1u << 13), native, rtc_base, ports);
            *transition = returned ? S3_RETURNED_VIA_VECTOR : S3_RETURNED_IN_PLACE;
            if (native) outw(port, control);
        }
        *vector = 0;
    }
    bool retired;
    if (native) {
        retired = vmm_unmap_page(low, &mapped) && mapped == low;
        if (retired) pmm_free_frame(low);
    } else {
        retired = wake_page_release(&w);
        console_printf("s3-private: expected=%x observed=%x retired=%u\n",
            w.root, s3_resume_wake_cr3, (uint64_t)retired);
        retired = retired && s3_resume_wake_cr3 == w.root;
    }
    bool pat_restored = false;
    if (returned) {
        uint64_t resumed_pat = s3_read_pat();
        pat_restored = resumed_pat == pat;
        console_printf("s3-fixture: pat_saved=%x pat_firmware=%x pat_resumed=%x pat_restored=%u\n",
            pat, s3_resume_firmware_pat, resumed_pat, (uint64_t)pat_restored);
    }
    bool pass = returned && pat_restored && *vector == 0 && retired && s3_root_admitted(root, desktop);
    console_printf("s3-fixture: resumed=%u vector_restored=%u page_retired=%u result=%s\n",
        (uint64_t)returned, (uint64_t)(*vector == 0), (uint64_t)retired, pass ? "PASS" : "INCOMPLETE");
    return pass;
}

#pragma weak pro81_pnot_q35_fixture

static const enum pro81_wake_checkpoint q35_pnot_expected[] = {
    PRO81_WAK_PNOT_NOTIFY_80_ENTER, PRO81_WAK_PNOT_NOTIFY_80_RETURN,
    PRO81_WAK_PNOT_SLEEP_ENTER, PRO81_WAK_PNOT_SLEEP_COMPLETE,
    PRO81_WAK_PNOT_NOTIFY_81_ENTER, PRO81_WAK_PNOT_NOTIFY_81_RETURN,
};

static struct {
    struct s3_rtc_trace *rtc;
    unsigned previous, count;
    bool failed;
} q35_pnot;

static void q35_trace_pnot(enum pro81_wake_checkpoint checkpoint) {
    unsigned stage = S3_RTC_WAK_DETAIL + checkpoint;
    if (q35_pnot.count >= sizeof q35_pnot_expected / sizeof q35_pnot_expected[0] ||
        checkpoint != q35_pnot_expected[q35_pnot.count] ||
        !rtc_trace_replace(q35_pnot.rtc, q35_pnot.previous, stage)) {
        q35_pnot.failed = true;
        return;
    }
    q35_pnot.previous = stage;
    q35_pnot.count++;
}

/* Check the guest before mounting anything, then repeat after the
 * workspace is parked. The physical target cannot enter this path. */
bool s3_q35_ready(void) {
    return q35_tcg() && q35_xhci() && s3_root_admitted(vmm_kernel_address_space(), false);
}

bool s3_q35_fixture(void *rsdp, const struct limine_memmap_response *map) {
    if (!s3_q35_ready()) {
        console_write("s3-fixture: refused platform or processor context\n");
        return false;
    }
    const struct pci_device *xhci = q35_xhci();
    if (!xhci || (xhci->bar[0] & 15u) != 4 || (!xhci->bar[1] && xhci->bar[0] == 4) ||
        pci_read_config32(xhci, 0x10) != xhci->bar[0] || pci_read_config32(xhci, 0x14) != xhci->bar[1]) {
        console_write("s3-fixture: refused xHCI PCI resource\n");
        return false;
    }
    uint32_t fadt_length = 0;
    const uint8_t *fadt = find_fadt(&fadt_length);
    uint64_t facs = fadt_facs(fadt, fadt_length, 0x205348434f42ull, 0x604); /* BOCHS */
    if (!facs || (facs & 63) || !contains_nvs(map, facs) || !hhdm_matches(facs) || !s3_rehearse(facs, 0, 0) ||
        !s3_rehearse(facs, 0, 0x604)) {
        console_write("s3-fixture: refused wake rehearsal\n");
        return false;
    }
    /* In the guest only, corrupt a byte of a second, unpublished image.
     * A bad readback must be recoverable before the positive S3 test. */
    struct wake_page probe = {0};
    uint64_t cr0;
    __asm__ volatile ("mov %%cr0,%0" : "=r"(cr0));
    bool rejected = false;
    if (wake_page_prepare(&probe, 0, cr0, s3_read_pat(), 0)) {
        volatile uint8_t *page = pmm_phys_to_virt(probe.low);
        page[0] ^= 1;
        rejected = !wake_page_readback(&probe);
    }
    bool released = wake_page_release(&probe) && s3_root_admitted(probe.kernel, false);
    console_printf("s3-private: damaged_rejected=%u retired=%u\n", (uint64_t)rejected, (uint64_t)released);
    if (!rejected || !released) return false;
    struct s3_rtc_trace rtc = {0};
    if ((inw(0x602) & (1u << 10)) || !rtc_trace_plan(&rtc, 0) || !rtc_trace_begin(&rtc)) {
        (void)rtc_trace_restore(&rtc);
        console_write("s3-fixture: refused inactive RTC alarm\n");
        return false;
    }
    uint64_t retained_root = 0, retained_mapping, frame = pmm_alloc_frame();
    const uint64_t test_address = 0x400000, sentinel = 0x5a031e7d12345678ull;
    uint64_t before_sleep = timer_monotonic_us();
    uint64_t kernel_root = vmm_kernel_address_space();
    bool console_admitted = s3_root_admitted(kernel_root, false);
    if (!frame || !vmm_create_address_space(&retained_root) ||
        !vmm_map_page_in_space(retained_root, test_address, frame, VMM_PAGE_USER)) {
        if (retained_root) vmm_destroy_address_space(retained_root);
        if (frame) pmm_free_frame(frame);
        (void)rtc_trace_restore(&rtc);
        return false;
    }
    bool running_refused = !s3_root_admitted(kernel_root, true) && !s3_root_admitted(kernel_root, false);
    bool parked = scheduler_s3_park();
    bool admission = console_admitted && running_refused && parked &&
        s3_root_admitted(kernel_root, true) && !s3_root_admitted(kernel_root, false);
    console_printf("s3-fixture: root_admission=%u\n", (uint64_t)admission);
    volatile uint64_t *contents = pmm_phys_to_virt(frame);
    *contents = sentinel;
    struct s3_interrupt_state interrupts;
    bool irq_saved = s3_interrupts_capture(&interrupts, "q35-pre-sleep");
    enum s3_transition transition;
    /* Sample using the same port selector as the early wake code. A
     * pre-existing wake flag must never validate a return from S3. */
    uint32_t initial = s3_read_status(S3_STATUS_Q35);
    bool ready = admission && irq_saved && initial < UINT16_MAX && !(initial & 0x100);
    if (ready && (initial & 0x8000)) outw(S3_STATUS_Q35, 0x8000);
    uint32_t baseline = s3_read_status(S3_STATUS_Q35);
    bool clean = ready && baseline == (initial & ~0x8000u);
    console_printf("q35-s3-baseline: initial=%x clean=%x ready=%u\n",
        (uint64_t)initial, (uint64_t)baseline, (uint64_t)clean);
    struct suspended_cpu cpu={0};
    suspend_cpu(&cpu);
    bool woke = clean && s3_wake_context(map, facs, 0x604, 1, false, rtc.base, &transition);
    console_printf("q35-s3-status: pm1=%x lid=%u\n", (uint64_t)s3_resume_pm1_status, (uint64_t)s3_resume_lid_status);
    bool retained = woke && s3_resume_pm1_status!=UINT16_MAX && (s3_resume_pm1_status & 0x8000) &&
        !s3_resume_lid_status && scheduler_s3_parked() &&
        vmm_virt_to_phys_in_space(retained_root, test_address, &retained_mapping) &&
        retained_mapping == frame && *contents == sentinel;
    if (woke) gdt_resume_tss();
    bool anchored = woke && timer_reference_reanchor() && timer_monotonic_us() >= before_sleep;
    enum s3_probe_result sample = anchored ? s3_interrupts_probe(&interrupts) : S3_PROBE_GUARD;
    console_printf("s3-isolated: anchored=%u result=%u parked=%u paused=%u\n",
        (uint64_t)anchored, (uint64_t)sample, (uint64_t)scheduler_s3_parked(),
        (uint64_t)lapic_periodic_timer_paused());
    bool clock = sample == S3_PROBE_OK && resume_parked_cpu(&cpu,&interrupts) &&
        resume_dispatch_timer();
    if (parked) scheduler_s3_unpark();
    vmm_destroy_address_space(retained_root);
    pmm_free_frame(frame);
    console_printf("s3-fixture: retained_root=%u runtime_clock=%u\n", (uint64_t)retained, (uint64_t)clock);
    bool stage_seen = rtc_trace_idle(&rtc) && rtc_alarm_read(1) == (rtc.base | S3_RTC_STACK);
    bool pci_marker = stage_seen && rtc_trace_step(&rtc, S3_RTC_STACK, S3_RTC_EHCI_ENTER);
    bool bar_restored = woke && pci_marker && restore_q35_xhci_bar(xhci);
    bool post_seen = pci_marker && rtc_trace_step(&rtc, S3_RTC_EHCI_ENTER,
        bar_restored ? S3_RTC_EHCI_READY : S3_RTC_EHCI_REFUSED);
    /* Q35 exercises the third group encoding using a synthetic Apple
     * checkpoint after its own PCI recovery. */
    bool wak_group_seen = post_seen && bar_restored && rtc_trace_step(&rtc, S3_RTC_EHCI_READY,
        S3_RTC_WAK_DETAIL + PRO81_WAK_AML_ENTERED);
    unsigned aml_enter = S3_RTC_WAK_DETAIL + PRO81_WAK_AML_ENTERED;
    unsigned rcba_read = S3_RTC_WAK_DETAIL + PRO81_WAK_RCBA_READ;
    unsigned rcba_write = S3_RTC_WAK_DETAIL + PRO81_WAK_RCBA_WRITE;
    bool access_seen = wak_group_seen && rtc_trace_replace(&rtc, aml_enter, rcba_read) &&
        rtc_trace_replace(&rtc, rcba_read, rcba_write) && rtc_trace_replace(&rtc, rcba_write, rcba_read) &&
        rtc_trace_replace(&rtc, rcba_read, rcba_read);
    unsigned p80d_read = S3_RTC_WAK_DETAIL + PRO81_WAK_GNVS_P80D_READ;
    unsigned p80d_write = S3_RTC_WAK_DETAIL + PRO81_WAK_GNVS_P80D_WRITE;
    bool gnvs_seen = access_seen && rtc_trace_replace(&rtc, rcba_read, p80d_read) &&
        rtc_trace_replace(&rtc, p80d_read, p80d_write) && rtc_trace_replace(&rtc, p80d_write, p80d_read);
    q35_pnot.rtc = &rtc;
    q35_pnot.previous = p80d_read;
    q35_pnot.count = 0;
    q35_pnot.failed = false;
    bool pnot_seen = gnvs_seen && retained && clock && pro81_pnot_q35_fixture &&
        pro81_pnot_q35_fixture(rsdp, map, q35_trace_pnot) && !q35_pnot.failed &&
        q35_pnot.count == sizeof q35_pnot_expected / sizeof q35_pnot_expected[0];
    q35_pnot.rtc = NULL;
    bool rtc_restored = rtc_trace_restore(&rtc);
    console_printf("s3-fixture: rtc_stack_marker=%u rtc_alarm_restored=%u\n",
        (uint64_t)stage_seen, (uint64_t)rtc_restored);
    console_printf("s3-fixture: rtc_post_group=%u\n", (uint64_t)post_seen);
    console_printf("s3-fixture: rtc_wak_group=%u\n", (uint64_t)wak_group_seen);
    console_printf("s3-fixture: rtc_access_group=%u\n", (uint64_t)access_seen);
    console_printf("s3-fixture: rtc_gnvs_group=%u\n", (uint64_t)gnvs_seen);
    console_printf("s3-fixture: rtc_pnot_sequence=%u\n", (uint64_t)pnot_seen);
    if (!woke || !stage_seen || !pnot_seen || !rtc_restored) return false;
    console_printf("q35-s3-usb: bar_restored=%u\n", (uint64_t)bar_restored);
    return bar_restored;
}

/* The separate battery and ACPI worker kernels use different uACPI adapters. */
#pragma weak pro81_sleep_aml_open
#pragma weak pro81_sleep_aml_lid
#pragma weak pro81_sleep_aml_prepare
#pragma weak pro81_sleep_aml_wake
#pragma weak pro81_sleep_aml_close

#define APPLE_LID_STATUS 0x424u
#define APPLE_LID_ENABLE 0x42cu
#define APPLE_LID_BIT 8u
#define APPLE_WAKE_STATUS 0x8000u
#define APPLE_POWER_BUTTON 0x0100u
#define APPLE_TRIAL_STATUS (APPLE_WAKE_STATUS | APPLE_POWER_BUTTON)

static const struct pci_device *apple_s3_ehci(bool topcase) {
    uint16_t id = topcase ? 0x1c2d : 0x1c26;
    uint32_t bar = topcase ? 0xa0906c00u : 0xa0906800u;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *device = pci_device_at(i);
        if (!device->bus && device->device == (topcase ? 0x1a : 0x1d) && device->function == 7 &&
            device->vendor_id == 0x8086 && device->device_id == id && device->class_code == 0x0c &&
            device->subclass == 3 && device->prog_if == 0x20 &&
            pci_read_config32(device, 0x10) == device->bar[0] &&
            device->bar[0] == bar) return device;
    }
    return NULL;
}

static bool restore_apple_ehci(const struct pci_device *device) {
    uint16_t command = pci_read_config16(device, 4);
    uint32_t bar = pci_read_config32(device, 0x10);
    if (pci_read_config32(device, 0) != ((uint32_t)device->device_id << 16 | 0x8086u) || command == UINT16_MAX ||
        (bar && bar != device->bar[0])) return false;
    uint16_t fenced = command & ~6u;
    pci_write_config16(device, 4, fenced);
    if (pci_read_config16(device, 4) != fenced) return false;
    if (!bar) pci_write_config32(device, 0x10, device->bar[0]);
    return pci_read_config32(device, 0x10) == device->bar[0];
}

static bool wait_for_lid(uint8_t expected, uint64_t timeout) {
    uint64_t start = timer_monotonic_us();
    do {
        uint8_t lid;
        if (!smc_lid_probe_read(&lid)) return false;
        if (lid == expected) return true;
    } while (timer_delay_us(25000) && timer_monotonic_us() - start < timeout);
    return false;
}

static bool apple_lid_route(const struct apple_mode *mode) {
    uint32_t low, high;
    return ioapic_read_gsi(mode->gsi, &low, &high) && low == mode->route_low && high == mode->route_high;
}

bool s3_pro81_lid_sleep(void *rsdp, const struct limine_memmap_response *map, const char *release,
    bool (*checkpoint_and_retire)(void *), void *context, bool *usb_safe, bool *woke,
    void (*pci_trace)(const char *phase)) {
    if (woke) *woke = false;
    uint64_t facs = apple_s3_fadt();
    bool desktop = scheduler_s3_parked();
    const struct pci_device *ehci = apple_s3_ehci(false);
    const struct pci_device *topcase = desktop ? apple_s3_ehci(true) : NULL;
    if (!display_profile_is_pro81() || !pch_is(0x1c49) || !apple_s3_table() || !ehci ||
        (desktop && !topcase) || facs != 0x8ad3e000 || !contains_nvs(map, facs) || !hhdm_matches(facs) ||
        !pro81_sleep_aml_open || !pro81_sleep_aml_lid || !pro81_sleep_aml_prepare ||
        !pro81_sleep_aml_wake || !pro81_sleep_aml_close) {
        console_printf("pro81-s3: refused native resources facs=%x ehci=%u\n", facs, (uint64_t)(ehci != NULL));
        return false;
    }

    const uint8_t *facs_data = pmm_phys_to_virt(facs);
    if (load_le(facs_data, 4) != 0x53434146 || load_le(facs_data + 4, 4) != 64 ||
        (load_le(facs_data + 16, 4) & 3)) {
        console_write("pro81-s3: refused FACS lock layout or ownership\n");
        return false;
    }

    struct apple_mode mode = {0};
    bool opened = false, prepared = false, armed = false, events_owned = false, lid_closed = false;
    bool stack_restored = false, cpu_restored = false, wake_method = false, lid_open = false;
    int64_t sleep_started = 0, sleep_elapsed = 0;
    uint16_t wake_status = 0;
    uint8_t lid_status = 0;
    bool clock_ready = true;
    if (!apple_mode_enter(&mode, desktop)) {
        console_write("pro81-s3: firmware refused SCI entry\n");
        goto cleanup;
    }
    if (mode.active_control != 1 || mode.active_fixed != APPLE_POWER_BUTTON ||
        mode.active_gpe != mode.gpe || !apple_lid_route(&mode)) goto cleanup;
    opened = pro81_sleep_aml_open(rsdp, map, facs);
    if (!opened) goto cleanup;
    bool smc_ready = desktop || smc_lid_probe_start();
    bool initial_open = smc_ready && (desktop || wait_for_lid(0, 2000000));
    console_printf("pro81-s3: smc_ready=%u initial_lid_open=%u lid_prompt_ready=%u\n",
        (uint64_t)smc_ready, (uint64_t)initial_open, (uint64_t)initial_open);
    if (!initial_open) goto cleanup;

    if (!desktop) {
        console_write("Lid sleep trial ready. Close the lid now and watch the front sleep light.\n");
        console_write("Wait 25 seconds, note whether the light pulsed, then reopen the lid.\n");
        console_write("The screen may stay dark while the report saves. Keep the charger and flash drive connected.\n");
        console_write("If the light is still pulsing 20 seconds after reopening, tap the power button once as a backup wake.\n");
        console_write("If Ubuntu does not return within 60 seconds of reopening, hold the power button to turn off, then start Ubuntu.\n");
        console_sync();
    }
    lid_closed = wait_for_lid(1, desktop ? 250000 : 90000000);
    if (!lid_closed) {
        console_write("pro81-s3: lid wait ended without a close event\n");
        goto cleanup;
    }
    /* The graphics aperture may be unavailable with the lid closed or
     * after firmware wake. Keep diagnostics on bootlog and serial. */
    if (!desktop) console_set_framebuffer_muted(true);

    bool lid_method = pro81_sleep_aml_lid(true);
    if (!lid_method) goto cleanup;
    /* _PTS can have side effects even if a later AML access fails.
     * Always run the wake method after an attempted preparation. */
    prepared = true;
    if (!pro81_sleep_aml_prepare()) goto cleanup;

    if (apple_gpe_enables() != mode.active_gpe || inw(0x402) != mode.active_fixed ||
        inw(0x404) != mode.active_control || !apple_lid_route(&mode)) goto cleanup;
    events_owned = true;
    /* Keep the fixed power button as a separately identified backup wake.
     * Leave unrelated status bits and restore inherited enables on return. */
    outb(0x428, 0);
    outw(0x400, APPLE_TRIAL_STATUS);
    outb(APPLE_LID_STATUS, APPLE_LID_BIT);
    if ((inw(0x400) & APPLE_TRIAL_STATUS) || (inb(APPLE_LID_STATUS) & APPLE_LID_BIT)) goto cleanup;
    outb(APPLE_LID_ENABLE, APPLE_LID_BIT);
    uint8_t lid = 0;
    armed = apple_gpe_enables() == (1ull << 35) && inw(0x402) == APPLE_POWER_BUTTON &&
        !(inb(APPLE_LID_STATUS) & APPLE_LID_BIT) && apple_lid_route(&mode);
    if (!armed || !smc_lid_probe_read(&lid) || !lid) goto cleanup;
    if (release && !rtc_trace_plan(&native_rtc_trace, (uint8_t)release[15])) {
        console_write("pro81-s3: refused RTC trace alarm ownership or format\n");
        goto cleanup;
    }
    console_printf("pro81-s3: pre_sleep_checkpoint=1 lid_closed=1 pts=1 lid_gpe_armed=1 pm1_control=%x pm1_status=%x lid_gpe_status=%x\n",
        (uint64_t)inw(0x404), (uint64_t)inw(0x400), (uint64_t)inb(APPLE_LID_STATUS));
    if (pci_trace) pci_trace("pre-sleep");
    if (!checkpoint_and_retire(context)) goto cleanup;
    if (pci_read_config32(ehci, 0) != 0x1c268086 || (pci_read_config16(ehci, 4) & 4) ||
        (topcase && (pci_read_config16(topcase, 4) & 4)) ||
        apple_gpe_enables() != (1ull << 35) || inw(0x402) != APPLE_POWER_BUTTON ||
        inw(0x404) != mode.active_control || (inw(0x400) & APPLE_TRIAL_STATUS) ||
        (inb(APPLE_LID_STATUS) & APPLE_LID_BIT) ||
        !apple_lid_route(&mode) || !smc_lid_probe_read(&lid) || !lid) {
        console_write("pro81-s3: entry refused after workspace retirement\n");
        goto cleanup;
    }
    if (release && !rtc_trace_begin(&native_rtc_trace)) {
        console_write("pro81-s3: RTC trace marker could not be verified\n");
        goto cleanup;
    }
    console_write("pro81-s3: workspace retired, preparing S3 request\n");
    enum s3_transition transition;
    sleep_started = timer_realtime_us();
    uint64_t monotonic_before = desktop ? timer_monotonic_us() : 0;
    cpu_restored = s3_wake_context(map, facs, 0x404, 5, true, release ? native_rtc_trace.base : 0, &transition);
    stack_restored = transition == S3_RETURNED_VIA_VECTOR;
    if (woke) *woke = stack_restored;
    wake_status = stack_restored ? s3_resume_pm1_status : inw(0x400);
    lid_status = stack_restored ? s3_resume_lid_status : inb(APPLE_LID_STATUS);
    console_printf("pro81-s3: sleep_return=%s early_pm1_status=%x early_lid_gpe_status=%x\n",
        stack_restored ? "wake-vector" : transition == S3_RETURNED_IN_PLACE ? "in-place" : "not-requested",
        (uint64_t)wake_status, (uint64_t)lid_status);
    if (stack_restored) {
        if (pci_trace) pci_trace("wake-vector");
        clock_ready = desktop ? timer_reference_resume(monotonic_before) : timer_reference_init();
        if (clock_ready) {
            (void)rtc_trace_step(&native_rtc_trace, S3_RTC_STACK, S3_RTC_CLOCK);
            (void)rtc_trace_step(&native_rtc_trace, S3_RTC_CLOCK, S3_RTC_WALL_ENTER);
            bool wall_ready = timer_wall_init();
            (void)rtc_trace_step(&native_rtc_trace, S3_RTC_WALL_ENTER, S3_RTC_WALL_RETURN);
            if (wall_ready && sleep_started > 0) sleep_elapsed = timer_realtime_us() - sleep_started;
            (void)rtc_trace_step(&native_rtc_trace, S3_RTC_WALL_RETURN, S3_RTC_EHCI_ENTER);
        }
        bool ehci_ready = restore_apple_ehci(ehci);
        bool topcase_ready = !topcase || restore_apple_ehci(topcase);
        if (desktop) console_printf("pro81-s3: resume_topcase_pci=%u\n", (uint64_t)topcase_ready);
        if (clock_ready) (void)rtc_trace_step(&native_rtc_trace, S3_RTC_EHCI_ENTER,
            ehci_ready ? S3_RTC_EHCI_READY : S3_RTC_EHCI_REFUSED);
        *usb_safe = ehci_ready && clock_ready;
        if (!topcase_ready) cpu_restored = false;
        console_printf("pro81-s3: resume_clock=%u resume_ehci=%u\n",(uint64_t)clock_ready,(uint64_t)ehci_ready);
    }

cleanup:
    if (stack_restored && clock_ready)
        (void)rtc_trace_step(&native_rtc_trace, S3_RTC_EHCI_READY, S3_RTC_SCI_ENTER);
    if (events_owned) {
        outb(APPLE_LID_ENABLE, 0);
        outb(0x428, (uint8_t)mode.active_gpe);
        outw(0x402, mode.active_fixed);
        outb(APPLE_LID_STATUS, APPLE_LID_BIT);
        outw(0x400, APPLE_TRIAL_STATUS);
    }
    bool sci_ready = true;
    if (stack_restored) {
        bool route_ready = clock_ready && ioapic_restore_masked_gsi(mode.gsi, mode.route_low, mode.route_high);
        if (route_ready) (void)rtc_trace_step(&native_rtc_trace, S3_RTC_SCI_ENTER, S3_RTC_SCI_ROUTE);
        sci_ready = route_ready && wait_for_sci(true);
        if (clock_ready) (void)rtc_trace_step(&native_rtc_trace,
            route_ready ? S3_RTC_SCI_ROUTE : S3_RTC_SCI_ENTER,
            sci_ready ? S3_RTC_SCI_READY : S3_RTC_SCI_REFUSED);
    }
    if (prepared && clock_ready && sci_ready) {
        if (stack_restored && pci_trace) pci_trace("before-wak");
        pro81_wake_trace_fn trace = NULL;
        if (stack_restored && rtc_trace_step(&native_rtc_trace, S3_RTC_SCI_READY, S3_RTC_WAK_ENTER)) {
            native_rtc_trace.wak_checkpoint = S3_RTC_WAK_ENTER;
            trace = rtc_trace_apple_wake;
        }
        wake_method = pro81_sleep_aml_wake(trace);
        unsigned released = S3_RTC_WAK_DETAIL + PRO81_WAK_LOCK_RELEASED;
        if (trace && native_rtc_trace.wak_checkpoint == released)
            (void)rtc_trace_step(&native_rtc_trace, released, S3_RTC_WAK_RETURN);
        if (stack_restored && pci_trace) pci_trace("after-wak");
    }
    if (stack_restored && clock_ready) lid_open = wait_for_lid(0, 15000000);
    bool aml_restored = pro81_sleep_aml_close();
    bool mode_restored = apple_mode_leave(&mode);
    bool power_wake = (wake_status & APPLE_TRIAL_STATUS) == APPLE_TRIAL_STATUS;
    bool source = (wake_status & APPLE_WAKE_STATUS) && (lid_status & APPLE_LID_BIT) && !power_wake;
    console_printf("pro81-s3: aml=%u lid_closed=%u armed=%u stack_resumed=%u cpu_restored=%u pm1_status=%x lid_gpe_status=%x lid_source=%u power_wake=%u lid_open=%u sleep_ms=%u wak=%u aml_restored=%u mode_restored=%u ehci_safe=%u\n",
        (uint64_t)opened, (uint64_t)lid_closed, (uint64_t)armed, (uint64_t)stack_restored,
        (uint64_t)cpu_restored, (uint64_t)wake_status, (uint64_t)lid_status, (uint64_t)source,
        (uint64_t)power_wake, (uint64_t)lid_open,
        (uint64_t)(sleep_elapsed > 0 ? sleep_elapsed / 1000 : 0), (uint64_t)wake_method, (uint64_t)aml_restored, (uint64_t)mode_restored, (uint64_t)*usb_safe);
    return armed && cpu_restored && source && lid_open && sleep_elapsed >= 3000000 && wake_method && aml_restored && mode_restored && *usb_safe;
}

void s3_pro81_lid_rtc_usb_ready(void) {
    if (!native_rtc_trace.owned) return;
    (void)rtc_trace_step(&native_rtc_trace, S3_RTC_WAK_RETURN, S3_RTC_USB);
    console_printf("s3-rtc: report_alarm_second=%x alarm_inactive=%u\n",
        (uint64_t)rtc_alarm_read(1), (uint64_t)rtc_alarm_inactive());
}

void s3_pro81_lid_rtc_finish(void) {
    if (native_rtc_trace.owned && !rtc_trace_restore(&native_rtc_trace))
        console_write("s3-rtc: final alarm restoration requires Ubuntu readback\n");
}
