#include <srvros/intel_peer_dma_tables.h>
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum { PAGE = 4096, WORDS = PAGE / sizeof(uint64_t), PAGES = 64 };
#define PRIVATE_BEGIN UINT64_C(0x1ff000)
#define PRIVATE_END   UINT64_C(0x201000)
#define FULL_SCANOUT_END (PRIVATE_BEGIN + 1484 * PAGE)
#define INTERRUPTS    UINT64_C(0xfee00000)
#define DISPLAY_BARS_BEGIN UINT64_C(0xb0000000)
#define DISPLAY_BARS_END   UINT64_C(0xc1000000)
#define LIMIT         (UINT64_C(1) << 39)
static _Alignas(PAGE) uint64_t arena[PAGES * WORDS];
static const struct intel_peer_dma_layout layout = {
    .arena = arena,
    .arena_physical = 0x1000000,
    .arena_pages = PAGES,
    .scanout_begin = 0x4000000,
    .scanout_end = 0x45cc000,
};
static const struct intel_peer_dma_span spans[] = {
    {0x1ff000, 0x201000, 0x00a0, INTEL_PEER_DMA_READ},
    {0x280000, 0x281000, 0x00a8, INTEL_PEER_DMA_WRITE},
    {0x282000, 0x283000, 0x00a0, INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE},
    {0x3ffff000, 0x40001000, 0x0200, INTEL_PEER_DMA_READ},
    {0x7ffffff000ull, 0x8000000000ull, 0x0200, INTEL_PEER_DMA_READ},
};
enum { SPAN_COUNT = sizeof spans / sizeof spans[0] };

static const uint64_t *follow(uint64_t entry, size_t pages, unsigned expected_flags)
{
    assert((entry & 0xfff) == expected_flags);
    const uint64_t physical = entry & ~UINT64_C(0xfff);
    assert(physical >= layout.arena_physical + PAGE);
    const uint64_t offset = physical - layout.arena_physical;
    assert(offset < pages * PAGE);
    return arena + offset / sizeof(uint64_t);
}

static uint64_t lookup(unsigned requester, uint64_t address, unsigned domain, size_t pages)
{
    const size_t root = (requester >> 8) * 2;
    assert(arena[root + 1] == 0);
    if (!arena[root]) return 0;
    const uint64_t *table = follow(arena[root], pages, 1);
    const size_t entry = (requester & 255) * 2;
    if (!table[entry]) {
        assert(table[entry + 1] == 0);
        return 0;
    }
    assert(table[entry + 1] == ((domain << 8) | 2));
    table = follow(table[entry], pages, 1);
    for (unsigned shift = 39; shift >= 21; shift -= 9) {
        const uint64_t entry = table[(address >> shift) & 511];
        if (!entry) return 0;
        if (entry & 128) {
            assert(shift < 39 && (entry & 4095) == (128 | 3));
            const uint64_t offset = (UINT64_C(1) << shift) - 1;
            assert((entry & offset) == (128 | 3));
            return (entry & ~offset) | (address & offset) | 3;
        }
        table = follow(entry, pages, 3);
    }
    return table[(address >> 12) & 511];
}

static size_t test_tables(void)
{
    memset(arena, 0xff, sizeof arena);
    const size_t pages = intel_peer_dma_build(&layout, spans, SPAN_COUNT);
    assert(pages && pages < PAGES);
    static const unsigned domains[] = {1, 2, 1, 3, 3};
    for (size_t i = 0; i < SPAN_COUNT; ++i) {
        const struct intel_peer_dma_span *span = &spans[i];
        for (uint64_t a = span->begin; a < span->end; a += PAGE) {
            assert(lookup(span->requester, a, domains[i], pages) == (a | span->access));
            assert(!lookup(0x0010, a, 0, pages));
            assert(!lookup(0x0300, a, 0, pages));
            for (size_t j = 0; j < SPAN_COUNT; ++j) {
                if (spans[j].requester != span->requester)
                    assert(!lookup(spans[j].requester, a, domains[j], pages));
            }
        }
        assert(!lookup(span->requester, span->end, domains[i], pages));
        assert(!lookup(span->requester, layout.scanout_end - PAGE, domains[i], pages));
        assert(!lookup(span->requester, layout.arena_physical, domains[i], pages));
    }
    return pages;
}

