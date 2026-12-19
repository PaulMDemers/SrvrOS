#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SRVROS_AIR72_EVENTS_HOST_TEST
static bool masked(void);
static uint8_t inb(uint16_t port);
static uint16_t inw(uint16_t port);
static void outb(uint16_t port, uint8_t value);
static void outw(uint16_t port, uint16_t value);
static void *pmm_phys_to_virt(uint64_t pa) { return (void *)(uintptr_t)pa; }
static bool vmm_virt_to_phys(uint64_t va, uint64_t *pa) { *pa = va; return true; }
#include "../kernel/src/arch/x86_64/air72_events.c"

enum fault {
    NORMAL, INTERRUPTS_ON, BAD_GSI, PIC_OPEN, APIC_OPEN, IN_SERVICE, ENTRY_TIMEOUT, EXIT_TIMEOUT,
    CLOCK_FAILURE, LOST_ROUTE, ACTIVE_CHANGE, EC_NO_REPLY, STALE_OUTPUT, CLOSED, ON_BATTERY,
    LID_PENDING, LID_STUCK, LID_CHANGED, FACS_CHANGED, WAKE_CHANGED, FIXED_CHANGED, REPAIR_FAILED,
    ARM_DROPPED, ARM_NEIGHBOR, ARM_PENDING, ARM_LOST, ARM_GPE_STUCK, ARM_CLEAR_RETRY, ARM_CLEAR_DROPPED, ARM_TIMEOUT, SLEEP_BUSY, SLEEP_DRIFT, SLEEP_TIMEOUT
};
static struct {
    enum fault fault;
    uint16_t control, fixed;
    uint8_t status[16], enables[16], facs[64], ec_address;
    unsigned requests, exits, repairs, commands, reads, toggles;
    bool address_expected, available, writing, need_value;
    unsigned writes, paired, ecss_reads;
    uint8_t wake;
    uint64_t time;
} m;

