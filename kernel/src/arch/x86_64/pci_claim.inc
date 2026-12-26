/* Included in pci.c so both ECAM and legacy writers use the same registry.
 * No MMIO, callbacks or delays under the registry lock. Acquisition refuses
 * an in-flight writer, including a reentrant claim from its transport. */
#include "../../pci_claim_internal.h"
#include <srvros/device_watch.h>
#include <srvros/vtd_legacy.h>

struct pci_reservation {
    const struct pci_claim *owner;
    const struct dma_domain *binding,*pin;
    bool used;
    const struct msi_route *route;
    struct vtd_requester irq;
    uint64_t generation;
    uint16_t ids[PCI_CLAIM_MEMBERS];
    unsigned count;
    enum pci_claim_state state;
};

static struct pci_reservation pci_reservations[PCI_MAX_DEVICES];
static uint64_t pci_generation;
static unsigned pci_claims, pci_writers;
static bool pci_scanning, pci_registry_busy;

static uint64_t registry_lock(void) {
    uint64_t flags = config_lock();
    while (__atomic_test_and_set(&pci_registry_busy, __ATOMIC_ACQUIRE))
        __asm__ volatile("pause");
    return flags;
}

static void registry_unlock(uint64_t flags) {
    __atomic_clear(&pci_registry_busy, __ATOMIC_RELEASE);
    config_unlock(flags);
}

static bool valid_bdf(const struct pci_device *d) {
    return d && d->device < 32 && d->function < 8;
}

static uint16_t requester_id(const struct pci_device *d) {
    return ((uint16_t)d->bus << 8) | (d->device << 3) | d->function;
}

static bool pci_reserved(uint16_t id) {
    if (!pci_claims) return false;
    for (unsigned i = 0; i < PCI_MAX_DEVICES; ++i) {
        const struct pci_reservation *r = &pci_reservations[i];
        for (unsigned j = 0; j < r->count; ++j)
            if (r->ids[j] == id) return true;
    }
    return false;
}

static bool pci_begin_write(const struct pci_device *d) {
    if (!valid_bdf(d)) return false;
    uint64_t flags = registry_lock();
    bool ok = !pci_scanning && !pci_reserved(requester_id(d)) && pci_writers != UINT32_MAX;
    if (ok) ++pci_writers;
    registry_unlock(flags);
    return ok;
}

static void pci_end_write(void) {
    uint64_t flags = registry_lock();
    --pci_writers;
    registry_unlock(flags);
}

static struct pci_reservation *reservation(const struct pci_claim *key) {
    if (!key || !key->generation) return 0;
    for (unsigned i = 0; i < PCI_MAX_DEVICES; ++i) {
        struct pci_reservation *r = &pci_reservations[i];
        if (r->owner == key && r->generation == key->generation) return r;
    }
    return 0;
}

bool pci_claim_open(struct pci_claim *key, const struct pci_device *const members[], unsigned count) {
    if (!key || !members || !count || count > PCI_CLAIM_MEMBERS) return false;
    uint64_t flags = registry_lock();
    bool ok = false;
    struct pci_reservation *slot = 0;
    struct pci_reservation next = {.count = count, .owner = key, .state = PCI_CLAIMED};
    if (key->generation || pci_scanning || pci_writers || pci_generation == UINT64_MAX) goto out;
    for (unsigned i = 0; i < PCI_MAX_DEVICES; ++i) {
        if (pci_reservations[i].owner == key) goto out;
        if (!slot && !pci_reservations[i].owner) slot = &pci_reservations[i];
    }
    if (!slot) goto out;
    for (unsigned i = 0; i < count; ++i) {
        const struct pci_device *d = members[i];
        if (!valid_bdf(d) || d->vendor_id == PCI_VENDOR_INVALID) goto out;
        uint16_t id = requester_id(d);
        if (pci_reserved(id)) goto out;
        for (unsigned j = 0; j < i; ++j)
            if (next.ids[j] == id) goto out;
        unsigned matches = 0;
        for (unsigned j = 0; j < device_count; ++j) {
            if (requester_id(&devices[j]) != id) continue;
            if (devices[j].vendor_id != d->vendor_id || devices[j].device_id != d->device_id)
                goto out;
            ++matches;
        }
        if (matches != 1) goto out;
        next.ids[i] = id;
    }
    key->generation = next.generation = ++pci_generation;
    *slot = next;
    ++pci_claims;
    ok = true;
out:
    registry_unlock(flags);
    return ok;
}

enum pci_claim_state pci_claim_state(const struct pci_claim *key) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    enum pci_claim_state state = r ? r->state : PCI_UNCLAIMED;
    registry_unlock(flags);
    return state;
}

