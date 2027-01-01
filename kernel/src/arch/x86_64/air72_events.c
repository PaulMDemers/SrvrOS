#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/ec_transport.h>
#include <srvros/timer.h>
#include "air72_events.h"
#include "s3_status.h"
#include "ioapic.h"
#include "irq.h"
#ifndef SRVROS_AIR72_EVENTS_HOST_TEST
#include <srvros/pmm.h>
#include <srvros/vmm.h>
#include "io.h"
static bool masked(void) {
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags));
    return !(flags & (1u << 9));
}
#endif

/* Exact resources from the Air FADT, ECDT and LID0._PRW. The EC and lid
 * use distinct GPEs. GPE status bytes are never acknowledged. */
enum {
    SMI_CMD = 0xb2, ENABLE = 0xf0, DISABLE = 0xf1,
    PM_STATUS = 0x1800, PM_ENABLE = 0x1802, PM_CONTROL = 0x1804, POWER_BUTTON = 1u << 8,
    GPE_STATUS = 0x1880, GPE_ENABLE = 0x1890, LID_BYTE = 14, EC_BYTE = 9,
    EC_DATA = 0x62, EC_COMMAND_PORT = 0x66, EC_SLEEP = 0x10, EC_LID = 0x60, EC_WAKE = 0x68,
    EC_SCI = 0x20,
    EC_BUSY = 0x53 /* SMI_EVT, BURST, IBF, OBF. */
};

/* Static AML set audited with the Air DSDT. It defines a private EC,
 * no _GLK, ByteAcc NoLock Preserve, ELSW at 60.0 and EWLO at 68.0.
 * No namespace initialization, dynamic table load or other EC owner. */
bool air72_event_tables(void) {
    static const struct { unsigned size; uint64_t digest; } expected[] = {
        {267, 0x7b1010f6c77d5eb9ull}, {36, 0x3855ae741a19efe5ull},
        {50, 0x9a34aad14986eaf5ull}, {11046, 0xf7634c379cd72fe5ull},
        {184, 0xc010202e36fbc93dull}, {2732, 0xec2802855c9ba1f7ull},
        {1527, 0x196a92da329719e3ull}, {3095, 0x2d3515d0b8520937ull}
    };
    unsigned seen = 0;
    for (uint64_t i = 0; i < acpi_table_count(); ++i) {
        const struct acpi_table_info *t = acpi_table_at(i);
        if (t->signature[0]!='S' || t->signature[1]!='S' ||
            t->signature[2]!='D' || t->signature[3]!='T') continue;
        unsigned j = 0;
        while (j < 8 && expected[j].size != t->length) ++j;
        if (j == 8 || (seen & (1u << j))) {
            console_printf("air72-aml: refused=shape length=%u seen=%x\n", (uint64_t)t->length, (uint64_t)seen);
            return false;
        }
        const uint8_t *data = pmm_phys_to_virt(t->physical_address);
        uint64_t hash = 14695981039346656037ull;
        for (unsigned k = 0; k < t->length; ++k) {
            if (!k || !((t->physical_address + k) & 4095)) {
                uint64_t pa;
                if (!vmm_virt_to_phys((uintptr_t)(data+k), &pa) || pa != t->physical_address+k) return false;
            }
            hash = (hash ^ data[k]) * 1099511628211ull;
        }
        if (hash != expected[j].digest) {
            console_printf("air72-aml: refused=identity ssdt=%u length=%u\n", (uint64_t)j+1, (uint64_t)t->length);
            return false;
        }
        seen |= 1u << j;
    }
    if (seen != 0xff) console_printf("air72-aml: refused=missing seen=%x\n", (uint64_t)seen);
    return seen == 0xff;
}

struct snapshot {
    uint16_t control, fixed, pic;
    uint32_t low, high;
    uint8_t gpe[16];
};

static bool snapshot(struct snapshot *s) {
    s->control = inw(PM_CONTROL);
    s->fixed = inw(PM_ENABLE);
    s->pic = irq_legacy_pic_mask();
    for (unsigned i = 0; i < 16; i++) s->gpe[i] = inb(GPE_ENABLE+i);
    return masked() && (s->pic & (1u << 9)) && ioapic_read_gsi(9, &s->low, &s->high) &&
        (s->low & (1u << 16)) && !(s->low & ((1u << 12) | (1u << 14)));
}

static bool same_routes(const struct snapshot *a, const struct snapshot *b) {
    return a->pic == b->pic && a->low == b->low && a->high == b->high;
}

static bool same_enables(const struct snapshot *a, const struct snapshot *b) {
    for (unsigned i = 0; i < 16; i++) if (a->gpe[i] != b->gpe[i]) return false;
    return true;
}

static uint64_t pack(const uint8_t *bytes) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; i++) value |= (uint64_t)bytes[i] << (8*i);
    return value;
}

static bool mode(bool enable) {
    outb(SMI_CMD, enable ? ENABLE : DISABLE);
    for (unsigned i = 0; i < 1000; ++i) {
        uint16_t control = inw(PM_CONTROL);
        if (control == UINT16_MAX || (control & (1u << 13))) return false;
        if ((control & 1) == (unsigned)enable) return true;
        if (!timer_delay_us(100)) return false;
    }
    return false;
}

static uint8_t ec_status(void *ctx) { (void)ctx; return inb(EC_COMMAND_PORT); }
static uint8_t ec_data(void *ctx) { (void)ctx; return inb(EC_DATA); }
static void ec_command(void *ctx, uint8_t value) {
    (void)ctx;
    if (value == 0x80) outb(EC_COMMAND_PORT, value);
}
static void ec_address(void *ctx, uint8_t value) {
    (void)ctx;
    if (value == EC_LID || value == EC_WAKE || value == EC_SLEEP) outb(EC_DATA, value);
}

struct source_stop {
    const char *reason;
    uint64_t value;
};

static bool source_failure(struct source_stop *stop, const char *reason, uint64_t value) {
    if (stop && !stop->reason) *stop=(struct source_stop){reason,value};
    return false;
}

/* Synchronous boot owner with SCI masked. Poll the live PM reference
 * independently of IRQ ticks. Never issue a query or consume stale OBF. */
static bool read_field_checked(struct ec_transport *ec, uint8_t address, uint8_t *byte,
                               struct source_stop *stop) {
    uint16_t control=inw(PM_CONTROL);
    if (control!=1) return source_failure(stop,"control",control);
    uint8_t status=inb(EC_COMMAND_PORT);
    if (status & EC_BUSY) return source_failure(stop,"ec-busy",status);
    if (!ec_transport_begin(ec, false, address, 0, timer_monotonic_us(), 20000))
        return source_failure(stop,"ec-begin",ec->error);
    for (;;) {
        int rc = ec_transport_poll(ec, timer_monotonic_us());
        if (rc > 0) {
            *byte = ec->result;
            if (*byte==UINT8_MAX) return source_failure(stop,"ec-invalid",*byte);
            status=inb(EC_COMMAND_PORT);
            if (status & EC_BUSY) return source_failure(stop,"ec-end-busy",status);
            return true;
        }
        if (rc < 0 || !timer_delay_us(10)) {
            ec_transport_cancel(ec);
            return source_failure(stop,rc<0 ? "ec-poll" : "ec-delay",ec->error);
        }
    }
}

static bool read_field(struct ec_transport *ec, uint8_t address, uint8_t *byte) {
    return read_field_checked(ec,address,byte,NULL);
}

