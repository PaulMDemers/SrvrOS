#ifndef SRVROS_DEVELOPER_SLOTS_H
#define SRVROS_DEVELOPER_SLOTS_H
#include <stdint.h>

/* Developer disk v1, x86-64, little endian, 512-byte sectors.
 * Recovery is always slot 0. The UEFI loader writes only the second
 * state sector to consume a trial. Only the monitor publishes decisions. */
#define DEV_START(n) ((1u + 206u*(n))*2048u)
#define DEV_LENGTH (206u*2048u)
#define DEV_CONTROL DEV_START(3)
#define DEV_WORK (DEV_CONTROL+2048u)
#define DEV_TYPE {0x9d,0x87,0x4b,0x63,0xd8,0xf4,0xcb,0x4c,0xb6,0xc1,0xa2,0x1b,0x07,0x99,0x67,0x26}
#define DEV_MAGIC 0x31525653u

struct dev_record {
    uint32_t magic, serial, generation, confirmed, trial;
    uint32_t reserved[122], crc;
};

static inline uint32_t dev_crc(const struct dev_record *record) {
    uint32_t crc=0xffffffffu;
    const uint8_t *p=(const uint8_t *)record;
    for (unsigned i=0;i<508;i++) {
        crc^=p[i];
        for (int j=0;j<8;j++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return ~crc;
}
static inline int dev_valid(const struct dev_record *r,uint32_t serial) {
    return r->magic==DEV_MAGIC && serial && r->serial==serial && r->generation &&
        r->confirmed<=2 && r->trial<=2 && (!r->trial || r->trial!=r->confirmed) &&
        r->crc==dev_crc(r);
}
static inline int dev_consumed(const struct dev_record *r,const struct dev_record *receipt) {
    return dev_valid(receipt,r->serial) && r->generation==receipt->generation &&
        r->confirmed==receipt->confirmed && r->trial==receipt->trial;
}
#endif
