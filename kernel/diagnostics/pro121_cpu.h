#pragma once
#include <stdbool.h>
/* Only for the separate MP-requesting EFI images. */
void pro121_cpu_run(bool correlated);
bool pro121_cpu_safe(void);
bool pro121_cpu_qualified(void);
void pro121_parked_measure(bool (*safe)(bool));
