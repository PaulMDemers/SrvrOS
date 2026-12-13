#ifndef SRVROS_BOOTLOG_H
#define SRVROS_BOOTLOG_H

#include <stdbool.h>
#include <stdint.h>

/* Only dedicated joined-provider and full-GT images select this provenance tail.
 * Ordinary images and older diagnostic payloads retain their 64 KiB budget. */
#if defined(SRVROS_INTEL_COMMAND_OWNERSHIP) || defined(SRVROS_INTEL_GT_BOOTSTRAP_NATIVE)
#define SRVROS_BOOTLOG_CAPACITY 98304u
#else
#define SRVROS_BOOTLOG_CAPACITY 65536u
#endif

#define BOOTLOG_DEFAULT_CAPACITY 65536u
#define BOOTLOG_CAPTURE_CAPACITY 131072u
#define BOOTLOG_LARGE_CAPTURE_CAPACITY 262144u
#define BOOTLOG_FULL_CAPTURE_CAPACITY 524288u
#define BOOTLOG_EXTENDED_CAPTURE_CAPACITY 1048576u
#define BOOTLOG_RADIO_CAPTURE_CAPACITY 2097152u
/* Separate opt-in calibration cleanup transcript, including all bounded drain rounds. */
#define BOOTLOG_CAL5_CAPTURE_CAPACITY 4194304u
/* Opt-in startup capture only. Refuse if the ordinary ring already wrapped;
 * a larger buffer cannot recover discarded proof. */
bool bootlog_extend_capture(void);
/* Fixed opt-in sizes only; never recover an already discarded prefix. */
bool bootlog_extend_capture_to(uint64_t capacity);
void bootlog_putc(char c);
uint64_t bootlog_size(void);
void bootlog_dump(uint64_t max_bytes);
uint64_t bootlog_snapshot(char *out,uint64_t capacity,uint64_t *total);
/* Same bounded chronological tail, dropping only an incomplete leading line.
 * Exact line boundaries preserve their first full record; total stays raw. */
uint64_t bootlog_snapshot_lines(char *out,uint64_t capacity,uint64_t *total);
uint64_t bootlog_total(void);
bool bootlog_persist(const char *path);

#endif
