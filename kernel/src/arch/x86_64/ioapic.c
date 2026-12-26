#include <srvros/acpi.h>
#include <srvros/console.h>
#include <srvros/irq_handlers.h>
#include <srvros/vmm.h>

#include "ioapic.h"
#include "irq.h"
#ifdef SRVROS_PRO112_HOLD
#include "../../../diagnostics/pro112_route_hold.h"
#endif

#define IOAPIC_DEFAULT_PHYS 0xfec00000u
#define IOAPIC_VIRTUAL_BASE 0xffffc000fec00000ull
#define IOAPIC_REGSEL 0x00
#define IOAPIC_WINDOW 0x10
#define IOAPIC_ID 0x00
#define IOAPIC_VER 0x01
#define IOAPIC_REDTBL_BASE 0x10

#define IOAPIC_REDIR_MASKED (1u << 16)
#define IOAPIC_REDIR_TRIGGER_LEVEL (1u << 15)
#define IOAPIC_REDIR_ACTIVE_LOW (1u << 13)

static volatile uint32_t *ioapic;
static uint32_t gsi_base;
static uint32_t max_redirection_entry;

enum { HOLD_LIMIT=32, DELIVERY=1u<<12, REMOTE_IRR=1u<<14 };
struct held_route {
    const struct ioapic_hold *owner;
    uint64_t generation;
    uint32_t gsi, low, high;
    bool changed;
    const struct ioapic_hold *parent;
    uint64_t parent_generation;
    struct irq_peer peer;
};
static struct held_route held_routes[HOLD_LIMIT];
static uint64_t hold_generation;
static unsigned held_count;
static bool initializing;

static bool route_held(uint32_t gsi) {
    if (initializing) return true;
    if (held_count)
        for (unsigned i=0;i<HOLD_LIMIT;++i)
            if (held_routes[i].owner && held_routes[i].gsi==gsi) return true;
    return false;
}

static uint64_t lock(void) {
#ifdef SRVROS_IOAPIC_HOST_TEST
    return 0;
#else
    uint64_t f;__asm__ volatile("pushfq;popq %0;cli":"=r"(f)::"memory");return f;
#endif
}
static void unlock(uint64_t f) {
#ifdef SRVROS_IOAPIC_HOST_TEST
    (void)f;
#else
    if(f&(1ull<<9))__asm__ volatile("sti":::"memory");
#endif
}
#ifdef SRVROS_IOAPIC_HOST_TEST
uint32_t ioapic_test_read(uint8_t reg);
void ioapic_test_write(uint8_t reg,uint32_t value);
#endif
static uint32_t read_reg(uint8_t reg) {
#ifdef SRVROS_IOAPIC_HOST_TEST
    return ioapic_test_read(reg);
#else
    ioapic[IOAPIC_REGSEL / sizeof(uint32_t)] = reg;
    return ioapic[IOAPIC_WINDOW / sizeof(uint32_t)];
#endif
}

static void write_reg(uint8_t reg, uint32_t value) {
#ifdef SRVROS_IOAPIC_HOST_TEST
    ioapic_test_write(reg,value);
#else
    ioapic[IOAPIC_REGSEL / sizeof(uint32_t)] = reg;
    ioapic[IOAPIC_WINDOW / sizeof(uint32_t)] = value;
#endif
}

static uint32_t redirection_flags(uint16_t acpi_flags) {
    uint32_t flags = 0;
    uint16_t polarity = acpi_flags & 0x3;
    uint16_t trigger = (acpi_flags >> 2) & 0x3;

    if (polarity == 3) {
        flags |= IOAPIC_REDIR_ACTIVE_LOW;
    }

    if (trigger == 3) {
        flags |= IOAPIC_REDIR_TRIGGER_LEVEL;
    }

    return flags;
}

