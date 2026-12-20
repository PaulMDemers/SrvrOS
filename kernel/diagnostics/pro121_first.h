#ifndef PRO121_FIRST_H
#define PRO121_FIRST_H
#include <stdbool.h>
#include <stdint.h>
#define PRO121_FIRST_PREFIX "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=first " \
    "srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release="
bool pro121_first_match(const uint64_t *,unsigned);
bool pro121_first_ready(void);
#endif
