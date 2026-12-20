#include <stddef.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include "air72_events.h"
#include "probe_session.h"

/* Evaluate only the pinned unit's policy and constant packages. With
 * live_ops=NULL the adapter writes private copies, including GNVS.OSYS.
 * Do not run global _INI, device power methods, or the EC transport. */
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

bool air72_snapshot_policy(void *rsdp, struct limine_memmap_response *map) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags));
    if (!(flags & (1u << 9)) || !timer_reference_ready() || !air72_event_tables() ||
        !aml_probe_open(rsdp, map, NULL)) return false;
    /* OSYS is a FieldUnit. OSDW dereferences it and compares to 0x2710. */
    uacpi_u64 darwin = 0;
    bool selected = !uacpi_execute(NULL, "\\PINI", NULL) &&
        !uacpi_eval_simple_integer(NULL, "\\OSDW", &darwin) && darwin == 1;
    bool sleep = selected && package("\\_S3", (uint64_t[]){5,5,0}, 3);
    bool lid = sleep && package("\\_SB.LID0._PRW", (uint64_t[]){0x70,4}, 2);
    bool usb = lid && package("\\_SB.PCI0.XHC1._PRW", (uint64_t[]){0x6d,3}, 2);
    bool clean = aml_probe_close();
    console_printf("air72-policy: private=1 irq=1 darwin=%u s3=%u lid=%u usb=%u closed=%u\n",
        (uint64_t)selected, (uint64_t)sleep, (uint64_t)lid, (uint64_t)usb, (uint64_t)clean);
    return usb && clean;
}
