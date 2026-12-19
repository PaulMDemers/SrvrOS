#ifndef SRVROS_S3_VECTOR_H
#define SRVROS_S3_VECTOR_H
#include <stdbool.h>
#include <stdint.h>

/* ACPI 5.2.10. The caller owns the wake image and has checked that the
 * entire aligned FACS is mapped NVS. Never replace a foreign vector or
 * restore a stale copy of the Global Lock or firmware-owned fields. */
struct s3_vector {
    volatile uint8_t *facs;
    const uint8_t *original;
    uint32_t low;
    bool published;
};

static bool s3_vector_matches(const struct s3_vector *v) {
    for (unsigned i=0; i<64; ++i) {
        uint8_t wanted = v->original[i];
        if (v->published && i>=12 && i<16) wanted = v->low >> (8*(i-12));
        if (v->facs[i] != wanted) return false;
    }
    return true;
}

static bool s3_vector_publish(struct s3_vector *v) {
    if (!v->facs || !v->original || ((uintptr_t)v->facs & 63) || v->published ||
        !v->low || v->low >= 0xa0000 || (v->low & 4095)) return false;
    const uint8_t *p = v->original;
    if (p[0]!='F' || p[1]!='A' || p[2]!='C' || p[3]!='S' || p[4]!=64 ||
        p[5] || p[6] || p[7] || (p[16]&3)) return false;
    for (unsigned i=0; i<64; ++i)
        if (((i>=12 && i<16) || (i>=24 && i<32) || (i>=36 && i<40)) && p[i]) return false;
    uint32_t expected = 0;
    v->published = s3_vector_matches(v) && __atomic_compare_exchange_n(
        (volatile uint32_t *)(v->facs+12), &expected, v->low, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return v->published;
}

/* Always attempt withdrawal after publication, even on a failed readback.
 * No page retirement if the vector changed or the full FACS differs. */
static bool s3_vector_withdraw(struct s3_vector *v) {
    uint32_t expected = v->low;
    if (!v->published || !__atomic_compare_exchange_n((volatile uint32_t *)(v->facs+12),
        &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return false;
    v->published = false;
    return s3_vector_matches(v);
}
#endif
