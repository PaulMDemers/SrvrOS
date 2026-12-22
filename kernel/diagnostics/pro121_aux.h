#ifndef PRO121_AUX_H
#define PRO121_AUX_H
#include "pro121_efi_snapshot.h"
#if !defined(PRO121_MAPPING_TRACE) || defined(PRO121_FIRST) || defined(PRO121_CPU_PARK)
#error Dedicated EFI display reader observation only
#endif
#define PRO121_AUX_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-readers=pair srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
enum { PRO121_AUX_MAPS = 3*(4+9)+2*7 };
struct pro121_aux {
    uint64_t begin[2],end[2];
    uint32_t wells[4],raw[2][7];
    unsigned samples,guards;
};
bool pro121_aux_offset(unsigned off);
bool pro121_aux_collect(const struct pro121_reader *,const struct pro121_efi_expected *,struct pro121_aux *);
void pro121_aux_log(const struct pro121_aux *,unsigned maps,unsigned unmaps,bool complete);
#endif
