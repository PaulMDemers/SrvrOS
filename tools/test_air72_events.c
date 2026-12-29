#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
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
    ARM_DROPPED, ARM_NEIGHBOR, ARM_PENDING, ARM_LOST, ARM_GPE_STUCK, ARM_CLEAR_RETRY, ARM_CLEAR_DROPPED, ARM_TIMEOUT, SLEEP_BUSY, SLEEP_DRIFT, SLEEP_TIMEOUT,
    CONNECT_DRIFT, CONNECT_DROP, CONNECT_TIMEOUT, CONNECT_WAKE, CONNECT_LID, CONNECT_READ_TIMEOUT,
    NO_CLOSE, NO_OPEN, NO_SIGNAL, LID_EARLY, LID_LATE_EARLY, LID_BOUNCE, LID_FAST,
    LID_NO_AC, LID_NO_SCREEN, LID_DROP_ARM, LID_DROP_CLEAR, LID_NO_GPE, LID_BAD_STATUS, LID_DELAYED, LID_QUERY, LID_REBOUND, LID_SNAPSHOT_DRIFT,
    WAKE_DROP_OTHER, WAKE_DROP_NEIGHBOR, WAKE_DROP_LID, WAKE_STUCK, WAKE_AGAIN, WAKE_BUTTON,
    WAKE_DRIFT, WAKE_GPE, WAKE_SCI, WAKE_TIMER, WAKE_ENABLE, WAKE_CONTROL,
    WAKE_RESTORE_OTHER, WAKE_RESTORE_NEIGHBOR, WAKE_LID_CHANGE, WAKE_LOST_AC,
    CT_DECODE, CT_PAD28, CT_PAD46, CT_SCREEN, CT_PAD_DROP, CT_DELAY, CT_EARLY, CT_BUTTON, CT_DROP, CT_REJECT,
    CT_EDGE, CT_CLEAR_RETRY, CT_CLEAR_DROP, CT_FOREIGN, CT_NEIGHBOR, CT_PAD_LOST, CT_TIMEOUT, SAMPLE_SCI, SAMPLE_READ, RETAINED_SCI
};
static struct {
    enum fault fault;
    uint16_t control, fixed;
    uint8_t status[16], enables[16], facs[64], ec_address;
    unsigned requests, exits, repairs, commands, reads, toggles;
    unsigned sci_writes;
    uint32_t sci_low, sci_high;
    bool route_changed, refuse_route, stale_route;
    bool address_expected, available, writing, need_value;
    unsigned writes, paired, ecss_reads, ecss_writes;
    uint8_t ecss;
    uint8_t wake;
    uint64_t time;
    bool prompt;
    unsigned samples;
    bool route, sources;
    uint16_t pm1;
    unsigned acks, intervals, pad_writes, prepare, clear, visits;
    uint8_t pad28, pad46;
    bool controller, returning;
    unsigned transient, control_writes, stopped;
    unsigned notice_at, queries, watch, total, notified;
    uint8_t query_code;
    bool query_answer, repeat, timeout, no_ac, button, stale;
    unsigned window_reads, sci_at, early_polls, early_fields, pad_fault;
    uint8_t bad_address, bad_value, extra_status;
    bool retained, early, vanish, inherit_wak;
    const char *phase, *reason;
    uint64_t observed;
} m;