static void test_refusals(size_t used)
{
    struct intel_peer_dma_layout small = layout;
    for (size_t capacity = 1; capacity < used; ++capacity) {
        memset(arena, 0xff, sizeof arena);
        small.arena_pages = capacity;
        assert(!intel_peer_dma_build(&small, spans, SPAN_COUNT));
        for (size_t i = 0; i < capacity * WORDS; ++i) assert(arena[i] == 0);
        assert(arena[capacity * WORDS] == UINT64_MAX);
    }

    const struct intel_peer_dma_span refused[] = {
        {0, PAGE, 0x00a0, 1},
        {0x100001, 0x101000, 0x00a0, 1},
        {0x100000, 0x101001, 0x00a0, 1},
        {0x100000, 0x100000, 0x00a0, 1},
        {0x100000, 0x101000, 0x0010, 1},
        {0x100000, 0x101000, 0x00a0, 0},
        {0x100000, 0x101000, 0x00a0, 5},
        {0x1000000, 0x1001000, 0x00a0, 1},
        {0x3fff000, 0x4001000, 0x00a0, 1},
        {0x45cb000, 0x45cd000, 0x00a0, 1},
        {0x8b7ff000, 0x8b801000, 0x00a0, 1},
        {0xbffff000, 0xc0001000, 0x00a0, 1},
        {0x7ffffff000ull, 0x8000001000ull, 0x00a0, 1},
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; ++i)
        assert(!intel_peer_dma_build(&layout, &refused[i], 1));

    struct intel_peer_dma_span overlap[] = {spans[0], spans[1]};
    overlap[1].begin = spans[0].end - PAGE;
    assert(!intel_peer_dma_build(&layout, overlap, 2));
    struct intel_peer_dma_layout invalid = layout;
    invalid.arena_physical = layout.scanout_end - PAGE;
    assert(!intel_peer_dma_build(&invalid, spans, SPAN_COUNT));
    invalid = layout;
    invalid.arena++;
    assert(!intel_peer_dma_build(&invalid, spans, SPAN_COUNT));
    invalid = layout;
    invalid.arena_pages = SIZE_MAX;
    assert(!intel_peer_dma_build(&invalid, spans, SPAN_COUNT));
}

static size_t test_identity(uint64_t private_end, bool display_bars)
{
    memset(arena, 0xff, sizeof arena);
    struct intel_peer_dma_layout identity = layout;
    if (private_end == FULL_SCANOUT_END) identity.arena_pages = 16;
    const size_t used = display_bars ?
        intel_peer_dma_build_display_identity(&identity, PRIVATE_BEGIN, private_end) :
        intel_peer_dma_build_identity(&identity, PRIVATE_BEGIN, private_end);
    assert(used && used < PAGES && arena[used * WORDS] == UINT64_MAX);
    for (unsigned requester = 0; requester <= UINT16_MAX; ++requester) {
        if (requester == 0x0010) {
            assert(!lookup(requester, 0, 0, used));
            continue;
        }
        assert(lookup(requester, 0, 1, used) == 3);
        assert(lookup(requester, layout.scanout_begin, 1, used) == (layout.scanout_begin | 3));
        assert(!lookup(requester, PRIVATE_BEGIN, 1, used));
        assert(!lookup(requester, layout.arena_physical, 1, used));
        const uint64_t mmio = 0xc0000000, aperture = DISPLAY_BARS_BEGIN;
        assert(lookup(requester, mmio, 1, used) == (display_bars ? 0 : (mmio | 3)));
        assert(lookup(requester, aperture, 1, used) == (display_bars ? 0 : (aperture | 3)));
    }
    const uint64_t holes[][2] = {
        {PRIVATE_BEGIN, private_end},
        {layout.arena_physical, layout.arena_physical + identity.arena_pages * PAGE},
        {INTERRUPTS, INTERRUPTS + 0x100000},
        {DISPLAY_BARS_BEGIN, DISPLAY_BARS_END},
    };
    const size_t hole_count = sizeof holes / sizeof holes[0] - !display_bars;
    for (size_t i = 0; i < hole_count; ++i) {
        const uint64_t begin = holes[i][0], end = holes[i][1];
        for (uint64_t page = begin; page < end; page += PAGE)
            assert(!lookup(0xf0f8, page, 1, used));
        assert(lookup(0xf0f8, begin - PAGE, 1, used) == ((begin - PAGE) | 3));
        assert(lookup(0xf078, end, 1, used) == (end | 3));
    }
    assert(lookup(0x00f8, LIMIT - PAGE, 1, used) == ((LIMIT - PAGE) | 3));
    assert(!lookup(0x00f8, LIMIT, 1, used));
    return used;
}

