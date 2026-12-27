// KVM guest only. Construct two active paths in private EFI loader RAM.
// The walker reads CPU tables. Neither target address is dereferenced.
#include "cpu_mapping.c"
#include "cpu_mapping_vm_io.h"

enum trial {
    STABLE, SHARED, DIRECT_RO, OTHER_RO, DIRECT_NX, OTHER_NX, OTHER_USER,
    DIRECT_UC, OTHER_UC, DIRECT_SAME_TYPE, OTHER_SAME_TYPE,
    LOST_DIRECT, LOST_OTHER, THIRD, MOVED, REPOINTED, BETWEEN, TRANSIENT, LOST_BOTH,
    TRIAL_COUNT
};

#define HIGH 0xffff8000fed91000ull
#define PD_SLOT ((TARGET >> 21) & 511)
enum frame { ROOT, LOW_PDP, LOW_PD, HIGH_PDP, HIGH_PD, SPARE, FRAMES };
static volatile uint64_t (*pt)[512];
static uint64_t original;
static unsigned mode;
static volatile unsigned notifications, gap_observed;
static bool installed;

int pair_case(void)
{
    unsigned char id;
    __asm__ volatile("inb $0xe9,%0" : "=a"(id));
    if (id < 0xa0 || id >= 0xa0 + TRIAL_COUNT) return 0;
    mode = id - 0xa0;
    return 1;
}

static void invalidate(void)
{
    const uintptr_t pages[] = {TARGET, HIGH, HIGH + (1ull << 39)};
    for (unsigned i = 0; i < 3; i++)
        __asm__ volatile("invlpg (%0)" :: "r"(pages[i]) : "memory");
}

static void activate(uint64_t root)
{
    __asm__ volatile("mov %0,%%cr3" :: "r"(root) : "memory");
    invalidate();
}

static uint64_t root_now(void)
{
    uint64_t root;
    __asm__ volatile("mov %%cr3,%0" : "=r"(root) :: "memory");
    return root;
}

static uint64_t address(unsigned n)
{
    return (uintptr_t)&pt[n][0];
}

static void copy_page(unsigned n, const volatile uint64_t *src)
{
    for (unsigned i = 0; i < 512; i++) pt[n][i] = src[i];
}

static bool same_context(const struct context *a, const struct context *b)
{
    return a->root == b->root && a->cr4 == b->cr4 && a->efer == b->efer &&
           a->large == b->large && x86_cache_equal(&a->cache, &b->cache);
}

// Record actual slot contents as well as decoded permissions. Never
// chase a changed pointer outside the descriptor-checked walker.
struct point {
    struct context cpu;
    struct walk walk;
    uint64_t slots[6];
    int error;
};
static struct point initial[2], returned[2];
static const void *memory_map;
static size_t count, stride;

static void capture(struct point *p)
{
    p->walk = (struct walk){memory_map, count, stride, &p->cpu, identity, 0, {0}};
    p->error = survey(&p->walk);
    for (unsigned i = 0; i < 2; i++) {
        unsigned pdp = i && mode != SHARED ? HIGH_PDP : LOW_PDP;
        p->slots[i*3] = pt[ROOT][256*i] & ~0x60ull;
        p->slots[i*3+1] = pt[pdp][3] & ~0x60ull;
        p->slots[i*3+2] = pt[pdp+1][PD_SLOT] & ~0x60ull;
    }
}

static bool same_slots(const struct point *a, const struct point *b)
{
    return !__builtin_memcmp(a->slots, b->slots, sizeof(a->slots));
}

static bool expected_leaf(const struct mapping *m, uint64_t va)
{
    return m->address == va && m->level == 2 && m->writable && !m->user &&
           m->executable && !m->index && !m->mt && m->pt == 6 && !m->effective;
}

static bool expected_pair(const struct report *r)
{
    return r->aliases == 2 && r->identity == 1 && r->wp && !r->non_uc &&
           expected_leaf(&r->direct, TARGET) && expected_leaf(&r->other, HIGH);
}

