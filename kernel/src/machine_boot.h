#ifndef SRVROS_MACHINE_BOOT_H
#define SRVROS_MACHINE_BOOT_H

#include <srvros/machine_profile.h>
#include <limine.h>
#include <stdbool.h>

enum machine_boot_mode { MACHINE_LEGACY, MACHINE_OBSERVE, MACHINE_REFUSE };

static inline bool machine_equal(const char *a, const char *b) {
    if (!a) return false;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static inline bool machine_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* A separate Limine module marks the probe ISO. Losing the command line
 * must not turn that medium into an ordinary hardware boot, or vice versa. */
static inline enum machine_boot_mode machine_boot_mode(const char *line,
                                                       const struct limine_module_response *modules) {
    for (uint64_t i = 0; modules && i < modules->module_count; i++) {
        if (!modules->modules || !modules->modules[i]) return MACHINE_REFUSE;
        if (machine_equal(modules->modules[i]->string, "srvros-machine-probe-v1")) {
            return modules->module_count == 1 && machine_equal(line, "srvros.machine=observe")
                ? MACHINE_OBSERVE : MACHINE_REFUSE;
        }
    }
    /* Without the marker, reject any attempt to select a machine mode. */
    for (const char *p = line; p && *p;) {
        while (machine_space(*p)) p++;
        const char *key = "srvros.machine";
        while (*key && *p == *key) { p++; key++; }
        if (!*key && (!*p || *p == '=' || machine_space(*p))) return MACHINE_REFUSE;
        while (*p && !machine_space(*p)) p++;
    }
    return MACHINE_LEGACY;
}

void machine_report(void);

#endif
