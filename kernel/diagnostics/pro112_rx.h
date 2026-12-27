#pragma once
#include <srvros/vtd_queue.h>
#include <srvros/device_watch.h>
#include <srvros/wifi_service.h>
#include "bcm4360_sta.h"
#include "../src/arch/x86_64/ioapic.h"

struct pro112_supervisor;
/* Optional reserved AP. arm publishes the target to the AP and waits
 * for its preflight with IRQs masked. CPU0 supplies its own absolute
 * teardown deadline and poll budget. Each optional wait step runs with
 * the caller's IRQ state restored and must be bounded independently.
 * No STA pointers on CPU1.
 * All queue callbacks and their clock belong exclusively to CPU1 from
 * handoff onward, including after an incomplete acknowledgement. */
struct pro112_cpu_watch {
    struct device_watch state;
    bool (*arm)(struct pro112_supervisor *,struct watch_target);
    uint64_t (*clock)(void);
    uint64_t deadline;
    unsigned polls;
    bool (*wait_step)(struct pro112_supervisor *);
};

/* Kept by the platform, never in STA memory or device-visible pages.
 * Pre-reserve a fresh queue job and a separately guarded PCI route.
 * The supervisor can trip key directly, without consulting STA. */
struct pro112_supervisor {
    /* Zero on the masked path. Live delivery belongs to the observed
     * SMBus peer. Its handler context is the original GSI 18 hold. */
    uint64_t peer_token;
    struct pro112_cpu_watch *watch;
    struct dma_cutoff key;
    const struct pci_device *card,*port;
    struct vtd_ticket ticket;
    struct vtd_job job;
    struct vtd_queue_io io;
    struct vtd_block block;
    bool (*config_owned)(void *,uint16_t);
    void *config_ctx;
};

/* One CPU0 attempt. Stable zeroed storage through reset on any failure.
 * The caller owns the original fenced BCM4360/RP03 pair, the platform's
 * shared input hold and an already verified D11 window. Its DMA provider
 * must independently prove firmware release, peer isolation, interrupt
 * exclusion and bounded recovery throughout. start publishes translations
 * without changing Command. drain verifies retirement after BME clears.
 * Only the independent supervisor may revoke a lost grant. No boot registration. */
enum pro112_startup_point { PRO112_HELD=1, PRO112_INIT_RETURN, PRO112_UP_RETURN,
                            PRO112_POWER, PRO112_CHANNEL, PRO112_RECEIVE };
/* CPU-owned evidence only. Late slots are never offered to the parser. */
struct pro112_rx_changes {
    unsigned sampled,late,changed_bytes;
    bool verified;
};
/* Copied advertisements only. No AP addresses or references to STA storage. */
struct pro112_networks {
    struct wifi_observation rows[8];
    unsigned count;
};
struct pro112_rx {
    struct sta_batch batch;
    struct pro112_rx_changes changes;
    struct pro112_networks networks;
#ifdef SRVROS_DMA_HOST_TEST
    /* Private packet order only. STA keeps its original descriptor order. */
    enum { RX_LINEAR, RX_LOWER_FIRST, RX_UPPER_FIRST } placement;
#endif
    struct pro112_supervisor *supervisor;
    struct pro112_cpu_watch *watch;
    bool watching,watch_closed;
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
    uint32_t base,tx_base[4],mac,channel;
    enum pro112_startup_point startup;
    bool admitted,attempted,master,switching,posted,retired;
    bool session,detached,input_released;
};
/* Supervisor CPU only, after the platform publishes the mappings. */
bool pro112_watch_start(struct pro112_supervisor *,struct watch_target,uint64_t now,
                        uint64_t gap,uint64_t limit);
/* The full STA session outlives its DMA domain. The original receipt
 * and PCI group stay pinned until the driver has actually detached. */
struct pro112_rx *pro112_rx_session_begin(const struct sta_bus *,struct sta_result *);
bool pro112_rx_session_check(struct pro112_rx *);
bool pro112_rx_radio_valid(const struct pro112_rx *);
bool pro112_rx_stopped(struct pro112_rx *);
bool pro112_rx_staged(struct pro112_rx *);
bool pro112_rx_session_end(struct pro112_rx *,bool detached);
bool pro112_rx_admit(const struct sta_bus *);
bool pro112_rx_check(const struct sta_bus *);
bool pro112_rx_revision(const struct sta_revision *);
bool pro112_rx_bind(struct pro112_rx *,struct pci_claim *,const struct pci_device *card,
                    const struct pci_device *port,const struct ioapic_hold *,const struct dma_provider *,
                    struct pro112_supervisor *);
/* If the other owner has a pending interrupt, keep our hold and let
 * that owner finish delivery. Never mask, reroute or acknowledge it. */
bool pro112_rx_release_input(struct pro112_rx *);
/* Serialized owner, after successful sta_prepare and input release.
 * Consumes the list even if the service is full. Pass NULL to discard.
 * The caller owns provider lifetime and wifi_service_remove. */
uint64_t pro112_rx_publish(struct pro112_rx *,const struct wifi_service_provider *);
