// Host-only validation of the exact handoff both loader and kernel accept.
#include <assert.h>
#include <stdio.h>
#include "record.h"

static void reject(struct exit_record r, const struct observation *first)
{
    r.check = exit_hash(&r);
    assert(!exit_valid(&r, first));
}

int main(void)
{
    struct observation first = {Q35_TAG, 42, Q35_UNIT, 2,
        {0xc3000000, 16, 9282482383832942086ull, 15732554, 268361728, Q35_IRTA}, 0};
    first.check = checksum(&first);
    assert(valid(&first, first.boot, first.before.root));
    struct exit_record r = {EXIT_TAG, first.boot, first.check, 1, 2, first.before, 0};
    r.check = exit_hash(&r);
    assert(exit_valid(&r, &first));
    for (unsigned i = 0; i < sizeof(r); i++) {
        for (unsigned bit = 0; bit < 8; bit++) {
            struct exit_record bad = r;
            ((unsigned char *)&bad)[i] ^= 1u << bit;
            assert(!exit_valid(&bad, &first));
        }
    }
#define BAD(field, value) do { struct exit_record bad = r; bad.field = (value); reject(bad, &first); } while (0)
    BAD(tag, 0);
    BAD(boot, first.boot + 1);
    BAD(source_check, first.check ^ 1);
    BAD(attempts, 0);
    BAD(attempts, 130);
    BAD(passes, 1);
    BAD(state.status, 0xc3000001);
    BAD(state.version, 17);
    BAD(state.cap, first.before.cap ^ 1);
    BAD(state.ecap, first.before.ecap ^ 1);
    BAD(state.root, first.before.root + 4096);
    BAD(state.irta, first.before.irta + 4096);
#undef BAD
    const uint64_t status[] = {0xc3000000, 0x43000000, 0xc1000000, 0x41000000};
    for (unsigned i = 0; i < 4; i++) {
        r.state.status = status[i];
        for (unsigned n = 1; n <= 129; n++) {
            r.attempts = n;
            r.check = exit_hash(&r);
            assert(exit_valid(&r, &first));
        }
    }
    puts("PASS Q35 exit record: 768 bit flips, 12 recomputed faults, 516 accepted combinations");
    return 0;
}
