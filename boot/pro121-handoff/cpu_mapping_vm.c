// Separate disposable KVM guest. Never linked with the Pro EFI observer.
#include "cpu_mapping.c"

static struct context baseline;
static struct walk before;

// Record VM-only changes by table slot. Never copy any leaf backing.
static uint64_t frames[64], prior[64][512];
static unsigned saved, compared, differences;
static bool compare_mode;

static void number(uint64_t n)
{
    for (int shift = 60; shift >= 0; shift -= 4) {
        unsigned char digit = "0123456789abcdef"[(n >> shift) & 15];
        __asm__ volatile("outb %0,$0xe9" :: "a"(digit));
    }
    __asm__ volatile("outb %0,$0xe9" :: "a"((unsigned char)' '));
}

static const volatile uint64_t *track(uint64_t addr)
{
    const volatile uint64_t *ptr = identity(addr);
    if (!compare_mode) {
        if (saved == 64) return NULL;
        frames[saved] = addr;
        for (unsigned i=0; i<512; i++) prior[saved][i] = ptr[i];
        saved++;
        return ptr;
    }
    if (compared >= saved || frames[compared] != addr) return NULL;
    unsigned slot = compared++;
    for (unsigned i=0; i<512; i++) {
        uint64_t a = prior[slot][i], b = ptr[i];
        if ((a ^ b) & ~0x60ull) {
            if (++differences > 128) return NULL;
            number(addr); number(i); number(a); number(b);
        }
    }
    return ptr;
}

int kvm_guest(void)
{
    uint32_t b,c,d;
    cpuid(1, &b, &c, &d);
    if (!(c >> 31)) return 0;
    cpuid(0x40000000, &b, &c, &d);
    return b == 0x4b4d564b && c == 0x564b4d56 && d == 0x4d;
}

int prepare_walk(const void *map, size_t count, size_t stride)
{
    before = (struct walk){map, count, stride, &baseline, track, 0, {0}};
    return sample(&baseline) && !survey(&before) && before.r.identity == 1 &&
        before.r.aliases == 1 && !before.r.non_uc && !before.r.direct.user;
}

int after_exit(void)
{
    struct context after;
    if (!sample(&after) || after.root != baseline.root || after.cr4 != baseline.cr4 ||
        after.efer != baseline.efer || !x86_cache_equal(&baseline.cache, &after.cache))
        return 1;
    struct walk w = {before.map, before.count, before.stride, &after, track, 0, {0}};
    compare_mode = true;
    if (survey(&w) || compared != saved) return 2;
    number(differences); number(before.r.tables); number(w.r.tables);
    number(__builtin_memcmp(&before.r, &w.r, sizeof(w.r)) != 0);
    number(before.hash); number(w.hash);
    const bool unchanged = equal(&before, &w);

    struct report r;
    if (pro121_aliases(before.map, before.count, before.stride, &r) ||
        __builtin_memcmp(&r, &before.r, sizeof(r))) return 4;
    // A distinct refusal code retains the full-map continuity failure.
    if (unchanged != (differences == 0)) return 5;
    return unchanged ? 0 : 3;
}
