#pragma once
#include <stdbool.h>
#include <stdint.h>
bool live112_pending(void);
bool live112_pinned(void);
bool live112_frame(unsigned, const void *, const uint32_t *);
bool live112_end(const void *,unsigned,bool);
void live112_checkpoint(void (*)(void *),void *);
bool live112_client(void);
