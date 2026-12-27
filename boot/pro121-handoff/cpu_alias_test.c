#include <assert.h>
#include <stdio.h>
#include "cpu_alias_model.c"

int main(void)
{
    const unsigned slots[] = {1, 255, 256, 511};
    const uint64_t addresses[] = {
        0x00000080fed91000ull, 0x00007f80fed91000ull,
        0xffff8000fed91000ull, 0xffffff80fed91000ull
    };
    struct report r;
    assert(!pro121_model_pair(&r) && r.other.address == addresses[2]);
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned l = 1; l <= 3; ++l)
            for (unsigned n = 0; n < 8; ++n)
                for (unsigned j = 0; j < 8; ++j) {
                    struct walk a = pair_model(slots[i], l, n, j), b = a;
                    assert(!survey(&a) && !survey(&b) && equal(&a, &b));
                    const struct mapping *m = &a.r.other;
                    assert(a.r.aliases == 2 && a.r.identity == 1 && a.r.uc_slots == 8);
                    assert(m->address == addresses[i] && m->level == l);
                    assert(m->writable == (n&1) && m->user == ((n>>1)&1) && m->executable == !(n&4));
                    assert(m->index == j && m->mt == 0 && !m->effective && !a.r.non_uc);
                    assert(m->pt == ((model.cache.pat >> (8*j)) & 255));
                    assert(a.r.direct.address == TARGET && a.r.direct.writable && !a.r.direct.user);
                    b.r.other.index ^= 1;
                    assert(!equal(&a, &b)); // even if the tree fingerprint agrees
                }
    struct walk a = pair_model(256, 2, 0, 0), b = a;
    assert(!survey(&a));
    pages[0][256] |= NX;
    assert(!survey(&b) && !equal(&a, &b));
    a = pair_model(256, 2, 0, 0);
    pages[0][257] = pages[0][256];
    assert(survey(&a) == EXTRA_ALIAS);
    a = pair_model(256, 1, 0, 0);
    pages[0][256] = 0;
    pages[1][0] = 0x105007;
    pages[5][0] = 0x106007;
    pages[6][(TARGET >> 12) & 511] = 0;
    pages[5][(TARGET >> 21) & 511] = 0;
    pages[6][0] = TARGET | 7;
    assert(!survey(&a) && a.r.other.level == 1 && a.r.other.address == 0 && a.r.identity == 1);
    puts("PASS 768 alias combinations, zero VA, extra mapping and drift");
}
