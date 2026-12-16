#ifndef SRVROS_AIR71_CPU_WAKE_H
#define SRVROS_AIR71_CPU_WAKE_H
#include <stdbool.h>
#include <stdint.h>

/* Diagnostic ELF only. A legacy interrupt line is not a device identity.
 * Slot 16 is the spurious vector. No I/O or tracing inside the handler. */
struct wake_counts { uint64_t lines[17]; };
extern struct wake_counts air71_wakes;
extern bool air71_counting;
extern const char air71_after_hlt[];
static inline void wake_record(struct wake_counts *c, uint64_t vector, uint64_t cs,
                               uint64_t rip, uint64_t resume) {
    if ((cs & 3) || rip != resume) return;
    if (vector >= 32 && vector < 48) c->lines[vector-32]++;
    else if (vector == 255) c->lines[16]++;
}

/* Inventory from the already checksummed MADT. This unit uses only local
 * APIC entries. Refuse x2APIC records and unsupported IDs, never truncate. */
struct wake_inventory { uint32_t enabled, disabled; bool valid; };
extern struct wake_inventory air71_inventory;
static inline struct wake_inventory wake_inventory(const uint8_t *p, uint32_t n) {
    struct wake_inventory out = {0};
    while (n) {
        if (n < 2 || p[1] < 2 || p[1] > n || p[0] == 9) return out;
        if (p[0] == 0) {
            if (p[1] != 8) return out;
            if (p[4] & 1) {
                if (p[3] >= 32 || (out.enabled & (1u << p[3]))) return out;
                out.enabled |= 1u << p[3];
            } else out.disabled++;
        }
        n -= p[1];
        p += p[1];
    }
    out.valid = out.enabled != 0;
    return out;
}
#endif
