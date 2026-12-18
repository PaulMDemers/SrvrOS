#ifndef AIR62_FILES_H
#define AIR62_FILES_H
#include <stdint.h>

/* Captured public Ubuntu license files. Ordered by the trial, not by LBA.
 * Both the extent checker and the command boundary use these same ranges. */
static const struct air62_file {
    const char *name;
    uint32_t inode, inode_sector, first, bytes;
    const char *sha256;
} air62_files[] = {
    {"BSD", 4085879, 130035003, 16842080, 1499,
     "5d588eb3b157d52112afea935c88a7ff9efddc1e2d95a42c25d3b96ad9055008"},
    {"Apache-2.0", 4085877, 130035002, 16842075, 11358,
     "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"},
    {"GPL-3", 4103166, 130043646, 16842103, 35149,
     "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"},
};
#define AIR62_FILE_COUNT (sizeof(air62_files) / sizeof(air62_files[0]))
#endif
