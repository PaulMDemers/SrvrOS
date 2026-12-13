#include <srvros/sdhci.h>

/* SD Host Controller Simplified Specification, Part A2: standard register
 * layout and single-block PIO. This core assumes the owner has initialized the
 * selected high-capacity card and enabled status latching. */
enum {
    BLOCK_SIZE = 0x04, BLOCK_COUNT = 0x06, ARGUMENT = 0x08,
    TRANSFER_MODE = 0x0c, COMMAND = 0x0e, RESPONSE = 0x10,
    BUFFER = 0x20, PRESENT = 0x24, INT_STATUS = 0x30,
    CMD_INHIBIT = 1u, DATA_INHIBIT = 2u, CARD_PRESENT = 1u << 16,
    CMD_COMPLETE = 1u, TRANSFER_COMPLETE = 2u, READ_READY = 1u << 5,
    ERROR_STATUS = 0xffff8000u,
    R1_ERRORS = 0xfff9a000u,
    CMD17_READ = (17u << 8) | 0x3au
};

bool sdhci_pio_init(struct sdhci_pio *host, struct sdhci_pio_ops ops,
    void *context, uint64_t blocks, uint32_t poll_limit) {
    if (!host || !ops.read32 || !ops.write32 || !ops.write16 ||
        !blocks || blocks > (1ull << 32) || !poll_limit) return false;
    host->ops = ops;
    host->context = context;
    host->blocks = blocks;
    host->poll_limit = poll_limit;
    host->retired = false;
    return true;
}

void sdhci_pio_retire(struct sdhci_pio *host) {
    if (host) host->retired = true;
}

static bool wait_idle(struct sdhci_pio *h) {
    for (uint32_t i = 0; i < h->poll_limit; ++i) {
        uint32_t p = h->ops.read32(h->context, PRESENT);
        if (!(p & CARD_PRESENT)) return false;
        if (!(p & (CMD_INHIBIT | DATA_INHIBIT))) return true;
    }
    return false;
}

static bool wait_status(struct sdhci_pio *h, uint32_t wanted) {
    for (uint32_t i = 0; i < h->poll_limit; ++i) {
        if (!(h->ops.read32(h->context, PRESENT) & CARD_PRESENT)) return false;
        uint32_t status = h->ops.read32(h->context, INT_STATUS);
        if (status & ERROR_STATUS) return false;
        if (status & wanted) {
            h->ops.write32(h->context, INT_STATUS, wanted);
            return true;
        }
    }
    return false;
}

bool sdhci_pio_read_block(struct sdhci_pio *h, uint64_t lba, void *output) {
    if (!h || h->retired || !output || lba >= h->blocks || lba > 0xffffffffull)
        return false;
    uint8_t data[512];
    if (!wait_idle(h)) goto fail;
    /* Unknown prior errors require owner recovery, never silently clear them. */
    if (h->ops.read32(h->context, INT_STATUS) & ERROR_STATUS) goto fail;
    /* Clear only stale normal status owned by this operation. */
    h->ops.write32(h->context, INT_STATUS,
        CMD_COMPLETE | TRANSFER_COMPLETE | READ_READY);
    h->ops.write16(h->context, BLOCK_SIZE, 512);
    h->ops.write16(h->context, BLOCK_COUNT, 1);
    h->ops.write32(h->context, ARGUMENT, (uint32_t)lba);
    h->ops.write16(h->context, TRANSFER_MODE, 0x10); /* read, no DMA */
    h->ops.write16(h->context, COMMAND, CMD17_READ);
    if (!wait_status(h, CMD_COMPLETE) ||
        (h->ops.read32(h->context, RESPONSE) & R1_ERRORS) ||
        !wait_status(h, READ_READY)) goto fail;
    for (unsigned i = 0; i < 128; ++i) {
        uint32_t word = h->ops.read32(h->context, BUFFER);
        for (unsigned j = 0; j < 4; ++j) data[i * 4 + j] = (uint8_t)(word >> (j * 8));
    }
    if (!wait_status(h, TRANSFER_COMPLETE)) goto fail;
    for (unsigned i = 0; i < 512; ++i) ((uint8_t *)output)[i] = data[i];
    return true;
fail:
    h->retired = true;
    return false;
}
