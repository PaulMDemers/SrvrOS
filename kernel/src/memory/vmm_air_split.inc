/* Air7,2 diagnostic image only. Keep the translations identical across
 * BOTH page-size changes (Intel SDM 3A 4.10.4.2). Remove/reinstate the
 * three 4K leaves only while all translations are at the small size. */
#include <srvros/air_mailbox_split.h>
#include <srvros/intel_peer_dma_tables.h>
#define AIR_LARGE_PA 0x8ac00000ull
#define AIR_LARGE_VA 0xffff80008ac00000ull
#define AIR_FIRST ((AIR_OPREGION_START - AIR_LARGE_PA) / PAGE_SIZE)
#define AIR_DIRTY 0x40ull
#define AIR_AD 0x60ull
#define AIR_LEAF (AIR_LARGE_PA | 0xa3ull)
_Static_assert(AIR_FIRST == 259 && AIR_OPREGION_PAGES == 3, "Air firmware page range");

/* A live drain needs scratch aliases while the large leaf is split.
 * Narrow the normal reserved guard rules. No page-table or RAM alias,
 * no permission changes, no mapping of the peer unit (already pinned). */
static bool split_access(enum reserved_mutation kind, uint64_t root, uint64_t va,
                         uint64_t pa, uint64_t flags)
{
    if (!split_drain || !reserved_guard.owner || !root || root != reserved_guard.root ||
        (va & 4095) || (pa & 4095)) return false;
    const uint64_t ro = VMM_PAGE_NO_EXECUTE | VMM_PAGE_CACHE_DISABLE;
    bool scratch = va == AIR_SPLIT_BACKING;
    if (kind == RESERVED_REMOVE) return scratch || va == AIR_SPLIT_PEER;
    if (kind != RESERVED_MAP) return false;
    if (scratch && pa == 0xfed90000) return flags == ro || flags == (ro | VMM_PAGE_WRITABLE);
    if (flags != ro) return false;
    if (scratch) return (pa >= 0xc0800000 && pa < 0xc1000000) || pa == 0xc0100000 ||
        pa == 0xc0045000 || pa == 0xc0060000 || pa == 0xc0070000;
    static const uint64_t sample[] = {
        0xc000a000, 0xc0138000, 0xc0ffd000, 0xc0808000, 0xc0809000,
        0xc080a000, 0xc080b000, 0xc0100000, 0xc0071000, 0xc0072000,
        0xc0ffe000, 0xc0fff000, 0xc0880000
    };
    uint64_t slot = (va - AIR_SPLIT_EDP) / 4096;
    return slot >= 17 && slot < 17 + sizeof(sample)/sizeof(sample[0]) && pa == sample[slot-17];
}

struct air_split_state {
    uint64_t root, table, cr4, efer;
    uint64_t *directory, *pt;
    const struct vmm_alias_ram *ram;
    unsigned count, bits;
};

static bool split_context(const struct air_split_state *s)
{
    return split_busy && !reserved_mutations && !(reserved_guard_flags() & 512) &&
        alias_inventory_cr4() == s->cr4 && alias_inventory_efer() == s->efer &&
        vmm_diagnostic_sole_kernel_root(s->root) && pmm_frame_has_tag(s->table, PMM_FRAME_DMA);
}

static uint64_t *split_directory(const struct air_split_state *s)
{
    uint64_t *table = kernel_pml4;
    const unsigned path[] = {pml4_index(AIR_LARGE_VA), pdpt_index(AIR_LARGE_VA)};
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t e = __atomic_load_n(&table[path[i]], __ATOMIC_ACQUIRE);
        if ((e & (PAGE_LARGE | 3)) != 3 || (e & PAGE_MASK) == s->table ||
            !alias_inventory_ram(s->ram, s->count, e & PAGE_MASK, PAGE_SIZE)) return NULL;
        table = entry_table(e);
        if (!table || !is_canonical((uint64_t)table)) return NULL;
        if (i == 1) {
            struct vmm_alias_observation a;
            if (!vmm_diagnostic_kernel_alias(s->root,(uint64_t)table,e & PAGE_MASK,1,s->bits,&a,NULL) ||
                !a.writable || a.user || a.pat_index) return NULL;
        }
    }
    return &table[pd_index(AIR_LARGE_VA)];
}

