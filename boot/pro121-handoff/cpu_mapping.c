/* Pro12,1 attended EFI census only. Walk CPU paging structures, never
 * dereference a leaf or use a VT-d register value as an address. */
#include <stddef.h>
#include <srvros/x86_cache.h>

#define TARGET 0xfed91000ull
#define PAGE 4096ull
#define NX (1ull << 63)
#define TABLE_LIMIT 2048
#define FLAGS_MASK 0x000ffffffffff000ull

struct descriptor {
    uint32_t type, pad;
    uint64_t base, virt, pages, attr;
};
struct mapping {
    uint64_t address; // canonical virtual address of TARGET, not the leaf base
    uint32_t level, writable, user, executable, index, mt, pt, effective;
};
struct report {
    uint32_t tables, aliases, identity, non_uc;
    uint32_t wp, descriptor, failed_level, uc_slots;
    struct mapping direct, other;
};
_Static_assert(sizeof(struct mapping) == 40 && sizeof(struct report) == 112, "EFI report");
struct context {
    uint64_t root, cr4, efer;
    bool large;
    struct x86_cache_snapshot cache;
};
struct walk {
    const uint8_t *map;
    size_t count, stride;
    const struct context *cpu;
    const volatile uint64_t *(*ram)(uint64_t);
    uint64_t hash;
    struct report r;
};
enum refusal {
    OK, BAD_MAP, BAD_CPU, BAD_CR3, BUDGET, TABLE_ADDRESS, TABLE_TYPE,
    TABLE_CACHE, ENTRY, MISALIGNED, CACHE, DRIFT, EXTRA_ALIAS
};

static int descriptor(const struct walk *w, uint64_t page, uint32_t *type)
{
    const struct descriptor *found = NULL;
    for (size_t i = 0; i < w->count; ++i) {
        const struct descriptor *d = (const void *)(w->map + i * w->stride);
        if ((d->base & 4095) || !d->pages || d->pages > (UINT64_MAX - d->base) / PAGE)
            return BAD_MAP;
        if (page < d->base || page >= d->base + d->pages * PAGE) continue;
        if (found) return BAD_MAP;
        found = d;
    }
    if (!found) return TABLE_ADDRESS;
    *type = found->type;
    // Only EFI loader data or boot services data with WB capability.
    // No reserved, runtime, protected, persistent or arbitrary free pages.
    if ((found->type != 2 && found->type != 4) || !(found->attr & 8) ||
        (found->attr & ((1ull << 63) | 0xcA000ull))) return TABLE_TYPE;
    return OK;
}

static int visit(struct walk *w, uint64_t table, unsigned level, uint64_t prefix,
                 uint64_t rights, unsigned table_pat)
{
    const struct x86_cache_snapshot *c = &w->cpu->cache;
    const uint64_t limit = 1ull << c->cpu.physical_bits;
    w->r.failed_level = level;
    w->r.descriptor = 0;
    if (table < 0x100000 || table >= limit || table == TARGET || table % PAGE)
        return TABLE_ADDRESS;
    if (w->r.tables >= TABLE_LIMIT) return BUDGET;
    int err = descriptor(w, table, &w->r.descriptor);
    if (err) return err;
    unsigned mt, pt, et;
    if (!x86_cache_page(c, table, table_pat, &mt, &pt, &et) || mt != 6 || et != 6)
        return TABLE_CACHE;
    const volatile uint64_t *entries = w->ram(table);
    if (!entries) return TABLE_ADDRESS;
    w->r.tables++;
    const unsigned shift = 12 + (level - 1) * 9;
    const uint64_t size = 1ull << shift;
    for (unsigned i = 0; i < 512; ++i) {
        const uint64_t p = entries[i];
        if (!(p & 1)) continue;
        w->r.failed_level = level;
        const uint64_t va = prefix | ((uint64_t)i << shift);
        const uint64_t perms = (rights & p & 6) | ((rights | p) & NX);
        const bool large = level > 1 && (p & 128);
        uint64_t base = p & FLAGS_MASK;
        if (base >= limit || (large && (level == 4 || (level == 3 && !w->cpu->large))) ||
            ((p & NX) && !(w->cpu->efer & 0x800))) return ENTRY;
        // A/D are set by hardware, including during this access.
        w->hash = (w->hash ^ va ^ level ^ (p & ~0x60ull)) * 1099511628211ull;
        unsigned index = (p >> 3) & 3;
        if (level > 1 && !large) {
            err = visit(w, base, level - 1, va, perms, index);
            if (err) return err;
            continue;
        }
        index |= ((p >> (large ? 12 : 7)) & 1) << 2;
        if (large) base &= ~PAGE;
        if (base & (size - 1)) return MISALIGNED;
        if (TARGET < base || TARGET - base >= size) continue;
        if (!x86_cache_page(c, TARGET, index, &mt, &pt, &et)) return CACHE;
        w->r.aliases++;
        w->r.non_uc += et != 0;
        // With LA57 excluded, bit 47 selects the upper canonical half.
        // A high-half address is data only. Never use it as a pointer.
        uint64_t address = va + (TARGET - base);
        if (address & (1ull << 47)) address |= 0xffff000000000000ull;
        const bool direct = address == TARGET;
        struct mapping *m = direct ? &w->r.direct : &w->r.other;
        if (m->level) return EXTRA_ALIAS; // also handles an alias at VA zero
        w->r.identity += direct;
        *m = (struct mapping){address, level, !!(perms & 2), !!(perms & 4),
                              !(perms & NX), index, mt, pt, et};
    }
    return OK;
}