static bool route_gsi(uint8_t irq, uint32_t gsi, uint8_t vector, uint16_t acpi_flags) {
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_irq_blocked(gsi)) return false;
#endif
    if (ioapic == 0) {
        return false;
    }

    if (gsi < gsi_base || gsi - gsi_base > max_redirection_entry) {
        console_printf("ioapic: cannot route irq=%u gsi=%u\n",
            (uint64_t)irq,
            (uint64_t)gsi);
        return false;
    }

    uint32_t index = gsi - gsi_base;
    uint32_t low = vector | redirection_flags(acpi_flags);
    uint32_t high = 0;

    uint64_t saved=lock();
    if (route_held(gsi)) { unlock(saved); return false; }
    uint8_t reg=IOAPIC_REDTBL_BASE+index*2;
    write_reg(reg,read_reg(reg)|IOAPIC_REDIR_MASKED);
    write_reg(reg+1,high);
    write_reg(reg,low);
    unlock(saved);

    console_printf("ioapic: irq=%u gsi=%u vector=%u flags=%x\n",
        (uint64_t)irq,
        (uint64_t)gsi,
        (uint64_t)vector,
        (uint64_t)acpi_flags);
    return true;
}

#ifdef PRO121_RTC
/* Private diagnostic link only. Inspect IRQ8 before ordinary startup
 * masks all routes. Reuse this mapping in the normal return sequence. */
bool pro121_map_ioapic(void) {
    if (ioapic) return true;
#else
static bool map_and_initialize(void) {
#endif
    const struct acpi_ioapic_info *info = acpi_ioapic();
    uint32_t physical = IOAPIC_DEFAULT_PHYS;

    if (info != 0 && info->present) {
        physical = info->address;
        gsi_base = info->gsi_base;
    } else {
        gsi_base = 0;
        console_write("ioapic: using default qemu address\n");
    }

    if (!vmm_map_page(IOAPIC_VIRTUAL_BASE,
            physical,
            VMM_PAGE_WRITABLE | VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE)) {
        console_write("ioapic: mapping failed\n");
        return false;
    }

    ioapic = (volatile uint32_t *)IOAPIC_VIRTUAL_BASE;
    max_redirection_entry = (read_reg(IOAPIC_VER) >> 16) & 0xff;
    if(max_redirection_entry>119) {
        console_write("ioapic: unsupported redirection register range\n");ioapic=0;return false;
    }

    console_printf("ioapic: id=%u max_redir=%u phys=%x gsi_base=%u\n",
        (uint64_t)((read_reg(IOAPIC_ID) >> 24) & 0xf),
        (uint64_t)max_redirection_entry,
        (uint64_t)physical,
        (uint64_t)gsi_base);

#ifdef PRO121_RTC
    return true;
}

static bool map_and_initialize(void) {
    if (!pro121_map_ioapic()) return false;
#endif
    for (uint32_t i = 0; i <= max_redirection_entry; i++) {
        write_reg(IOAPIC_REDTBL_BASE + i * 2, IOAPIC_REDIR_MASKED);
        write_reg(IOAPIC_REDTBL_BASE + i * 2 + 1, 0);
    }

    return true;
}

bool ioapic_init(void) {
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_irq_blocked(UINT32_MAX)) return false;
#endif
    uint64_t flags=lock();
    if (held_count || initializing) { unlock(flags); return false; }
    initializing=true;
    unlock(flags);
    bool ok=map_and_initialize();
    flags=lock();
    initializing=false;
    unlock(flags);
    return ok;
}

bool ioapic_route_isa_irq(uint8_t irq, uint8_t vector) {
    uint32_t gsi = irq;
    uint16_t acpi_flags = 0;
    const struct acpi_interrupt_source_override *override = acpi_irq_override(irq);

    if (override != 0) {
        gsi = override->gsi;
        acpi_flags = override->flags;
    }

    return route_gsi(irq, gsi, vector, acpi_flags);
}

bool ioapic_route_pci_irq(uint8_t irq, uint8_t vector) {
    if (irq >= 16) {
        return false;
    }

    return route_gsi(irq, irq, vector, 0x000f);
}

static bool gsi_register(uint32_t gsi,uint8_t *reg) {
    if(!ioapic || gsi<gsi_base || gsi-gsi_base>max_redirection_entry || gsi-gsi_base>119)return false;
    *reg=IOAPIC_REDTBL_BASE+2*(gsi-gsi_base);return true;
}
/* Any stable-field change observed by any reader poisons all holders
 * of this input, even if the next observation matches the old route. */
static void observe_route(uint32_t gsi, uint32_t low, uint32_t high) {
    if (!held_count) return;
    for (unsigned i=0;i<HOLD_LIMIT;++i) {
        struct held_route *h=&held_routes[i];
        if (!h->owner || h->gsi!=gsi) continue;
        uint32_t varying=(h->low&IOAPIC_REDIR_MASKED) ? 0 : DELIVERY;
        if (varying && (h->low&IOAPIC_REDIR_TRIGGER_LEVEL)) varying|=REMOTE_IRR;
        if (((low^h->low)&~varying) || high!=h->high) h->changed=true;
    }
}

