#ifndef PRO121_EFI_RETURN_H
#define PRO121_EFI_RETURN_H
#include "pro121_efi_import.h"
struct pro121_receipt {
    enum pro121_efi_result result;
    const struct pro121_efi_expected *expected;
    uint64_t release;
    unsigned opened, closed;
    bool uncertain, surveyed;
};
bool pro121_save_receipt(const struct pro121_receipt *,bool (*safe)(bool usb));
#endif
