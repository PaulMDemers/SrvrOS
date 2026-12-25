#pragma once
#include <srvros/dma.h>
#include "bcm4360_sta.h"
#include "../src/arch/x86_64/ioapic.h"

/* One CPU0 attempt. Stable zeroed storage through reset on any failure.
 * The caller owns the original fenced BCM4360/RP03 pair, the platform's
 * shared input hold and an already verified D11 window. Its DMA provider
 * must independently prove firmware release, peer isolation, interrupt
 * exclusion and bounded recovery throughout. start publishes translations
 * without changing Command. drain verifies retirement after BME clears.
 * This transport issues the only Command transitions. No boot registration. */
struct pro112_rx {
    struct sta_batch batch;
    struct dma_provider platform;
    struct dma_domain domain;
    struct dma_buffer ring,data;
    struct pci_claim *claim;
    const struct pci_device *card,*port;
    const struct ioapic_hold *owner;
    struct ioapic_hold input;
    const struct sta_bus *bus;
    const uint8_t *pool;
    uint32_t pool_base,capacity;
    volatile uint32_t *regs;
    const struct sta_result *result;
    uint64_t claim_epoch,input_epoch,ring_ticket,data_ticket;
    uint32_t base;
    bool admitted,attempted,master,switching,posted,retired;
};
bool pro112_rx_admit(const struct sta_bus *);
bool pro112_rx_check(const struct sta_bus *);
bool pro112_rx_revision(const struct sta_revision *);
bool pro112_rx_bind(struct pro112_rx *,struct pci_claim *,const struct pci_device *card,
                    const struct pci_device *port,const struct ioapic_hold *,const struct dma_provider *);
/* If the other owner has a pending interrupt, keep our hold and let
 * that owner finish delivery. Never mask, reroute or acknowledge it. */
bool pro112_rx_release_input(struct pro112_rx *);
