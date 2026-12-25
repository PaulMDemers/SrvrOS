#ifndef PRO121_EFI_WAKE_H
#define PRO121_EFI_WAKE_H
#include "pro121_efi_routes.h"
#include "pro121_efi_snapshot.h"
enum { PRO121_WAKE_REQ=0xa188, PRO121_WAKE_ACK=0x130044 };
bool pro121_kernel_wake(const struct pro121_reader *reader);

/* Passive DWORD reads only. Preserve the upper request mask verbatim.
 * A change between endpoints is evidence, never permission to write. */
static inline bool pro121_read_wake(const struct pro121_reader *r,struct pro121_wake *out) {
    struct pro121_wake first={0};
    *out=first;
    for(unsigned i=0;i<2;i++) {
        struct pro121_wake w={.command=r->config(4)&65535};
        if(w.command!=7 || !r->words(PRO121_WAKE_REQ,1,&w.request) || w.request==UINT32_MAX ||
           !r->words(PRO121_WAKE_ACK,1,&w.ack) || w.ack==UINT32_MAX ||
           (r->config(4)&65535)!=w.command)return false;
        if(i && (w.request!=first.request || w.ack!=first.ack))return false;
        first=w;
    }
    first.passes=2;
    *out=first;
    return true;
}
#endif
