#ifndef SRVROS_PRO81_SLEEP_AML_H
#define SRVROS_PRO81_SLEEP_AML_H

#include <stdbool.h>
#include <stdint.h>

struct limine_memmap_response;

enum pro81_wake_checkpoint {
    PRO81_WAK_LPC_CHECK,
    PRO81_WAK_GRAPHICS_PCI_CHECK,
    PRO81_WAK_GRAPHICS_NVS_CHECK,
    PRO81_WAK_LOCK_WAIT,
    PRO81_WAK_LOCK_ACQUIRED,
    PRO81_WAK_AML_ENTERED,
    PRO81_WAK_AML_RETURNED,
    PRO81_WAK_LOCK_RELEASED,
    PRO81_WAK_HARDWARE_REFUSED,
    PRO81_WAK_LOCK_REFUSED,
    PRO81_WAK_RCBA_MAP,
    PRO81_WAK_RCBA_READ,
    PRO81_WAK_RCBA_WRITE,
    PRO81_WAK_RCBA_READBACK,
    PRO81_WAK_GNVS_MAP,
    PRO81_WAK_POST_WRITE,
    PRO81_WAK_EC_STATE_WRITE,
    PRO81_WAK_EC_STATE_READBACK,
    PRO81_WAK_EC_READ,
    PRO81_WAK_GRAPHICS_LID_ACCESS,
    PRO81_WAK_GNVS_ASLB_READ,
    PRO81_WAK_GNVS_OSYS_READ,
    PRO81_WAK_GNVS_P80D_READ,
    PRO81_WAK_GNVS_P80D_WRITE,
    PRO81_WAK_GNVS_LIDS_READ,
    PRO81_WAK_GNVS_LIDS_WRITE,
    PRO81_WAK_GNVS_PWRS_READ,
    PRO81_WAK_GNVS_PWRS_WRITE,
    PRO81_WAK_GNVS_TCNT_READ_REFUSED,
};

typedef void (*pro81_wake_trace_fn)(enum pro81_wake_checkpoint);

bool pro81_sleep_aml_open(void *rsdp, const struct limine_memmap_response *map, uint64_t facs);
bool pro81_sleep_aml_lid(bool enable);
bool pro81_sleep_aml_prepare(void);
bool pro81_sleep_aml_wake(pro81_wake_trace_fn trace);
bool pro81_sleep_aml_close(void);

#endif
