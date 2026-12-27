// Included only in a private Q35 build of Limine's common/lib/misc.c.
// No EFI calls, allocations, table walks through VT-d pointers, or GCMD stores.
#include "record.h"

static bool q35_nvs(uint64_t base, uint64_t length)
{
    if (!efi_mmap || efi_desc_ver != 1 || efi_desc_size < sizeof(EFI_MEMORY_DESCRIPTOR) ||
        efi_desc_size > 256 || efi_desc_size % 8 || efi_mmap_size % efi_desc_size ||
        efi_mmap_size / efi_desc_size > 4096 || base < 0x100000 || base >= 0xa0000000 ||
        (base & 4095) || length > 0xa0000000 - base) return false;
    bool found = false;
    for (size_t i = 0; i < efi_mmap_size; i += efi_desc_size) {
        const EFI_MEMORY_DESCRIPTOR *d = (void *)efi_mmap + i;
        uint64_t start = d->PhysicalStart;
        if ((start & 4095) || d->NumberOfPages > (UINT64_MAX - start) / 4096) return false;
        uint64_t end = start + d->NumberOfPages * 4096;
        if (start >= base + length || end <= base) continue;
        if (found || start > base || end < base + length || d->Type != EfiACPIMemoryNVS ||
            (d->Attribute & (EFI_MEMORY_RP | EFI_MEMORY_RO | EFI_MEMORY_WP | EFI_MEMORY_RUNTIME))) return false;
        found = true;
    }
    return found;
}

static volatile uint8_t *q35_receipt(void)
{
    // TCG only. Identify the existing Air fixture record in the final memory map.
    unsigned a,b,c,d;
    asm volatile ("cpuid" : "=a"(a),"=b"(b),"=c"(c),"=d"(d) : "a"(0x40000000), "c"(0));
    if (b != 0x54474354 || c != 0x43544743 || d != 0x47435447 ||
        !gST || gST->BootServices || !gST->ConfigurationTable || gST->NumberOfTableEntries > 1024)
        return NULL;
    const uint64_t guid[] = {0x4f3b82df4047fba3ull, 0x1186613c5635f19cull};
    uintptr_t page = 0;
    for (size_t i = 0; i < gST->NumberOfTableEntries; i++) {
        EFI_CONFIGURATION_TABLE *t = &gST->ConfigurationTable[i];
        if (memcmp(&t->VendorGuid, guid, 16)) continue;
        if (page || !t->VendorTable) return NULL;
        page = (uintptr_t)t->VendorTable;
    }
    if (page >= 0x10000000 || !q35_nvs(page, 4096) || !q35_nvs(EXIT_SCRATCH, 4 * 4096)) return NULL;
    return (volatile uint8_t *)page;
}

static uint32_t q35_word(void *ctx, unsigned offset)
{
    return *(const volatile uint32_t *)((uintptr_t)ctx + offset);
}

static inline uintptr_t q35_root(void)
{
    uintptr_t root;
    asm volatile ("mov %%cr3,%0" : "=r"(root) :: "memory");
    return root;
}

static bool q35_measure(const struct sample *before, struct sample *out)
{
    // Disposable, single-vCPU, identity-mapped OVMF. No edits to inherited tables.
    const uintptr_t root = q35_root(), alias = 2ull << 39;
    uintptr_t cr0, cr4;
    uint32_t pat, high;
    asm volatile ("mov %%cr0,%0; mov %%cr4,%1" : "=r"(cr0), "=r"(cr4));
    asm volatile ("rdmsr" : "=a"(pat), "=d"(high) : "c"(0x277));
    if (!(cr0 & (1u << 16)) || (cr4 & ((1u << 12) | (1u << 17))) || (pat >> 24) ||
        (root & 4095) || root < 0x100000 || root >= 0xa0000000 ||
        (root >= EXIT_SCRATCH && root < EXIT_SCRATCH + 16384)) return false;
    const volatile uint64_t *old = (void *)root;
    volatile uint64_t (*pt)[512] = (void *)EXIT_SCRATCH;
    if (old[2] || !(old[0] & 1)) return false;
    for (unsigned n = 0; n < 4; n++)
        for (unsigned i = 0; i < 512; i++) if (pt[n][i]) return false;
    for (unsigned i = 0; i < 512; i++) pt[0][i] = old[i];
    pt[3][0] = Q35_UNIT | 0x19; // present, supervisor, read-only, PAT index 3 (UC)
    pt[2][0] = (EXIT_SCRATCH + 12288) | 1;
    pt[1][0] = (EXIT_SCRATCH + 8192) | 1;
    pt[0][2] = (EXIT_SCRATCH + 4096) | 1;
    asm volatile ("mov %0,%%cr3; invlpg (%1)" :: "r"((uintptr_t)EXIT_SCRATCH), "r"(alias) : "memory");
    bool ok = compare(q35_word, (void *)alias, before, out);
    asm volatile ("mov %0,%%cr3; invlpg (%1)" :: "r"(root), "r"(alias) : "memory");
    if (q35_root() != root || old[2]) {
        for (;;) asm volatile ("cli; hlt");
    }
    for (unsigned n = 0; n < 4; n++)
        for (unsigned i = 0; i < 512; i++) pt[n][i] = 0;
    return ok;
}

__attribute__((noinline, noclone)) static void q35_after_exit(size_t attempts)
{
    volatile uint8_t *page = q35_receipt();
    if (!page) return;
    const volatile uint64_t *counter = (const volatile void *)(page + EXIT_MARKER);
    const volatile uint64_t *arm = (const volatile void *)(page + EXIT_ARM);
    const volatile uint64_t *token = (const volatile void *)(page + 144);
    const volatile struct observation *slot = (const volatile void *)(page + RECEIPT_OFFSET);
    const struct observation first = *slot;
    const uintptr_t root = (uintptr_t)page - 16 * 4096;
    volatile uint64_t *dst = (volatile void *)(page + EXIT_SLOT);
    if (*arm != EXIT_COOKIE || *counter != 1 || !valid(&first, *token, root)) return;
    for (unsigned i = 0; i < 12; i++) if (dst[i]) return;
    struct exit_record result = {EXIT_TAG, first.boot, first.check, attempts, 2, {0}, 0};
    if (!q35_measure(&first.before, &result.state)) return;
    result.check = exit_hash(&result);
    const struct observation last = *slot;
    if (!exit_valid(&result, &first) || *counter != 1 || *arm != EXIT_COOKIE ||
        !valid(&last, *token, root) || last.check != first.check) return;
    const uint64_t *words = (const void *)&result;
    for (unsigned i = 0; i < 12; i++) if (dst[i]) return;
    for (unsigned i = 1; i < 12; i++) dst[i] = words[i];
    asm volatile ("sfence" ::: "memory");
    dst[0] = EXIT_TAG;
}