static struct acpi_table_info tables[8];
static unsigned count;
uint64_t acpi_table_count(void) { return count; }
const struct acpi_table_info *acpi_table_at(uint64_t i) { assert(i<count); return &tables[i]; }
void console_printf(const char *fmt, ...) {
    if (strstr(fmt,"air72-notice:") || strstr(fmt,"air72-watch:")) {
        va_list ap;
        va_start(ap,fmt);
        if (strstr(fmt,"air72-notice: phase=")) {
            assert(!strcmp(fmt,"air72-notice: phase=before-fields retained=1 code=%x\n"));
            assert(m.early && !m.total && !m.notified++ && va_arg(ap,uint64_t)==m.query_code);
        } else {
            assert(va_arg(ap,uint64_t)==m.notice_at);
            assert(va_arg(ap,uint64_t)==(m.early ? 0 : m.query_code));
            if (strstr(fmt,"air72-watch:")) {
                assert(!m.watch++ && va_arg(ap,uint64_t)==25);
            } else assert(!m.early && !m.notified++);
        }
        va_end(ap);
        return;
    }
    if (!strstr(fmt,"air72-source-stop:")) return;
    assert(!m.reason && m.sources);
    va_list ap;
    va_start(ap,fmt);
    if (strstr(fmt,"phase=")) {
        m.phase=va_arg(ap,const char *);
        m.retained=va_arg(ap,uint64_t);
    } else m.stopped=va_arg(ap,uint64_t);
    m.reason=va_arg(ap,const char *);
    m.observed=va_arg(ap,uint64_t);
    va_end(ap);
}
void console_write(const char *s) {
    assert(strstr(s,"CLOSE THE LID NOW") && m.writes==4 && m.toggles==6 && !(m.wake&1));
    m.prompt=true;
}
bool console_sync(void) { return m.controller ? m.fault!=CT_SCREEN : m.prompt && m.fault!=LID_NO_SCREEN; }
uint32_t s3_read_status(uint32_t ports) {
    if(m.sources) {
        assert(ports==S3_STATUS_AIR72 && m.control && !m.prompt);
        if (m.writes==3 && !m.intervals && ++m.window_reads==1 && m.inherit_wak) m.pm1|=0x8000;
        return ((uint32_t)m.status[LID_BYTE]<<16)|m.pm1;
    }
    assert(ports==((0x188eu<<16)|0x1800u) && (m.prompt || (m.route && !m.samples && m.writes==4)));
    /* A pre-existing WAK_STS on the Air remains set at both samples. */
    return m.fault==LID_BAD_STATUS ? 0xffffff : ((uint32_t)m.status[LID_BYTE]<<16)|(m.route?0x8001:0x100);
}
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
    if (m.route_changed) *low |= m.sci_low;
    *high = m.fault == LOST_ROUTE && m.requests ? 0x1000000 : (m.route_changed ? m.sci_high : 0);
    return true;
}
bool ioapic_restore_masked_gsi(uint32_t gsi,uint32_t low,uint32_t high) {
    assert(gsi==9 && low==0x10000 && !high && m.route_changed && !m.sci_writes++);
    assert(masked() && m.control==1 && m.fixed==POWER_BUTTON);
    if(m.refuse_route)return false;
    if(!m.stale_route)m.route_changed=false;
    return true;
}
uint64_t timer_monotonic_us(void) { return m.time; }
bool timer_delay_us(uint64_t delay) {
    m.time += delay;
    assert(m.time <= (m.prompt ? 80000000 : m.notice_at ? 700000 : m.sources ? 500000 : 200000));
    if (delay==100000 && m.controller) {
        assert(m.pad46==4 && !m.ecss && m.intervals==25);
        if (m.fault==CT_DELAY) return false;
        if (m.fault==CT_EARLY) m.time--;
        if (m.fault==CT_BUTTON) m.pm1|=POWER_BUTTON;
    }
    if(m.sources && delay==10000) {
        assert((m.wake&1) && m.fixed==POWER_BUTTON && m.enables[14]==1 && !m.enables[12]);
        ++m.total;
        if(++m.intervals==12) {
            if(m.fault==WAKE_AGAIN)m.pm1|=0x8000;
            if(m.fault==WAKE_BUTTON)m.pm1|=0x100;
            if(m.fault==WAKE_GPE)m.status[14]|=1;
            if(m.fault==WAKE_DRIFT)m.enables[14]|=0x10;
            if(m.fault==WAKE_TIMER)return false;
            if(m.fault==WAKE_ENABLE)m.enables[9]|=0x40;
            if(m.fault==WAKE_CONTROL)m.fixed=0;
        }
    }
    if (m.prompt && delay==20000) {
        ++m.samples;
        if (m.fault==LID_DELAYED && m.samples==110) m.status[LID_BYTE]|=1;
        if (m.fault==LID_QUERY && m.samples==90) m.status[EC_BYTE]|=0x40;
        if ((m.fault==LID_EARLY && m.samples==5) || (m.fault==LID_LATE_EARLY && m.samples==24) ||
            (m.samples==90 && m.fault!=NO_SIGNAL && m.fault!=LID_DELAYED && m.fault!=LID_QUERY && m.fault!=NO_CLOSE && m.fault!=NO_OPEN &&
             m.fault!=LID_FAST && m.enables[LID_BYTE]&1) || (m.samples==17 && m.fault==LID_FAST))
            m.status[LID_BYTE]|=1;
    }
    return m.fault != CLOCK_FAILURE;
}
static uint16_t inw(uint16_t port) {
    assert(port==PM_CONTROL || port==PM_ENABLE);
    return port==PM_CONTROL ? m.control : m.fixed;
}
static uint8_t inb(uint16_t port) {
    if (port==PAD28 || port==PAD46) {
        /* Retained entry verifies the pads around the early query and on
         * rollback, including a poisoned transport that forbids disarm. */
        bool before_fields=!m.intervals && m.writes==3 && m.window_reads && m.fixed==POWER_BUTTON;
        bool rolled_back=((m.retained && m.phase) || m.stopped) && !m.fixed &&
            (m.writes==4 || (m.writes==3 && (m.timeout || m.stale)));
        assert(m.controller && m.control && (m.intervals==25 || (!m.requests && !m.pad_writes &&
               ((!m.intervals && !m.writes) || before_fields || rolled_back))));
        if (before_fields && port==PAD46 && m.pad_fault==m.queries+1) return 4;
        return port==PAD28 ? m.pad28 : m.pad46;
    }
    if (port==EC_COMMAND_PORT && m.fault==CT_TIMEOUT && m.prepare) return 2;
    if (port==EC_COMMAND_PORT) {
        if (m.transient) { --m.transient; return 2; }
        if ((m.fault==RETAINED_SCI || (m.sci_at && m.window_reads==m.sci_at)) &&
            (!m.queries || (m.repeat && !m.notice_at))) {
            if (!m.queries && m.writes==3 && m.window_reads>=2) {
                if (!m.early_polls++) return EC_SCI | m.extra_status;
                if (m.vanish) return m.available;
                if (m.stale) return EC_SCI | 1;
            }
            return EC_SCI | m.available;
        }
        if (m.notice_at && m.intervals==m.notice_at && (!m.queries || m.repeat) && m.enables[14]==1)
            return EC_SCI | m.available | m.stale;
        if ((m.fault==ARM_TIMEOUT && m.writes) || (m.fault==CONNECT_TIMEOUT && m.ecss_writes)) return 2;
        if (m.fault==SAMPLE_SCI && m.intervals==15 && (m.enables[14]&1))return 0x20|m.available;
        if(m.fault==WAKE_SCI && m.intervals>=12)return 0x20|m.available;
        if(m.fault==LID_QUERY && m.samples>=90) return 0x20|m.available;
        return m.fault==STALE_OUTPUT || m.available;
    }
    if (port==EC_DATA) {
        assert(m.available && m.control==1);
        m.available=false;
        if (m.query_answer) {
            m.query_answer=false;
            if (m.button) m.pm1|=POWER_BUTTON;
            return m.query_code;
        }
        ++m.reads;
        if (m.early && !m.total && !m.enables[LID_BYTE])
            m.early_fields |= m.ec_address==EC_SLEEP ? 1 : m.ec_address==EC_LID ? 2 : 4;
        if (m.bad_address && (m.window_reads==2 || m.early) && m.ec_address==m.bad_address) {
            m.bad_address=0;
            return m.bad_value;
        }
        if (m.queries && m.no_ac && m.ec_address==EC_LID) return 1;
        if (m.ec_address==EC_SLEEP) {
            ++m.ecss_reads;
            if (m.fault==CONNECT_DRIFT && m.ecss_reads==2) return 0;
            return m.fault==SLEEP_BUSY || (m.fault==SLEEP_DRIFT && m.ecss_reads==2) ? 3 : m.ecss;
        }
        if(m.ec_address==EC_LID && m.intervals>=12) {
            if(m.fault==SAMPLE_READ && m.intervals==15 && (m.enables[14]&1))return 255;
            if(m.fault==WAKE_LID_CHANGE)return 2;
            if(m.fault==WAKE_LOST_AC)return 1;
        }
        if (m.ec_address==EC_LID && m.fault==CONNECT_LID && m.ecss_reads) return 2;
        if (m.ec_address==EC_LID && m.prompt) {
            if (m.fault==LID_REBOUND && m.samples>=100 && m.samples<=105) return 2;
            if (m.fault==LID_NO_AC && m.samples==29) return 0;
            if (m.fault==NO_CLOSE || m.samples<10 || (m.fault==LID_BOUNCE && m.samples==12)) return 3;
            return m.fault==NO_OPEN || m.samples<(m.fault==LID_FAST?17u:90u) ? 2 : 3;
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
    if (m.fault==LID_SNAPSHOT_DRIFT && m.samples==94 && port==GPE_STATUS+LID_BYTE) return 0;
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
    if (port==PAD46) {
        assert(m.controller && m.intervals==25);
        if (m.returning) assert(!m.ecss && !(m.wake&1) && !(m.enables[LID_BYTE]&1));
        else assert(m.enables[LID_BYTE]==1 && !m.enables[12]);
        assert(!m.pad28 && ((value==4 && !m.pad46) || (!value && m.pad46==4)));
        ++m.pad_writes;
        if ((value && m.fault!=CT_PAD_DROP) || (!value && m.fault!=CT_PAD_LOST)) m.pad46=value;
        return;
    }
    if (port==EC_COMMAND_PORT) {
        if (value==0x84) {
            assert(m.controller && !m.queries++ && masked() && m.writes==3 && !m.pad_writes);
            assert(!m.available && !m.address_expected && !m.need_value && !m.pad46 && !m.ecss);
            assert(m.wake==0xa5 && m.fixed==POWER_BUTTON && !pack(m.enables) && m.pm1==1);
            m.early=!m.total;
            if (m.early) {
                assert(!m.requests && !m.intervals && !pack(m.enables+8) && m.early_polls>=2);
                assert(!m.vanish && !m.stale && !m.extra_status && !m.acks);
            } else {
                assert(m.notice_at && m.intervals==m.notice_at && pack(m.enables+8)==0x0001000000000000ull);
            }
            m.query_answer=true;
            m.available=!m.timeout;
            m.intervals=0;
            return;
        }
        assert((value==0x80 || value==0x81) && !m.available && !m.address_expected && !m.need_value);
        m.writing=value==0x81;
        ++m.commands;
        m.address_expected=true;
    } else if (port==EC_DATA) {
        if (m.need_value) {
            if (m.ec_address==EC_SLEEP) {
                if (m.returning) {
                    assert((m.ecss==3 || (m.ecss==5 && !(m.wake&1))) && !value && !m.ecss_writes++);
                    m.need_value=false;
                    if (m.fault!=CONNECT_DROP) m.ecss=0;
                    return;
                }
                if (m.controller && m.writes==3) {
                    assert(m.writing && m.intervals==25 && m.time>=350000 && m.wake==0xa5);
                    assert(m.enables[LID_BYTE]==1 && !m.enables[12] && (m.pad46 & 4));
                    if (value) {
                        assert(value==3 && !m.ecss && !m.prepare && m.pad46==4);
                        m.prepare++;
                        if (m.fault!=CT_DROP) m.ecss=3;
                    } else {
                        assert(m.prepare==1 && m.ecss==3 && m.clear<2);
                        ++m.clear;
                        if (m.fault!=CT_CLEAR_DROP && (m.fault!=CT_CLEAR_RETRY || m.clear==2)) m.ecss=0;
                    }
                    m.need_value=false;
                    return;
                }
                assert(m.writing && !value && m.ecss==5 && m.ecss_reads==2 && !m.ecss_writes);
                assert(!m.writes && !m.toggles && !(m.enables[LID_BYTE]&1));
                ++m.ecss_writes;
                m.need_value=false;
                if (m.fault!=CONNECT_DROP) m.ecss=0;
                if (m.fault==CONNECT_WAKE) m.wake^=2;
                return;
            }
            assert(m.ec_address==EC_WAKE && m.writing && value==(m.wake^1));
            assert(!(m.enables[LID_BYTE]&1));
            ++m.writes;
            m.need_value=false;
            bool dropped = (value&1) ? m.fault==ARM_DROPPED :
                m.fault==ARM_CLEAR_DROPPED || (m.fault==ARM_CLEAR_RETRY && m.writes==2);
            if (m.prompt && ((m.writes==5 && m.fault==LID_DROP_ARM) ||
                             (m.writes==6 && m.fault==LID_DROP_CLEAR))) dropped=true;
            if (!dropped) m.wake=value;
            if (m.fault==ARM_NEIGHBOR && m.writes==1) m.wake ^= 0x10;
            if (m.fault==ARM_PENDING && m.writes==1) m.status[LID_BYTE]|=1;
            return;
        }
        assert(m.address_expected && (value==EC_WAKE || value==EC_SLEEP || (!m.writing && value==EC_LID)));
        m.address_expected=false;
        m.ec_address=value;
        m.need_value=m.writing;
        m.available=!m.writing && m.fault!=EC_NO_REPLY &&
            !(value==EC_SLEEP && (m.fault==SLEEP_TIMEOUT || (m.fault==CONNECT_READ_TIMEOUT && m.ecss_writes)));
    } else {
        if(m.sources && (m.returning || m.writes==3)) {
            unsigned i=port-GPE_ENABLE;
            assert(i==12 || i==14);
            if (m.early && i==LID_BYTE && value==1) assert(m.early_fields==7 && !m.total);
            uint8_t delta=m.enables[i]^value;
            assert((i==12 && delta==0x40) || (i==14 && (delta==1 || delta==4)));
            if((m.fault==WAKE_DROP_OTHER && i==12 && !value) ||
               (m.fault==WAKE_DROP_NEIGHBOR && i==14 && !value && delta==4) ||
               (m.fault==WAKE_DROP_LID && i==14 && value==1) ||
               (m.fault==WAKE_RESTORE_OTHER && i==12 && value==0x40) ||
               (m.fault==WAKE_RESTORE_NEIGHBOR && i==14 && value==4))return;
            m.enables[i]=value;
            return;
        }
        assert(port==GPE_ENABLE+LID_BYTE);
        assert(value==(m.enables[LID_BYTE]^1));
        ++m.toggles;
        if (m.prompt && m.fault==LID_NO_GPE) return;
        if (m.fault!=LID_STUCK && !(m.fault==ARM_GPE_STUCK && m.writes)) m.enables[LID_BYTE]=value;
        if (m.fault==LID_CHANGED) m.enables[LID_BYTE]|=4;
    }
}
static void outw(uint16_t port, uint16_t value) {
    if (port==PM_CONTROL) {
        assert(m.returning && value==1 && !(m.control&~0x1c01u) && !m.control_writes++);
        if (m.fault!=ENTRY_TIMEOUT) m.control=value;
        return;
    }
    if(port==PM_STATUS) {
        if (m.returning) {
            assert(m.sources && !m.acks++ && value && value==(m.pm1&0x8100));
            assert(!m.pad46 && !pack(m.enables) && !pack(m.enables+8));
            if (m.fault!=WAKE_STUCK) m.pm1&=~value;
            return;
        }
        assert(m.sources && value==0x8000 && m.pm1==0x8001 && m.control==1 && m.fixed==POWER_BUTTON);
        assert(!m.acks && m.writes==3 && (m.wake&1) && !pack(m.enables) && !pack(m.enables+8));
        m.acks++;
        if(m.fault!=WAKE_STUCK)m.pm1&=~value;
        return;
    }
    if (!m.returning && port==PM_ENABLE && m.control && !m.requests && m.controller) {
        assert(!m.exits && !pack(m.enables) && !pack(m.enables+8));
        assert((value==POWER_BUTTON && !m.fixed) || (!value && m.fixed==POWER_BUTTON));
        if (m.fault!=REPAIR_FAILED)m.fixed=value;
        return;
    }
    if (m.returning && port==PM_ENABLE && !value) {
        assert(m.control==1 && m.fixed==POWER_BUTTON && !pack(m.enables) && !pack(m.enables+8));
        if (m.fault!=REPAIR_FAILED) m.fixed=0;
        return;
    }
    if (m.returning) {
        assert(port==PM_ENABLE && value==POWER_BUTTON && !m.fixed && !(m.pm1&0x8100));
        assert(!pack(m.enables) && !pack(m.enables+8) && !m.repairs++);
        if (m.fault!=REPAIR_FAILED) m.fixed=value;
        if (m.fault==WAKE_AGAIN) m.pm1|=POWER_BUTTON;
        if (m.fault==WAKE_DRIFT) m.enables[6]=1;
        return;
    }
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
static bool decoded(void);
static void wake_reset(enum fault fault) {
    arm_reset(fault);
    m.control=1; m.fixed=POWER_BUTTON; m.controller=m.returning=m.sources=true;
    m.intervals=25; m.ecss=3; m.wake=0xa5; m.pad46=4;
    m.enables[12]=0; m.enables[14]=1;
    m.pm1=0x8101;
}
static void wake_cleanup_tests(void) {
    struct air72_controller owner={.decoded=decoded};
    struct snapshot runtime={.fixed=POWER_BUTTON,.gpe={[12]=0x40,[14]=4}};
    struct snapshot isolated={.fixed=POWER_BUTTON,.gpe={[14]=1}};
    const struct air72_sources sources={&isolated,&runtime,&owner};
    for (unsigned fault=0; fault<7; ++fault) {
        wake_reset(NORMAL);
        owner.unsafe=true;
        owner.resumed=false;
        runtime.pic=0xffff;
        runtime.low=1u<<16;
        assert(air72_wake_restore(&sources)==AIR72_CLEAN);
        if(fault==1)m.fault=APIC_OPEN;
        if(fault==2)m.fault=REPAIR_FAILED;
        if(fault==3)m.enables[12]=0x40;
        if(fault==4)m.fixed|=1;
        if(fault==5)m.pad46=4;
        if(fault==6)m.control=0;
        assert(air72_resume_sources(&sources)==!fault && owner.resumed==!fault && owner.unsafe==!!fault);
        if(!fault)assert(!m.fixed && m.control==1 && !air72_resume_sources(&sources));
    }
    owner=(struct air72_controller){.decoded=decoded};
    for (unsigned fault=0;fault<8;fault++) {
        wake_reset(NORMAL);
        owner=(struct air72_controller){.decoded=decoded,.unsafe=true};
        assert(air72_wake_restore(&sources)==AIR72_CLEAN);
        m.route_changed=true;
        m.sci_low=0x8029;
        m.refuse_route=fault==1;
        m.stale_route=fault==2;
        if(fault==3)m.fault=APIC_OPEN;
        if(fault==4)m.fault=IN_SERVICE;
        if(fault==5)m.fault=PIC_OPEN;
        if(fault==6)m.enables[9]=1;
        if(fault==7)m.fault=INTERRUPTS_ON;
        assert(air72_resume_sources(&sources)==!fault);
        assert(m.sci_writes==(fault<3) && owner.resumed==!fault && owner.unsafe==!!fault);
        assert(m.fixed==(fault ? POWER_BUTTON : 0));
    }
    owner=(struct air72_controller){.decoded=decoded};
    /* Revision 25 saw a masked GSI 9 with unrelated firmware payload
     * bits. Only the pre-sleep entry may be written back. */
    for (unsigned fault=0;fault<7;fault++) {
        wake_reset(NORMAL);
        owner=(struct air72_controller){.decoded=decoded,.unsafe=true};
        assert(air72_wake_restore(&sources)==AIR72_CLEAN);
        m.route_changed=true;
        m.sci_low=0x0fc1;
        m.sci_high=0x96dd0000;
        if(fault==1)m.sci_low|=1u<<12;
        if(fault==2)m.sci_low|=1u<<14;
        if(fault==3)m.fault=APIC_OPEN;
        if(fault==4)m.stale_route=true;
        if(fault==5)m.refuse_route=true;
        if(fault==6)m.sci_high=UINT32_MAX;
        assert(air72_resume_sources(&sources)==!fault);
        assert(m.sci_writes==(!fault || fault==4 || fault==5));
        assert(owner.resumed==!fault && owner.unsafe==!!fault);
        assert(m.fixed==(fault ? POWER_BUTTON : 0));
    }
    owner=(struct air72_controller){.decoded=decoded};
    for (unsigned bits=0; bits<128; bits++) {
        wake_reset(NORMAL);
        if (bits&1) m.ecss=0;
        if (bits&2) m.wake&=~1u;
        if (bits&4) m.pad46=0;
        if (bits&8) memcpy(m.enables,runtime.gpe,16);
        if (bits&16) m.pm1&=~0x8000;
        if (bits&32) m.pm1&=~POWER_BUTTON;
        if (bits&64) m.fixed=0;
        m.pm1|=0x400;
        m.status[7]=0x80;
        assert(air72_wake_restore(&sources)==AIR72_CLEAN);
        assert(!m.ecss && m.wake==0xa4 && !m.pad46 && m.pm1==0x401 && m.status[7]==0x80);
        assert(m.ecss_writes==!(bits&1) && m.writes==!(bits&2) && m.pad_writes==!(bits&4));
        assert(!pack(m.enables) && !pack(m.enables+8));
        assert(m.fixed==POWER_BUTTON && m.repairs==!!(bits&64));
    }
    for (unsigned b=0; b<256; b++) {
        wake_reset(NORMAL);m.pad46=b;
        enum air72_cleanup result=air72_wake_restore(&sources);
        assert((result==AIR72_CLEAN)==(b==0 || b==4));
        assert(m.pad_writes==(b==4) && m.pad46==(b==4 ? 0 : b));
        wake_reset(NORMAL);m.enables[14]=b;
        result=air72_wake_restore(&sources);
        assert((result==AIR72_CLEAN)==(b==0 || b==1 || b==4));
        if (result!=AIR72_CLEAN) assert(m.enables[14]==b && !m.acks);
    }
    const enum fault faults[]={INTERRUPTS_ON,CT_DECODE,CONNECT_DROP,CT_PAD_LOST,
        WAKE_DROP_OTHER,WAKE_DROP_NEIGHBOR,WAKE_STUCK};
    const enum air72_cleanup expected[]={AIR72_CONTEXT,AIR72_DECODE,AIR72_ECSS,AIR72_PADS,
        AIR72_MASKS,AIR72_MASKS,AIR72_STATUS};
    for (unsigned i=0;i<sizeof faults/sizeof *faults;i++) {
        wake_reset(faults[i]);
        if (i==4 || i==5) memcpy(m.enables,runtime.gpe,16);
        assert(air72_wake_restore(&sources)==expected[i]);
        assert(m.acks==(faults[i]==WAKE_STUCK));
    }
    for (unsigned i=0;i<16;i++) {
        for (unsigned bit=1;bit<=128;bit<<=1) {
            wake_reset(NORMAL);
            m.enables[i]=bit;
            bool known=(bit==runtime.gpe[i] || bit==isolated.gpe[i]);
            enum air72_cleanup rc=air72_wake_restore(&sources);
            assert((rc==AIR72_CLEAN)==known);
            assert(m.enables[i]==(known ? 0 : bit) && m.acks==known);
        }
    }
    for (unsigned fixed=0; fixed<=65535; fixed++) {
        wake_reset(NORMAL);m.fixed=fixed;
        enum air72_cleanup rc=air72_wake_restore(&sources);
        if (fixed && fixed!=POWER_BUTTON)
            assert(rc==AIR72_FIXED && m.fixed==fixed && !m.repairs && !m.acks);
        else assert(rc==AIR72_CLEAN && m.fixed==POWER_BUTTON && m.repairs==!fixed);
    }
    wake_reset(NORMAL);m.status[12]=0x40;m.status[14]=4;
    memcpy(m.enables,runtime.gpe,16);
    assert(air72_wake_restore(&sources)==AIR72_CLEAN && !m.enables[12] && !m.enables[14]);
    assert(m.acks==1 && m.status[12]==0x40 && m.status[14]==4);
    wake_reset(REPAIR_FAILED);m.fixed=0;
    assert(air72_wake_restore(&sources)==AIR72_FIXED && m.repairs==1);
    wake_reset(WAKE_AGAIN);m.fixed=0;
    assert(air72_wake_restore(&sources)==AIR72_STATUS && m.acks==1 && (m.pm1&POWER_BUTTON));
    wake_reset(WAKE_DRIFT);m.fixed=0;
    assert(air72_wake_restore(&sources)==AIR72_MASKS && m.enables[6]==1);
    puts("air72-handoff: PASS all 65536 fixed enables, 128 GPE bits, pending graphics, dropped rearm and fresh event");
    for (unsigned u=0;u<=65535;u++) {
        wake_reset(NORMAL);m.control=u;
        enum air72_cleanup rc=air72_wake_restore(&sources);
        if (u&~0x1c01u) assert(rc==AIR72_CONTROL && !m.commands && !m.control_writes);
        else assert(rc==AIR72_CLEAN && m.control==1 && m.control_writes==(u!=1));
    }
    wake_reset(ENTRY_TIMEOUT);m.control=0;
    assert(air72_wake_restore(&sources)==AIR72_SCI && !m.commands);
    wake_reset(NORMAL);runtime.gpe[0]=1;
    assert(air72_wake_restore(&sources)==AIR72_CONTEXT && !m.commands);
    runtime.gpe[0]=0;
    wake_reset(NORMAL);m.transient=500;
    assert(air72_wake_restore(&sources)==AIR72_CLEAN && m.time>=50000);
    wake_reset(NORMAL);m.transient=501;
    assert(air72_wake_restore(&sources)==AIR72_EC_BUSY && !m.commands);
    wake_reset(STALE_OUTPUT);
    assert(air72_wake_restore(&sources)==AIR72_EC_BUSY && !m.commands && !m.reads);
    wake_reset(EC_NO_REPLY);
    assert(air72_wake_restore(&sources)==AIR72_EC_READ && !m.ecss_writes);
    wake_reset(ARM_CLEAR_DROPPED);
    assert(air72_wake_restore(&sources)==AIR72_EWLO && m.writes==1);
    wake_reset(NORMAL);m.ecss=5;m.wake=0xa4;
    assert(air72_wake_restore(&sources)==AIR72_CLEAN && m.ecss_writes==1 && !m.writes);
    wake_reset(ON_BATTERY);m.ecss=5;m.wake=0xa4;
    assert(air72_wake_restore(&sources)==AIR72_ECSS && !m.ecss_writes);
    puts("air72-wake-control: PASS all 65536 control values, EC settling, guarded reconnect and distinct refusal signals");
    puts("air72-cleanup: PASS retained and reset fields, foreign bytes, lost writes and selective PM1 acknowledgement");
}
static void source_tests(void) {
    wake_cleanup_tests();
    for (unsigned i=0;i<=255;i++) {
        arm_reset(NORMAL);
        m.control=1; m.returning=true; m.ecss=i; m.wake=0xa5;
        assert((air72_wake_disarm()==AIR72_CLEAN)==(i==0 || i==3));
        assert(m.ecss_writes==(i==3) && m.writes==(i==0 || i==3));
        assert(m.wake==((i==0 || i==3)?0xa4:0xa5));
    }
    arm_reset(CONNECT_DROP); m.returning=true; m.control=1; m.ecss=3;
    assert(air72_wake_disarm()==AIR72_ECSS && m.ecss_writes==1 && !m.writes);
    arm_reset(NORMAL);
    assert(air72_wake_disarm()==AIR72_CONTROL && !m.commands);
    puts("air72-disarm: PASS all EC sleep bytes, neighboring wake bits, dropped clear and SCI refusal");
    for(unsigned i=0;i<65536;i++) {
        arm_reset(NORMAL);
        m.sources=true;
        m.pm1=i;
        m.ecss=5;
        bool ok=roundtrip(m.facs,AIR72_WAKE);
        assert(ok==(i==1 || i==0x8001));
        assert(m.acks==(i==0x8001) && m.pm1==(i==0x8001?1:i));
        if (ok) assert(!m.reason);
        else assert(m.phase && !strcmp(m.phase,"initial") && !strcmp(m.reason,"status") &&
                    m.observed==i && !m.retained);
        assert(m.intervals==(ok?25:0) && m.wake==0xa4 && !m.control && !m.fixed);
        assert(m.enables[12]==0x40 && m.enables[14]==4 && !m.prompt && !m.ecss);
    }
    for(enum fault f=WAKE_DROP_OTHER;f<=WAKE_LOST_AC;f++) {
        arm_reset(f);
        m.sources=true;
        m.pm1=0x8001;
        assert(!roundtrip(m.facs,AIR72_WAKE) && m.exits==1 && !m.control && m.wake==0xa4);
        assert(m.acks==(f!=WAKE_DROP_OTHER && f!=WAKE_DROP_NEIGHBOR));
        assert(m.enables[12]==(f==WAKE_RESTORE_OTHER?0:0x40));
        assert(m.enables[14]==(f==WAKE_RESTORE_NEIGHBOR?0:f==WAKE_DRIFT?0x14:4));
        if(f==WAKE_LID_CHANGE || f==WAKE_LOST_AC)assert(m.intervals==12);
        assert(m.enables[9]==(f==WAKE_ENABLE?0x40:0));
        if (f==WAKE_DROP_OTHER) assert(!strcmp(m.phase,"mask-other") && m.observed==0xc40);
        if (f==WAKE_DROP_NEIGHBOR) assert(!strcmp(m.phase,"mask-lid") && m.observed==0xe04);
        if (f==WAKE_STUCK) assert(!strcmp(m.phase,"after-ack") && m.observed==0x8001);
        if (f==WAKE_DROP_LID) assert(!strcmp(m.phase,"after-enable") && m.observed==0xe00);
        if (f>=WAKE_AGAIN && f<=WAKE_CONTROL) assert(m.stopped==12 && !m.phase);
        if (f==WAKE_TIMER) assert(!strcmp(m.reason,"clock"));
        if (f==WAKE_LOST_AC) assert(!strcmp(m.reason,"lid-ac") && m.observed==1);
        if (f==WAKE_GPE) assert(!strcmp(m.reason,"status") && m.observed==0x10001);
        if (f==WAKE_ENABLE) assert(!strcmp(m.reason,"enable") && m.observed==0x940);
        if(f==WAKE_BUTTON)assert(m.pm1==0x101);
        if(f==WAKE_GPE)assert(m.status[14]==1);
    }
    for (enum fault f=SAMPLE_SCI;f<=SAMPLE_READ;f++) {
        arm_reset(f);
        m.sources=true;
        m.pm1=1;
        assert(!roundtrip(m.facs,AIR72_WAKE));
        assert(m.stopped==15 && m.intervals==15 && !m.acks && !m.control && m.exits==1);
        assert(!strcmp(m.reason,f==SAMPLE_SCI?"ec-status":"ec-read"));
        assert(m.observed==(f==SAMPLE_SCI?0x20:0));
        assert(m.wake==0xa4 && m.enables[12]==0x40 && m.enables[14]==4);
    }
    puts("air72-source-stop: PASS refusal at sample 15, original status and clean rollback");
    puts("air72-sources: PASS 65536 PM1 states, isolated lid and button, missed writes, drift and rollback");
}

static void arm_tests(void) {
    arm_reset(NORMAL);
    assert(roundtrip(m.facs, AIR72_ARM) && m.writes==4 && m.wake==0xa4 && m.paired==2);
    assert(m.toggles==6 && m.enables[14]==4 && m.exits==1 && m.repairs==1);
    arm_reset(NORMAL);
    m.wake|=1;
    assert(!roundtrip(m.facs, AIR72_ARM) && m.writes==0 && m.wake==0xa5);
    arm_reset(NORMAL);
    m.enables[5]=4;
    assert(!roundtrip(m.facs, AIR72_ARM) && !m.writes);
    for (enum fault f=ARM_DROPPED; f<=ARM_TIMEOUT; ++f) {
        arm_reset(f);
        assert(!roundtrip(m.facs, AIR72_ARM) && m.exits==1 && !m.control && m.enables[14]==4);
        if (f==ARM_CLEAR_RETRY || f==ARM_CLEAR_DROPPED) assert(m.writes==3);
        else assert(m.writes>0 && m.writes<=2);
        if (f==ARM_NEIGHBOR) assert(m.wake==0xb4);
        else if (f==ARM_CLEAR_DROPPED || f==ARM_TIMEOUT) assert(m.wake==0xa5);
        else assert(m.wake==0xa4);
        if (f==ARM_TIMEOUT) assert(m.writes==1 && m.time>=20000);
    }
    arm_reset(NORMAL);
    assert(roundtrip(m.facs, AIR72_IRQ) && m.ecss_reads==2 && m.writes==4 && m.wake==0xa4);
    for (enum fault f=SLEEP_BUSY; f<=SLEEP_TIMEOUT; ++f) {
        arm_reset(f);
        assert(!roundtrip(m.facs, AIR72_IRQ) && !m.control && m.exits==1 && m.repairs==1);
        assert(m.wake==0xa4 && m.writes==(f==SLEEP_DRIFT?4u:0u));
        if (f==SLEEP_TIMEOUT) assert(m.time>=20000);
    }
    puts("air72-ecss: PASS idle, nonzero entry, changed state and read timeout with ACPI rollback");
    puts("air72-arm: PASS two paired cycles, inherited enables, neighboring flags, stale and timed out writes");
}
static void connect_tests(void) {
    for (unsigned initial=0; initial<=255; ++initial) {
        arm_reset(NORMAL);
        m.ecss=initial;
        bool expected = initial==0 || initial==5;
        assert(roundtrip(m.facs, AIR72_CONNECT)==expected);
        assert(m.ecss_writes==(initial==5) && m.ecss==(expected?0:initial));
        assert(m.writes==(expected?4u:0u) && m.wake==0xa4 && !m.control && !m.fixed && m.repairs==1);
        if (expected) assert(m.ecss_reads==5 && m.paired==2);
    }
    for (enum fault f=CONNECT_DRIFT; f<=CONNECT_READ_TIMEOUT; ++f) {
        arm_reset(f);
        m.ecss=5;
        assert(!roundtrip(m.facs, AIR72_CONNECT));
        assert(!m.writes && !m.toggles && !m.control && !m.fixed && m.repairs==1);
        assert(m.ecss_writes==(unsigned)(f!=CONNECT_DRIFT && f!=CONNECT_LID));
        if (f==CONNECT_TIMEOUT || f==CONNECT_READ_TIMEOUT) assert(m.time>=20000);
    }
    for (enum fault f=INTERRUPTS_ON; f<=ON_BATTERY; ++f) {
        if (f==EXIT_TIMEOUT) continue;
        arm_reset(f);
        m.ecss=5;
        assert(!roundtrip(m.facs, AIR72_CONNECT) && !m.ecss_writes && !m.writes);
    }
    arm_reset(NORMAL);
    m.ecss=5;
    assert(!roundtrip(m.facs, AIR72_IRQ) && !m.ecss_writes && !m.writes);
    arm_reset(NORMAL);
    m.ecss=5;
    m.enables[0]=4;
    assert(!roundtrip(m.facs, AIR72_CONNECT) && !m.ecss_writes);
    arm_reset(NORMAL);
    m.ecss=5;
    m.wake|=1;
    assert(!roundtrip(m.facs, AIR72_CONNECT) && !m.ecss_writes);
    /* Exercise both the high-level policy and each transport callback
     * with a live port and valid transport so other guards cannot mask it. */
    arm_reset(NORMAL);
    m.control=1;
    struct ec_transport ec;
    ec_transport_init(&ec, (struct ec_io){0, ec_status, ec_data, ec_command, ec_address});
    assert(!write_field(&ec,EC_SLEEP,3) && !write_field(&ec,EC_SLEEP,5) && !write_field(&ec,EC_LID,0));
    for (unsigned val=1; val<=255; ++val) {
        ec.write=true;
        ec.address=EC_SLEEP;
        ec.value=val;
        ec.phase=EC_COMMAND;
        wake_command(&ec,0x81);
        ec.phase=EC_ADDRESS;
        wake_data(&ec,EC_SLEEP);
        ec.phase=EC_VALUE;
        wake_data(&ec,val);
    }
    assert(!m.commands && !m.ecss_writes);
    arm_reset(EXIT_TIMEOUT);
    m.ecss=5;
    assert(!roundtrip(m.facs, AIR72_CONNECT) && m.ecss_writes==1 && !m.ecss && m.exits==1);
    puts("air72-connect: PASS all 256 inherited bytes, dropped write, drift, timeout, prior profile and no replay");
}
struct armed_test { unsigned fault, calls; };

static bool armed_visit(void *context, const struct air72_sources *sources) {
    struct armed_test *test = context;
    assert(!test->calls++ && air72_sources_ready(sources));
    assert(m.intervals == 25 && m.pm1 == 1 && m.control == 1 && m.fixed == POWER_BUTTON);
    assert(m.wake == 0xa5 && !m.ecss && m.enables[14] == 1 && !m.enables[12]);
    if (test->fault == 1) return false;
    if (test->fault == 2) {
        m.pm1 |= POWER_BUTTON;
        assert(!air72_sources_ready(sources));
    }
    if (test->fault == 3) m.ecss = 3;
    if (test->fault == 4) m.wake ^= 2;
    return true;
}

static void armed_tests(void) {
    for (unsigned i = 0; i <= 5; i++) {
        arm_reset(i == 5 ? WAKE_LOST_AC : NORMAL);
        m.sources = true;
        m.pm1 = 0x8001;
        m.ecss = 5;
        struct armed_test test = {i, 0};
        const struct air72_checkpoint checkpoint = {armed_visit, &test, NULL};
        assert(!run_events(m.facs, AIR72_ARM, &checkpoint) && !m.requests);
        assert(run_events(m.facs, AIR72_WAKE, &checkpoint) == (i == 0));
        assert(test.calls == (i != 5) && m.exits == 1 && !m.control && !m.fixed);
        assert(m.enables[12] == 0x40 && m.enables[14] == 4 && m.wake == (i == 4 ? 0xa6 : 0xa4));
    }
    puts("air72-interval: PASS second arm, refusal, fresh button, EC drift, lost AC and rollback");
}

static bool decoded(void) { return m.fault != CT_DECODE; }

static bool controller_visit(void *ctx, const struct air72_sources *sources) {
    assert(ctx==&m && !m.visits && m.ecss==3 && m.pad46==4 && !m.pad28);
    assert(m.prepare==1 && !m.clear && air72_sources_ready(sources));
    m.visits++;
    if (m.fault==CT_EDGE) m.pm1|=POWER_BUTTON;
    if (m.fault==CT_FOREIGN) m.ecss=5;
    if (m.fault==CT_NEIGHBOR) m.pad46|=8;
    return m.fault!=CT_REJECT;
}

static bool firmware_wake_visit(void *ctx, const struct air72_sources *sources) {
    assert(controller_visit(ctx,sources));
    m.returning=true;
    m.pm1=0x8101;
    m.ecss_writes=0;
    return air72_wake_restore(sources)==AIR72_CLEAN && air72_resume_sources(sources);
}

static void notice_tests(void) {
    for (unsigned i=0; i<256+6; ++i) {
        arm_reset(NORMAL);
        m.sources=m.controller=true;
        m.pm1=1;
        m.ecss=5;
        m.notice_at=i==261?25:15;
        m.query_code=i<256?i:0x40;
        m.repeat=i==256;
        m.no_ac=i==257;
        m.button=i==258;
        m.stale=i==259;
        m.timeout=i==260;
        bool accept=i==0 || i==0x10 || i==0x40 || i==0xce || i==0xd0 || i==261;
        struct air72_controller owner={.decoded=decoded,.desktop=true};
        const struct air72_checkpoint check={firmware_wake_visit,&m,&owner};
        assert(run_events(m.facs,AIR72_WAKE,&check)==accept);
        assert(m.queries==!m.stale && m.notified==(!m.stale && !m.timeout));
        assert(m.watch==accept && m.visits==accept && m.prepare==accept);
        if (accept) {
            assert(m.total==m.notice_at+25 && m.intervals==25 && owner.resumed && !owner.unsafe);
        } else {
            assert(!m.pad_writes && !m.control && !m.fixed && m.exits==1 && !owner.resumed);
            assert(owner.unsafe==m.timeout && m.enables[12]==0x40 && m.enables[14]==4);
            if (!m.timeout) assert(m.wake==0xa4);
            if (m.button) assert(m.pm1&POWER_BUTTON);
        }
    }
    puts("air72-notice: PASS 256 query codes, fresh window, late and repeated SCI, AC, button, stale output and timeout");
}

static void retained_reset(enum fault fault) {
    arm_reset(fault);
    m.sources=m.controller=true;
    m.pm1=m.control=1;
    m.enables[12]=m.enables[14]=0;
}

static void retained_notice_tests(void) {
    /* Reproduce the Air's SCI from event setup. Also exercise one that
     * first appears at the before-fields check, after the lid is armed. */
    for (unsigned i=0;i<=256;i++) {
        retained_reset(i==256 ? NORMAL : RETAINED_SCI);
        if (i==256) m.sci_at=2;
        m.query_code=i==256 ? 0x40 : i;
        bool accept=i==0 || i==0x10 || i==0x40 || i==0xce || i==0xd0 || i==256;
        struct air72_controller owner={.decoded=decoded,.desktop=true,.retained=true};
        const struct air72_checkpoint check={firmware_wake_visit,&m,&owner};
        assert(run_events(m.facs,AIR72_WAKE,&check)==accept);
        assert(m.early && m.queries==1 && m.notified==1 && m.watch==accept);
        assert(!m.requests && !m.exits && m.control==1 && !m.fixed && !m.ecss && m.wake==0xa4);
        assert(!pack(m.enables) && !pack(m.enables+8) && !owner.unsafe && owner.resumed==accept);
        if (accept) {
            assert(!m.reason && m.early_fields==7 && m.total==25 && m.intervals==25);
            assert(m.prepare==1 && m.visits==1 && m.returning && m.acks==1);
        } else {
            assert(!m.total && !m.prepare && !m.visits && !m.pad_writes && !m.acks);
            assert(m.retained && !strcmp(m.phase,"before-fields") &&
                   !strcmp(m.reason,"ec-notice") && m.observed==i);
        }
    }

    enum { PERSISTENT, SECOND, VANISH, STALE, TIMEOUT, BUSY, WAK, PAD_BEFORE, PAD_AFTER,
           BUTTON, LOST_AC, BAD_SLEEP, BAD_WAKE };
    static const struct {
        const char *phase,*reason;
        uint64_t value;
    } cases[] = {
        [PERSISTENT]={"before-fields","ec-status",EC_SCI},
        [SECOND]={NULL,"ec-status",EC_SCI},
        [VANISH]={"before-fields","ec-query",EC_OK},
        [STALE]={"before-fields","ec-query",EC_UNEXPECTED_OUTPUT},
        [TIMEOUT]={"before-fields","ec-query",EC_TIMEOUT},
        [BUSY]={"before-fields","ec-status",EC_SCI|2},
        [WAK]={"before-fields","ec-status",EC_SCI},
        [PAD_BEFORE]={"before-fields","pads",0},
        [PAD_AFTER]={"before-fields","pads",0},
        [BUTTON]={"before-fields","status",POWER_BUTTON|1},
        [LOST_AC]={"lid-ac","ec-value",1},
        [BAD_SLEEP]={"sleep","ec-value",3},
        [BAD_WAKE]={"wake","ec-value",0xa4},
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];i++) {
        retained_reset(RETAINED_SCI);
        m.query_code=0x10;
        m.repeat=i==PERSISTENT || i==SECOND;
        if (i==SECOND) m.notice_at=25;
        m.vanish=i==VANISH;
        m.stale=i==STALE;
        m.timeout=i==TIMEOUT;
        if (i==BUSY) m.extra_status=2;
        m.inherit_wak=i==WAK;
        if (i==PAD_BEFORE || i==PAD_AFTER) m.pad_fault=i==PAD_BEFORE ? 1 : 2;
        m.button=i==BUTTON;
        m.no_ac=i==LOST_AC;
        if (i==BAD_SLEEP || i==BAD_WAKE) {
            m.bad_address=i==BAD_SLEEP ? EC_SLEEP : EC_WAKE;
            m.bad_value=cases[i].value;
        }
        struct air72_controller owner={.decoded=decoded,.desktop=true,.retained=true};
        const struct air72_checkpoint check={firmware_wake_visit,&m,&owner};
        assert(!run_events(m.facs,AIR72_WAKE,&check));
        bool sent=i!=VANISH && i!=STALE && i!=BUSY && i!=WAK && i!=PAD_BEFORE;
        bool poisoned=i==STALE || i==TIMEOUT;
        assert(m.queries==sent && m.notified==(sent && !poisoned) && !m.watch);
        if (cases[i].phase) assert(m.retained && !strcmp(m.phase,cases[i].phase) && !m.total);
        else assert(!m.phase && m.stopped==25 && m.total==25);
        assert(m.reason && !strcmp(m.reason,cases[i].reason) && m.observed==cases[i].value);
        assert(!m.prepare && !m.visits && !m.pad_writes && !m.acks && !m.requests && !m.exits);
        assert(m.pm1==(i==BUTTON ? 0x101 : i==WAK ? 0x8001 : 1));
        assert(!owner.resumed && owner.unsafe==poisoned && m.control==1 && !m.fixed);
        assert(!pack(m.enables) && !pack(m.enables+8) && m.writes==(poisoned ? 3u : 4u));
        assert(m.wake==(poisoned ? 0xa5 : 0xa4));
    }

    /* The same notification on first entry must still stop here. */
    arm_reset(RETAINED_SCI);
    m.sources=m.controller=true;
    m.pm1=1;
    struct air72_controller owner={.decoded=decoded,.desktop=true};
    const struct air72_checkpoint check={firmware_wake_visit,&m,&owner};
    assert(!run_events(m.facs,AIR72_WAKE,&check));
    assert(!m.retained && !strcmp(m.phase,"before-fields") && !strcmp(m.reason,"ec-status"));
    assert(!m.queries && !m.total && !m.pad_writes && m.wake==0xa4 && !m.control && !m.fixed);
    assert(m.enables[12]==0x40 && m.enables[14]==4 && !owner.unsafe);
    puts("air72-notice: PASS retained SCI, all codes, fresh fields, one query across both windows and rollback");
}

static void retained_source_tests(void) {
    /* Later checks remain strict, regardless of retained ownership. */
    static const struct {
        unsigned sci_at;
        uint8_t address, byte;
        const char *phase, *reason;
        unsigned reads;
    } cases[] = {
        {3,0,EC_SCI,"after-fields","ec-status",3},
        {4,0,EC_SCI,"mask-other","ec-status",6},
        {5,0,EC_SCI,"mask-lid","ec-status",7},
        {7,0,EC_SCI,"before-enable","ec-status",8},
        {8,0,EC_SCI,"after-enable","ec-status",9},
        {0,EC_SLEEP,3,"sleep","ec-value",2},
        {0,EC_LID,1,"lid-ac","ec-value",2},
        {0,EC_WAKE,0xa4,"wake","ec-value",2},
        {0,EC_SLEEP,0xff,"sleep","ec-invalid",2},
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        retained_reset(NORMAL);
        m.sci_at=cases[i].sci_at;
        m.bad_address=cases[i].address;
        m.bad_value=cases[i].byte;
        struct air72_controller owner={.decoded=decoded,.desktop=true,.retained=true};
        const struct air72_checkpoint check={firmware_wake_visit,&m,&owner};
        assert(!run_events(m.facs,AIR72_WAKE,&check));
        assert(m.retained && m.phase && !strcmp(m.phase,cases[i].phase));
        assert(!strcmp(m.reason,cases[i].reason) && m.observed==cases[i].byte);
        assert(m.window_reads==cases[i].reads && !m.bad_address && !m.intervals && !m.queries);
        assert(!m.prepare && !m.visits && !m.pad_writes && !m.acks && !m.requests && !m.exits);
        assert(!owner.resumed && !owner.unsafe && m.control==1 && !m.fixed && m.wake==0xa4);
        assert(m.writes==4 && !pack(m.enables) && !pack(m.enables+8));
    }
    puts("air72-source-stop: PASS retained SCI after fields, EC values, masking, pairing and rollback");
}

static void controller_tests(void) {
    arm_reset(NORMAL);
    m.sources=m.controller=true;
    m.pm1=1;
    m.ecss=5;
    struct air72_controller live={.decoded=decoded};
    const struct air72_checkpoint handoff={firmware_wake_visit,&m,&live};
    assert(run_events(m.facs,AIR72_WAKE,&handoff));
    assert(live.resumed && !live.unsafe && !m.exits && m.control==1 && !m.fixed && !m.pad46 &&
           !m.ecss && m.wake==0xa4 && m.visits==1 && !pack(m.enables) && !pack(m.enables+8));
    /* Continue from the first return with the SCI owned and all GPEs
     * masked. Reset only the model's per-transaction observations. */
    for (unsigned trial=0;trial<6;trial++) {
        m.requests=m.visits=m.writes=m.prepare=m.intervals=m.acks=m.pad_writes=0;
        m.clear=m.watch=m.time=m.ecss_writes=0;
        m.returning=false;
        m.fault=trial==4 ? CT_REJECT : NORMAL;
        live=(struct air72_controller){.decoded=decoded,.desktop=true,.retained=true};
        if(trial==0)m.enables[12]=0x40;
        if(trial==1)m.control=0;
        if(trial==2)m.fixed=POWER_BUTTON;
        if(trial==3)m.pm1|=POWER_BUTTON;
        struct air72_checkpoint again={trial==4?controller_visit:firmware_wake_visit,&m,&live};
        assert(run_events(m.facs,AIR72_WAKE,&again)==(trial==5));
        assert(!m.exits && !m.requests && !live.unsafe && live.resumed==(trial==5));
        if(trial<4) {
            assert(!m.visits && !m.writes && m.fixed==(trial==2?POWER_BUTTON:0));
            m.enables[12]=0; m.control=1; m.fixed=0; m.pm1=1;
        } else assert(m.visits==1 && m.control==1 && !m.fixed && !m.pad46 &&
                      !m.ecss && m.wake==0xa4 && !pack(m.enables) && !pack(m.enables+8));
    }
    puts("air72-controller: PASS retained SCI sleep, refusal and rollback without SMI or firmware GPE replay");
    for (unsigned i=0; i<=CT_TIMEOUT-CT_DECODE+1; ++i) {
        enum fault f=i ? CT_DECODE+i-1 : NORMAL;
        arm_reset(f);
        m.sources=m.controller=true;
        m.pm1=1;
        m.ecss=5;
        if (f==CT_PAD28) m.pad28=4;
        if (f==CT_PAD46) m.pad46=1;
        struct air72_controller owner={.decoded=decoded};
        const struct air72_checkpoint checkpoint={controller_visit,&m,&owner};
        assert(run_events(m.facs,AIR72_WAKE,&checkpoint)==!i);
        assert(!m.control && !m.fixed && m.exits==1 && m.repairs==1);
        assert(m.enables[12]==0x40 && m.enables[LID_BYTE]==4);
        assert(owner.unsafe==(f>=CT_CLEAR_DROP));
        if (i && f<=CT_SCREEN) assert(!m.pad_writes);
        if (i && f<=CT_BUTTON) assert(!m.prepare && !m.visits);
        if (f==CT_TIMEOUT) assert(m.prepare==1 && !m.clear && !m.visits && !m.pad46);
        if (f==CT_FOREIGN) assert(!m.clear && m.ecss==5);
        if (f==CT_NEIGHBOR) assert(m.pad_writes==1 && m.pad46==12 && !m.ecss);
        if (f==CT_REJECT || f==CT_EDGE || !i)
            assert(m.prepare==1 && m.clear==1 && m.visits==1 && m.pad_writes==2);
        if (f==CT_CLEAR_RETRY || f==CT_CLEAR_DROP) assert(m.clear==2);
        if (!owner.unsafe) assert(!m.ecss && m.wake==0xa4 && m.pad46==(f==CT_PAD46 ? 1 : 0));
    }
    puts("air72-controller: PASS paired ECSS and GN46, delay, dropped writes, vector refusal, drift and poison");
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
    assert(air72_event_tables());
    for (unsigned i=0; i<8; ++i) {
        uint8_t *b=pmm_phys_to_virt(tables[i].physical_address);
        b[12]^=1;
        assert(!air72_event_tables());
        b[12]^=1;
    }
    struct acpi_table_info last=tables[7];
    tables[7]=tables[0];
    assert(!air72_event_tables());
    tables[7]=last;
    count--;
    assert(!air72_event_tables());
    for (unsigned i=0; i<8; ++i) free(pmm_phys_to_virt(tables[i].physical_address));
    puts("Air7,2 static AML set and changed, missing and duplicate tables verified");
}
int main(int argc, char **argv) {
    reset(NORMAL);
    assert(!air72_event_check(m.facs, AIR72_EVENTS));
    assert(!m.requests);
    assert(roundtrip(m.facs, AIR72_EVENTS));
    assert(m.requests==1 && m.exits==1 && m.repairs==1 && m.commands==4 && m.reads==4);
    assert(!m.control && !m.fixed && m.toggles==2 && m.enables[LID_BYTE]==0x80 && m.enables[0]==0x40);
    reset(NORMAL);
    m.fixed=POWER_BUTTON;
    assert(roundtrip(m.facs, AIR72_EVENTS) && !m.repairs && m.fixed==POWER_BUTTON);
    for (enum fault f=INTERRUPTS_ON; f<=REPAIR_FAILED; ++f) {
        reset(f);
        assert(!roundtrip(m.facs, AIR72_EVENTS));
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
        assert(!roundtrip(m.facs, AIR72_EVENTS) && !m.requests);
    }
    arm_tests();
    source_tests();
    connect_tests();
    for(unsigned i=0; i<=LID_BAD_STATUS-NO_CLOSE+1; ++i) {
        enum fault fault=i ? (enum fault)(NO_CLOSE+i-1) : NORMAL;
        arm_reset(fault);
        m.ecss=5;
        bool pass=roundtrip(m.facs,AIR72_LID);
        assert(pass==(fault==NORMAL || fault==LID_BOUNCE));
        assert(m.prompt && m.requests==1 && m.exits==1 && m.repairs==1 && !m.ecss);
        assert(m.wake==0xa4 && m.enables[LID_BYTE]==4 && !m.control);
        if (pass) assert(m.paired==3 && m.samples==94 && m.status[LID_BYTE]==1 && m.writes==6);
        if (fault==LID_EARLY || fault==NO_CLOSE || fault==LID_NO_SCREEN) assert(m.writes==4);
        if (fault==LID_DROP_CLEAR) assert(m.writes==7);
    }
    puts("air72-lid: PASS closed arming, early and missing signals, bounce, timeouts and independent rollback");
    for(unsigned i=0; i<=LID_SNAPSHOT_DRIFT-NO_CLOSE+1; ++i) {
        enum fault fault=i ? (enum fault)(NO_CLOSE+i-1) : NORMAL;
        arm_reset(fault);
        m.route=true;
        m.ecss=5;
        bool complete=roundtrip(m.facs,AIR72_ROUTE);
        assert(complete==(fault==NORMAL || fault==NO_SIGNAL || fault==LID_BOUNCE ||
                          fault==LID_DELAYED || fault==LID_QUERY));
        assert(m.wake==0xa4 && m.enables[LID_BYTE]==4 && !m.control && !m.ecss);
        if (complete) {
            assert(m.samples==119 && m.paired==3 && m.writes==6);
            assert(m.status[LID_BYTE]==(fault!=NO_SIGNAL && fault!=LID_QUERY));
            assert(m.status[EC_BYTE]==(fault==LID_QUERY?0x40:0));
        }
    }
    puts("air72-route: PASS inherited 0x8001, independent EC, absent, delayed, bounce and drift");
    armed_tests();
    controller_tests();
    retained_notice_tests();
    retained_source_tests();
    notice_tests();
    if (argc==2) capture(argv[1]);
    puts("air72-events: PASS masked mode, read-only EC, lid enable rollback and fault injection");
}