static struct acpi_table_info tables[8];
static unsigned count;
uint64_t acpi_table_count(void) { return count; }
const struct acpi_table_info *acpi_table_at(uint64_t i) { assert(i<count); return &tables[i]; }
void console_printf(const char *fmt, ...) { (void)fmt; }
static bool masked(void) { return m.fault != INTERRUPTS_ON; }
uint16_t irq_legacy_pic_mask(void) { return m.fault == PIC_OPEN ? 0xfdff : 0xffff; }
const struct acpi_interrupt_source_override *acpi_irq_override(uint8_t irq) {
    static const struct acpi_interrupt_source_override bad = {.present=true, .source=9, .gsi=4};
    assert(irq == 9);
    return m.fault == BAD_GSI ? &bad : NULL;
}
bool ioapic_read_gsi(uint32_t gsi, uint32_t *low, uint32_t *high) {
    assert(gsi == 9);
    *low = m.fault == APIC_OPEN ? 0 : 1u<<16;
    if (m.fault == IN_SERVICE) *low |= 1u<<14;
    *high = m.fault == LOST_ROUTE && m.requests ? 0x1000000 : 0;
    return true;
}
uint64_t timer_monotonic_us(void) { return m.time; }
bool timer_delay_us(uint64_t delay) {
    m.time += delay;
    assert(m.time <= 200000);
    return m.fault != CLOCK_FAILURE;
}
static uint16_t inw(uint16_t port) {
    assert(port==PM_CONTROL || port==PM_ENABLE);
    return port==PM_CONTROL ? m.control : m.fixed;
}
static uint8_t inb(uint16_t port) {
    if (port==EC_COMMAND_PORT) {
        if (m.fault==ARM_TIMEOUT && m.writes) return 2;
        return m.fault==STALE_OUTPUT || m.available;
    }
    if (port==EC_DATA) {
        assert(m.available && m.control==1);
        m.available=false;
        ++m.reads;
        if (m.ec_address==EC_SLEEP) {
            ++m.ecss_reads;
            return m.fault==SLEEP_BUSY || (m.fault==SLEEP_DRIFT && m.ecss_reads==2) ? 3 : 0;
        }
        if (m.ec_address==EC_LID) return m.fault==CLOSED ? 2 : m.fault==ON_BATTERY ? 1 : 3;
        if (m.enables[LID_BYTE]&1) {
            assert(m.wake&1);
            ++m.paired;
            if (m.fault==ARM_LOST) m.wake &= ~1u;
        }
        return (m.fault==WAKE_CHANGED && m.reads==3) ? 0x80 : m.wake;
    }
    assert(port>=GPE_STATUS && port<GPE_ENABLE+16);
    return port<GPE_ENABLE ? m.status[port-GPE_STATUS] : m.enables[port-GPE_ENABLE];
}
static void outb(uint16_t port, uint8_t value) {
    if (port==SMI_CMD) {
        if (value==ENABLE) {
            assert(!m.requests && !m.control);
            ++m.requests;
            if (m.fault==ENTRY_TIMEOUT || m.fault==CLOCK_FAILURE) return;
            m.control=1;
            m.fixed=POWER_BUTTON;
            if (m.fault==ACTIVE_CHANGE) m.enables[5]=2;
        } else {
            assert(value==DISABLE && m.requests==1 && !m.exits);
            ++m.exits;
            if (m.fault!=EXIT_TIMEOUT) m.control=0;
            if (m.fault==FACS_CHANGED) m.facs[12]=1;
            if (m.fault==FIXED_CHANGED) m.fixed=0x500;
        }
        return;
    }
    assert(m.control==1 && !m.exits);
    if (port==EC_COMMAND_PORT) {
        assert((value==0x80 || value==0x81) && !m.available && !m.address_expected && !m.need_value);
        m.writing=value==0x81;
        ++m.commands;
        m.address_expected=true;
    } else if (port==EC_DATA) {
        if (m.need_value) {
            assert(m.ec_address==EC_WAKE && m.writing && value==(m.wake^1));
            assert(!(m.enables[LID_BYTE]&1));
            ++m.writes;
            m.need_value=false;
            bool dropped = (value&1) ? m.fault==ARM_DROPPED :
                m.fault==ARM_CLEAR_DROPPED || (m.fault==ARM_CLEAR_RETRY && m.writes==2);
            if (!dropped) m.wake=value;
            if (m.fault==ARM_NEIGHBOR && m.writes==1) m.wake ^= 0x10;
            if (m.fault==ARM_PENDING && m.writes==1) m.status[LID_BYTE]|=1;
            return;
        }
        assert(m.address_expected && (value==EC_WAKE || (!m.writing && (value==EC_LID || value==EC_SLEEP))));
        m.address_expected=false;
        m.ec_address=value;
        m.need_value=m.writing;
        m.available=!m.writing && m.fault!=EC_NO_REPLY &&
            !(value==EC_SLEEP && m.fault==SLEEP_TIMEOUT);
    } else {
        assert(port==GPE_ENABLE+LID_BYTE);
        assert(value==(m.enables[LID_BYTE]^1));
        ++m.toggles;
        if (m.fault!=LID_STUCK && !(m.fault==ARM_GPE_STUCK && m.writes)) m.enables[LID_BYTE]=value;
        if (m.fault==LID_CHANGED) m.enables[LID_BYTE]|=4;
    }
}
static void outw(uint16_t port, uint16_t value) {
    assert(port==PM_ENABLE && value==0 && m.exits && !m.control && m.fixed==POWER_BUTTON);
    ++m.repairs;
    if (m.fault!=REPAIR_FAILED) m.fixed=value;
}
static void reset(enum fault fault) {
    memset(&m,0,sizeof m);
    m.fault=fault;
    m.wake=0x81;
    memcpy(m.facs, "FACS", 4);
    m.facs[4]=64;
    m.facs[32]=1;
    m.enables[LID_BYTE]=0x80;
    m.enables[0]=0x40;
    if (fault==LID_PENDING) m.status[LID_BYTE]=1;
}
static void arm_reset(enum fault fault) {
    reset(fault);
    m.wake=0xa4;
    m.enables[0]=0;
    m.enables[12]=0x40;
    m.enables[14]=4;
}
static void arm_tests(void) {
    arm_reset(NORMAL);
    assert(roundtrip(m.facs, true, false) && m.writes==4 && m.wake==0xa4 && m.paired==2);
    assert(m.toggles==6 && m.enables[14]==4 && m.exits==1 && m.repairs==1);
    arm_reset(NORMAL);
    m.wake|=1;
    assert(!roundtrip(m.facs, true, false) && m.writes==0 && m.wake==0xa5);
    arm_reset(NORMAL);
    m.enables[5]=4;
    assert(!roundtrip(m.facs, true, false) && !m.writes);
    for (enum fault f=ARM_DROPPED; f<=ARM_TIMEOUT; ++f) {
        arm_reset(f);
        assert(!roundtrip(m.facs, true, false) && m.exits==1 && !m.control && m.enables[14]==4);
        if (f==ARM_CLEAR_RETRY || f==ARM_CLEAR_DROPPED) assert(m.writes==3);
        else assert(m.writes>0 && m.writes<=2);
        if (f==ARM_NEIGHBOR) assert(m.wake==0xb4);
        else if (f==ARM_CLEAR_DROPPED || f==ARM_TIMEOUT) assert(m.wake==0xa5);
        else assert(m.wake==0xa4);
        if (f==ARM_TIMEOUT) assert(m.writes==1 && m.time>=20000);
    }
    arm_reset(NORMAL);
    assert(roundtrip(m.facs, true, true) && m.ecss_reads==2 && m.writes==4 && m.wake==0xa4);
    for (enum fault f=SLEEP_BUSY; f<=SLEEP_TIMEOUT; ++f) {
        arm_reset(f);
        assert(!roundtrip(m.facs, true, true) && !m.control && m.exits==1 && m.repairs==1);
        assert(m.wake==0xa4 && m.writes==(f==SLEEP_DRIFT?4u:0u));
        if (f==SLEEP_TIMEOUT) assert(m.time>=20000);
    }
    puts("air72-ecss: PASS idle, nonzero entry, changed state and read timeout with ACPI rollback");
    puts("air72-arm: PASS two paired cycles, inherited enables, neighboring flags, stale and timed out writes");
}
static void capture(const char *dir) {
    for (unsigned i=0; i<8; ++i) {
        char path[1024];
        snprintf(path,sizeof path,"%s/SSDT%u",dir,i+1);
        FILE *f=fopen(path,"rb");
        assert(f && !fseek(f,0,SEEK_END));
        long size=ftell(f);
        assert(size>=36 && size<=65536);
        rewind(f);
        uint8_t *b=malloc(size);
        assert(b && fread(b,1,size,f)==(size_t)size);
        fclose(f);
        tables[i]=(struct acpi_table_info){.signature="SSDT", .physical_address=(uintptr_t)b, .length=size};
        count++;
    }
    assert(air_tables());
    for (unsigned i=0; i<8; ++i) {
        uint8_t *b=pmm_phys_to_virt(tables[i].physical_address);
        b[12]^=1;
        assert(!air_tables());
        b[12]^=1;
    }
    struct acpi_table_info last=tables[7];
    tables[7]=tables[0];
    assert(!air_tables());
    tables[7]=last;
    count--;
    assert(!air_tables());
    for (unsigned i=0; i<8; ++i) free(pmm_phys_to_virt(tables[i].physical_address));
    puts("Air7,2 static AML set and changed, missing and duplicate tables verified");
}
int main(int argc, char **argv) {
    reset(NORMAL);
    assert(!air72_event_check(m.facs, false, false));
    assert(!m.requests);
    assert(roundtrip(m.facs, false, false));
    assert(m.requests==1 && m.exits==1 && m.repairs==1 && m.commands==4 && m.reads==4);
    assert(!m.control && !m.fixed && m.toggles==2 && m.enables[LID_BYTE]==0x80 && m.enables[0]==0x40);
    reset(NORMAL);
    m.fixed=POWER_BUTTON;
    assert(roundtrip(m.facs, false, false) && !m.repairs && m.fixed==POWER_BUTTON);
    for (enum fault f=INTERRUPTS_ON; f<=REPAIR_FAILED; ++f) {
        reset(f);
        assert(!roundtrip(m.facs, false, false));
        assert(m.requests==m.exits);
        if (f<=IN_SERVICE || f==STALE_OUTPUT || f==LID_PENDING) assert(!m.requests);
        else assert(m.requests==1);
        if (f==LID_CHANGED) assert(m.enables[LID_BYTE]==0x84);
        if (f==EC_NO_REPLY) assert(m.commands==1 && !m.reads && !m.toggles);
        if (f==EXIT_TIMEOUT || f==FIXED_CHANGED || f==LOST_ROUTE) assert(!m.repairs);
        if (f==ENTRY_TIMEOUT || f==CLOCK_FAILURE || f==ACTIVE_CHANGE) assert(!m.commands);
    }
    for (unsigned i=0; i<8; ++i) {
        reset(NORMAL);
        if (i==0) m.enables[EC_BYTE]=0x40;
        if (i==1) m.enables[LID_BYTE]=1;
        if (i==2) m.facs[16]=2;
        if (i==3) m.status[0]=0x40;
        if (i==4) m.control=1;
        if (i==5) m.facs[24]=1;
        if (i==6) m.facs[36]=1;
        if (i==7) m.facs[0]=0;
        assert(!roundtrip(m.facs, false, false) && !m.requests);
    }
    arm_tests();
    if (argc==2) capture(argv[1]);
    puts("air72-events: PASS masked mode, read-only EC, lid enable rollback and fault injection");
}