/* Ordinary binding permits only EWLO and ECSS=0. The controller trial
 * uses a separate command and data binding for the single ECSS=3 write. */
static bool permitted_write(const struct ec_transport *ec) {
    return ec->write && (ec->address == EC_WAKE || (ec->address == EC_SLEEP && !ec->value));
}

static void wake_command(void *ctx, uint8_t value) {
    struct ec_transport *ec = ctx;
    if (ec->phase == EC_COMMAND && permitted_write(ec) && value == 0x81)
        outb(EC_COMMAND_PORT, value);
}

static void wake_data(void *ctx, uint8_t value) {
    struct ec_transport *ec = ctx;
    if (permitted_write(ec) &&
        ((ec->phase == EC_ADDRESS && value == ec->address) || (ec->phase == EC_VALUE && value == ec->value)))
        outb(EC_DATA, value);
}

static void prepare_command(void *ctx, uint8_t value) {
    struct ec_transport *ec = ctx;
    if (ec->write && ec->address == EC_SLEEP && ec->value == 3 &&
        ec->phase == EC_COMMAND && value == 0x81) outb(EC_COMMAND_PORT, value);
}

static void prepare_data(void *ctx, uint8_t value) {
    struct ec_transport *ec = ctx;
    if (ec->write && ec->address == EC_SLEEP && ec->value == 3 &&
        ((ec->phase == EC_ADDRESS && value == EC_SLEEP) ||
         (ec->phase == EC_VALUE && value == 3))) outb(EC_DATA, value);
}

static bool transfer_write(struct ec_transport *ec, uint8_t address, uint8_t value, bool prepare) {
    if (prepare ? (address != EC_SLEEP || value != 3) : (address != EC_WAKE && (address != EC_SLEEP || value)))
        return false;
    if (inw(PM_CONTROL) != 1 ||
        (inb(EC_COMMAND_PORT) & EC_BUSY) || !masked()) return false;
    if (!ec_transport_begin(ec, true, address, value, timer_monotonic_us(), 20000)) return false;
    struct ec_io saved = ec->io;
    ec->io = (struct ec_io){ec, ec_status, ec_data,
        prepare ? prepare_command : wake_command, prepare ? prepare_data : wake_data};
    int rc;
    while (!(rc = ec_transport_poll(ec, timer_monotonic_us()))) {
        if (!timer_delay_us(10)) {
            ec_transport_cancel(ec);
            break;
        }
    }
    ec->io = saved;
    return rc > 0 && !(inb(EC_COMMAND_PORT) & EC_BUSY);
}

static bool write_field(struct ec_transport *ec, uint8_t address, uint8_t value) {
    return transfer_write(ec, address, value, false);
}

static bool set_ewlo(struct ec_transport *ec, uint8_t live, bool enable) {
    return (live & 1) != (unsigned)enable && write_field(ec, EC_WAKE, live ^ 1);
}

/* A fresh EC owner after firmware. Allow transient input busy, burst
 * or SMI ownership to settle before the first command only. Never
 * consume a stale output, issue a query or retry a failed transfer. */
static enum air72_cleanup air72_wake_disarm(void) {
    if (!masked() || inw(PM_CONTROL)!=1) return AIR72_CONTROL;
    for (unsigned i=0; ; ++i) {
        uint8_t status=inb(EC_COMMAND_PORT);
        if (!(status & EC_BUSY)) break;
        if ((status & 1) || i==500 || !timer_delay_us(100)) return AIR72_EC_BUSY;
    }
    struct ec_transport ec;
    ec_transport_init(&ec, (struct ec_io){0, ec_status, ec_data, ec_command, ec_address});
    uint8_t sleep, wake, after;
    if (!read_field(&ec, EC_SLEEP, &sleep)) return AIR72_EC_READ;
    if (sleep==5) {
        /* The known disconnected boot state needs the same checks as
         * _REG(3,1). Require stable AC, open lid and disarmed EWLO. */
        uint8_t lid, confirm;
        if (!read_field(&ec, EC_LID, &lid) || (lid&3)!=3 ||
            !read_field(&ec, EC_WAKE, &wake) || (wake&1) || wake==0xfe ||
            !read_field(&ec, EC_SLEEP, &confirm) || confirm!=5) return AIR72_ECSS;
    } else if (sleep && sleep!=3) return AIR72_ECSS;
    if (sleep && (!write_field(&ec, EC_SLEEP, 0) || !read_field(&ec, EC_SLEEP, &after) || after))
        return AIR72_ECSS;
    uint8_t live;
    if (!read_field(&ec, EC_WAKE, &live)) return AIR72_EWLO;
    if (sleep==5) {
        uint8_t lid;
        if (live!=wake || !read_field(&ec, EC_LID, &lid) || (lid&3)!=3) return AIR72_EWLO;
    }
    if ((live&1) && (!set_ewlo(&ec, live, false) ||
        !read_field(&ec, EC_WAKE, &after) || after!=(live^1))) return AIR72_EWLO;
    return AIR72_CLEAN;
}

static bool active_unchanged(const struct snapshot *active) {
    struct snapshot now = {0};
    return snapshot(&now) && now.control == 1 && now.fixed == active->fixed &&
        same_routes(active, &now) && same_enables(active, &now) && !(inb(GPE_STATUS+LID_BYTE) & 1);
}

/* Air EC._REG(3,1) assigns ECSS=0 before sampling lid and AC. This
 * storage-only owner implements just that field effect, not the AML
 * namespace notifications. Never replay an inherited sleep value.
 * Refuse unstable inputs and do not retry an uncertain transaction. */
static bool connect_ec(const struct snapshot *active, struct ec_transport *ec, uint8_t wake) {
    uint8_t first=255, confirm=255, after=255, lid=0, live=0;
    bool ready = !(wake & 1) && wake != 0xfe && active_unchanged(active) &&
        read_field(ec, EC_SLEEP, &first) && (first==0 || first==5) &&
        read_field(ec, EC_LID, &lid) && (lid & 3)==3 &&
        read_field(ec, EC_WAKE, &live) && live==wake &&
        read_field(ec, EC_SLEEP, &confirm) && confirm==first && active_unchanged(active);
    bool write = ready && first==5;
    bool done = ready && (!write || write_field(ec, EC_SLEEP, 0));
    bool verified = done && read_field(ec, EC_SLEEP, &after) && !after &&
        read_field(ec, EC_LID, &lid) && (lid & 3)==3 &&
        read_field(ec, EC_WAKE, &live) && live==wake && active_unchanged(active);
    console_printf("air72-connect: initial=%u confirm=%u requested=%u completed=%u readback=%u verified=%u poisoned=%u\n",
        (uint64_t)first, (uint64_t)confirm, (uint64_t)write, (uint64_t)(write && done),
        (uint64_t)after, (uint64_t)verified, (uint64_t)ec->poisoned);
    return verified;
}

/* Preserve unrelated bits even on a failed readback. When arming, also
 * require a matching EC read while both halves of the wake path are set. */
static bool lid_roundtrip(const struct snapshot *active, struct ec_transport *ec, uint8_t expected) {
    if (!active_unchanged(active)) return false;
    uint8_t saved = active->gpe[LID_BYTE];
    if ((saved & 1) || inb(GPE_ENABLE+LID_BYTE) != saved) return false;
    outb(GPE_ENABLE+LID_BYTE, saved | 1);
    uint8_t observed = inb(GPE_ENABLE+LID_BYTE), armed = 0;
    bool confirmed = !ec || (observed == (saved | 1) &&
        read_field(ec, EC_WAKE, &armed) && armed == expected);
    uint8_t live = inb(GPE_ENABLE+LID_BYTE);
    if (live & 1) outb(GPE_ENABLE+LID_BYTE, live & ~1u);
    uint8_t restored = inb(GPE_ENABLE+LID_BYTE);
    return confirmed && observed == (saved | 1) && live == observed && restored == saved && !(inb(GPE_STATUS+LID_BYTE) & 1);
}