bool ioapic_hold_gsi(struct ioapic_hold *key,uint32_t gsi,uint32_t low,uint32_t high) {
    if (!key || (low&(DELIVERY|REMOTE_IRR))) return false;
    uint64_t flags=lock();
    struct held_route *slot=0;
    uint8_t reg;
    bool ok=false;
    if (initializing || key->generation || hold_generation==UINT64_MAX || !gsi_register(gsi,&reg))
        goto out;
    uint32_t a=read_reg(reg), b=read_reg(reg+1);
    observe_route(gsi,a,b);
    if (low!=a || high!=b) goto out;
    for (unsigned i=0;i<HOLD_LIMIT;++i) {
        struct held_route *h=&held_routes[i];
        if (h->owner==key || (h->owner && h->gsi==gsi && h->changed)) goto out;
        if (!h->owner) slot=h;
    }
    if (!slot) goto out;
    key->generation=++hold_generation;
    *slot=(struct held_route){.owner=key,.generation=key->generation,.gsi=gsi,.low=low,.high=high};
    ++held_count;
    ok=true;
out:
    unlock(flags);
    return ok;
}

bool ioapic_hold_join(struct ioapic_hold *key,const struct ioapic_hold *owner,uint32_t gsi,uint64_t token) {
    if (!owner || !key || owner==key) return false;
    uint64_t flags=lock();
    bool ok=false;
    for (unsigned i=0;i<HOLD_LIMIT;i++) {
        const struct held_route *h=&held_routes[i];
        if (h->owner!=owner || h->generation!=owner->generation || h->gsi!=gsi || h->changed) continue;
        if (h->parent) break;
        bool masked=(h->low&IOAPIC_REDIR_MASKED)!=0;
        unsigned vector=h->low&255;
        /* Only fixed, active-low level PCI delivery to CPU0 has a
         * matching shared handler here. Never infer line from GSI. */
        if (masked ? token!=0 : (!token || h->high || vector<IRQ_VECTOR_BASE ||
            vector>=IRQ_VECTOR_BASE+IRQ_COUNT ||
            (h->low&~255u)!=(IOAPIC_REDIR_TRIGGER_LEVEL|IOAPIC_REDIR_ACTIVE_LOW))) break;
        if (!ioapic_hold_gsi(key,gsi,h->low,h->high)) break;
        for (unsigned j=0;j<HOLD_LIMIT;j++) {
            struct held_route *child=&held_routes[j];
            if (child->owner!=key) continue;
            if (!masked && !irq_peer_pin(&child->peer,vector-IRQ_VECTOR_BASE,token,owner)) {
                /* Nothing published outside this critical section. */
                *child=(struct held_route){0};
                --held_count;
                key->generation=0;
                break;
            }
            child->parent=owner;
            child->parent_generation=owner->generation;
            ok=true;
            break;
        }
        break;
    }
    unlock(flags);
    return ok;
}

static bool verify_hold(const struct ioapic_hold *key,struct ioapic_hold *release,
                        const struct ioapic_hold *parent) {
    if (!key) return false;
    uint64_t flags=lock();
    bool ok=false;
    for (unsigned i=0;i<HOLD_LIMIT;++i) {
        struct held_route *h=&held_routes[i];
        if (h->owner!=key || h->generation!=key->generation) continue;
        uint8_t reg;
        if (!gsi_register(h->gsi,&reg)) h->changed=true;
        if (h->changed) break;
        uint32_t low=read_reg(reg), high=read_reg(reg+1);
        observe_route(h->gsi,low,high);
        if (h->changed) break;
        if (h->parent && (h->parent_generation!=h->parent->generation ||
            (!(h->low&IOAPIC_REDIR_MASKED) && !irq_peer_check(&h->peer)))) {
            h->changed=true;
            break;
        }
        if (release) {
            if (h->parent!=parent || (low&(DELIVERY|REMOTE_IRR))) break;
            bool pinned=false;
            for (unsigned j=0;j<HOLD_LIMIT;j++)
                if (held_routes[j].parent==key) pinned=true;
            if (pinned || (h->peer.token && !irq_peer_unpin(&h->peer))) break;
            *h=(struct held_route){0};
            release->generation=0;
            --held_count;
        }
        ok=true;
        break;
    }
    unlock(flags);
    return ok;
}

