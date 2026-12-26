#ifndef SRVROS_AHCI_H
#define SRVROS_AHCI_H

#include <stdbool.h>
#include <stdint.h>

bool ahci_init(void);
void ahci_print_status(void);
struct block_device;
/* Synchronous terminal diagnostics on the selected raw disk. No callbacks
 * or scheduler service turns are admitted by AHCI during the operation. */
bool ahci_run_polled(struct block_device *device,bool (*work)(void *),void *context);
enum ahci_probe_result { AHCI_PROBE_REFUSED, AHCI_PROBE_FAILED, AHCI_PROBE_PASS, AHCI_PROBE_UNSAFE };
typedef enum ahci_probe_result (*ahci_view_check_fn)(struct block_device *view);
enum air62_view { AIR62_EFI, AIR62_EXT4_SUPER, AIR62_EXT4_WALK, AIR62_EXT4_FILES, AIR62_EXT4_RANGES, AIR62_EXT4_BROWSE, AIR62_EXT4_LAZY };
/* A successful browse admission keeps the read-only port until unmount. */
bool ahci_air72_platform(void);
enum ahci_probe_result ahci_air72_open(struct block_device **out);
/* Only an explicit RAM console or Home request can acquire the private data view. */
bool ahci_air72_mount_rw(struct block_device *root,const char *path);
enum ahci_probe_result ahci_air72_stop(void);
bool ahci_air62_browsing(void);
bool ahci_air62_enable_partition_reads(void);
uint64_t ahci_air62_reads(void);
void ahci_ssd_health(void);
/* FAILED means stopped with a fault. UNSAFE forbids further shutdown I/O. */
enum ahci_probe_result ahci_air62_stop(void);
enum ahci_probe_result ahci_air62_probe(bool partition, enum air62_view view, ahci_view_check_fn check);
enum ahci_probe_result ahci_air61_probe(bool port_state, bool reset, bool partition);
enum ahci_probe_result ahci_air61_discovery(void);
enum ahci_probe_result ahci_air61_scratch(const uint8_t proof[64], bool verify, bool internal);

#endif