static bool split_large(const struct air_split_state *s, uint64_t entry)
{
    for (unsigned i = 0; i < AIR_OPREGION_PAGES; ++i) {
        uint64_t pa = AIR_OPREGION_START + i * PAGE_SIZE;
        struct vmm_unmapped_detail d;
        unsigned hits;
        if (!pmm_frame_has_tag(pa, PMM_FRAME_RESERVED) ||
            !vmm_diagnostic_page_aliases(s->root, pa, s->bits, s->ram, s->count, &hits, &d) ||
            hits != 1 || d.walk.level != 3 || d.virtual_base != AIR_LARGE_VA ||
            d.physical != AIR_LARGE_PA || d.bytes != 0x200000 || d.entry != entry ||
            !d.writable || d.user || d.no_execute) return false;
    }
    return split_context(s) && split_directory(s) == s->directory;
}

static void split_flush(struct air_split_report *r, unsigned first, unsigned count)
{
    for (unsigned i = first; i < first + count; ++i) {
        uint64_t va = AIR_LARGE_VA + i * PAGE_SIZE;
#ifdef SRVROS_VMM_HOST_TEST
        vmm_test_split_invalidate(va);
#else
        invlpg(va);
#endif
        ++r->invalidations;
    }
}

static uint64_t split_pte(unsigned i)
{
    /* Only 0x8ac000a3 is admitted. PAT, PCD, PWT, U/S, G and NX are zero.
     * Bit 7 is PS on the source PDE and must not become the 4K PAT bit. */
    return (AIR_LARGE_PA + i * PAGE_SIZE) | 0x23ull;
}

static bool split_verify(const struct air_split_state *s, bool holes, uint64_t *dirty)
{
    if (!split_context(s) || split_directory(s) != s->directory ||
        __atomic_load_n(s->directory, __ATOMIC_ACQUIRE) != (s->table | 0x23ull)) return false;
    for (unsigned i = 0; i < 512; ++i) {
        uint64_t e = __atomic_load_n(s->pt + i, __ATOMIC_ACQUIRE);
        if (holes && i >= AIR_FIRST && i < AIR_FIRST + AIR_OPREGION_PAGES) {
            if (e) return false;
        } else {
            if ((e & ~AIR_DIRTY) != split_pte(i)) return false;
            *dirty |= e & AIR_DIRTY;
        }
    }
    return true;
}

static bool split_absent(const struct air_split_state *s)
{
    const struct vmm_physical_span span = {AIR_OPREGION_START,AIR_OPREGION_PAGES};
    struct vmm_alias_inventory inv;
    return vmm_diagnostic_kernel_physical_unmapped(s->root,&span,1,s->bits,s->ram,s->count,&inv,NULL);
}

