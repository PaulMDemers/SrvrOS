/* Isolated SDHC/SDXC read trial at 3.3 V, one bit and 400 kHz. */
enum {
    SDHCI_BLOCK_SIZE = 0x04,
    SDHCI_BLOCK_COUNT = 0x06,
    SDHCI_ARGUMENT = 0x08,
    SDHCI_TRANSFER_MODE = 0x0c,
    SDHCI_COMMAND = 0x0e,
    SDHCI_RESPONSE = 0x10,
    SDHCI_DATA = 0x20,
    SDHCI_HOST_CONTROL = 0x28,
    SDHCI_POWER_CONTROL = 0x29,
    SDHCI_CLOCK_CONTROL = 0x2c,
    SDHCI_TIMEOUT_CONTROL = 0x2e,
    SDHCI_RESET = 0x2f,
    SDHCI_IRQ_STATUS = 0x30,
    SDHCI_IRQ_ENABLE = 0x34,
    SDHCI_SIGNAL_ENABLE = 0x38,
    SDHCI_HOST_CONTROL_2 = 0x3e,
    SDHCI_INHIBIT = 3,
    SDHCI_DATA_ACTIVE = 1 << 2,
    SDHCI_WRITE_AVAILABLE = 1 << 10,
    SDHCI_READ_AVAILABLE = 1 << 11,
    SDHCI_DAT0 = 1 << 20,
    SDHCI_CARD_PRESENT = SDHCI_CARD_INSERTED | SDHCI_CARD_STABLE | SDHCI_CARD_DETECT,
    SDHCI_CLOCK_INTERNAL = 1,
    SDHCI_CLOCK_STABLE = 2,
    SDHCI_CLOCK_SD = 4,
    SDHCI_POWER_330 = 0x0e,
    SDHCI_POWER_ON = 1,
    SDHCI_RESET_ALL = 1,
    SDHCI_CMD_DONE = 1,
    SDHCI_DATA_DONE = 2,
    SDHCI_WRITE_READY = 1 << 4,
    SDHCI_BUFFER_READY = 1 << 5,
    SDHCI_CARD_REMOVAL = 1 << 7,
    SDHCI_IRQ_ERRORS = 0x07ff8000,
    SDHCI_IRQ_PIO = SDHCI_IRQ_ERRORS | SDHCI_CMD_DONE | SDHCI_DATA_DONE | SDHCI_BUFFER_READY | SDHCI_WRITE_READY,
    SDHCI_SINGLE_BLOCK = 1 << 1,
    SDHCI_TRANSFER_READ = 1 << 4,
    SDHCI_R2 = 1 | (1 << 3),
    SDHCI_R3 = 2,
    SDHCI_R1 = 2 | (1 << 3) | (1 << 4),
    SDHCI_R1B = SDHCI_R1 | 1,
    SDHCI_DATA_PRESENT = 1 << 5,
    SDXC_OCR_330 = (1 << 20) | (1 << 21),
    SDXC_R1_ERRORS = 0xfff9a008,
    SDXC_BLOCK_BYTES = 512,
    SDXC_POLL_US = 10,
    SDXC_COMMAND_US = 100000,
    SDXC_DATA_US = 1000000,
    SDXC_INIT_TRACE_COMMANDS = 24,
};

#define SDHCI8(regs, offset) (*(volatile uint8_t *)((regs) + (offset)))
#define SDHCI16(regs, offset) (*(volatile uint16_t *)((regs) + (offset)))
#define SDHCI32(regs, offset) (*(volatile uint32_t *)((regs) + (offset)))

struct sdxc_pio {
    volatile uint8_t *regs;
    unsigned commands, last_command;
    uint32_t rca;
    uint64_t io_deadline, first_write_lba, write_lbas;
    unsigned writes, confirmed_writes;
    bool read_failed, write_failed, programming, trace_init;
};

/* The read-only block registry retains the context until reboot. */
static struct sdxc_pio sdxc_io;

static bool sdxc_card_present(uint32_t present) {
    return present != UINT32_MAX && (present & SDHCI_CARD_PRESENT) == SDHCI_CARD_PRESENT;
}

static void sdxc_trace_state(const struct sdxc_pio *io, const char *step, bool ok, uint64_t start) {
    if (!io->trace_init) return;
    volatile uint8_t *regs = io->regs;
    console_printf("pro81-sdxc-init: step=%s ok=%u elapsed_us=%u present=%x irq=%x reset=%x power=%x clock=%x\n",
        step, (uint64_t)ok, timer_monotonic_us() - start, (uint64_t)SDHCI32(regs, SDHCI_PRESENT),
        (uint64_t)SDHCI32(regs, SDHCI_IRQ_STATUS), (uint64_t)SDHCI8(regs, SDHCI_RESET),
        (uint64_t)SDHCI8(regs, SDHCI_POWER_CONTROL), (uint64_t)SDHCI16(regs, SDHCI_CLOCK_CONTROL));
}

