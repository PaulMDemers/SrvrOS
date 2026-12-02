#include <limine.h>
#include <stdint.h>

extern volatile uint64_t limine_base_revision[];
#ifdef SRVROS_AIR_KEEP_BOOT_IOMMU
extern volatile struct limine_x86_64_keep_iommu_request air_keep_boot_iommu;
#endif

static void report(const char *message)
{
    for (; *message; ++message)
        __asm__ volatile("outb %0, $0xe9" :: "a"(*message));
}

void kmain(void)
{
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision))
        report("srvr-iommu-kernel unsupported\n");
    else {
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
