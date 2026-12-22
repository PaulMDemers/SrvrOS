#ifndef PRO121_AUX_H
#define PRO121_AUX_H
#include "pro121_efi_snapshot.h"
#if !defined(PRO121_MAPPING_TRACE) || defined(PRO121_FIRST) || defined(PRO121_CPU_PARK)
#error Dedicated EFI display reader observation only
#endif
#ifdef PRO121_ROUTING
#define PRO121_AUX_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-readers=routing srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
#elif defined(PRO121_PSR_DRY)
#define PRO121_AUX_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-readers=psr-dry srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
#elif defined(PRO121_IRQ)
#define PRO121_AUX_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-readers=irq srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
#else
#define PRO121_AUX_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-readers=pair srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
#endif
#include "pro121_readers.h"
bool pro121_aux_offset(unsigned off);
bool pro121_aux_collect(const struct pro121_reader *,const struct pro121_efi_expected *,struct pro121_aux *);
void pro121_aux_log(const struct pro121_efi_expected *,const struct pro121_aux *,unsigned maps,unsigned unmaps,bool complete);
#endif
