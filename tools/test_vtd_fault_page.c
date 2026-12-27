/* Synthetic Pro registers only. No PCIe or remapper access. */
#include <assert.h>
#include <stddef.h>
#include "../kernel/diagnostics/vtd_fault_page.h"
#include "pro112_d11_address.h"

static uint32_t regs[0x210/4];
static unsigned calls,change;

static uint32_t sample(unsigned off) {
    assert(off==8 || off==12 || off==0x34 || (off>=0x200 && off<0x210 && !(off&3)));
    return regs[off/4]^(++calls==change);
}

static bool observe(struct vtd_fault_page *fault) {
    calls=0;
    return vtd_fault_sample(sample,VTD_PRO112_CAP,fault);
}

static void test(bool read) {
    struct vtd_fault_page fault;
    uint32_t *record=&regs[0x200/4],*status=&regs[0x34/4];
    *status=record[3]=0;
    assert(observe(NULL) && !observe(&fault));
    record[3]=read?0xc0000006:0x80000005;
    assert(!observe(NULL) && !observe(&fault));
    *status=2;
    record[0]=read?0xc1019000:0x407f000;
    record[1]=0;
    record[2]=0x200;
    assert(!observe(NULL) && observe(&fault) && calls==18);
    assert(fault.read==read && fault.reason==(read?6:5) && fault.source==0x200);
    uint64_t predicted=read?predicted_iova(0x036c0851,0xc1019000,0x80000000,4096):
                            predicted_iova(2048,0x407f800,0x80000000,2048);
    assert(fault.page==(predicted&~UINT64_C(4095)));
    if (!read) assert(fault.page!=predicted); /* Slots 254 and 255 share the page. */
    for (change=1;change<=18;change++) assert(!observe(&fault));
    change=0;
    for (unsigned bit=0;bit<32;bit++) {
        *status=2^(1u<<bit);
        assert(!observe(&fault));
    }
    *status=2;
    for (unsigned bit=0;bit<128;bit++) {
        record[bit/32]^=1u<<(bit%32);
        if (read && bit==98) assert(observe(&fault) && fault.reason==2);
        else if (bit<12 || bit>=80) assert(!observe(&fault));
        else {
            assert(observe(&fault));
            if (bit<64) assert(fault.page==((uint64_t)record[0]|((uint64_t)record[1]<<32)));
            else assert(fault.source==record[2] && fault.source!=0x200);
        }
        record[bit/32]^=1u<<(bit%32);
    }
}

int main(void) {
    regs[2]=(uint32_t)VTD_PRO112_CAP;
    regs[3]=VTD_PRO112_CAP>>32;
    assert(!vtd_fault_sample(sample,VTD_PRO112_CAP^1,NULL) && !calls);
    assert(!vtd_fault_sample(sample,VTD_Q35_CAP,NULL) && calls==1);
    test(true);
    test(false);
}