static void test_display_identity_refusals(size_t used)
{
    struct intel_peer_dma_layout bad = layout;
    bad.arena_physical = 0xc0800000;
    assert(!intel_peer_dma_build_display_identity(&bad, PRIVATE_BEGIN, PRIVATE_END));
    bad = layout;
    bad.scanout_begin = DISPLAY_BARS_END - PAGE;
    bad.scanout_end = DISPLAY_BARS_END + PAGE;
    assert(!intel_peer_dma_build_display_identity(&bad, PRIVATE_BEGIN, PRIVATE_END));
    assert(!intel_peer_dma_build_display_identity(&layout, DISPLAY_BARS_END - PAGE, DISPLAY_BARS_END));

    memset(arena, 0xff, sizeof arena);
    bad = layout;
    bad.arena_pages = used - 1;
    assert(!intel_peer_dma_build_display_identity(&bad, PRIVATE_BEGIN, FULL_SCANOUT_END));
    for (size_t i = 0; i < bad.arena_pages * WORDS; ++i) assert(arena[i] == 0);
    assert(arena[bad.arena_pages * WORDS] == UINT64_MAX);
}

static size_t test_air_boot_identity(uint64_t private_end, bool proxy, bool mailbox)
{
    struct intel_peer_dma_layout air = layout;
    air.arena_pages = 16;
    air.scanout_begin = 0x8c001000;
    air.scanout_end = 0x8c5cd000;
    size_t (*build)(const struct intel_peer_dma_layout *, uint64_t, uint64_t) =
        mailbox && private_end == FULL_SCANOUT_END+32*PAGE ? intel_peer_dma_build_air_render_identity :
        mailbox ? intel_peer_dma_build_air_mailbox_identity :
        proxy ? intel_peer_dma_build_air_proxy_identity : intel_peer_dma_build_air_boot_identity;
    const size_t used = build(&air, PRIVATE_BEGIN, private_end);
    assert(used && used <= air.arena_pages);
    const uint64_t holes[][2] = {{0x8b800000, 0x90000000}, {DISPLAY_BARS_BEGIN, DISPLAY_BARS_END}};
    for (size_t i = 0; i < sizeof holes / sizeof holes[0]; ++i) {
        for (uint64_t page = holes[i][0]; page < holes[i][1]; page += PAGE)
            assert(!lookup(0x00a0, page, 1, used));
        assert(lookup(0x00a0, holes[i][0] - PAGE, 1, used) == ((holes[i][0] - PAGE) | 3));
        assert(lookup(0xf0f8, holes[i][1], 1, used) == (holes[i][1] | 3));
    }
    assert(!lookup(0x10, 0x90000000, 0, used));
    assert(!lookup(0x00a0, PRIVATE_BEGIN, 1, used));
    assert(!lookup(0x00a0, air.arena_physical, 1, used));
    for (uint64_t page = PRIVATE_BEGIN; page < private_end; page += PAGE)
        assert(!lookup(0x00a0, page, 1, used));
    assert(lookup(0x00a0, private_end, 1, used) == (private_end | 3));
    if (proxy) {
        for (uint64_t addr = 0xc1610000; addr < 0xc1614000; addr += PAGE)
            assert(!lookup(0x00a0, addr, 1, used));
        assert(lookup(0x00a0, 0xc160f000, 1, used) == 0xc160f003);
        assert(lookup(0x00a0, 0xc1614000, 1, used) == 0xc1614003);
        assert(!intel_peer_dma_build_air_proxy_identity(&air, 0xc1610000, 0xc1610000 + private_end - PRIVATE_BEGIN));
    }
    if (mailbox) {
        const uint64_t ranges[][2] = {{0x8ad03000,0x8ad06000},{0xfed1d000,0xfed1e000},{0xfed90000,0xfed92000}};
        for (unsigned i = 0; i < 3; ++i) {
            uint64_t first = ranges[i][0], end = ranges[i][1];
            for (uint64_t page = first; page < end; page += PAGE)
                assert(!lookup(0x00a0, page, 1, used));
            assert(lookup(0x00a0, first - PAGE, 1, used) == ((first - PAGE) | 3));
            assert(lookup(0x00a0, end, 1, used) == (end | 3));
            assert(!build(&air, first, first + private_end - PRIVATE_BEGIN));
        }
    }
    air.scanout_end -= PAGE;
    assert(!build(&air, PRIVATE_BEGIN, private_end));
    return used;
}