/* Only the explicit awake wake-source trial may consume inherited WAK_STS.
 * PM1_STS is write-one-to-clear. Never echo the sampled register, clear a
 * button event, touch GPE status, or write the sleep control register. */
struct wake_sample {
    uint32_t before, after, final;
    unsigned samples;
    bool acknowledged, paired, restored, queried;
    const char *phase;
    struct source_stop stop;
};

/* Only the isolated desktop checks may distinguish a lone notification
 * from a busy EC. All commit checks require both clear. */
static bool check_sources(const struct snapshot *active, uint32_t status, struct source_stop *stop,
                          bool *notice) {
    struct snapshot now={0};
    if (!snapshot(&now)) return source_failure(stop,"snapshot",0);
    if (!same_routes(active,&now)) return source_failure(stop,"route",now.low);
    for (unsigned i=0;i<16;i++)
        if (now.gpe[i]!=active->gpe[i]) return source_failure(stop,"enable",(i<<8)|now.gpe[i]);
    if (now.control!=1) return source_failure(stop,"control",now.control);
    if (now.fixed!=POWER_BUTTON) return source_failure(stop,"fixed",now.fixed);
    uint32_t pm=s3_read_status(S3_STATUS_AIR72);
    if (pm!=status) return source_failure(stop,"status",pm);
    uint8_t ec=inb(EC_COMMAND_PORT);
    if (ec & EC_BUSY || ((ec & EC_SCI) && (!notice || ec != EC_SCI)))
        return source_failure(stop,"ec-status",ec);
    if (notice) *notice = ec == EC_SCI;
    for (unsigned i=0;i<16;i++) {
        uint8_t pending=inb(GPE_STATUS+i)&now.gpe[i];
        if (pending) return source_failure(stop,"pending",(i<<8)|pending);
    }
    return true;
}

static bool sources_idle(const struct snapshot *active, uint32_t status) {
    return check_sources(active,status,NULL,NULL);
}

/* QR_EC has no address or data write. Only this temporary binding can
 * submit it, once, with the EC GPE masked and the vector unpublished. */
struct notice_io {
    struct ec_transport *ec;
    bool sent;
};

static void query_command(void *ctx, uint8_t value) {
    struct notice_io *io = ctx;
    struct ec_transport *ec = io->ec;
    if (!io->sent && ec->query && ec->phase == EC_COMMAND && ec->last_status == EC_SCI &&
        value == 0x84 && masked() && inw(PM_CONTROL) == 1 && !inb(GPE_ENABLE+EC_BYTE)) {
        outb(EC_COMMAND_PORT, value);
        io->sent = true;
    }
}

static bool query_notice(struct ec_transport *ec, uint8_t *code, bool require_sent) {
    if (!ec_transport_begin_query(ec, timer_monotonic_us(), 20000)) return false;
    struct ec_io saved = ec->io;
    struct notice_io io = {.ec=ec};
    ec->io.context = &io;
    ec->io.write_command = query_command;
    int rc;
    while (!(rc = ec_transport_poll(ec, timer_monotonic_us()))) {
        if ((ec->phase == EC_READ_RESULT && !io.sent) || !timer_delay_us(10)) {
            ec_transport_cancel(ec);
            break;
        }
    }
    ec->io = saved;
    /* The transport can complete without sending QR_EC if SCI vanished.
     * A retained notification needs an actual response, even for zero. */
    if (rc <= 0 || (require_sent && !io.sent)) return false;
    *code = ec->result;
    return true;
}

/* Pinned Air DSDT, Darwin branch. SMB0 and ALS0 have no running
 * subscribers while Home is parked. Battery service samples afresh
 * on resume. _QCE and _QD0 are empty. Never qualify a lid, power,
 * sleep-button, performance or unknown notification as quiescent. */
static bool passive_notice(uint8_t code) {
    return !code || code == 0x10 || code == 0x40 || code == 0xce || code == 0xd0;
}

/* Share one query across the early retained check and the timed window.
 * Both callers already checked the live route, PM1 and every enable.
 * Only the timed window has the lid GPE enabled. */
static bool handle_notice(const struct snapshot *isolated, struct ec_transport *ec,
                          struct wake_sample *sample, unsigned interrupted, uint8_t *code) {
    struct source_stop *stop = &sample->stop;
    uint64_t allowed = interrupted ? 0x0001000000000000ull : 0;
    if (sample->queried || pack(isolated->gpe) || pack(isolated->gpe+8) != allowed ||
        !query_notice(ec,code,!interrupted)) return source_failure(stop,"ec-query",ec->error);
    sample->queried = true;
    if (interrupted)
        console_printf("air72-notice: sample=%u code=%x\n",(uint64_t)interrupted,(uint64_t)*code);
    else
        console_printf("air72-notice: phase=before-fields retained=1 code=%x\n",(uint64_t)*code);
    if (!passive_notice(*code)) return source_failure(stop,"ec-notice",*code);
    /* Allow SCI to settle once. Any remaining notification vetoes entry. */
    if (!timer_delay_us(1000)) return source_failure(stop,"clock",0);
    return check_sources(isolated,1,stop,NULL);
}

static bool watch_sources(const struct snapshot *isolated, struct ec_transport *ec,
                          uint8_t armed, struct wake_sample *sample, bool desktop) {
    struct source_stop *stop = &sample->stop;
    unsigned interrupted = 0;
    uint8_t code = 0;
    while (sample->samples < 25) {
        if (!timer_delay_us(10000)) return source_failure(stop,"clock",0);
        bool notice = false;
        if (!check_sources(isolated,1,stop,desktop && !sample->queried ? &notice : NULL)) return false;
        uint8_t lid = 0;
        if (notice) {
            interrupted = sample->samples + 1;
            if (!handle_notice(isolated,ec,sample,interrupted,&code)) return false;
            uint8_t sleep = 255, wake = 0;
            if (!read_field(ec,EC_SLEEP,&sleep) || sleep || !read_field(ec,EC_WAKE,&wake) || wake!=armed)
                return source_failure(stop,"ec-state",ec->error);
        }
        if (!read_field(ec,EC_LID,&lid)) return source_failure(stop,"ec-read",ec->error);
        if ((lid&3)!=3) return source_failure(stop,"lid-ac",lid&3);
        if (notice) {
            if (!check_sources(isolated,1,stop,NULL)) return false;
            sample->samples = 0;
        } else ++sample->samples;
    }
    if (desktop)
        console_printf("air72-watch: interrupted=%u code=%x fresh=%u\n",
            (uint64_t)interrupted,(uint64_t)code,(uint64_t)sample->samples);
    return true;
}

struct air72_sources {
    const struct snapshot *isolated, *runtime;
    struct air72_controller *controller;
};

enum { PAD28 = 0x9e4, PAD46 = 0xa74, SENSE_OFF = 4 };

static bool pads_match(const struct air72_controller *owner, uint8_t expected) {
    return owner->decoded() && !inb(PAD28) && inb(PAD46) == expected;
}

