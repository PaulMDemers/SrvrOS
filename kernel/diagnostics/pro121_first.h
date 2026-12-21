#ifndef PRO121_FIRST_H
#define PRO121_FIRST_H
#include <stdbool.h>
#include <stdint.h>
#if defined(PRO121_STREAMLINED)
#if !defined(PRO121_FIRST) || !defined(PRO121_INIT_AUDIT) || !defined(PRO121_MAPPING_TRACE)
#error Streamlined observation requires EFI mapping and five-point admission
#endif
#ifdef PRO121_COMPARE
#define PRO121_BCS_MODE "compare"
#else
#define PRO121_BCS_MODE "stream"
#endif
#elif defined(PRO121_INIT_AUDIT)
#define PRO121_BCS_MODE "init"
#else
#define PRO121_BCS_MODE "first"
#endif
#define PRO121_FIRST_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=" PRO121_BCS_MODE " " \
    "srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
bool pro121_first_match(const uint64_t *,unsigned);
bool pro121_first_ready(void);
#endif