bool ioapic_hold_check(const struct ioapic_hold *key) { return verify_hold(key,0,0); }
bool ioapic_hold_release(struct ioapic_hold *key) { return verify_hold(key,key,0); }
bool ioapic_hold_leave(struct ioapic_hold *key,const struct ioapic_hold *owner) {
    return owner && verify_hold(key,key,owner);
}

bool ioapic_read_gsi(uint32_t gsi,uint32_t *low,uint32_t *high) {
    uint8_t reg;if(!low || !high || !gsi_register(gsi,&reg))return false;
    uint64_t f=lock();
    *low=read_reg(reg);
    *high=read_reg(reg+1);
    observe_route(gsi,*low,*high);
    unlock(f);
    return true;
}
bool ioapic_prepare_gsi(uint32_t gsi,uint8_t vector,bool active_low,bool level) {
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_irq_blocked(gsi)) return false;
#endif
    uint8_t reg;if(vector<IRQ_VECTOR_BASE || vector>=IRQ_VECTOR_BASE+IRQ_COUNT || !gsi_register(gsi,&reg))return false;
    uint64_t f=lock();
    if (route_held(gsi)) { unlock(f); return false; }
    uint32_t old=read_reg(reg);
    if(!(old&IOAPIC_REDIR_MASKED) || (old&((1u<<12)|(1u<<14)))) { unlock(f);return false; }
    uint32_t low=vector|IOAPIC_REDIR_MASKED|(active_low?IOAPIC_REDIR_ACTIVE_LOW:0)|(level?IOAPIC_REDIR_TRIGGER_LEVEL:0);
    write_reg(reg,old|IOAPIC_REDIR_MASKED);write_reg(reg+1,0);write_reg(reg,low);
    bool ok=(read_reg(reg)&(0xfff|IOAPIC_REDIR_MASKED|IOAPIC_REDIR_ACTIVE_LOW|IOAPIC_REDIR_TRIGGER_LEVEL))==low && read_reg(reg+1)==0;
    unlock(f);return ok;
}
bool ioapic_mask_gsi(uint32_t gsi,bool masked) {
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_irq_blocked(gsi)) return false;
#endif
    uint8_t reg;if(!gsi_register(gsi,&reg))return false;
    uint64_t f=lock();
    if (route_held(gsi)) { unlock(f); return false; }
    uint32_t low=read_reg(reg);
    if(!masked && ((low&0xff)<IRQ_VECTOR_BASE || (low&0xff)>=IRQ_VECTOR_BASE+IRQ_COUNT)) { unlock(f);return false; }
    write_reg(reg,masked?low|IOAPIC_REDIR_MASKED:low&~IOAPIC_REDIR_MASKED);
    bool ok=((read_reg(reg)&IOAPIC_REDIR_MASKED)!=0)==masked;
    if(!ok)write_reg(reg,read_reg(reg)|IOAPIC_REDIR_MASKED);
    unlock(f);return ok;
}

bool ioapic_restore_masked_gsi(uint32_t gsi, uint32_t low, uint32_t high) {
#ifdef SRVROS_PRO112_HOLD
    if (pro112_hold_irq_blocked(gsi)) return false;
#endif
    uint8_t reg;
    const uint32_t pending = (1u << 12) | (1u << 14);
    if (!gsi_register(gsi, &reg) || !(low & IOAPIC_REDIR_MASKED) ||
        (low & pending) || (high & 0x00ffffff)) return false;
    uint64_t flags = lock();
    if (route_held(gsi)) { unlock(flags); return false; }
    uint32_t current = read_reg(reg);
    if (!(current & IOAPIC_REDIR_MASKED) || (current & pending)) {
        unlock(flags);
        return false;
    }
    write_reg(reg, current | IOAPIC_REDIR_MASKED);
    write_reg(reg + 1, high);
    write_reg(reg, low);
    bool ok = read_reg(reg) == low && read_reg(reg + 1) == high;
    if (!ok) write_reg(reg, read_reg(reg) | IOAPIC_REDIR_MASKED);
    unlock(flags);
    return ok;
}