/* The firmware enable image is not a runtime subscription list.
 * No GPE handler is ready in this phase. In particular _L66 can enter
 * graphics AML while the GPU is still offline. Mask only the two
 * inherited sources that wake_window isolated. Preserve all status bits
 * for later owners and refuse unexpected enables anywhere in the bank. */
static bool wake_gpes_quiet(const struct air72_sources *s, bool quiesce) {
    if (!masked() || inw(PM_CONTROL)!=1) return false;
    for (unsigned i=0; i<16; ++i) {
        uint8_t live=inb(GPE_ENABLE+i);
        if (live && (!quiesce || live!=s->runtime->gpe[i])) return false;
    }
    if (quiesce) {
        for (unsigned i=0; i<16; ++i) {
            if (!s->runtime->gpe[i]) continue;
            uint8_t live=inb(GPE_ENABLE+i);
            if (!live) continue;
            if (live!=s->runtime->gpe[i]) return false;
            outb(GPE_ENABLE+i,0);
            if (inb(GPE_ENABLE+i)) return false;
        }
    }
    return true;
}

/* Only WAK_STS and PWRBTN_STS were observed on the verified return.
 * Re-arm the saved fixed button if firmware reset its enable, but never
 * replay other enables or swallow a newly arriving event on retry. */
static enum air72_cleanup wake_events(const struct air72_sources *s) {
    enum { BUTTON_WAKE=0x8000 | POWER_BUTTON, LID_PENDING_BIT=1u<<16 };
    uint16_t fixed=inw(PM_ENABLE);
    if (fixed && fixed!=POWER_BUTTON) return AIR72_FIXED;
    if (!wake_gpes_quiet(s,true) || !wake_gpes_quiet(s,false)) return AIR72_MASKS;
    if (inw(PM_ENABLE)!=fixed) return AIR72_FIXED;
    uint32_t status=s3_read_status(S3_STATUS_AIR72);
    if ((uint16_t)status==UINT16_MAX || (status & LID_PENDING_BIT)) return AIR72_STATUS;
    if (status & BUTTON_WAKE) outw(PM_STATUS,status & BUTTON_WAKE);
    if (s3_read_status(S3_STATUS_AIR72) & (BUTTON_WAKE | LID_PENDING_BIT)) return AIR72_STATUS;
    if (inw(PM_ENABLE)!=fixed) return AIR72_FIXED;
    if (!fixed) outw(PM_ENABLE,POWER_BUTTON);
    if (inw(PM_ENABLE)!=POWER_BUTTON) return AIR72_FIXED;
    if (!wake_gpes_quiet(s,false)) return AIR72_MASKS;
    if (s3_read_status(S3_STATUS_AIR72) & (BUTTON_WAKE | LID_PENDING_BIT)) return AIR72_STATUS;
    return pads_match(s->controller,0) ? AIR72_CLEAN : AIR72_PADS;
}

/* The sole caller observed fresh WAK_STS and PWRBTN_STS on the private
 * return, with the lid clear. IF is clear.
 * Do not call snapshot() here: the interrupt fabric is not restored. */
enum air72_cleanup air72_wake_restore(const struct air72_sources *s) {
    if (!s || !s->controller || !s->isolated || !s->runtime ||
        s->runtime->fixed!=POWER_BUTTON || s->isolated->fixed!=POWER_BUTTON ||
        (s->controller->retained && !s->controller->desktop) ||
        pack(s->runtime->gpe) || pack(s->runtime->gpe+8)!=(s->controller->retained?0:0x0004004000000000ull) ||
        pack(s->isolated->gpe) || pack(s->isolated->gpe+8)!=0x0001000000000000ull ||
        !masked()) return AIR72_CONTEXT;

    /* Like Linux acpi_suspend_enter, reassert SCI_EN before using the EC.
     * The pinned _S0 type is zero. Clear only SLP_TYP, never echo SLP_EN
     * or an unrecognized control bit, and never enter SMM via SMI_CMD. */
    uint16_t control=inw(PM_CONTROL);
    if ((control & ~0x1c01u) || inw(PM_CONTROL)!=control) return AIR72_CONTROL;
    if (control!=1) outw(PM_CONTROL,1);
    if (inw(PM_CONTROL)!=1) return AIR72_SCI;

    /* Drop the owned lid enable before clearing EWLO. Leave any other
     * enable bits untouched even when the remainder cannot be resumed. */
    uint8_t lid=inb(GPE_ENABLE+LID_BYTE);
    if (lid==1) outb(GPE_ENABLE+LID_BYTE,0);
    if (inb(GPE_ENABLE+LID_BYTE)&1) return AIR72_LID_MASK;
    enum air72_cleanup ec=air72_wake_disarm();
    if (ec!=AIR72_CLEAN) return ec;
    if (!s->controller->decoded()) return AIR72_DECODE;
    if (pads_match(s->controller,SENSE_OFF)) outb(PAD46,0);
    if (!pads_match(s->controller,0)) return AIR72_PADS;

    return wake_events(s);
}

/* Take over the quiescent SCI instead of reverting to firmware SMI mode.
 * Never replay legacy GPE enables until their handlers are available.
 * The completion flag transfers the entire nested EC transaction to the
 * new owner. The old EC transport and pre-sleep snapshots are now stale. */
bool air72_resume_sources(const struct air72_sources *s) {
    struct snapshot now={0};
    if (!s || !s->runtime || !s->controller || !s->controller->unsafe || s->controller->resumed)
        return false;
    const struct snapshot *saved=s->runtime;
    bool quiet=snapshot(&now) && now.pic==UINT16_MAX && saved->pic==now.pic &&
        now.fixed==POWER_BUTTON && wake_gpes_quiet(s,false) && pads_match(s->controller,0);
    /* Like Pro8,1, restore the saved SCI redirection entry after S3.
     * Both routes must be masked with no delivery or remote IRR pending.
     * Never enable an interrupt or replay the firmware GPE subscriptions. */
    bool changed=quiet && !same_routes(saved,&now);
    /* A masked post-S3 entry can retain data in bits 63:48, including
     * bit 48. It is not a destination to install. Compare two idle
     * samples and replace both halves with the saved empty route. */
    struct snapshot confirm={0};
    bool route=quiet && saved->low==0x10000 && !saved->high &&
        (!changed || (!(now.low & ~0x1ffffu) && !(now.high & 0xffffu) &&
          snapshot(&confirm) && same_routes(&now,&confirm) && confirm.fixed==POWER_BUTTON &&
          wake_gpes_quiet(s,false) && pads_match(s->controller,0) &&
          ioapic_restore_masked_gsi(9,saved->low,saved->high)));
    console_printf("air72-sci: quiet=%u changed=%u route=%u pic=%x low=%x high=%x fixed=%x control=%x\n",
        (uint64_t)quiet,(uint64_t)changed,(uint64_t)route,(uint64_t)now.pic,
        (uint64_t)now.low,(uint64_t)now.high,(uint64_t)now.fixed,(uint64_t)now.control);
    struct snapshot after={0};
    bool checked=snapshot(&after) && same_routes(saved,&after) && after.fixed==POWER_BUTTON &&
        wake_gpes_quiet(s,false) && pads_match(s->controller,0);
    console_printf("air72-sci-readback: checked=%u low=%x high=%x\n",
        (uint64_t)checked,(uint64_t)after.low,(uint64_t)after.high);
    if (!route || !checked || inw(PM_ENABLE)!=POWER_BUTTON) return false;
    outw(PM_ENABLE,0);
    if (!snapshot(&now) || !same_routes(s->runtime,&now) || now.fixed ||
        !wake_gpes_quiet(s,false) || !pads_match(s->controller,0)) return false;
    s->controller->unsafe=false;
    s->controller->resumed=true;
    return true;
}

