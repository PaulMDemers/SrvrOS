#pragma once
#include <stdbool.h>
#include <stdint.h>
bool live112_pending(void);
bool live112_pinned(void);
#ifdef SRVROS_PRO112_INTERACTIVE
bool live112_dim(bool dim);
bool live112_sleep_begin(void);
bool live112_sleep_end(void);
#endif
bool live112_frame(unsigned, const void *, const uint32_t *);
bool live112_end(const void *,unsigned,bool);
void live112_checkpoint(void (*)(void *),void *);
bool live112_client(void);

#ifdef SRVROS_PRO112_APPS
#include "pro112_limits.h"
struct pipeline112_frame {
    uint64_t entry,packed,checked,copied,guarded,armed,accepted,complete;
    unsigned tiles,candidates,writes;
};
extern struct pipeline112_frame pipeline112[PRO112_CLIENT_LIMIT];
#endif
