#ifndef SRVROS_BCM4360_STA_H
#define SRVROS_BCM4360_STA_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Local 6.30.223.271 amd64 STA interface, per wlc_pub.h and wlioctl.h.
 * This is a single attach / revision query / detach, never wlc_up(). */
struct sta_revision {
    uint32_t vendor, device, radio, chiprev, core, board, board_vendor, boardrev;
    uint32_t driver, ucode, bus, chip, phy, phyrev, analog, package, nvram;
};
struct sta_bus {
    volatile uint8_t *regs, *ram;
    uint32_t base, ram_base;
    uint8_t *pool;
    uint32_t physical, capacity;
    unsigned (*read)(unsigned offset);
    bool (*write)(unsigned offset,unsigned value);
    uint64_t (*now)(void);
    bool (*delay)(uint64_t);
};
struct sta_result {
    unsigned error, refused, detail, allocated, peak, reads, writes, timers, pending;
    bool attached, queried;
    struct sta_revision rev;
};
bool sta_matches(uint16_t vendor,uint16_t device);
bool sta_attach(const struct sta_bus *bus,struct sta_result *result);
void air_bcm4360_probe(void);
void air_bcm4360_result(void);
bool air_bcm4360_retired(void);
#endif