static bool resumed(const struct air72_checkpoint *c) {
    return c && c->controller && c->controller->resumed;
}

bool air72_sources_ready(const struct air72_sources *sources) {
    return masked() && sources && sources->isolated && sources_idle(sources->isolated, 1) &&
        (!sources->controller || pads_match(sources->controller, SENSE_OFF));
}

/* Apple Darwin _PTS sets GN28=0, GN46=1, delays 100 ms, then writes
 * ECSS=3. GN28 already matches. Exercise the two physical changes only
 * on the observed all-zero pads, with the paired wake sources isolated.
 * No AML, PM1 control, status acknowledgement or port 80 writes here. */
static bool controller_window(const struct air72_checkpoint *checkpoint,
                              const struct air72_sources *sources,
                              struct ec_transport *ec, uint8_t armed) {
    struct air72_controller *owner = sources->controller;
    uint8_t sleep=255, live=0, lid=0, before=255, after=255, final=255;
    if (owner->unsafe || !owner->decoded || !pads_match(owner, 0) ||
        !sources_idle(sources->isolated, 1) || !read_field(ec, EC_SLEEP, &sleep) || sleep ||
        !read_field(ec, EC_LID, &lid) || (lid&3)!=3 ||
        !read_field(ec, EC_WAKE, &live) || live!=armed || !pads_match(owner, 0)) return false;

    console_printf("air72-controller: begin=1 gn28=0 gn46=0 ecss=0 sleep=0\n");
    if ((!owner->desktop && !console_sync()) || !sources_idle(sources->isolated,1) || !pads_match(owner,0)) return false;
    owner->unsafe = true;
    outb(PAD46, SENSE_OFF);
    uint64_t start = timer_monotonic_us();
    bool waited = air72_sources_ready(sources) && timer_delay_us(100000);
    uint64_t delay = timer_monotonic_us() - start;
    bool ready = waited && delay >= 100000 && delay < 500000 && air72_sources_ready(sources) &&
        read_field(ec, EC_LID, &lid) && (lid&3)==3 && read_field(ec, EC_WAKE, &live) &&
        live==armed && read_field(ec, EC_SLEEP, &sleep) && !sleep && air72_sources_ready(sources);
    bool wrote = ready && transfer_write(ec, EC_SLEEP, 3, true);
    bool submitted = ready && ec->write && ec->phase == EC_DONE;
    bool verified = wrote && read_field(ec, EC_SLEEP, &before) && before==3 && air72_sources_ready(sources);
    bool visited = verified && checkpoint->visit(checkpoint->context, sources);
    if (owner->resumed) return visited;
    bool held = visited && air72_sources_ready(sources);

    /* No EC transaction while the vector is live. A failed visit still
     * needs the same unwind. Never replay an uncertain or foreign byte. */
    bool sampled = submitted && !ec->poisoned && read_field(ec, EC_SLEEP, &after);
    bool cleared = sampled && after==3 && write_field(ec, EC_SLEEP, 0);
    bool awake = sampled && (after==0 || cleared) && read_field(ec, EC_SLEEP, &final) && !final;
    bool retry = cleared && final==3;
    if (retry) awake = write_field(ec, EC_SLEEP, 0) && read_field(ec, EC_SLEEP, &final) && !final;
    bool owned = owner->decoded() && inb(PAD46) == SENSE_OFF;
    if (owned) outb(PAD46, 0);
    bool restored = pads_match(owner, 0);
    owner->unsafe = !restored || ec->poisoned || (submitted && !awake);
    bool pass = held && cleared && awake && !retry && owned && !owner->unsafe;
    console_printf("air72-controller: delay_us=%u sent=%u before=%u visit=%u after=%u cleared=%u retry=%u final=%u pads=%u unsafe=%u pass=%u sleep=0\n",
        delay, (uint64_t)submitted, (uint64_t)before, (uint64_t)visited, (uint64_t)after,
        (uint64_t)cleared, (uint64_t)retry, (uint64_t)final, (uint64_t)restored,
        (uint64_t)owner->unsafe, (uint64_t)pass);
    return pass;
}

/* Reuse each live check. Keep the first failing phase and value in RAM
 * until arm_cycle has attempted disarm. No logging or queries in this path. */
static bool window_idle(struct wake_sample *sample, const char *phase,
                        const struct snapshot *active, uint32_t status) {
    sample->phase=phase;
    return check_sources(active,status,&sample->stop,NULL);
}

static bool window_field(struct wake_sample *sample, const char *phase, struct ec_transport *ec,
                         uint8_t address, uint8_t mask, uint8_t expected) {
    uint8_t value;
    sample->phase=phase;
    if (!read_field_checked(ec,address,&value,&sample->stop)) return false;
    return (value & mask)==expected || source_failure(&sample->stop,"ec-value",value);
}

/* This unit enters ACPI mode with GPE 0x66 and 0x72 enabled. Change
 * only those two bits and the lid bit, preserving any foreign changes
 * during cleanup. All paths after the first write converge on rollback. */