bool pci_claim_requester(const struct pci_claim *key, uint16_t *id) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    bool ok = id && r && r->state != PCI_QUARANTINED;
    if (ok) *id = r->ids[0];
    registry_unlock(flags);
    return ok;
}

/* Require both original enumerated descriptors in requester-first order. */
bool pci_claim_pair(const struct pci_claim *key,const struct pci_device *device,const struct pci_device *port) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool endpoint=false,bridge=false;
    if (r && r->count==2 && r->state!=PCI_QUARANTINED) {
        for (unsigned i=0;i<device_count;i++) {
            if (device==devices+i && requester_id(device)==r->ids[0]) endpoint=true;
            if (port==devices+i && requester_id(port)==r->ids[1]) bridge=true;
        }
    }
    registry_unlock(flags);
    return endpoint && bridge;
}

static bool domain_available(const struct pci_reservation *r,const struct dma_domain *domain) {
    if (!domain || !r || r->state!=PCI_CLAIMED) return false;
    for (unsigned i=0;i<PCI_MAX_DEVICES;i++) {
        const struct pci_reservation *other=pci_reservations+i;
        if (other->binding==domain || (other!=r && other->pin==domain)) return false;
    }
    return true;
}

bool pci_claim_pin_domain(struct pci_claim *key,const struct dma_domain *domain) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=domain_available(r,domain) && !r->pin;
    if (ok) r->pin=domain;
    registry_unlock(flags);
    return ok;
}

bool pci_claim_unpin_domain(struct pci_claim *key,const struct dma_domain *domain) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=domain && r && r->state==PCI_CLAIMED && r->pin==domain;
    if (ok) {
        r->pin=0;
        r->used=false;
    }
    registry_unlock(flags);
    return ok;
}

bool pci_claim_attach(struct pci_claim *key, const struct dma_domain *domain) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    bool ok=domain_available(r,domain) && (!r->pin || (r->pin==domain && !r->used));
    if (ok) {
        if (r->pin) r->used=true;
        r->state = PCI_ATTACHED;
        r->binding = domain;
    }
    registry_unlock(flags);
    return ok;
}

bool pci_claim_bound(const struct pci_claim *key, const struct dma_domain *domain) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    bool ok = domain && r && r->state == PCI_ATTACHED && r->binding == domain;
    registry_unlock(flags);
    return ok;
}

bool pci_claim_irq_released(const struct pci_claim *key,const struct dma_domain *domain) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=domain && r && r->state==PCI_ATTACHED && r->binding==domain && !r->route;
    registry_unlock(flags);
    return ok;
}

bool pci_claim_matches_watch(const struct pci_claim *key,const struct watch_target *w) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=r && r->state==PCI_ATTACHED && r->ids[0]==w->requester &&
        (r->route ? w->vector && r->irq.vector==w->vector && r->irq.domain==w->domain &&
                    r->irq.interrupt_index==w->interrupt_index : !w->vector && !w->interrupt_index);
    registry_unlock(flags);
    return ok;
}

bool pci_claim_pin_msi(struct pci_claim *key,const struct msi_route *route,const struct vtd_requester *irq) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=route && r && !r->route && r->state==PCI_ATTACHED && irq && irq->source==r->ids[0];
    for (unsigned i=0;ok && i<PCI_MAX_DEVICES;i++)
        if (pci_reservations[i].route==route) ok=false;
    if (ok) { r->route=route; r->irq=*irq; }
    registry_unlock(flags);
    return ok;
}

bool pci_claim_unpin_msi(struct pci_claim *key, const struct msi_route *route) {
    uint64_t flags=registry_lock();
    struct pci_reservation *r=reservation(key);
    bool ok=route && r && r->route==route && r->state==PCI_ATTACHED;
    if (ok) r->route=0;
    registry_unlock(flags);
    return ok;
}

bool pci_claim_detach(struct pci_claim *key, const struct dma_domain *domain) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    bool ok = domain && r && r->state == PCI_ATTACHED && r->binding == domain && !r->route;
    if (ok) {
        r->binding = 0;
        r->state = PCI_CLAIMED;
    }
    registry_unlock(flags);
    return ok;
}

bool pci_claim_release(struct pci_claim *key) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    bool ok = r && r->state == PCI_CLAIMED && !r->pin;
    if (ok) {
        *r = (struct pci_reservation){0};
        key->generation = 0;
        --pci_claims;
    }
    registry_unlock(flags);
    return ok;
}

bool pci_claim_quarantine(struct pci_claim *key) {
    uint64_t flags = registry_lock();
    struct pci_reservation *r = reservation(key);
    if (r) r->state = PCI_QUARANTINED;
    registry_unlock(flags);
    return r != 0;
}
