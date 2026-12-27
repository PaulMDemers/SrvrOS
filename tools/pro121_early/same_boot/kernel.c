// Single-CPU disposable Q35 kernel. No controller commands or native target.
#include <limine.h>
#include <srvros/air_efi_peer.h>
#include "compare.h"
#ifdef Q35_LOADER_SAMPLE
#include "../exit_loader/record.h"
#endif

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_memmap_request memmap_request;
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
extern volatile struct limine_x86_64_keep_iommu_request air_keep_boot_iommu;
#endif
__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request efi = {.id = LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_address_request image = {.id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID};

_Static_assert(AIR_EFI_PEER_CLONE_OFFSET + sizeof(struct air_efi_peer_clone) <= RECEIPT_OFFSET &&
               RECEIPT_OFFSET + sizeof(struct observation) <= 4096, "NVS layout");

static void put(char c) { __asm__ volatile("outb %0, $0xe9" :: "a"(c)); }
static void say(const char *s) { while (*s) put(*s++); }
static void hex(uint64_t n, unsigned digits)
{
    while (digits) put("0123456789abcdef"[(n >> (4 * --digits)) & 15]);
}

static bool covered(uint64_t base, uint64_t bytes, uint64_t type)
{
    const struct limine_memmap_response *map = memmap_request.response;
    for (uint64_t i = 0; i < map->entry_count; ++i) {
        const struct limine_memmap_entry *e = map->entries[i];
        if (e->type == type && base >= e->base && e->length >= bytes &&
            base - e->base <= e->length - bytes) return true;
    }
    return false;
}

static uint32_t word(void *ctx, unsigned offset)
{
    return *(const volatile uint32_t *)((uintptr_t)ctx + offset);
}

// Base revision 6 need not map MMIO. Use one unused lower-half PML4
// slot and three private guest pages, then remove it on both paths.
static bool measure(const struct sample *before, struct sample *after)
{
    static uint64_t tables[3][512] __attribute__((aligned(4096)));
    const struct limine_executable_address_response *img = image.response;
    uint64_t cr3, cr4;
    uint32_t pat, hi;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    __asm__ volatile("rdmsr" : "=a"(pat), "=d"(hi) : "c"(0x277));
    if (!img || img->revision || cr4 & (1u << 12) || (cr3 & 4095) || pat >> 24 ||
        !covered(cr3, 4096, LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE) ||
        (uintptr_t)tables < img->virtual_base) return false;
    const uint64_t phys = (uintptr_t)tables - img->virtual_base + img->physical_base;
    if ((phys & 4095) || !covered(phys, sizeof(tables), LIMINE_MEMMAP_EXECUTABLE_AND_MODULES))
        return false;
    volatile uint64_t *pml4 = (void *)(uintptr_t)(cr3 + hhdm_request.response->offset);
    const uintptr_t va = 1ull << 39;
    if (pml4[1]) return false;
    tables[2][0] = Q35_UNIT | 0x19; // supervisor, read-only, PAT index 3 (UC)
    tables[1][0] = (phys + 8192) | 3;
    tables[0][0] = (phys + 4096) | 3;
    __asm__ volatile("" ::: "memory");
    pml4[1] = phys | 3;
    __asm__ volatile("invlpg (%0)" :: "r"(va) : "memory");
    bool ok = compare(word, (void *)va, before, after);
    pml4[1] = 0;
    __asm__ volatile("invlpg (%0)" :: "r"(va) : "memory");
    return ok && !pml4[1];
}

static void run(void)
{
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) || !efi.response || efi.response->revision ||
        !hhdm_request.response || !memmap_request.response) return;
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
    if (!air_keep_boot_iommu.response || air_keep_boot_iommu.response->revision) return;
    const char *policy = "keep";
#else
    const char *policy = "default";
#endif
    const struct air_efi_peer_prepared *p = air_efi_peer_find(
        efi.response->address, hhdm_request.response->offset, memmap_request.response);
    struct air_efi_peer_lifetime_report lifetime;
    if (!p || !air_efi_peer_lifetime_find(p, memmap_request.response, &lifetime) ||
        lifetime.arenas_reserved != 3 || lifetime.irta_type != LIMINE_MEMMAP_ACPI_NVS) return;

    const volatile uint8_t *page = (const volatile uint8_t *)p;
    const volatile uint64_t *challenge = (const volatile uint64_t *)(page + 144);
    const volatile struct observation *slot = (const volatile struct observation *)(page + RECEIPT_OFFSET);
    const uint64_t boot = *challenge, root = p->root;
    if (!boot || page[152] > 1) return;
    say("pro121-kernel ready boot=");
    hex(boot, 16);
    put('\n');
    // Positive cases arrive with gate=1. Only refusal cases wait for QTest.
    for (unsigned i = 0; i < 100000000 && !page[152]; ++i) __asm__ volatile("pause");
    if (page[152] != 1) return;
    const struct observation first = *slot;
    if (!valid(&first, boot, root) || *challenge != boot) {
        say("pro121-kernel refused receipt\n");
        return;
    }
#ifdef Q35_LOADER_SAMPLE
    const volatile struct exit_record *result = (const volatile void *)(page + EXIT_SLOT);
    const struct exit_record middle = *result;
    if (!exit_valid(&middle, &first) ||
        *(const volatile uint64_t *)(page + EXIT_MARKER) != 1 ||
        *(const volatile uint64_t *)(page + EXIT_ARM) != EXIT_COOKIE) {
        say("pro121-kernel refused receipt\n");
        return;
    }
#endif
    struct sample after;
    if (!measure(&first.before, &after)) {
        say("pro121-kernel refused sample\n");
        return;
    }
    const struct observation last = *slot;
    if (*challenge != boot || page[152] != 1 || !valid(&last, boot, root) ||
        !same_unit_and_pointers(&first.before, &last.before) || first.before.status != last.before.status ||
        air_efi_peer_find(efi.response->address, hhdm_request.response->offset, memmap_request.response) != p)
        return;
#ifdef Q35_LOADER_SAMPLE
    const struct exit_record again = *result;
    if (!exit_valid(&again, &last) || again.check != middle.check) return;
    say("pro121-loader gsts="); hex(middle.state.status, 8);
    say(" attempts="); hex(middle.attempts, 2); put('\n');
#endif
    say("pro121-kernel policy="); say(policy);
    say(" boot="); hex(boot, 16);
    say(" before="); hex(first.before.status, 8);
    say(" after="); hex(after.status, 8);
    say(" xor="); hex(first.before.status ^ after.status, 8);
    say(" passes=2+2 pointers=same grants=0\n");
}

void kmain(void)
{
    __asm__ volatile("cli");
    run();
    say("pro121-kernel stopped\n");
    for (;;) __asm__ volatile("hlt");
}