static bool wake_window(const struct snapshot *active,struct ec_transport *ec,uint8_t armed,
                        struct wake_sample *sample, const struct air72_checkpoint *checkpoint) {
    enum { OTHER=12, OTHER_BIT=0x40, NEIGHBOR=4, WAKE=0x8000 };
    uint8_t lid=0,sleep=255,live=0;
    bool retained=checkpoint && checkpoint->controller && checkpoint->controller->retained;
    sample->before=s3_read_status(S3_STATUS_AIR72);
    sample->phase="initial";
    if (sample->before!=1 && sample->before!=(WAKE|1))
        return source_failure(&sample->stop,"status",sample->before);
    uint64_t low=pack(active->gpe), high=pack(active->gpe+8);
    if (low) return source_failure(&sample->stop,"gpe-low",low);
    if (high!=(retained?0:0x0004004000000000ull))
        return source_failure(&sample->stop,"gpe-high",high);
    /* After wake one the desktop owns SCI with every GPE masked. A
     * notification may already be pending before the first field read.
     * Never consume one here on first entry or with inherited WAK_STS. */
    bool desktop=checkpoint && checkpoint->controller && checkpoint->controller->desktop &&
        !checkpoint->controller->unsafe && !checkpoint->controller->resumed;
    bool notice=false;
    sample->phase="before-fields";
    if (!check_sources(active,sample->before,&sample->stop,
                       retained && desktop && sample->before==1 ? &notice : NULL)) return false;
    if (notice) {
        uint8_t code;
        if (!pads_match(checkpoint->controller,0)) return source_failure(&sample->stop,"pads",0);
        if (!handle_notice(active,ec,sample,0,&code)) return false;
        if (!pads_match(checkpoint->controller,0)) return source_failure(&sample->stop,"pads",0);
    }
    if (!window_field(sample,"sleep",ec,EC_SLEEP,0xff,0) ||
        !window_field(sample,"lid-ac",ec,EC_LID,3,3) ||
        !window_field(sample,"wake",ec,EC_WAKE,0xff,armed) ||
        !window_idle(sample,"after-fields",active,sample->before)) return false;

    struct snapshot isolated=*active;
    isolated.gpe[OTHER]=0;
    if(!retained)outb(GPE_ENABLE+OTHER,0);
    bool masked_other=window_idle(sample,"mask-other",&isolated,sample->before);
    isolated.gpe[LID_BYTE]=0;
    if(!retained && masked_other)outb(GPE_ENABLE+LID_BYTE,0);
    bool clean=masked_other && window_idle(sample,"mask-lid",&isolated,sample->before);
    if(clean && (sample->before&WAKE)) {
        outw(PM_STATUS,WAKE);
        sample->acknowledged=true;
    }
    sample->after=s3_read_status(S3_STATUS_AIR72);
    if (clean && sample->after!=1) {
        sample->phase="after-ack";
        source_failure(&sample->stop,"status",sample->after);
    }
    bool enable=clean && sample->after==1 && window_idle(sample,"before-enable",&isolated,1);
    isolated.gpe[LID_BYTE]=1;
    if(enable)outb(GPE_ENABLE+LID_BYTE,1);
    sample->paired=enable && window_idle(sample,"after-enable",&isolated,1) &&
        window_field(sample,"paired-wake",ec,EC_WAKE,0xff,armed);
    if (sample->paired) sample->phase=NULL; /* The observation loop reports sample numbers. */
    bool held=sample->paired && watch_sources(&isolated,ec,armed,sample,desktop) &&
        read_field(ec,EC_WAKE,&live) && live==armed &&
        read_field(ec,EC_SLEEP,&sleep) && !sleep && sources_idle(&isolated,1);

    if (held && checkpoint) {
        const struct air72_sources sources = {&isolated, active, checkpoint->controller};
        bool visited = checkpoint->controller ? controller_window(checkpoint, &sources, ec, armed) :
            air72_sources_ready(&sources) && checkpoint->visit(checkpoint->context, &sources);
        if (resumed(checkpoint)) return visited;
        held = visited && sources_idle(&isolated,1) && read_field(ec, EC_WAKE, &live) && live == armed &&
            read_field(ec, EC_SLEEP, &sleep) && !sleep && read_field(ec, EC_LID, &lid) && (lid & 3) == 3;
    }

    uint8_t current=inb(GPE_ENABLE+LID_BYTE);
    if(enable && (current&1))outb(GPE_ENABLE+LID_BYTE,current&~1u);
    current=inb(GPE_ENABLE+LID_BYTE);
    if(!retained && masked_other && !(current&NEIGHBOR))outb(GPE_ENABLE+LID_BYTE,current|NEIGHBOR);
    current=inb(GPE_ENABLE+OTHER);
    if(!retained && !(current&OTHER_BIT))outb(GPE_ENABLE+OTHER,current|OTHER_BIT);
    sample->final=s3_read_status(S3_STATUS_AIR72);
    sample->restored=active_unchanged(active);
    return held && sample->restored && sample->final==1 && sources_idle(active,1);
}

/* LID0._PSW uses ByteAcc, Preserve on EWLO. Never clear an inherited
 * enable, roll back using a fresh byte, and never reset a poisoned EC. */
static bool arm_cycle(const struct snapshot *active, struct ec_transport *ec, uint8_t original, unsigned cycle,
                      bool isolate, const struct air72_checkpoint *checkpoint) {
    uint8_t lid = 0, before = 0, armed = 0, live = 0, final = 0;
    bool ready = !(original & 1) && original != 0xfe &&
        read_field(ec, EC_LID, &lid) && (lid & 3) == 3 && active_unchanged(active) &&
        read_field(ec, EC_WAKE, &before) && before == original;
    bool wrote = ready && set_ewlo(ec, before, true);
    bool submitted = ready && ec->write && ec->phase == EC_DONE;
    bool checked = wrote && read_field(ec, EC_WAKE, &armed) && armed == (original | 1);
    struct wake_sample sample={0};
    bool paired = checked && (isolate ? wake_window(active,ec,armed,&sample,checkpoint) : lid_roundtrip(active, ec, armed));
    if (resumed(checkpoint)) return paired;
    /* Cleanup is independent of the GPE and readback verdicts. If the
     * transport desynchronized, no further command can safely be issued. */
    bool sampled = submitted && !ec->poisoned && read_field(ec, EC_WAKE, &live);
    bool cleared = sampled && (live & 1) && set_ewlo(ec, live, false);
    bool verified = sampled && read_field(ec, EC_WAKE, &final);
    /* A clean read showing our unchanged armed value permits one more
     * disarm attempt. Even recovered write loss fails this cycle. */
    bool retry = cleared && verified && final == (original | 1);
    if (retry) verified = set_ewlo(ec, final, false) && read_field(ec, EC_WAKE, &final);
    bool restored = verified && final == original && active_unchanged(active) &&
        read_field(ec, EC_LID, &lid) && (lid & 3) == 3;
    if (checkpoint && checkpoint->controller && (ec->poisoned || (submitted && (!verified || final != original))))
        checkpoint->controller->unsafe = true;
    bool ok = paired && live == armed && cleared && !retry && restored;
    if (sample.stop.reason && sample.phase)
        console_printf("air72-source-stop: phase=%s retained=%u reason=%s value=%x sleep=0\n",
            sample.phase,(uint64_t)(checkpoint && checkpoint->controller && checkpoint->controller->retained),
            sample.stop.reason,sample.stop.value);
    else if (sample.stop.reason)
        console_printf("air72-source-stop: sample=%u reason=%s value=%x sleep=0\n",
            (uint64_t)sample.samples+1,sample.stop.reason,(uint64_t)sample.stop.value);
    if(isolate)console_printf("air72-sources: before=%x ack=%u after=%x paired=%u samples=%u final=%x restored=%u pass=%u sleep=0\n",
        (uint64_t)sample.before,(uint64_t)sample.acknowledged,(uint64_t)sample.after,(uint64_t)sample.paired,
        (uint64_t)sample.samples,(uint64_t)sample.final,(uint64_t)sample.restored,(uint64_t)ok);
    console_printf("air72-arm: cycle=%u ready=%u wrote=%u checked=%u paired=%u cleared=%u retry=%u restored=%u poisoned=%u pass=%u\n",
        (uint64_t)cycle, (uint64_t)ready, (uint64_t)wrote, (uint64_t)checked, (uint64_t)paired,
        (uint64_t)cleared, (uint64_t)retry, (uint64_t)restored, (uint64_t)ec->poisoned, (uint64_t)ok);
    return ok;
}

/* The lid is already closed on entry to a real suspend. Wait for a
 * stable close before arming here too. Never acknowledge a pending GPE
 * or consume an EC query. An event seen before opening is ambiguous. */
static bool wait_lid(struct ec_transport *ec, bool open, unsigned limit, unsigned *samples,
                     uint32_t *status, bool *early) {
    unsigned stable=0;
    for (unsigned i=0; i<limit; ++i) {
        uint8_t lid;
        if (!timer_delay_us(20000) || !read_field(ec,EC_LID,&lid) || !(lid&2)) return false;
        ++*samples;
        *status=s3_read_status(S3_STATUS_AIR72);
        if ((*status&0xffff)==0xffff || (*status>>16)==0xff) return false;
        if ((!open || !(lid&1)) && (*status&(1u<<16))) *early=true;
        stable=((lid&1)==(unsigned)open)?stable+1:0;
        if (stable==5) return true;
    }
    return false;
}

/* A runtime EC notification and LID0._PRW are separate observations.
 * Capture the entire status bank without acknowledging any event or
 * consuming the EC query. No console traffic while the route is armed. */
