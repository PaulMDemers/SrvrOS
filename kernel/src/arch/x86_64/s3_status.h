#ifndef SRVROS_S3_STATUS_H
#define SRVROS_S3_STATUS_H
#include <stdint.h>

/* PM1_STS word in the low half and optional lid GPE byte port in the
 * high half. Only select a pair after checking the board and tables. */
enum {
    S3_STATUS_Q35 = 0x0600,
    S3_STATUS_PRO81 = (0x424u << 16) | 0x400,
    S3_STATUS_AIR72 = (0x188eu << 16) | 0x1800
};
uint32_t s3_read_status(uint32_t ports);
#endif
