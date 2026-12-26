#include <assert.h>
#include <stdio.h>
#include "compare.h"

struct fake {
    unsigned count, fault;
    uint32_t status;
    bool ones;
};

static uint32_t read_word(void *ctx, unsigned offset)
{
    struct fake *f = ctx;
    const unsigned order[] = {28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28};
    unsigned n = f->count++;
    assert(n < 30 && order[n % 15] == offset);
    uint32_t value;
    switch (offset) {
    case 28: value = f->status; break;
    case 0: value = 0x10; break;
    case 8: value = 0x20660462; break;
    case 12: value = 0xd2008c; break;
    case 16: value = 0xf010da; break;
    case 32: value = 0xffee000; break;
    case 184: value = Q35_IRTA; break;
    default: value = 0; break;
    }
    if (n != f->fault) return value;
    return f->ones ? UINT32_MAX : value ^ 1;
}

int main(void)
{
    struct observation r = {Q35_TAG, 42, Q35_UNIT, 2,
        {0xc3000000, 0x10, 0xd2008c20660462, 0xf010da, 0xffee000, Q35_IRTA}, 0};
    r.check = checksum(&r);
    assert(valid(&r, 42, 0xffee000) && !valid(&r, 43, 0xffee000) && !valid(&r, 42, 0xffef000));
    for (unsigned i = 0; i < sizeof(r); ++i) {
        struct observation bad = r;
        ((unsigned char *)&bad)[i] ^= 1;
        assert(!valid(&bad, 42, 0xffee000));
    }
    struct sample after;
    const uint32_t states[] = {0xc3000000, 0x43000000, 0x41000000, 0xc1000000};
    for (unsigned i = 0; i < 4; ++i) {
        struct fake f = {0, 30, states[i], false};
        assert(compare(read_word, &f, &r.before, &after) && f.count == 30 && after.status == f.status);
    }
    for (unsigned i = 0; i < 60; ++i) {
        struct fake f = {0, i % 30, 0x41000000, i >= 30};
        assert(!compare(read_word, &f, &r.before, &after));
    }
    for (unsigned i = 0; i < 5; ++i) {
        struct fake f = {0, 30, 0x41000000, false};
        struct observation bad = r;
        uint64_t *field[] = {&bad.before.version, &bad.before.cap, &bad.before.ecap,
                             &bad.before.root, &bad.before.irta};
        *field[i] ^= 0x1000;
        bad.check = checksum(&bad);
        assert(!compare(read_word, &f, &bad.before, &after));
        if (i >= 3) assert(!valid(&bad, 42, 0xffee000));
    }
    puts("PASS 4 status paths, 88 receipt corruptions, stale boot, wrong root, 60 read faults, 5 identity/pointer changes");
}
