#include <stddef.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include "air72_events.h"
#include "probe_session.h"

#include <uacpi/namespace.h>
#include <uacpi/opregion.h>

/* The callbacks used by this one-shot namespace have no hardware access.
 * Even a malformed operation region can only reach the scratch arrays. */
enum { GNVS = 0x8ad28a90, PNVS = 0x8ad2af90, IGDM = 0x8ad03190, CLID = 0x1ac };
static struct {
    uint8_t gnvs[0x282], pnvs[83], igdm[8192];
    uint8_t pad28, pad46, wake, sleep;
    unsigned ec_ops, io_ops, stores;
    bool fault;
} image;

static bool inside(uintptr_t start, size_t length, uintptr_t address, size_t width) {
    return width && width <= length && address >= start && address - start <= length - width;
}

static void *private_map(uacpi_phys_addr address, uacpi_size width) {
    if (inside(GNVS, sizeof image.gnvs, address, width)) return image.gnvs + (address-GNVS);
    if (inside(PNVS, sizeof image.pnvs, address, width)) return image.pnvs + (address-PNVS);
    if (inside(IGDM, sizeof image.igdm, address, width)) return image.igdm + (address-IGDM);
    return NULL;
}

static bool private_memory(void *p, unsigned width, bool write, uacpi_u64 *value) {
    uintptr_t a = (uintptr_t)p;
    bool gnvs = inside((uintptr_t)image.gnvs, sizeof image.gnvs, a, width);
    bool clid = inside((uintptr_t)image.igdm + CLID, 4, a, width);
    if (width != 1 || (!gnvs && !clid && !inside((uintptr_t)image.pnvs, sizeof image.pnvs, a, width)))
        return false;
    if (write) {
        if (!clid && (!gnvs || !(inside((uintptr_t)image.gnvs, 2, a, width) ||
                                inside((uintptr_t)image.gnvs + 11, 6, a, width)))) return false;
        ++image.stores;
        *(uint8_t *)p = *value;
    } else *value = *(uint8_t *)p;
    return true;
}

/* Darwin _PTS and _WAK each post a dword then update GN28 and GN46.
 * Require read/modify/write with the exact neighbors in the snapshot. */
static bool private_io_map(uacpi_io_addr base, uacpi_size length) {
    return (base == 0x80 && length == 4) || (base == 0x800 && length == 0x400);
}

static bool private_io(uacpi_io_addr port, unsigned width, bool write, uacpi_u64 *value) {
    unsigned step = image.io_ops % 5;
    if (image.io_ops >= 10) return false;
    if (!step) {
        if (port != 0x80 || width != 4 || !write || *value != (image.io_ops ? 0 : 3)) return false;
    } else {
        bool high = step >= 3;
        uint8_t *pad = high ? &image.pad46 : &image.pad28;
        if (width != 1 || port != (high ? 0xa74 : 0x9e4) || write != !(step & 1)) return false;
        if (!write) *value = *pad;
        else {
            if (*value != (unsigned)(high ? *pad | 4 : *pad & ~4)) return false;
            *pad = *value;
        }
    }
    image.io_ops++;
    return true;
}

/* Simulate an open lid and AC. Preserve a test pattern in the seven bits
 * adjacent to EWLO so a whole-byte clobber cannot pass. */
static uacpi_status private_ec(uacpi_region_op op, uacpi_handle data) {
    if (op == UACPI_REGION_OP_DETACH) return UACPI_STATUS_OK;
    if (op == UACPI_REGION_OP_ATTACH) {
        uacpi_region_attach_data *attach = data;
        if (attach->generic_info.base || attach->generic_info.length != 255) goto deny;
        attach->out_region_context = &image;
        return UACPI_STATUS_OK;
    }
    static const struct { uint8_t address, write, value; } ops[] = {
        {16,1,0}, {96,0,3}, {96,0,3}, {96,0,3}, /* _REG */
        {104,0,0xa4}, {104,1,0xa5},              /* lid _PSW(1) */
        {16,1,3}, {16,1,0},                      /* _PTS, _WAK */
        {96,0,3}, {96,0,3}, {96,0,3},
        {104,0,0xa5}, {104,1,0xa4}
    };
    uacpi_region_rw_data *rw = data;
    unsigned i = image.ec_ops;
    if ((op != UACPI_REGION_OP_WRITE && op != UACPI_REGION_OP_READ) ||
        rw->region_context != &image || rw->byte_width != 1 || i >= sizeof ops / sizeof ops[0] ||
        rw->offset != ops[i].address || (op == UACPI_REGION_OP_WRITE) != ops[i].write) goto deny;
    if (ops[i].write) {
        if (rw->value != ops[i].value) goto deny;
        if (rw->offset == 16) image.sleep = rw->value;
        else image.wake = rw->value;
    } else rw->value = rw->offset == 104 ? image.wake : 3;
    image.ec_ops++;
    return UACPI_STATUS_OK;
deny:
    image.fault = true;
    return UACPI_STATUS_DENIED;
}

static bool call(const char *name, unsigned argument, bool wake) {
    uacpi_object *arg = uacpi_object_create_integer(argument), *result = NULL;
    if (!arg) return false;
    uacpi_object_array args = { &arg, 1 }, values;
    bool ok = !uacpi_eval(NULL, name, &args, &result);
    if (wake && ok) {
        ok = result && !uacpi_object_get_package(result, &values) && values.count == 2;
        for (unsigned i = 0; ok && i < 2; i++) {
            uacpi_u64 value;
            ok = !uacpi_object_get_integer(values.objects[i], &value) && !value;
        }
    }
    if (result) uacpi_object_unref(result);
    uacpi_object_unref(arg);
    return ok && !image.fault && aml_probe_clean();
}