struct lid_route {
    uint64_t low,high;
    uint32_t status;
    bool sci;
};

static bool sample_route(struct lid_route *sample) {
    uint8_t bank[16],status=inb(EC_COMMAND_PORT);
    for(unsigned i=0;i<16;i++) bank[i]=inb(GPE_STATUS+i);
    sample->low=pack(bank);
    sample->high=pack(bank+8);
    sample->sci=(status&0x20)!=0;
    sample->status=s3_read_status(S3_STATUS_AIR72);
    return !(status&EC_BUSY) && (sample->status&0xffff)!=0xffff &&
        bank[LID_BYTE]!=0xff && (sample->status>>16)==bank[LID_BYTE];
}

static void log_route(const char *phase,const struct lid_route *s) {
    console_printf("air72-route: phase=%s pm1=%x gpe0=%x gpe1=%x sci=%u\n",
        phase,(uint64_t)(s->status&0xffff),s->low,s->high,(uint64_t)s->sci);
}

static bool lid_signal(const struct snapshot *active, struct ec_transport *ec, uint8_t original, bool survey) {
    struct lid_route start={0},closed_sample={0},armed_sample={0},open_sample={0},late={0};
    bool captured=!survey || (sample_route(&start) && !(start.status&(1u<<16)));
    console_write("\n*** CLOSE THE LID NOW ***\n"
                  "Count to five, then open it and leave it open.\n"
                  "Awake signal test. Keep AC and USB attached. No buttons needed.\n");
    unsigned down=0,up=0;
    uint32_t closed_status=0,opened_status=0;
    bool early=false;
    uint8_t before=0,armed=0,live=0,final=0,lid=0,sleep=255;
    bool closed=console_sync() && wait_lid(ec,false,2250,&down,&closed_status,&early);
    if(survey)captured=captured && closed && sample_route(&closed_sample) &&
        closed_sample.status==closed_status;
    bool ready=captured && closed && !early && !(original&1) && original!=0xfe && active_unchanged(active) &&
        read_field(ec,EC_SLEEP,&sleep) && !sleep && read_field(ec,EC_WAKE,&before) && before==original &&
        read_field(ec,EC_LID,&lid) && (lid&3)==2 && active_unchanged(active);
    bool wrote=ready && set_ewlo(ec,before,true);
    bool submitted=ready && ec->write && ec->phase==EC_DONE;
    bool verified=wrote && read_field(ec,EC_WAKE,&armed) && armed==(original|1) &&
        read_field(ec,EC_LID,&lid) && (lid&3)==2 && active_unchanged(active);
    uint8_t saved=active->gpe[LID_BYTE];
    if (verified) outb(GPE_ENABLE+LID_BYTE,saved|1);
    bool paired=verified && inb(GPE_ENABLE+LID_BYTE)==(saved|1) &&
        read_field(ec,EC_WAKE,&live) && live==armed && !(inb(GPE_STATUS+LID_BYTE)&1);
    if(survey)captured=captured && paired && sample_route(&armed_sample) &&
        !(armed_sample.status&(1u<<16));
    /* Even on an early event, wait for reopen before returning to USB. */
    bool opened=closed && !ec->poisoned && wait_lid(ec,true,1500,&up,&opened_status,&early);
    if(survey) {
        captured=captured && opened && sample_route(&open_sample) && open_sample.status==opened_status;
        /* Observe a delayed assertion separately from the first stable
         * open. Do not call an old PM1 WAK_STS a fresh wake. */
        for(unsigned i=0;captured && i<25;i++)
            captured=timer_delay_us(20000) && read_field(ec,EC_LID,&lid) && (lid&3)==3;
        captured=captured && sample_route(&late);
    }
    uint8_t enabled=inb(GPE_ENABLE+LID_BYTE);
    if (verified && (enabled&1)) outb(GPE_ENABLE+LID_BYTE,enabled&~1u);
    bool masked_again=inb(GPE_ENABLE+LID_BYTE)==saved;
    bool sampled=submitted && !ec->poisoned && read_field(ec,EC_WAKE,&live);
    bool cleared=sampled && (live&1) && set_ewlo(ec,live,false);
    bool checked=sampled && read_field(ec,EC_WAKE,&final);
    bool retry=cleared && checked && final==(original|1);
    if (retry) checked=set_ewlo(ec,final,false) && read_field(ec,EC_WAKE,&final);
    struct snapshot now={0};
    bool restored=masked_again && (!submitted || (checked && final==original)) &&
        snapshot(&now) && same_routes(active,&now) && same_enables(active,&now) &&
        now.control==active->control && now.fixed==active->fixed &&
        read_field(ec,EC_SLEEP,&sleep) && !sleep && read_field(ec,EC_LID,&lid) && (lid&3)==3;
    bool observed=captured && closed && paired && enabled==(saved|1) && opened && up>=25 && !early &&
        live==armed && cleared && !retry && restored;
    bool pass=observed && (opened_status&(1u<<16));
    if(survey) {
        log_route("initial",&start);
        log_route("closed",&closed_sample);
        log_route("armed",&armed_sample);
        log_route("open",&open_sample);
        log_route("settled",&late);
        console_printf("air72-route: captured=%u observed=%u signal=%u late=%u sleep=0\n",
            (uint64_t)captured,(uint64_t)observed,(uint64_t)pass,
            (uint64_t)(observed && !pass && (late.status&(1u<<16))));
    }
    console_printf("air72-lid: closed=%u down=%u paired=%u opened=%u up=%u early=%u before=%x after=%x cleared=%u retry=%u restored=%u pass=%u sleep=0\n",
        (uint64_t)closed,(uint64_t)down,(uint64_t)paired,(uint64_t)opened,(uint64_t)up,(uint64_t)early,
        (uint64_t)closed_status,(uint64_t)opened_status,(uint64_t)cleared,(uint64_t)retry,
        (uint64_t)restored,(uint64_t)pass);
    return survey ? observed : pass;
}

