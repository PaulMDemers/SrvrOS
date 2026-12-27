// Fake RAM pages only, for the host and the synthetic EFI profile.
// Both paths resolve the same physical page. Neither is installed.
#define HOST_MODEL
#include "cpu_mapping.c"

static uint64_t pages[7][512];
static struct context model;
static struct descriptor region = {4, 0, 0x100000, 0, 7, 8};

static const volatile uint64_t *fake_ram(uint64_t p)
{
    if (p < region.base || p - region.base >= sizeof(pages) || p % PAGE) return NULL;
    return pages[(p-region.base)/PAGE];
}

static struct walk pair_model(unsigned slot, unsigned level, unsigned rights, unsigned index)
{
    __builtin_memset(pages, 0, sizeof(pages));
    model = (struct context){
        .root = region.base, .cr4 = 32, .efer = 0xc00, .large = true,
        .cache = {
            .cpu = {{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x11000,39,0x80010000},
            .status = CACHE_OBSERVED, .pat = 0x0607040600070406ull,
            .def_type = 0x806, .count = 1, .cap = 1,
            .base = {TARGET}, .mask = {((1ull << 39) - 4096) | 0x800}
        }
    };
    pages[0][0] = 0x101003;
    pages[1][3] = 0x102003;
    pages[2][(TARGET >> 21) & 511] = (TARGET & ~0x1fffffull) | 0x83;
    // Restrict the alternate path at its ancestor, leaving the leaf W/U/X.
    pages[0][slot] = 0x104001 | ((rights & 3) << 1) | (rights & 4 ? NX : 0);
    for (unsigned l = 3; l >= level; --l) {
        unsigned shift = 12 + (l-1)*9;
        uint64_t base = TARGET & ~((1ull << shift)-1);
        uint64_t selector = ((index & 3) << 3) | (index & 4 ? (l == 1 ? 128 : PAGE) : 0);
        pages[7-l][(TARGET >> shift) & 511] = l == level ?
            base | 7 | selector | (l > 1 ? 128 : 0) : (0x104000 + (4-l)*PAGE) | 7;
    }
    return (struct walk){(void *)&region, 1, sizeof(region), &model, fake_ram, 0, {0}};
}

int pro121_model_pair(struct report *out)
{
    struct walk a = pair_model(256, 1, 4, 3), b = a;
    if (survey(&a) || survey(&b) || !equal(&a, &b)) return DRIFT;
    *out = a.r;
    return OK;
}
