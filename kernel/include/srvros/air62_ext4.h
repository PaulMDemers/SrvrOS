#ifndef SRVROS_AIR62_EXT4_H
#define SRVROS_AIR62_EXT4_H
#include <srvros/ahci.h>

enum ahci_probe_result air62_ext4_check(struct block_device *root);
enum ahci_probe_result air62_ext4_walk(struct block_device *root);
enum ahci_probe_result air62_ext4_files(struct block_device *root);
enum ahci_probe_result air62_ext4_ranges(struct block_device *root);
enum ahci_probe_result air62_ext4_mount(struct block_device *root);
enum ahci_probe_result air62_ext4_lazy(struct block_device *root);
bool air62_ext4_verify_mount(void);
bool air62_ext4_verify_general(void);
bool air62_ext4_verify_links(void);
#endif
