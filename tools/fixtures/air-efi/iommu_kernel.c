#include <limine.h>
#include <srvros/air_efi_peer.h>
#include <stdbool.h>
#include <stdint.h>

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_memmap_request memmap_request;
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
extern volatile struct limine_x86_64_keep_iommu_request air_keep_boot_iommu;
#endif

__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request efi = {.id = LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID};

static void debug_byte(char byte)
{
    __asm__ volatile("outb %0, $0xe9" :: "a"(byte));
}

static void report(const char *message)
{
    for (; *message; ++message)
        debug_byte(*message);
}

static const struct air_efi_peer_prepared *read_prepared(void)
{
    const struct limine_efi_system_table_response *system = efi.response;
    const struct limine_hhdm_response *direct = hhdm_request.response;
    if (!system || system->revision || !direct) return 0;
    return air_efi_peer_find(system->address, direct->offset, memmap_request.response);
}

static void hex(uint64_t value)
{
    for (int shift = 60; shift >= 0; shift -= 4)
        debug_byte("0123456789abcdef"[(value >> shift) & 15]);
}

void kmain(void)
{
    const struct air_efi_peer_prepared *prepared = LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) ? read_prepared() : 0;
    const struct air_efi_peer_graphics *graphics = air_efi_peer_graphics_find(prepared);
    struct air_efi_peer_lifetime_report lifetime;
    struct air_efi_peer_clone clone;
    if (!prepared || prepared->previous.status != AIR_EFI_PEER_FIRMWARE_GSTS ||
        !graphics || graphics->command != 7 || graphics->request != 0x10000 || graphics->ack || graphics->mmio != 1 ||
        !air_efi_peer_matches_disabled(&prepared->previous, AIR_EFI_PEER_DISABLED_GSTS, 0x8afa8000, 0x8afa7007) ||
        air_efi_peer_matches_disabled(&prepared->previous, AIR_EFI_PEER_FIRMWARE_GSTS, 0x8afa8000, 0x8afa7007) ||
        air_efi_peer_matches_disabled(&prepared->previous, AIR_EFI_PEER_DISABLED_GSTS, 0x8afa9000, 0x8afa7007) ||
        air_efi_peer_matches_disabled(&prepared->previous, AIR_EFI_PEER_DISABLED_GSTS, 0x8afa8000, 0x8afa6007) ||
        !air_efi_peer_lifetime_find(prepared, memmap_request.response, &lifetime) ||
        lifetime.arenas_reserved != 3 || lifetime.irta_type != LIMINE_MEMMAP_ACPI_NVS ||
        !air_efi_peer_clone_find(prepared, hhdm_request.response->offset, memmap_request.response, &lifetime, &clone))
        report("srvr-iommu-kernel unsupported\n");
    else {
        volatile uint64_t *last = (void *)(uintptr_t)(clone.root + hhdm_request.response->offset +
                                                       AIR_EFI_PEER_CLONE_PAGES * 4096 - sizeof(uint64_t));
        const uint64_t saved = *last;
        *last ^= 1;
        const bool refused = !air_efi_peer_clone_find(prepared, hhdm_request.response->offset,
                                                      memmap_request.response, &lifetime, &clone);
        *last = saved;
        if (!refused) {
            report("srvr-iommu-kernel unsupported\n");
            for (;;) __asm__ volatile("cli; hlt");
        }
        report("srvr-iommu-kernel unpublished clone digest verified\n");
        report("srvr-iommu-kernel table lifetime reservation verified\n");
        report("srvr-iommu-kernel prepared root=");
        hex(prepared->root);
        report(" digest=");
        hex(prepared->digest);
        report("\n");
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
        const struct limine_x86_64_keep_iommu_response *response = air_keep_boot_iommu.response;
        report(response && !response->revision ? "srvr-iommu-kernel keep=1\n" :
                                                 "srvr-iommu-kernel unsupported\n");
#else
        report("srvr-iommu-kernel keep=0\n");
#endif
    }
    for (;;) __asm__ volatile("cli; hlt");
}