static bool sdxc_wait_present(volatile uint8_t *regs, uint32_t mask, uint32_t expected, unsigned timeout) {
    for (unsigned elapsed = 0; elapsed < timeout; elapsed += SDXC_POLL_US) {
        uint32_t present = SDHCI32(regs, SDHCI_PRESENT);
        if (!sdxc_card_present(present) ||
            (SDHCI32(regs, SDHCI_IRQ_STATUS) & (SDHCI_IRQ_ERRORS | SDHCI_CARD_REMOVAL))) return false;
        if ((present & mask) == expected) return true;
        if (!timer_delay_us(SDXC_POLL_US)) break;
    }
    return false;
}

static bool sdxc_wait_irq(volatile uint8_t *regs, uint32_t wanted, unsigned timeout) {
    for (unsigned elapsed = 0; elapsed < timeout; elapsed += SDXC_POLL_US) {
        uint32_t status = SDHCI32(regs, SDHCI_IRQ_STATUS);
        if ((status & (SDHCI_IRQ_ERRORS | SDHCI_CARD_REMOVAL)) ||
            !sdxc_card_present(SDHCI32(regs, SDHCI_PRESENT))) return false;
        if (status & wanted) {
            SDHCI32(regs, SDHCI_IRQ_STATUS) = wanted;
            return true;
        }
        if (!timer_delay_us(SDXC_POLL_US)) break;
    }
    return false;
}

static bool sdxc_reset(volatile uint8_t *regs) {
    SDHCI8(regs, SDHCI_RESET) = SDHCI_RESET_ALL;
    for (unsigned elapsed = 0; elapsed < SDXC_COMMAND_US; elapsed += SDXC_POLL_US) {
        if (!SDHCI8(regs, SDHCI_RESET)) return true;
        if (!timer_delay_us(SDXC_POLL_US)) break;
    }
    return false;
}

static bool sdxc_power_on(struct sdxc_pio *io, uint32_t caps, bool hotplug) {
    volatile uint8_t *regs = io->regs;
    uint64_t start = io->trace_init ? timer_monotonic_us() : 0;
    sdxc_trace_state(io, "before-reset", true, start);
    bool reset = sdxc_reset(regs);
    sdxc_trace_state(io, "reset", reset, start);
    if (!reset) return false;
    SDHCI32(regs, SDHCI_SIGNAL_ENABLE) = 0;
    SDHCI32(regs, SDHCI_IRQ_STATUS) = SDHCI_IRQ_PIO | SDHCI_CARD_REMOVAL;
    SDHCI32(regs, SDHCI_IRQ_ENABLE) = SDHCI_IRQ_PIO | (hotplug ? SDHCI_CARD_REMOVAL : 0);
    SDHCI8(regs, SDHCI_HOST_CONTROL) = 0;
    SDHCI16(regs, SDHCI_HOST_CONTROL_2) = 0;
    SDHCI8(regs, SDHCI_TIMEOUT_CONTROL) = 0x0e;
    SDHCI16(regs, SDHCI_CLOCK_CONTROL) = 0;
    SDHCI8(regs, SDHCI_POWER_CONTROL) = 0;
    bool power_off = !SDHCI8(regs, SDHCI_POWER_CONTROL) && timer_delay_us(20000);
    sdxc_trace_state(io, "power-off", power_off, start);
    if (!power_off) return false;
    SDHCI8(regs, SDHCI_POWER_CONTROL) = SDHCI_POWER_330;
    SDHCI8(regs, SDHCI_POWER_CONTROL) = SDHCI_POWER_330 | SDHCI_POWER_ON;
    bool power_on = SDHCI8(regs, SDHCI_POWER_CONTROL) == (SDHCI_POWER_330 | SDHCI_POWER_ON) &&
        timer_delay_us(10000);
    sdxc_trace_state(io, "power-on", power_on, start);
    if (!power_on) return false;

    /* SDHCI v3 divided clock. The captured base clock is 200 MHz. */
    unsigned base_khz = ((caps >> 8) & 0xff) * 1000;
    unsigned divisor = (base_khz + 799) / 800;
    uint16_t clock = (uint16_t)(((divisor & 0xff) << 8) | ((divisor & 0x300) >> 2) | SDHCI_CLOCK_INTERNAL);
    SDHCI16(regs, SDHCI_CLOCK_CONTROL) = clock;
    for (unsigned elapsed = 0; elapsed < SDXC_COMMAND_US; elapsed += SDXC_POLL_US) {
        uint16_t live = SDHCI16(regs, SDHCI_CLOCK_CONTROL);
        if (live == (clock | SDHCI_CLOCK_STABLE)) {
            SDHCI16(regs, SDHCI_CLOCK_CONTROL) = clock | SDHCI_CLOCK_SD;
            bool ready = SDHCI16(regs, SDHCI_CLOCK_CONTROL) == (live | SDHCI_CLOCK_SD) &&
                timer_delay_us(1000);
            sdxc_trace_state(io, "card-clock", ready, start);
            return ready;
        }
        if (live == UINT16_MAX || !timer_delay_us(SDXC_POLL_US)) break;
    }
    sdxc_trace_state(io, "internal-clock", false, start);
    return false;
}

