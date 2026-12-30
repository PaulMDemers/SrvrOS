#pragma once
#include <stdbool.h>

/* Pro11,2 private Home only. No change until a marked native session dims. */
void pro112_cpu_arm(void);
#ifndef PRO112_CPU_HOST
/* Resolved only by the explicit peer ELF. */
bool pro112_peers_begin(bool native) __attribute__((weak));
bool pro112_peers_scale(bool lower) __attribute__((weak));
bool pro112_peers_end(void) __attribute__((weak));
bool pro112_peers_rehearse(void) __attribute__((weak));
#endif
void pro112_cpu_dim(bool dim);
void pro112_cpu_report(void);
