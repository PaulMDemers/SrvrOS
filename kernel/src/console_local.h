#pragma once
#include <stdbool.h>
#include <stddef.h>

/* Short printable labels for a local boot prompt. No UART or boot log. */
bool console_local_label(const char *text, size_t size);
