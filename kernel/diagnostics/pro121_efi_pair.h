#ifndef PRO121_EFI_PAIR_H
#define PRO121_EFI_PAIR_H
#include "pro121_efi_import.h"
#include <stddef.h>

// x86-64 wire image of boot/pro121-handoff/vtd_pair.zig.
struct pro121_vtd_wire {
    uint64_t tag, release, nonce, page, synthetic, measured, unit, status;
    uint8_t pointers[32], check[32];
};
_Static_assert(sizeof(struct pro121_vtd_wire)==128 && offsetof(struct pro121_vtd_wire,check)==96,
               "Pro VT-d observation");
typedef uint32_t (*pro121_read_word)(void *,unsigned);
bool pro121_pair_valid(const struct pro121_vtd_wire *,const struct pro121_efi_expected *);
bool pro121_pair_bind(const struct pro121_vtd_wire *,const struct pro121_efi_expected *,bool);
bool pro121_pair_sample(pro121_read_word,void *,uint64_t root,uint32_t status);
bool pro121_pair_ready(void);
void pro121_pair_print(void);
#endif
