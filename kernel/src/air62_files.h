#ifndef AIR62_FILES_H
#define AIR62_FILES_H
#include <stdint.h>

/* Captured public Ubuntu license files. Ordered by the trial, not by LBA.
 * Both the extent checker and the command boundary use these same ranges. */
struct air62_extent {
    uint32_t logical, physical, blocks;
};
static const struct air62_file {
    const char *name;
    uint32_t inode, inode_sector, bytes, count;
    struct air62_extent runs[3];
    const char *sha256;
} air62_files[] = {
    {"BSD", 4085879, 130035003, 1499, 1, {{0, 16842080, 1}},
     "5d588eb3b157d52112afea935c88a7ff9efddc1e2d95a42c25d3b96ad9055008"},
    {"Apache-2.0", 4085877, 130035002, 11358, 1, {{0, 16842075, 3}},
     "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"},
    {"GPL-3", 4103166, 130043646, 35149, 1, {{0, 16842103, 9}},
     "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"},
};
#define AIR62_FILE_COUNT (sizeof(air62_files) / sizeof(air62_files[0]))

/* Logical gaps are holes, never DMA permissions. */
#define AIR62_RANGE_DIR "/var/tmp/srvros-air62-ranges"
static const struct air62_file air62_ranges[] = {
    {"large.bin", 2522748, 79708221, 4194427, 2,
     {{0, 27503616, 1024}, {1024, 27514880, 1}},
     "9c6889d67af7abc4c33a6d756b8873373cc3eef6a5817bb3c536fb73616eebf7"},
    {"fragmented.bin", 2522749, 79708222, 917577, 2,
     {{0, 29457920, 64}, {64, 29458016, 161}},
     "29ac5ca2d3442765c8ce58561a40080b197e42ccd480bac777004de907455ec2"},
    {"sparse.bin", 2522750, 79708222, 8388695, 3,
     {{32, 24809504, 2}, {1024, 24810496, 4}, {2016, 24811488, 1}},
     "8a61d98161b17feb8b9f5d7eadbec6b47e86fbe044b0e988dfeb3d486b6bc963"},
};
_Static_assert(sizeof(air62_ranges)==sizeof(air62_files), "trial file counts differ");
#endif