static bool twice(struct point p[2])
{
    struct context last;
    if (!sample(&p[0].cpu) || p[0].cpu.root != address(ROOT)) return false;
    capture(&p[0]);
    if (p == returned && mode == BETWEEN) {
        pt[HIGH_PD][PD_SLOT] &= ~2ull;
        invalidate();
    }
    if (!sample(&p[1].cpu) || !same_context(&p[0].cpu, &p[1].cpu)) return false;
    capture(&p[1]);
    return sample(&last) && same_context(&p[1].cpu, &last);
}

static bool consistent(const struct point p[2])
{
    return p[0].error == p[1].error && same_slots(p, p+1) && equal(&p[0].walk, &p[1].walk);
}

int install_pair(const void *map, size_t n, size_t size, void *space)
{
    struct context c;
    if (!sample(&c)) return 10;
    struct walk w = {map, n, size, &c, identity, 0, {0}};
    if (survey(&w) || !w.r.wp || w.r.aliases != 1 || !expected_leaf(&w.r.direct, TARGET) ||
        !(c.efer & 0x800)) return 11;
    // Selector 3 is UC and selector 4 is WB on this OVMF fixture. Both
    // resolve to UC at the target. Never write PAT, MTRRs or CR0.WP.
    for (unsigned i = 3; i <= 4; i++) {
        unsigned mt, pat, et;
        if (!x86_cache_page(&c.cache, TARGET, i, &mt, &pat, &et) ||
            mt || et || pat != (i == 3 ? 0u : 6u)) return 12;
    }
    pt = space;
    if (address(ROOT) < 0x100000 || address(ROOT) % PAGE ||
        address(ROOT) > 0x20000000 - FRAMES * PAGE) return 13;
    for (unsigned i = 0; i < FRAMES; i++) {
        uint32_t t;
        if (descriptor(&w, address(i), &t) || t != 2 || address(i) == c.root) return 14;
    }
    // The successful original walk established this exact identity path.
    const volatile uint64_t *top = identity(c.root);
    if (top[256] || top[257] || !(top[0] & 1)) return 15;
    const uint64_t pdp = top[0] & FLAGS_MASK;
    uint32_t type;
    if (pdp == TARGET || descriptor(&w, pdp, &type) || type != 4) return 16;
    const uint64_t entry = identity(pdp)[3];
    const uint64_t pd = entry & FLAGS_MASK;
    if ((entry & 129) != 1 || pd == TARGET || descriptor(&w, pd, &type) || type != 4) return 17;
    const uint64_t leaf = identity(pd)[PD_SLOT];
    if ((leaf & (FLAGS_MASK | 129)) != ((TARGET & ~0x1fffffull) | 129)) return 18;
    memory_map = map;
    count = n;
    stride = size;
    __builtin_memset(space, 0, FRAMES * PAGE);
    copy_page(ROOT, top);
    copy_page(LOW_PDP, identity(pdp));
    copy_page(LOW_PD, identity(pd));
    pt[ROOT][0] = address(LOW_PDP) | (top[0] & ~FLAGS_MASK);
    pt[LOW_PDP][3] = address(LOW_PD) | (entry & ~FLAGS_MASK);
    pt[ROOT][256] = address(mode == SHARED ? LOW_PDP : HIGH_PDP) | 3;
    pt[HIGH_PDP][3] = address(HIGH_PD) | 3;
    pt[HIGH_PD][PD_SLOT] = (TARGET & ~0x1fffffull) | 0x83;
    copy_page(SPARE, pt[HIGH_PD]);
    original = c.root;
    if (root_now() != original) return 20;
    activate(address(ROOT));
    installed = true;
    if (!twice(initial) || !consistent(initial) || initial[0].error ||
        !expected_pair(&initial[0].walk.r) || notifications) return 21;
    return 0;
}