static void test_identity_refusals(size_t used)
{
    struct intel_peer_dma_layout small = layout;
    const uint64_t refused[] = {
        0, PRIVATE_BEGIN + 1, layout.arena_physical, layout.scanout_begin,
        0x8b800000, 0xb0000000, INTERRUPTS, LIMIT,
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; ++i)
        assert(!intel_peer_dma_build_identity(&layout, refused[i], refused[i] + PAGE));
    for (size_t capacity = 1; capacity < used; ++capacity) {
        memset(arena, 0xff, sizeof arena);
        small.arena_pages = capacity;
        assert(!intel_peer_dma_build_identity(&small, PRIVATE_BEGIN, PRIVATE_END));
        for (size_t i = 0; i < capacity * WORDS; ++i) assert(arena[i] == 0);
        assert(arena[capacity * WORDS] == UINT64_MAX);
    }

    assert(intel_peer_dma_build_identity(&layout, 0x3ffff000, 0x40001000));
    assert(!lookup(0x00f8, 0x3ffff000, 1, PAGES));
    assert(!lookup(0x00f8, 0x40000000, 1, PAGES));
    assert(lookup(0x00f8, 0x40001000, 1, PAGES) == 0x40001003);
}

static size_t seed_image(bool corrupt, bool fresh)
{
    size_t (*build)(const struct intel_peer_dma_layout *,uint64_t,uint64_t,uint64_t)=
        fresh ? intel_peer_dma_build_air_fresh_identity : intel_peer_dma_build_air_seed_identity;
    bool (*check)(const uint64_t *,uint64_t,size_t,uint64_t,uint64_t,uint64_t)=
        fresh ? intel_peer_dma_check_air_fresh : intel_peer_dma_check_air_seed;
    unsigned frames=fresh?51:19;
    const uint64_t ram=PRIVATE_BEGIN, firmware=0x1800000, interrupt=0x1801000;
    struct intel_peer_dma_layout l=layout;
    l.arena_pages=16;
    l.scanout_begin=0x8c001000;
    l.scanout_end=0x8c5cd000;
    assert(!build(&l,ram,firmware,firmware));
    assert(!build(&l,ram,ram,interrupt));
    assert(!build(&l,ram,l.arena_physical,interrupt));
    assert(!build(&l,0x8b7ff000,firmware,interrupt));
    size_t n=build(&l,ram,firmware,interrupt);
    assert(!(fresh?intel_peer_dma_check_air_seed:intel_peer_dma_check_air_fresh)(arena,l.arena_physical,n,ram,firmware,interrupt));
    assert(n && check(arena,l.arena_physical,n,ram,firmware,interrupt));
    assert(!check(arena,l.arena_physical,n,ram+PAGE,firmware,interrupt));
    assert(!check(arena,l.arena_physical,n,ram,firmware,interrupt+PAGE));
    for(unsigned i=0;i<frames;i++)assert(!lookup(0xa0,ram+i*PAGE,1,n));
    assert(lookup(0xa0,ram+frames*PAGE,1,n)==((ram+frames*PAGE)|3));
    for(unsigned i=0;i<26;i++) {
        assert(!lookup(0xa0,0x8f041000+i*PAGE,1,n));
        assert(!lookup(0xa0,0xb3040000+i*PAGE,1,n));
    }
    if(corrupt)for(size_t i=0;i<n*WORDS;i++) {
        arena[i]^=2;
        assert(!check(arena,l.arena_physical,n,ram,firmware,interrupt));
        arena[i]^=2;
    }
    return n;
}