bool air_mailbox_split(struct air_split_report *r, uint64_t root, uint64_t table,
                       const struct vmm_alias_ram *ram, unsigned count, bool drain,
                       bool (*exercise)(void *), void *context)
{
    if (!r || r->step || r->retained || !exercise || !ram || !count || count > VMM_ALIAS_RAM_LIMIT ||
        !table || (table & 4095) || table == root || (table >= AIR_LARGE_PA && table < AIR_LARGE_PA + 0x200000) ||
        reserved_guard.owner || reserved_mutations || split_busy || (reserved_guard_flags() & 512) ||
        pmm_hhdm_offset() != AIR_LARGE_VA - AIR_LARGE_PA || !vmm_diagnostic_sole_kernel_root(root)) return false;
    struct air_split_state s = {.root=root,.table=table,.ram=ram,.count=count,.bits=39,
        .cr4=alias_inventory_cr4(),.efer=alias_inventory_efer(),.pt=pmm_phys_to_virt(table)};
#ifdef SRVROS_VMM_HOST_TEST
    s.bits = 52;
#endif
    split_busy = true;
    *r = (struct air_split_report){.step=1,.table=table};
    const struct vmm_alias_span temp = {(uint64_t)s.pt,table,1};
    struct vmm_alias_inventory inv;
    struct vmm_alias_observation a;
    bool ok = false;
    if (!s.pt || !split_context(&s) ||
        !vmm_diagnostic_unique_kernel_aliases(root,&temp,1,s.bits,ram,count,&inv,NULL) ||
        !vmm_diagnostic_kernel_alias(root,temp.virtual_base,table,1,s.bits,&a,NULL) ||
        !a.writable || a.user || a.pat_index || !(s.directory=split_directory(&s))) goto done;
    r->step = 2;
    r->original = __atomic_load_n(s.directory,__ATOMIC_ACQUIRE);
    if (r->original != AIR_LEAF || !split_large(&s,r->original)) goto done;
    for (unsigned i=0;i<512;++i) s.pt[i]=split_pte(i);
    for (unsigned i=0;i<512;++i)
        if (__atomic_load_n(s.pt+i,__ATOMIC_ACQUIRE)!=split_pte(i)) goto done;
    uint64_t expected = AIR_LEAF, dirty = 0;
    if (!split_context(&s) || split_directory(&s)!=s.directory ||
        !__atomic_compare_exchange_n(s.directory,&expected,table|0x23ull,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))
        goto done;
    r->retained = true;
    r->step = 3;
    split_flush(r,0,512);
    if (!split_verify(&s,false,&dirty)) return false;
    for (unsigned i=AIR_FIRST;i<AIR_FIRST+AIR_OPREGION_PAGES;++i) {
        expected = split_pte(i);
        if (!__atomic_compare_exchange_n(s.pt+i,&expected,0,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)) return false;
    }
    split_flush(r,AIR_FIRST,AIR_OPREGION_PAGES);
    r->step = 4;
    if (!split_verify(&s,true,&dirty)) return false;
    r->neighbors = 512-AIR_OPREGION_PAGES;
    if (split_absent(&s)) {
        ++r->absent;
        split_drain = drain;
        ok = exercise(context);
        split_drain = false;
    }
    if (reserved_guard.owner || reserved_mutations || !split_verify(&s,true,&dirty) || !split_absent(&s)) return false;
    ++r->absent;
    r->step = 5;
    for (unsigned i=AIR_FIRST;i<AIR_FIRST+AIR_OPREGION_PAGES;++i) {
        expected = 0;
        if (!__atomic_compare_exchange_n(s.pt+i,&expected,split_pte(i),false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))
            return false;
    }
    split_flush(r,AIR_FIRST,AIR_OPREGION_PAGES);
    if (!split_verify(&s,false,&dirty)) return false;
    expected = table|0x23ull;
    if (!__atomic_compare_exchange_n(s.directory,&expected,AIR_LEAF|dirty,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))
        return false;
    split_flush(r,0,512);
    r->step = 6;
    r->restored = __atomic_load_n(s.directory,__ATOMIC_ACQUIRE);
    if (r->restored != (AIR_LEAF|dirty) || !split_large(&s,r->restored) ||
        !vmm_diagnostic_kernel_alias(root,AIR_LARGE_VA,AIR_LARGE_PA,512,s.bits,&a,NULL) ||
        a.leaf_sizes != 2 || a.pat_index || !a.writable || a.user || a.no_execute) return false;
    r->returned = 512;
    r->retained = false;
    r->step = 7;
done:
    split_busy = false;
    return ok && r->step==7 && r->absent==2;
}
