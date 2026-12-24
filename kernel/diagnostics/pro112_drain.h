#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The Mac can only inventory the unit. The single register request
 * and the alternate hardware profile exist in the test binary only. */
struct pro112_drain_io {
    void *ctx;
    uint64_t (*guard)(void *);
    bool (*read)(void *,unsigned,uint32_t *);
#ifdef PRO112_DRAIN_TEST
    bool (*write)(void *,unsigned,uint32_t);
    bool q35, replay_commands;
#ifdef PRO112_DRAIN_GUEST
    uint32_t predecessor; /* Guest allocation, never obtained from MMIO. */
#endif
#endif
};
struct pro112_drain_frame {
    uint64_t root, irta, context, iotlb;
    uint32_t pmen;
};
struct pro112_drain {
    const struct pro112_drain *self;
    struct pro112_drain_io io;
    struct pro112_drain_frame view[2];
    uint64_t first, last;
    unsigned reads, samples;
    bool observed;
#ifdef PRO112_DRAIN_TEST
    unsigned attempts, polls;
    bool complete;
#endif
};
bool pro112_drain_inventory(struct pro112_drain *,struct pro112_drain_io);
#ifdef PRO112_DRAIN_TEST
bool pro112_drain_exercise(struct pro112_drain *,struct pro112_drain_io);
#endif
