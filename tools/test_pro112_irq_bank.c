/* Exercise the private reader on a mock aperture with exact offset checks. */
#include <assert.h>
#include <stdio.h>
#define SRVROS_LAPIC_HOST_TEST
#define SRVROS_PRO112_IRQQUIET
#include "../kernel/src/arch/x86_64/lapic.c"

static unsigned reads;
uint32_t lapic_test_read(unsigned offset) {
    reads++;
    return offset;
}

int main(void) {
    struct pro112_bank b;
    assert(!pro112_irq_bank(1,&b));
    lapic=&reads;
    assert(!pro112_irq_bank(1,NULL) && !pro112_irq_bank(0,&b) && !pro112_irq_bank(8,&b));
    assert(!reads);
    for (unsigned i=1;i<=7;i++) {
        assert(pro112_irq_bank(i,&b));
        assert(b.isr==0x100+16*i && b.irr==0x200+16*i && b.tmr==0x180+16*i);
    }
    assert(reads==21);
    puts("PASS all seven xAPIC bank offsets, no reserved bank reads");
}