static bool sdxc_command(struct sdxc_pio *io, unsigned cmd, uint32_t argument, uint16_t flags) {
    volatile uint8_t *regs = io->regs;
    uint64_t start = io->trace_init ? timer_monotonic_us() : 0;
    io->last_command = cmd;
    bool issued = sdxc_wait_present(regs, SDHCI_INHIBIT, 0, SDXC_COMMAND_US);
    bool completed = false;
    if (issued) {
        SDHCI32(regs, SDHCI_IRQ_STATUS) = SDHCI_IRQ_PIO;
        SDHCI32(regs, SDHCI_ARGUMENT) = argument;
        SDHCI16(regs, SDHCI_COMMAND) = (uint16_t)((cmd << 8) | flags);
        io->commands++;
        completed = sdxc_wait_irq(regs, SDHCI_CMD_DONE, SDXC_COMMAND_US);
    }
    if (io->trace_init && (!completed || io->commands <= SDXC_INIT_TRACE_COMMANDS))
        console_printf("pro81-sdxc-cmd: cmd=%u issued=%u completed=%u elapsed_us=%u present=%x irq=%x response=%x\n",
            (uint64_t)cmd, (uint64_t)issued, (uint64_t)completed, timer_monotonic_us() - start,
            (uint64_t)SDHCI32(regs, SDHCI_PRESENT), (uint64_t)SDHCI32(regs, SDHCI_IRQ_STATUS),
            (uint64_t)SDHCI32(regs, SDHCI_RESPONSE));
    return completed;
}

static bool sdxc_r1(struct sdxc_pio *io, unsigned cmd, uint32_t argument, uint16_t flags) {
    return sdxc_command(io, cmd, argument, flags) &&
        !(SDHCI32(io->regs, SDHCI_RESPONSE) & SDXC_R1_ERRORS);
}

static bool sdxc_card_ready(struct sdxc_pio *io) {
    return sdxc_r1(io, 13, io->rca, SDHCI_R1) &&
        (SDHCI32(io->regs, SDHCI_RESPONSE) & 0x1f00) == 0x0900;
}

static uint64_t sdxc_identify(struct sdxc_pio *io) {
    volatile uint8_t *regs = io->regs;
    if (!sdxc_command(io, 0, 0, 0) || !sdxc_command(io, 8, 0x1aa, SDHCI_R1) ||
        SDHCI32(regs, SDHCI_RESPONSE) != 0x1aa) return 0;

    uint32_t ocr = 0;
    uint64_t start = timer_monotonic_us();
    for (unsigned attempt = 0; attempt < 100 && timer_monotonic_us() - start < SDXC_DATA_US; attempt++) {
        if (!sdxc_r1(io, 55, 0, SDHCI_R1) || !(SDHCI32(regs, SDHCI_RESPONSE) & (1u << 5)) ||
            !sdxc_command(io, 41, SDXC_OCR_330 | (1u << 30), SDHCI_R3)) return 0;
        ocr = SDHCI32(regs, SDHCI_RESPONSE);
        if (ocr & (1u << 31)) break;
        if (!timer_delay_us(10000)) return 0;
    }
    if ((ocr >> 30) != 3 || !(ocr & SDXC_OCR_330) ||
        !sdxc_command(io, 2, 0, SDHCI_R2) || !sdxc_command(io, 3, 0, SDHCI_R1)) return 0;
    uint32_t r6 = SDHCI32(regs, SDHCI_RESPONSE);
    uint32_t rca = r6 & 0xffff0000;
    if (!rca || (r6 & 0xe000) || !sdxc_command(io, 9, rca, SDHCI_R2)) return 0;
    io->rca = rca;

    /* SDHCI strips the low CRC byte from a 136-bit response. */
    uint32_t csd_msb = (SDHCI32(regs, SDHCI_RESPONSE + 12) << 8) | SDHCI8(regs, SDHCI_RESPONSE + 11);
    uint32_t csd_hi = (SDHCI32(regs, SDHCI_RESPONSE + 8) << 8) | SDHCI8(regs, SDHCI_RESPONSE + 7);
    uint32_t csd_lo = (SDHCI32(regs, SDHCI_RESPONSE + 4) << 8) | SDHCI8(regs, SDHCI_RESPONSE + 3);
    if ((csd_msb >> 30) != 1) return 0;
    uint32_t c_size = ((csd_hi & 0x3f) << 16) | (csd_lo >> 16);
    uint64_t sectors = ((uint64_t)c_size + 1) * 1024;
    if (!sdxc_r1(io, 7, rca, SDHCI_R1B) || !sdxc_wait_irq(regs, SDHCI_DATA_DONE, SDXC_DATA_US) ||
        !sdxc_card_ready(io)) return 0;
    return sectors;
}