static void scanout_image(void)
{
    struct intel_peer_dma_layout l=layout;
    l.arena_pages=AIR_SCANOUT_TABLE_PAGES;
    l.scanout_begin=0x8c001000;
    l.scanout_end=0x8c5cd000;
    const uint64_t firmware=0x8afa8000, interrupt=0x8afa7000;
    const unsigned small=AIR_SCANOUT_TABLE_PAGES+1184;
    assert(!intel_peer_dma_build_air71_scanout_identity(&l,PRIVATE_BEGIN,firmware,interrupt));
    l.scanout_end=l.scanout_begin+1184*PAGE;
    assert(!intel_peer_dma_build_air_scanout_identity(&l,PRIVATE_BEGIN,firmware,interrupt));
    size_t air71=intel_peer_dma_build_air71_scanout_identity(&l,PRIVATE_BEGIN,firmware,interrupt);
    assert(air71 && intel_peer_dma_check_air71_scanout(arena,l.arena_physical,air71,PRIVATE_BEGIN,firmware,interrupt));
    assert(!intel_peer_dma_check_air_scanout(arena,l.arena_physical,air71,PRIVATE_BEGIN,firmware,interrupt));
    for(unsigned i=0;i<small;i++) assert(!lookup(0xa0,l.arena_physical+i*PAGE,1,air71));
    uint64_t next=l.arena_physical+small*PAGE;
    assert(lookup(0xa0,next,1,air71)==(next|3));
    assert(!intel_peer_dma_build_air71_scanout_identity(&l,next-PAGE,firmware,interrupt));
    l.scanout_end=0x8c5cd000;
    const unsigned span=AIR_SCANOUT_TABLE_PAGES+1484;
    const uint64_t end=l.arena_physical+span*PAGE;
    assert(!intel_peer_dma_build_air_scanout_identity(&l,end-PAGE,firmware,interrupt));
    assert(!intel_peer_dma_build_air_scanout_identity(&l,PRIVATE_BEGIN,end-PAGE,interrupt));
    arena[AIR_SCANOUT_TABLE_PAGES*WORDS]=0xdeadbeef;
    size_t n=intel_peer_dma_build_air_scanout_identity(&l,PRIVATE_BEGIN,firmware,interrupt);
    assert(n && arena[AIR_SCANOUT_TABLE_PAGES*WORDS]==0xdeadbeef);
    assert(intel_peer_dma_check_air_scanout(arena,l.arena_physical,n,PRIVATE_BEGIN,firmware,interrupt));
    assert(!intel_peer_dma_check_air_fresh(arena,l.arena_physical,n,PRIVATE_BEGIN,firmware,interrupt));
    for (unsigned i=0;i<span;i++) assert(!lookup(0xa0,l.arena_physical+i*PAGE,1,n));
    assert(lookup(0xa0,end,1,n)==(end|3));
    const uint64_t starts[]={0x410000,0x3fffe000,0x7fff0000,0x8b800000-span*PAGE};
    for (unsigned i=0;i<sizeof starts/sizeof starts[0];i++) {
        l.arena_physical=starts[i];
        n=intel_peer_dma_build_air_scanout_identity(&l,PRIVATE_BEGIN,firmware,interrupt);
        assert(n && intel_peer_dma_check_air_scanout(arena,starts[i],n,PRIVATE_BEGIN,firmware,interrupt));
        arena[(n-1)*WORDS]^=2;
        assert(!intel_peer_dma_check_air_scanout(arena,starts[i],n,PRIVATE_BEGIN,firmware,interrupt));
    }
    l.arena_physical+=PAGE;
    assert(!intel_peer_dma_build_air_scanout_identity(&l,PRIVATE_BEGIN,firmware,interrupt));
}