static int survey(struct walk *w)
{
    const struct context *c = w->cpu;
    if (!w->map || (uintptr_t)w->map % 8 || w->stride < sizeof(struct descriptor) ||
        w->stride > 256 || w->stride % 8 || !w->count || w->count > 4096) return BAD_MAP;
    if (!(c->cache.cpu.cr0 & (1ull << 31)) || !(c->cr4 & 32) ||
        (c->cr4 & ((1ull << 12) | (1ull << 17))) || !(c->efer & 0x400) ||
        !(c->cache.def_type & 0x800)) return BAD_CPU;
    if (c->root & ~FLAGS_MASK) return BAD_CR3;
    w->r.wp = !!(c->cache.cpu.cr0 & 0x10000);
    for (unsigned i = 0; i < 8; i++) {
        unsigned mt, pt, et;
        if (!x86_cache_page(&c->cache, TARGET, i, &mt, &pt, &et)) return CACHE;
        if (!pt && !et) w->r.uc_slots |= 1u << i;
    }
    w->hash = 14695981039346656037ull;
    int error = visit(w, c->root, 4, 0, 6, 0);
    if (!error) w->r.failed_level = w->r.descriptor = 0;
    return error;
}

static bool equal(const struct walk *a, const struct walk *b)
{
    return a->cpu->root == b->cpu->root && a->cpu->cr4 == b->cpu->cr4 &&
           a->cpu->efer == b->cpu->efer && a->cpu->large == b->cpu->large &&
           x86_cache_equal(&a->cpu->cache, &b->cpu->cache) && a->hash == b->hash &&
           __builtin_memcmp(&a->r, &b->r, sizeof(a->r)) == 0;
}

#ifndef HOST_MODEL
static uint32_t cpuid(uint32_t leaf, uint32_t *b, uint32_t *c, uint32_t *d)
{
    uint32_t a;
    __asm__ volatile("cpuid" : "=a"(a),"=b"(*b),"=c"(*c),"=d"(*d) : "a"(leaf),"c"(0) : "memory");
    return a;
}

static bool cpu(void *ctx, struct x86_cache_cpu *out)
{
    (void)ctx;
    uint32_t b,c,d;
    if (cpuid(0, &out->vendor[0], &out->vendor[2], &out->vendor[1]) < 1) return false;
    out->signature = cpuid(1, &b, &c, &d);
    out->features = d;
    if ((d & 0x11030) != 0x11030 || (b >> 24) ||
        cpuid(0x80000000, &b, &c, &d) < 0x80000008) return false;
    out->physical_bits = cpuid(0x80000008, &b, &c, &d) & 255;
    __asm__ volatile("mov %%cr0,%0" : "=r"(out->cr0));
    return true;
}

static bool msr(void *ctx, uint32_t reg, uint64_t *v)
{
    (void)ctx;
    uint32_t a,d;
    __asm__ volatile("lfence; rdmsr; lfence" : "=a"(a),"=d"(d) : "c"(reg) : "memory");
    *v = ((uint64_t)d << 32) | a;
    return true;
}

static uint64_t clock_sample(void *ctx)
{
    (void)ctx;
    uint32_t a,d;
    __asm__ volatile("lfence; rdtsc; lfence" : "=a"(a),"=d"(d) :: "memory");
    // Conservative tick budget, not an elapsed-time measurement.
    return (((uint64_t)d << 32) | a) / 1000;
}

static bool sample(struct context *ctx)
{
    const struct x86_cache_io io = {NULL, cpu, msr, clock_sample};
    if (!x86_cache_snapshot(&ctx->cache, &io)) return false;
    uint32_t b,c,d;
    cpuid(0x80000001, &b, &c, &d);
    ctx->large = !!(d & (1u << 26));
    __asm__ volatile("mov %%cr3,%0; mov %%cr4,%1" : "=r"(ctx->root),"=r"(ctx->cr4) :: "memory");
    return msr(NULL, 0xc0000080, &ctx->efer);
}

static const volatile uint64_t *identity(uint64_t addr)
{
    return (const volatile uint64_t *)(uintptr_t)addr;
}

int pro121_aliases(const void *map, size_t count, size_t stride, struct report *out)
{
    struct context first, second, last;
    struct walk a = {map, count, stride, &first, identity, 0, {0}};
    struct walk b = {map, count, stride, &second, identity, 0, {0}};
    if (!sample(&first)) return BAD_CPU;
    int result = survey(&a);
    *out = a.r;
    if (result) return result;
    if (!sample(&second) || !x86_cache_equal(&first.cache, &second.cache) ||
        first.root != second.root || first.cr4 != second.cr4 || first.efer != second.efer)
        return DRIFT;
    if (survey(&b) || !equal(&a, &b) || !sample(&last) ||
        !x86_cache_equal(&last.cache, &second.cache) || last.root != second.root ||
        last.cr4 != second.cr4 || last.efer != second.efer) return DRIFT;
    return OK;
}
#endif
