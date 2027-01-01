#pragma once
#include <stdbool.h>

/* Pro11,2 private Home only. CPU0 changes ratio only during battery idle. */
void pro112_cpu_arm(void);
bool pro112_peers_begin(bool native);
bool pro112_peers_scale(bool lower);
bool pro112_peers_end(void);
bool pro112_peers_rehearse(void);
void pro112_cpu_dim(bool dim);
bool pro112_cpu_idle_active(void);
void pro112_cpu_report(void);