/* Unpublished Pro12,1 policy sketch. Physical pages here are synthetic.
 * xHCI/HDA allocations are representative, not complete driver manifests. */
static void test_pro121_requesters(void)
{
    enum { XHCI=0xa0, HDA=0xd8, WIFI=0x300, USB=0x2000000, AUDIO=0x2100000, SQ=0x2200000 };
    const struct intel_peer_dma_span plan[] = {
        {USB, USB+PAGE, XHCI, INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE},
        {AUDIO, AUDIO+PAGE, HDA, INTEL_PEER_DMA_READ},
        {SQ, SQ+PAGE, WIFI, INTEL_PEER_DMA_READ},
        {SQ+PAGE, SQ+2*PAGE, WIFI, INTEL_PEER_DMA_WRITE},
        {SQ+2*PAGE, SQ+3*PAGE, WIFI, INTEL_PEER_DMA_READ},
        {SQ+3*PAGE, SQ+4*PAGE, WIFI, INTEL_PEER_DMA_WRITE},
    };
    for (unsigned phase=0; phase<3; phase++) {
        /* Independent offline images before, during and after Wi-Fi. */
        const size_t pages=intel_peer_dma_build(&layout,plan,phase==1 ? 6 : 2);
        assert(pages);
        for (unsigned rid=0; rid<=UINT16_MAX; rid++) {
            unsigned domain=rid==XHCI ? 1 : rid==HDA ? 2 : 3;
            assert(lookup(rid,USB,domain,pages)==(rid==XHCI ? USB|3 : 0));
            assert(lookup(rid,AUDIO,domain,pages)==(rid==HDA ? AUDIO|1 : 0));
            for (unsigned i=0; i<4; i++) {
                unsigned page=SQ+i*PAGE;
                unsigned expected=phase==1 && rid==WIFI ? page | (i%2 ? 2u : 1u) : 0;
                assert(lookup(rid,page,domain,pages)==expected);
            }
        }
        const uint64_t denied[]={SQ-PAGE,SQ+4*PAGE,layout.arena_physical,layout.scanout_begin,
                                 0x8b800000,0xc1000000,0xfed91000,INTERRUPTS};
        for (unsigned i=0; i<sizeof denied/sizeof denied[0]; i++)
            assert(!lookup(WIFI,denied[i],3,pages));
    }
}