static bool sdxc_read_sector(struct sdxc_pio *io, uint32_t lba, uint8_t block[SDXC_BLOCK_BYTES]) {
    volatile uint8_t *regs = io->regs;
    if (!sdxc_wait_present(regs, SDHCI_INHIBIT, 0, SDXC_COMMAND_US)) return false;
    SDHCI16(regs, SDHCI_BLOCK_SIZE) = SDXC_BLOCK_BYTES;
    SDHCI16(regs, SDHCI_BLOCK_COUNT) = 1;
    SDHCI16(regs, SDHCI_TRANSFER_MODE) = SDHCI_TRANSFER_READ | SDHCI_SINGLE_BLOCK;
    if (!sdxc_r1(io, 17, lba, SDHCI_R1 | SDHCI_DATA_PRESENT) ||
        !sdxc_wait_irq(regs, SDHCI_BUFFER_READY, SDXC_DATA_US) ||
        !sdxc_wait_present(regs, SDHCI_READ_AVAILABLE, SDHCI_READ_AVAILABLE, SDXC_COMMAND_US)) return false;
    for (unsigned offset = 0; offset < SDXC_BLOCK_BYTES; offset += 4) {
        uint32_t word = SDHCI32(regs, SDHCI_DATA);
        for (unsigned byte = 0; byte < 4; byte++) block[offset + byte] = (uint8_t)(word >> (byte * 8));
    }
    return sdxc_wait_irq(regs, SDHCI_DATA_DONE, SDXC_DATA_US) &&
        sdxc_wait_present(regs, SDHCI_INHIBIT, 0, SDXC_COMMAND_US);
}

static void sdxc_hex(const uint8_t *bytes, uint64_t size, char *hex) {
    const char digits[] = "0123456789abcdef";
    for (uint64_t i = 0; i < size; i++) {
        hex[2 * i] = digits[bytes[i] >> 4];
        hex[2 * i + 1] = digits[bytes[i] & 15];
    }
    hex[2 * size] = '\0';
}

static void sdxc_digest(const uint8_t *data, uint64_t size, char hex[65]) {
    uint8_t digest[32];
    sha256_digest(data, size, digest);
    sdxc_hex(digest, sizeof digest, hex);
}

static bool sdxc_log_sector(struct sdxc_pio *io, uint32_t lba) {
    uint8_t block[SDXC_BLOCK_BYTES];
    if (!sdxc_read_sector(io, lba, block)) return false;
    char hex[65];
    sdxc_digest(block, sizeof block, hex);
    console_printf("pro81-sdxc-read: lba=%u bytes=512 sha256=%s\n", (uint64_t)lba, hex);
    return true;
}

