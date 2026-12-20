#ifndef PRO121_EFI_IMPORT_H
#define PRO121_EFI_IMPORT_H
#include <stdbool.h>
#include <stdint.h>

/* Native x64 wire layout from boot/pro121-handoff/observer.zig.
 * Identity and live data come from outside the observation page. Keep the
 * starting EFI snapshot solely to detect replacement during collection. */
struct pro121_efi_snapshot {
    uint32_t device, subsystem, stolen, aliases;
    uint8_t registers[32], ggtt[32];
};
#ifdef PRO121_MAPPING_TRACE
struct pro121_mode { uint64_t base,width,height,pitch; };
struct pro121_regions { uint8_t frame[32],ring[32]; };
struct pro121_mapping {
    uint64_t magic,loaded,prepared;
    struct pro121_efi_snapshot early;
    struct pro121_mode before,after;
    struct pro121_regions first,last;
};
_Static_assert(sizeof(struct pro121_mapping)==296,"EFI mapping trace v1");
#endif
struct pro121_efi_expected {
#ifdef PRO121_MAPPING_TRACE
    struct pro121_mapping mapping;
    struct pro121_mode loader;
    struct pro121_regions kernel;
    uint64_t observed;
#endif
    uint64_t release, nonce, exited, page;
    uint32_t cpu, smi;
    bool synthetic;
    struct pro121_efi_snapshot live, initial;
};
enum pro121_efi_result {
    PRO121_EFI_SYSTEM, PRO121_EFI_EXIT, PRO121_EFI_TABLE, PRO121_EFI_RECORD,
    PRO121_EFI_RANGE, PRO121_EFI_COPY, PRO121_EFI_BINDING, PRO121_EFI_LIVE,
    PRO121_EFI_CHANGED, PRO121_EFI_MISSING, PRO121_EFI_CONSISTENT, PRO121_EFI_READY
};
/* Early boot CPU only, after PMM and VMM initialization, before reclamation.
 * The boot page address is used only to check aliases. No ownership is granted. */
/* Seed release from Limine and times from the separate boot page. The caller
 * supplies CPU, SMI and source type. READY still requires a full live survey. */
uint64_t pro121_loader_release(void);
enum pro121_efi_result pro121_efi_begin(struct pro121_efi_expected *,uint64_t now);
enum pro121_efi_result pro121_efi_import(const struct pro121_efi_expected *,uint64_t now);
#endif