int main(int argc, char **argv)
{
    memset(arena, 0xff, sizeof arena);
    assert(!intel_peer_dma_build(&layout, NULL, 1));
    assert(intel_peer_dma_build(&layout, NULL, 0) == 1);
    for (size_t i = 0; i < WORDS; ++i) assert(arena[i] == 0);
    assert(arena[WORDS] == UINT64_MAX);
    if (argc == 2 && strcmp(argv[1], "--qemu-deny-image") == 0)
        return fwrite(arena, PAGE, 1, stdout) == 1 ? 0 : 1;

    if (argc == 2 && strcmp(argv[1], "--qemu-fresh-image") == 0) {
        size_t n=seed_image(false,true);
        return fwrite(arena,PAGE,n,stdout)==n?0:1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-seed-image") == 0) {
        size_t n=seed_image(false,false);
        return fwrite(arena,PAGE,n,stdout)==n?0:1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-identity-image") == 0) {
        const size_t pages = test_identity(PRIVATE_END, false);
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-scanout-image") == 0) {
        const size_t pages = test_identity(FULL_SCANOUT_END, false);
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-render-identity-image") == 0) {
        const size_t pages = test_air_boot_identity(FULL_SCANOUT_END+32*PAGE, true, true);
        assert(intel_peer_dma_check_air_render(arena,layout.arena_physical,pages,PRIVATE_BEGIN));
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-mailbox-identity-image") == 0) {
        const size_t pages = test_air_boot_identity(FULL_SCANOUT_END, true, true);
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-proxy-identity-image") == 0) {
        const size_t pages = test_air_boot_identity(FULL_SCANOUT_END, true, false);
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-fenced-identity-image") == 0) {
        const size_t pages = test_air_boot_identity(FULL_SCANOUT_END, false, false);
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--qemu-display-identity-image") == 0) {
        const size_t pages = test_identity(FULL_SCANOUT_END, true);
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;
    }
    if (argc==1) test_pro121_requesters();
    const size_t pages = test_tables();
    if (argc == 2 && strcmp(argv[1], "--qemu-image") == 0)
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;

    test_refusals(pages);
    scanout_image();
    test_identity_refusals(test_identity(PRIVATE_END, false));
    assert(test_identity(FULL_SCANOUT_END, false) <= 16);
    test_display_identity_refusals(test_identity(FULL_SCANOUT_END, true));
    test_air_boot_identity(FULL_SCANOUT_END, true, false);
    const size_t used = test_air_boot_identity(FULL_SCANOUT_END, true, true);
    const uint64_t base = layout.arena_physical;
    assert(intel_peer_dma_check_air_mailbox(arena, base, used, PRIVATE_BEGIN));
    assert(!intel_peer_dma_check_air_mailbox(arena, base, used - 1, PRIVATE_BEGIN));
    assert(!intel_peer_dma_check_air_mailbox(arena, base, used + 1, PRIVATE_BEGIN));
    assert(!intel_peer_dma_check_air_mailbox(arena, base, used, PRIVATE_BEGIN + PAGE));
    assert(!intel_peer_dma_check_air_mailbox(arena, base, used, base));
    assert(!intel_peer_dma_check_air_mailbox(arena, base + PAGE, used, PRIVATE_BEGIN));
    assert(!intel_peer_dma_check_air_mailbox(arena + 1, base, used, PRIVATE_BEGIN));
    for (size_t i = 0; i < used * WORDS; ++i) {
        const uint64_t saved = arena[i];
        arena[i] ^= 1;
        assert(!intel_peer_dma_check_air_mailbox(arena, base, used, PRIVATE_BEGIN));
        arena[i] = PRIVATE_BEGIN | 3;
        assert(!intel_peer_dma_check_air_mailbox(arena, base, used, PRIVATE_BEGIN));
        arena[i] = saved;
    }
    printf("Air mailbox tree: %zu corruptions rejected\n", 2 * used * WORDS);
    struct intel_peer_dma_layout native = layout;
    native.arena_physical = 0x401000;
    native.arena_pages = 16;
    native.scanout_begin = 0x8c001000;
    native.scanout_end = 0x8c5cd000;
    assert(intel_peer_dma_build_air_mailbox_identity(&native, 0x411000, 0x9dd000) == 14);
    assert(intel_peer_dma_check_air_mailbox(arena, 0x401000, 14, 0x411000));
    assert(!intel_peer_dma_check_air_render(arena,0x401000,14,0x411000));
    assert(!intel_peer_dma_build_air_render_identity(&native,0x411000,0x9dd000));
    assert(!intel_peer_dma_build_air_mailbox_identity(&native,0x411000,0x9fd000));
    assert(intel_peer_dma_build_air_render_identity(&native,0x411000,0x9fd000)==14);
    assert(intel_peer_dma_check_air_render(arena,0x401000,14,0x411000));
    assert(!intel_peer_dma_check_air_mailbox(arena,0x401000,14,0x411000));
    test_air_boot_identity(FULL_SCANOUT_END+32*PAGE,true,true);
    test_air_boot_identity(PRIVATE_END, false, false);
    test_air_boot_identity(FULL_SCANOUT_END, false, false);
    printf("Air fresh: %zu corruptions rejected\n",seed_image(true,true)*WORDS);
    printf("Air seed: %zu corruptions rejected\n",seed_image(true,false)*WORDS);
    puts("intel-peer-dma-tables: PASS confined and identity roots, permissions, reserved holes and bounds");
}
