#ifndef PRO121_EFI_IMPORT_H
#define PRO121_EFI_IMPORT_H
#include <stdbool.h>
#include <stdint.h>

/* Native x64 wire layout from boot/pro121-handoff/observer.zig.
 * All expectations must come from outside the EFI observation page. */
struct pro121_efi_snapshot {
    uint32_t device, subsystem, stolen, aliases;
    uint8_t registers[32], ggtt[32];
};
struct pro121_efi_expected {
    uint64_t release, nonce;
    uint32_t cpu, smi;
    bool synthetic;
    struct pro121_efi_snapshot live;
};
enum pro121_efi_result {
    PRO121_EFI_SYSTEM, PRO121_EFI_EXIT, PRO121_EFI_TABLE, PRO121_EFI_RECORD,
    PRO121_EFI_RANGE, PRO121_EFI_COPY, PRO121_EFI_BINDING, PRO121_EFI_LIVE,
    PRO121_EFI_CHANGED, PRO121_EFI_MISSING, PRO121_EFI_CONSISTENT
};
/* Early boot CPU only, after PMM and VMM initialization, before reclamation.
 * This returns an observation status. No owner, addresses or rights escape. */
enum pro121_efi_result pro121_efi_import(const struct pro121_efi_expected *);
#endif
