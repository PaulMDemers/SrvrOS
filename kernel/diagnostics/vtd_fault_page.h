#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Read-only diagnostic for two verified legacy remappers. The caller
 * owns the unit and the sampling interval. One primary record cannot
 * report the byte offset, distinguish repeated faults or witness success.
 * Never acknowledge it here. Keep all address bits above the offset. */
struct vtd_fault_page {
    uint64_t page;
    uint16_t source;
    uint8_t reason;
    bool read;
};

#define VTD_PRO112_CAP UINT64_C(0x00d2008020660462)
#define VTD_Q35_CAP    UINT64_C(0x80d2008c222f0606)

static inline bool vtd_fault_sample(uint32_t (*read32)(unsigned),uint64_t cap,
                                    struct vtd_fault_page *out) {
    if (!read32 || (cap!=VTD_PRO112_CAP && cap!=VTD_Q35_CAP)) return false;
    /* Both profiles have NFR=0. Check CAP before selecting FRCD and
     * again after the two FSTS-bracketed copies. No overflow, other
     * pending error, nonzero index, PASID, AT or interrupt fault. */
    unsigned base=((cap>>24)&1023)*16;
    uint32_t status=out?2:0,words[4];
    for (unsigned pass=0;pass<2;pass++) {
        if (read32(8)!=(uint32_t)cap || read32(12)!=(uint32_t)(cap>>32) ||
            read32(0x34)!=status) return false;
        for (unsigned i=0;i<4;i++) {
            uint32_t value=read32(base+i*4);
            if (pass && value!=words[i]) return false;
            words[i]=value;
        }
        if (read32(0x34)!=status) return false;
    }
    if (read32(8)!=(uint32_t)cap || read32(12)!=(uint32_t)(cap>>32)) return false;
    if (!out) return !(words[3]>>31); /* Clean baseline. Invalid contents may persist. */
    if ((words[0]&4095) || (words[2]>>16) || (words[3]&0xbfffff00)!=0x80000000) return false;
    unsigned reason=words[3]&255;
    bool read=(words[3]>>30)&1;
    if (reason!=2 && reason!=(read?6:5)) return false;
    *out=(struct vtd_fault_page){((uint64_t)words[1]<<32)|words[0],(uint16_t)words[2],reason,read};
    return true;
}
