#ifndef SRVROS_SDHCI_H
#define SRVROS_SDHCI_H

#include <stdbool.h>
#include <stdint.h>

/* A transfer core, not a controller or card discovery driver. The owner must
 * exclusively claim a standard SDHCI register window, disable interrupt signal
 * delivery, enable command/data status latching, initialize and select an SDHC
 * or SDXC card with 512-byte block addressing, and determine its sector count.
 * MMIO callbacks must preserve the specified access width and ordering. No DMA
 * is used. The owner serializes all calls and must quiesce/reset the controller
 * before unmapping it; retirement here only prevents further submissions. */
struct sdhci_pio_ops {
    uint8_t (*read8)(void *context, uint16_t offset);
    uint16_t (*read16)(void *context, uint16_t offset);
    uint32_t (*read32)(void *context, uint16_t offset);
    void (*write32)(void *context, uint16_t offset, uint32_t value);
    void (*write16)(void *context, uint16_t offset, uint16_t value);
    void (*write8)(void *context, uint16_t offset, uint8_t value);
};

struct sdhci_pio {
    struct sdhci_pio_ops ops;
    void *context;
    uint64_t blocks;
    uint32_t poll_limit;
    bool retired;
};

/* The caller establishes the preconditions above. Invalid arguments refuse
 * without touching registers. poll_limit bounds each hardware wait. */
bool sdhci_pio_init(struct sdhci_pio *host, struct sdhci_pio_ops ops,
    void *context, uint64_t blocks, uint32_t poll_limit);
/* Exactly one 512-byte block. Failure after a hardware access retires the
 * core; output is unchanged on failure. No write or automatic recovery. */
bool sdhci_pio_read_block(struct sdhci_pio *host, uint64_t lba, void *output);
void sdhci_pio_retire(struct sdhci_pio *host);
/* QEMU-oriented initialization, restricted to standard SDHCI v2/v3,
 * 3.3 V and high-capacity SD cards. Exclusive owner supplies valid mapped
 * accessors; no IRQ handler or concurrent operation may touch the controller.
 * Poll limits bound each wait and ACMD41 attempts; they are not time units.
 * On any failure, owner must quiesce/reset before releasing the mapping. */
enum sdhci_card_stage {
    SDHCI_CARD_INVALID, SDHCI_CARD_RESET, SDHCI_CARD_CAPABILITIES,
    SDHCI_CARD_CLOCK, SDHCI_CARD_PRESENT, SDHCI_CARD_CMD0,
    SDHCI_CARD_CMD8, SDHCI_CARD_ACMD41, SDHCI_CARD_CMD2,
    SDHCI_CARD_CMD3, SDHCI_CARD_CMD9, SDHCI_CARD_CMD7,
    SDHCI_CARD_READY
};
struct sdhci_card {
    struct sdhci_pio pio;
    enum sdhci_card_stage stage;
    uint64_t blocks;
    uint16_t rca;
};
bool sdhci_card_init(struct sdhci_card *card, struct sdhci_pio_ops ops,
    void *context, uint32_t poll_limit);
#endif