// Only the guest fixture registers this event. It touches private cells
// and never invokes a service, reads a target or edits a firmware table.
void pair_notify(void)
{
    if (++notifications != 1 || !installed || root_now() != address(ROOT)) return;
    volatile uint64_t *lo = &pt[LOW_PD][PD_SLOT], *hi = &pt[HIGH_PD][PD_SLOT];
    switch (mode) {
    case DIRECT_RO: *lo &= ~2ull; break;
    case OTHER_RO: pt[ROOT][256] &= ~2ull; break;
    case DIRECT_NX: *lo |= NX; break;
    case OTHER_NX: pt[HIGH_PDP][3] |= NX; break;
    case OTHER_USER: pt[ROOT][256] |= 4; pt[HIGH_PDP][3] |= 4; *hi |= 4; break;
    case DIRECT_UC: *lo |= 24; break;
    case OTHER_UC: *hi |= 24; break;
    case DIRECT_SAME_TYPE: *lo |= PAGE; break;
    case OTHER_SAME_TYPE: *hi |= PAGE; break;
    case LOST_DIRECT: *lo = 0; break;
    case LOST_OTHER: *hi = 0; break;
    case LOST_BOTH: *lo = 0; *hi = 0; break;
    case THIRD: pt[ROOT][257] = pt[ROOT][256]; break;
    case MOVED: pt[ROOT][257] = pt[ROOT][256]; pt[ROOT][256] = 0; break;
    case REPOINTED: pt[HIGH_PDP][3] = address(SPARE) | 3; break;
    case TRANSIENT: {
        uint64_t saved = *hi;
        *hi = 0;
        invalidate();
        gap_observed = *hi == 0;
        *hi = saved;
        break;
    }
    default: break;
    }
    invalidate();
}

// Include every observation word, including both potentially different
// fingerprints in the interrupted case. This is an accidental-error check.
static uint64_t sum;
static void record(uint64_t n)
{
    sum += n;
    number(n);
}

static void emit(const struct point *p)
{
    const struct report *r = &p->walk.r;
    record(p->error); record(r->tables); record(r->aliases); record(r->identity);
    record(r->non_uc); record(r->wp); record(r->uc_slots); record(p->walk.hash);
    const struct mapping *paths[] = {&r->direct, &r->other};
    for (unsigned i = 0; i < 2; i++) {
        const struct mapping *m = paths[i];
        record(m->address); record(m->level); record(m->writable); record(m->user);
        record(m->executable); record(m->index); record(m->mt); record(m->pt); record(m->effective);
        for (unsigned j = 0; j < 3; j++) record(p->slots[3*i+j]);
    }
}

int observe_return(void)
{
    // First guest operation on success. Nothing is printed until both
    // samples complete, including a second pass on a partial refusal.
    if (!twice(returned) || notifications != 1) return 22;
    const struct point *a = initial, *b = returned;
    bool controls = same_context(&a->cpu, &b->cpu);
    bool repeat = consistent(b);
    bool paired = controls && repeat && !b->error && expected_pair(&b->walk.r) &&
                  same_slots(a,b) && a->walk.r.uc_slots == b->walk.r.uc_slots;
    bool whole = paired && equal(&a->walk, &b->walk);
    record(mode); record(notifications); record(controls); record(repeat);
    record(paired); record(whole); record(gap_observed);
    emit(a); emit(a+1); emit(b); emit(b+1);
    return 0;
}

int restore_root(void)
{
    if (!installed) return 1; // No private root was activated.
    activate(original);
    if (root_now() != original || identity(original)[256] || identity(original)[257]) return 0;
    for (unsigned i = 0; i < FRAMES; i++)
        for (unsigned j = 0; j < 512; j++) pt[i][j] = 0;
    for (unsigned i = 0; i < FRAMES; i++)
        for (unsigned j = 0; j < 512; j++) if (pt[i][j]) return 0;
    record(1);
    number(sum);
    return 1;
}