static bool transition(void) {
    uacpi_namespace_node *ec;
    if (uacpi_namespace_node_find(NULL, "\\_SB.PCI0.LPCB.EC", &ec) ||
        uacpi_install_address_space_handler(ec, UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, private_ec, &image))
        return false;
    uacpi_u64 state;
    bool ready = image.ec_ops == 4 && !image.sleep && aml_probe_clean() &&
        call("\\_TTS", 3, false) && !uacpi_eval_simple_integer(NULL, "\\SLTP", &state) && state == 3 &&
        call("\\_SB.LID0._PSW", 1, false) && image.wake == 0xa5 && image.ec_ops == 6;
    uint64_t start = timer_monotonic_us();
    bool prepared = ready && call("\\_PTS", 3, false) && image.sleep == 3 &&
        image.ec_ops == 7 && image.io_ops == 5 && image.gnvs[11] == 3;
    uint64_t elapsed = timer_monotonic_us() - start;
    bool woke = prepared && call("\\_WAK", 3, true) && image.ec_ops == 11 && !image.sleep &&
        image.io_ops == 10 && !image.gnvs[11] && image.gnvs[15] == 1 && image.gnvs[16] == 1 &&
        image.igdm[CLID] == 1 && !image.igdm[CLID+1] && !image.igdm[CLID+2] && !image.igdm[CLID+3];
    bool ended = woke && call("\\_SB.LID0._PSW", 0, false) && image.wake == 0xa4 &&
        call("\\_TTS", 0, false) && !uacpi_eval_simple_integer(NULL, "\\SLTP", &state) && !state;
    bool removed = !uacpi_uninstall_address_space_handler(ec, UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, private_ec);
    console_printf("air72-methods: private=1 ready=%u pts=%u delay_us=%u wak=%u ended=%u removed=%u ec=%u io=%u stores=%u sleep=0\n",
        (uint64_t)ready, (uint64_t)prepared, elapsed, (uint64_t)woke, (uint64_t)ended, (uint64_t)removed,
        (uint64_t)image.ec_ops, (uint64_t)image.io_ops, (uint64_t)image.stores);
    return ended && removed && elapsed >= 100000 && elapsed < 5000000 &&
        image.ec_ops == 13 && image.stores == 28 && !image.fault;
}

static bool package(const char *path, const uint64_t *expected, unsigned count) {
    uacpi_object *object = NULL;
    uacpi_object_array values;
    bool ok = !uacpi_eval_simple(NULL, path, &object) && object &&
        !uacpi_object_get_package(object, &values) && values.count == count;
    for (unsigned i = 0; ok && i < count; i++) {
        uacpi_u64 value = 0;
        ok = !uacpi_object_get_integer(values.objects[i], &value) && value == expected[i];
    }
    if (object) uacpi_object_unref(object);
    return ok;
}

bool air72_snapshot_policy(void *rsdp, struct limine_memmap_response *map,
                           const struct air72_aml_seed *seed) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags));
    if (!(flags & (1u << 9)) || !timer_reference_ready() || !air72_event_tables() || !seed) return false;
    static struct aml_pci_dword bar = {.address={.device=31, .function=3}, .offset=0x20};
    static const struct aml_live_ops scratch = {private_map, private_memory, private_io, private_io_map, &bar};
    bar.value = seed->smbus;
    image.pad28 = seed->pad28;
    image.pad46 = seed->pad46;
    image.sleep = 5;
    image.wake = 0xa4;
    for (unsigned i=0; i<sizeof image.gnvs; ++i) image.gnvs[i] = seed->gnvs[i];
    for (unsigned i=0; i<sizeof image.pnvs; ++i) image.pnvs[i] = seed->pnvs[i];
    for (unsigned i=0; i<4; ++i) image.igdm[CLID+i] = seed->clid[i];
    if (!aml_probe_open(rsdp, map, &scratch)) return false;
    /* OSYS is a FieldUnit. OSDW dereferences it and compares to 0x2710. */
    uacpi_u64 darwin = 0;
    bool selected = !uacpi_execute(NULL, "\\PINI", NULL) &&
        !uacpi_eval_simple_integer(NULL, "\\OSDW", &darwin) && darwin == 1;
    bool sleep = selected && package("\\_S3", (uint64_t[]){5,5,0}, 3);
    bool lid = sleep && package("\\_SB.LID0._PRW", (uint64_t[]){0x70,4}, 2);
    bool usb = lid && package("\\_SB.PCI0.XHC1._PRW", (uint64_t[]){0x6d,3}, 2);
    bool methods = usb && transition();
    bool clean = aml_probe_close();
    console_printf("air72-policy: private=1 irq=1 darwin=%u s3=%u lid=%u usb=%u closed=%u\n",
        (uint64_t)selected, (uint64_t)sleep, (uint64_t)lid, (uint64_t)usb, (uint64_t)clean);
    return methods && clean && image.pad28 == (seed->pad28 & ~4u) &&
        image.pad46 == (seed->pad46 | 4u);
}
