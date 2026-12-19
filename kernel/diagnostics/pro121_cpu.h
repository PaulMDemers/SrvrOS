#pragma once
#include <stdbool.h>
/* Only for the separate MP-requesting EFI images. */
void pro121_cpu_run(bool correlated);
bool pro121_cpu_safe(void);