static bool sdxc_write_sector(struct sdxc_pio *io, uint32_t lba, const uint8_t block[SDXC_BLOCK_BYTES]) {
    volatile uint8_t *regs = io->regs;
    uint32_t ready = SDHCI_INHIBIT | SDHCI_WRITE_PROTECT_LEVEL;
    if (!sdxc_wait_present(regs, ready, SDHCI_WRITE_PROTECT_LEVEL, SDXC_COMMAND_US)) return false;
    SDHCI16(regs, SDHCI_BLOCK_SIZE) = SDXC_BLOCK_BYTES;
    SDHCI16(regs, SDHCI_BLOCK_COUNT) = 1;
    SDHCI16(regs, SDHCI_TRANSFER_MODE) = SDHCI_SINGLE_BLOCK;
    if (!sdxc_r1(io, 24, lba, SDHCI_R1 | SDHCI_DATA_PRESENT) ||
        !sdxc_wait_irq(regs, SDHCI_WRITE_READY, SDXC_DATA_US) ||
        !sdxc_wait_present(regs, SDHCI_WRITE_AVAILABLE, SDHCI_WRITE_AVAILABLE, SDXC_COMMAND_US)) return false;
    io->programming = true;
    io->writes++;
    for (unsigned offset = 0; offset < SDXC_BLOCK_BYTES; offset += 4) {
        uint32_t word = 0;
        for (unsigned byte = 0; byte < 4; byte++) word |= (uint32_t)block[offset + byte] << (byte * 8);
        SDHCI32(regs, SDHCI_DATA) = word;
    }
    if (!sdxc_wait_irq(regs, SDHCI_DATA_DONE, SDXC_DATA_US) ||
        !sdxc_wait_present(regs, SDHCI_INHIBIT | SDHCI_DAT0, SDHCI_DAT0, SDXC_DATA_US)) return false;
    io->programming = false;
    if (!sdxc_card_ready(io)) return false;
    io->confirmed_writes++;
    return true;
}

#include "pro81_sdxc_mount.inc"

static bool sdxc_run_pio(volatile uint8_t *regs, uint32_t caps, enum pro81_sdxc_mode mode, bool *storage_retired) {
    /* Block registry contexts outlive the isolated mount and are invalidated
     * before the controller is retired. */
    struct sdxc_pio *io = &sdxc_io;
    *io = (struct sdxc_pio){.regs = regs};
    console_write("pro81-sdxc-read: initializing at 3.3 V, 400 kHz, one-bit PIO\n");
    bool powered = sdxc_power_on(io, caps, false);
    uint64_t sectors = powered ? sdxc_identify(io) : 0;
    console_printf("pro81-sdxc-read: powered=%u block_addressed=%u sectors=%u\n",
        (uint64_t)powered, (uint64_t)(sectors != 0), sectors);
    bool valid = sectors > 2048 && sectors - 1 <= UINT32_MAX;
    if (mode == PRO81_SDXC_MOUNT || mode == PRO81_SDXC_WRITE)
        return valid && sdxc_mount_partition(io, sectors, mode == PRO81_SDXC_WRITE, storage_retired);
    unsigned read = 0;
    if (valid) {
        const uint32_t lbas[] = {0, 1, 2048, (uint32_t)(sectors - 1)};
        for (; read < sizeof lbas / sizeof lbas[0]; read++)
            if (!sdxc_log_sector(io, lbas[read])) break;
    }
    console_printf("pro81-sdxc-read: blocks=%u commands=%u last_cmd=%u irq=%x present=%x\n",
        (uint64_t)read, (uint64_t)io->commands, (uint64_t)io->last_command,
        (uint64_t)SDHCI32(regs, SDHCI_IRQ_STATUS), (uint64_t)SDHCI32(regs, SDHCI_PRESENT));
    return read == 4;
}

static bool sdxc_retire_pio(volatile uint8_t *regs) {
    if (sdxc_io.programming) {
        /* Errors may remain latched. Check the physical busy line before
         * resetting or removing power from a possibly programming card. */
        for (unsigned elapsed = 0; elapsed < SDXC_DATA_US; elapsed += SDXC_POLL_US) {
            uint32_t present = SDHCI32(regs, SDHCI_PRESENT);
            uint32_t active = SDHCI_INHIBIT | SDHCI_DATA_ACTIVE;
            if (sdxc_card_present(present) && (present & (active | SDHCI_DAT0)) == SDHCI_DAT0) {
                sdxc_io.programming = false;
                break;
            }
            if (!timer_delay_us(SDXC_POLL_US)) break;
        }
        if (sdxc_io.programming) return false;
    }
    SDHCI32(regs, SDHCI_SIGNAL_ENABLE) = 0;
    SDHCI32(regs, SDHCI_IRQ_ENABLE) = 0;
    bool reset = sdxc_reset(regs);
    SDHCI16(regs, SDHCI_CLOCK_CONTROL) = 0;
    SDHCI8(regs, SDHCI_POWER_CONTROL) = 0;
    return reset && !SDHCI16(regs, SDHCI_CLOCK_CONTROL) && !SDHCI8(regs, SDHCI_POWER_CONTROL) &&
        !SDHCI32(regs, SDHCI_SIGNAL_ENABLE) && !SDHCI32(regs, SDHCI_IRQ_ENABLE);
}