static bool run_events(const volatile uint8_t *facs, enum air72_s3_check check,
                       const struct air72_checkpoint *checkpoint) {
    if (checkpoint && (check != AIR72_WAKE || !checkpoint->visit)) return false;
    struct air72_controller *owner=checkpoint ? checkpoint->controller : NULL;
    bool retained=owner && owner->retained;
    if (retained && (!owner->desktop || owner->unsafe || owner->resumed || !owner->decoded ||
        !masked())) return false;
    bool attend = check == AIR72_LID || check == AIR72_ROUTE;
    bool connect = check == AIR72_CONNECT || attend || check == AIR72_WAKE;
    bool check_sleep = check == AIR72_IRQ || connect;
    bool arm = check_sleep || check == AIR72_ARM;
    if (!arm && check != AIR72_EVENTS) return false;
    struct snapshot before = {0}, active = {0}, final = {0};
    uint8_t original[64];
    for (unsigned i = 0; i < sizeof original; ++i) original[i] = facs[i];
    const struct acpi_interrupt_source_override *iso = acpi_irq_override(9);
    bool route = (!iso || (!iso->bus && iso->source == 9 && iso->gsi == 9)) && snapshot(&before);
    uint8_t status = inb(EC_COMMAND_PORT);
    console_printf("air72-events-start: route=%u pic=%x low=%x high=%x control=%x fixed=%x gpe0=%x gpe1=%x ec=%x\n",
        (uint64_t)route, (uint64_t)before.pic, (uint64_t)before.low, (uint64_t)before.high,
        (uint64_t)before.control, (uint64_t)before.fixed, pack(before.gpe), pack(before.gpe+8), (uint64_t)status);
    if (pack(original) != 0x0000004053434146ull || original[32] != 1 ||
        original[36] || original[37] || original[38] || original[39] ||
        !route || before.control != (unsigned)retained || (before.fixed & ~POWER_BUTTON) || (before.gpe[LID_BYTE] & 1) ||
        (before.gpe[EC_BYTE] & 0x40) || (inb(GPE_STATUS+LID_BYTE) & 1) || (status & EC_BUSY) ||
        (original[16] & 3) || pack(original+24)) return false;
    for (unsigned i = 12; i < 16; ++i) if (original[i]) return false;
    for (unsigned i = 0; i < 16; ++i) {
        uint8_t pending = inb(GPE_STATUS+i) & before.gpe[i];
        if (pending) {
            console_printf("air72-events: refused=pending byte=%u pending=%x sleep=0\n", (uint64_t)i, (uint64_t)pending);
            return false;
        }
    }
    struct snapshot confirm = {0};
    if (!snapshot(&confirm) || !same_routes(&before, &confirm) || !same_enables(&before, &confirm) ||
        confirm.control != before.control || confirm.fixed != before.fixed) return false;

    /* A resumed Home already owns SCI_EN and has no firmware GPE
     * subscribers. Borrow just the fixed button, never send an SMI or
     * restore the old GPE enables on this path. */
    if (retained) {
        if (!pads_match(owner,0) || before.fixed || before.pic!=UINT16_MAX || before.low!=0x10000 || before.high ||
            pack(before.gpe) || pack(before.gpe+8) || inw(PM_CONTROL)!=1 ||
            inw(PM_ENABLE) || s3_read_status(S3_STATUS_AIR72)!=1) return false;
        outw(PM_ENABLE,POWER_BUTTON);
    }
    bool entered = retained ? inw(PM_ENABLE)==POWER_BUTTON : mode(true);
    bool admitted = snapshot(&active) && entered && active.control == 1 &&
        !(active.fixed & ~POWER_BUTTON) && same_routes(&before, &active) &&
        same_enables(&before, &active);
    struct ec_transport ec;
    ec_transport_init(&ec, (struct ec_io){0, ec_status, ec_data, ec_command, ec_address});
    uint8_t lid = 0, wake = 0, lid2 = 0, wake2 = 0;
    bool read = admitted && read_field(&ec, EC_LID, &lid) && read_field(&ec, EC_WAKE, &wake);
    bool profile = !before.fixed && active.fixed == POWER_BUTTON && before.pic == 0xffff &&
        before.low == 0x10000 && !before.high && !pack(before.gpe) &&
        pack(before.gpe+8) == (retained?0:0x0004004000000000ull);
    if (connect)
        read = read && profile && (lid & 3) == 3 && connect_ec(&active, &ec, wake);
    /* Require idle on both sides of arming, even after successful initialization. */
    uint8_t start_sleep = 0xff, end_sleep = 0xff;
    if (check_sleep)
        read = read && arm && read_field(&ec, EC_SLEEP, &start_sleep) && !start_sleep;
    bool toggled = read && (lid & 3) == 3 && lid_roundtrip(&active, NULL, 0);
    /* Admit writes only under the exact rollback profile from this Air. */
    if (arm && toggled) {
        toggled = profile && arm_cycle(&active, &ec, wake, 1, false, NULL) &&
            arm_cycle(&active, &ec, wake, 2, check == AIR72_WAKE, checkpoint);
    }
    if (resumed(checkpoint)) return toggled;
    bool stable = toggled && read_field(&ec, EC_WAKE, &wake2) && read_field(&ec, EC_LID, &lid2) &&
        wake == wake2 && (lid2 & 3) == 3;
    if (check_sleep) {
        stable = stable && read_field(&ec, EC_SLEEP, &end_sleep) && !end_sleep &&
            active_unchanged(&active);
        console_printf("air72-ecss: before=%u after=%u idle=%u\n",
            (uint64_t)start_sleep, (uint64_t)end_sleep, (uint64_t)stable);
    }
    if (stable && attend) stable=lid_signal(&active,&ec,wake,check==AIR72_ROUTE);
    bool exited = retained ? inw(PM_CONTROL)==1 : mode(false);
    bool route_ok = snapshot(&final) && same_routes(&before, &final);
    bool enables = same_enables(&before, &final);
    /* Repair only an observed 0 -> PWRBTN_EN transition that survived
     * DISABLE. Never touch PM1 status or replay unrelated enable bits. */
    bool repair = entered && exited && route_ok && enables && final.control==before.control && !before.fixed &&
        active.fixed == POWER_BUTTON && final.fixed == POWER_BUTTON && inw(PM_ENABLE) == POWER_BUTTON;
    if (repair) {
        outw(PM_ENABLE, before.fixed);
        final.fixed = inw(PM_ENABLE);
    }
    bool same = true;
    for (unsigned i = 0; i < sizeof original; ++i) if (original[i] != facs[i]) same = false;
    bool restored = exited && route_ok && enables && final.control==before.control && final.fixed == before.fixed && same;
    if (retained)
        restored = restored && snapshot(&confirm) && same_routes(&before,&confirm) &&
            same_enables(&before,&confirm) && confirm.control==1 && !confirm.fixed && pads_match(owner,0);
    if (checkpoint && checkpoint->controller && (!restored || ec.poisoned))
        checkpoint->controller->unsafe = true;
    console_printf("air72-events-active: entered=%u control=%x fixed=%x gpe0=%x gpe1=%x read=%u open=%u ac=%u ewlo=%u toggle=%u stable=%u phase=%u error=%u\n",
        (uint64_t)entered, (uint64_t)active.control, (uint64_t)active.fixed, pack(active.gpe), pack(active.gpe+8),
        (uint64_t)read, (uint64_t)(lid & 1), (uint64_t)((lid >> 1) & 1), (uint64_t)(wake & 1),
        (uint64_t)toggled, (uint64_t)stable, (uint64_t)ec.failed_phase, (uint64_t)ec.error);
    console_printf("air72-events-final: exited=%u control=%x fixed=%x gpe0=%x gpe1=%x repair=%u route=%u facs_same=%u restored=%u\n",
        (uint64_t)exited, (uint64_t)final.control, (uint64_t)final.fixed, pack(final.gpe), pack(final.gpe+8),
        (uint64_t)repair, (uint64_t)route_ok, (uint64_t)same, (uint64_t)restored);
    return stable && restored;
}

static bool roundtrip(const volatile uint8_t *facs, enum air72_s3_check check) {
    return run_events(facs, check, NULL);
}

static bool check_events(const volatile uint8_t *facs, enum air72_s3_check check,
                         const struct air72_checkpoint *checkpoint) {
    bool tables = air72_event_tables();
    bool pass = tables && (checkpoint ? run_events(facs, check, checkpoint) : roundtrip(facs, check));
    if (resumed(checkpoint)) return pass;
    console_printf("air72-events: tables=%u pass=%u sleep=0\n", (uint64_t)tables, (uint64_t)pass);
    return pass;
}

bool air72_event_check(const volatile uint8_t *facs, enum air72_s3_check check) {
    return check_events(facs, check, NULL);
}

bool air72_event_checkpoint(const volatile uint8_t *facs, const struct air72_checkpoint *checkpoint) {
    return checkpoint && check_events(facs, AIR72_WAKE, checkpoint);
}
