#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include "../kernel/src/arch/x86_64/air72_peers.inc"

static struct pci_device dev[26];
static uint32_t cfg[26][64];
static unsigned count, writes, log_bus[8], drop, pending, delay, bad_read;
static bool clock_failed;

uint64_t pci_device_count(void) { return count; }
const struct pci_device *pci_device_at(uint64_t n) { return n < count ? dev + n : NULL; }
uint32_t pci_read_config32(const struct pci_device *p, uint8_t off) {
    assert(!(off & 3));
    return cfg[p - dev][off / 4];
}
uint8_t pci_read_config8(const struct pci_device *p, uint8_t off) {
    return pci_read_config32(p, off & ~3) >> (8 * (off % 4));
}
uint16_t pci_read_config16(const struct pci_device *p, uint8_t off) {
    assert(!(off & 1));
    if (off == 4 && bad_read && writes == bad_read) {
        bad_read = 0;
        return UINT16_MAX;
    }
    if (off == 0x9a && writes == 2 && p->bus == 3 && pending) {
        pending--;
        return 0x20;
    }
    return pci_read_config32(p, off & ~3) >> (8 * (off % 4));
}
void pci_write_config16(const struct pci_device *p, uint8_t off, uint16_t value) {
    assert(off == 4 && (p->bus == 2 || p->bus == 3 || p->bus == 7));
    assert(writes < 8 && (pci_read_config16(p, 4) ^ value) == 4);
    log_bus[writes++] = p->bus;
    if (drop != writes) cfg[p - dev][1] = 0x100000 | value;
}
bool timer_delay_us(uint64_t us) {
    assert(us == 10);
    delay++;
    return !clock_failed;
}

static struct air_peer_hold setup(void) {
    count = 26;
    writes = drop = pending = delay = bad_read = 0;
    clock_failed = false;
    memset(cfg, 0, sizeof cfg);
    memset(dev, 0, sizeof dev);
    dev[3].device = 20;
    cfg[3][0] = 0x9cb18086;
    cfg[3][1] = 2;
    for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
        const struct air_peer_spec *s = &air_peers[i];
        struct pci_device *p = &dev[s->index];
        p->bus = s->bus;
        p->vendor_id = s->id;
        p->device_id = s->id >> 16;
        uint32_t *c = cfg[s->index];
        c[0] = s->id;
        c[1] = 0x100000 | s->original;
        c[2] = s->class_revision;
        c[4] = p->bar[0] = 0x12340000;
        c[11] = s->subsystem;
        c[13] = 0x40;
        c[0x40/4] = 0x9001;
        c[0x90/4] = 0x20010;
    }
    return (struct air_peer_hold){0};
}

static void originals(void) {
    assert(cfg[16][1] == 0x100006 && cfg[17][1] == 0x100006 &&
           cfg[18][1] == 0x100006 && cfg[25][1] == 0x100007 && cfg[3][1] == 2);
}

static void test_routes(void) {
    struct air_peer_hold hold = setup();
    for (unsigned i = 0; i < AIR_FUNCTIONS; ++i) {
        if (!cfg[i][0]) cfg[i][0] = ((i+1) << 16) | 0x8086;
        dev[i].vendor_id = cfg[i][0];
        dev[i].device_id = cfg[i][0] >> 16;
        if (i >= 4 && i < 4 + AIR_BRIDGES) {
            dev[i].class_code = 6;
            dev[i].subclass = 4;
            dev[i].header_type = 1;
            cfg[i][3] = 1 << 16;
        }
    }
    assert(air_peers_begin(&hold));
    struct air_routes state = {0};
    assert(!air_routes_check(&state, false) && air_routes_check(&state, true));
    assert(!air_routes_check(&state, true) && air_routes_check(&state, false));
    cfg[4][7] ^= 1u << 31; /* secondary status is volatile */
    assert(air_routes_check(&state, false));
    for (unsigned i = 0; i < AIR_FUNCTIONS; ++i) {
        unsigned end = dev[i].header_type ? 13 : 10;
        for (unsigned k = 0; k < end; ++k) {
            if (k == 2) continue;
            uint32_t bit = k == 3 ? (1u << 16) : 1;
            cfg[i][k] ^= bit;
            assert(!air_routes_check(&state, false) && state.command_only==(k==1));
            cfg[i][k] ^= bit;
        }
    }
    cfg[0][1]^=4;
    cfg[25][4]^=16;
    assert(!air_routes_check(&state, false) && !state.command_only);
    cfg[25][4]^=16;
    assert(!air_routes_check(&state, false) && state.command_only);
    cfg[0][1]^=4;
    --count;
    assert(!air_routes_check(&state, false) && !state.command_only);
    ++count;
    assert(air_routes_check(&state, false) && writes == 3);
    assert(air_peers_restore(&hold));
    assert(!air_routes_check(&state, false));
    puts("air72-resources: PASS commands, endpoints, bridge windows and status isolation");
}

int main(void) {
    test_routes();
    struct air_peer_hold hold = setup();
    pending = 3;
    assert(air_peers_begin(&hold) && writes == 3 && hold.checked == 2 && delay == 3);
    assert(hold.attempted == 11 && hold.verified == 11 && !air_peers_begin(&hold));
    assert(cfg[16][1] == 0x100002 && cfg[17][1] == 0x100002 && cfg[25][1] == 0x100003);
    /* Before publication, while live, and after timer delivery. */
    for (unsigned check = 3; check <= 5; check++)
        assert(air_peers_check(&hold, false) && hold.checked == check && writes == 3);
    assert(air_peers_restore(&hold));
    const unsigned order[] = {2,3,7,7,3,2};
    assert(writes == 6 && !memcmp(log_bus, order, sizeof order));
    originals();
    /* A pending transaction at any of the three checkpoints must fail
     * immediately without polling or making another command change. */
    for (unsigned phase = 3; phase <= 5; phase++) {
        for (unsigned i = 0; i < AIR_PEER_COUNT; i++) {
            hold = setup();
            assert(air_peers_begin(&hold));
            for (unsigned j = 3; j < phase; j++) assert(air_peers_check(&hold, false));
            cfg[air_peers[i].index][0x98/4] = 0x200000;
            assert(!air_peers_check(&hold, false) && hold.checked == phase - 1);
            assert(hold.failed_bus == air_peers[i].bus && !delay && writes == 3);
            assert(air_peers_restore(&hold) && writes == 6 && !memcmp(log_bus, order, sizeof order));
            originals();
        }
    }
    for (unsigned fault = 0; fault < 21; fault++) {
        hold = setup();
        uint32_t *c = cfg[25];
        switch (fault) {
        case 0: count--; break;
        case 1: cfg[3][1] |= 4; break;
        case 2: cfg[3][0]++; break;
        case 3: dev[16].bus++; break;
        case 4: c[0]++; break;
        case 5: c[1]++; break;
        case 6: c[2]++; break;
        case 7: c[3] |= 0x10000; break;
        case 8: c[4]++; break;
        case 9: c[11]++; break;
        case 10: c[13] = 0x41; break;
        case 11: c[13] = 0x20; break;
        case 12: c[0x40/4] = 0x4001; break;
        case 13: c[0x40/4] = 0x29010; break;
        case 14: c[13] = 0xfc; c[63] = 0x20010; break;
        case 15: c[0x90/4] = 0x420010; break;
        case 16: c[0x90/4] = UINT32_MAX; break;
        case 17: c[0x98/4] = 0x200000; break;
        case 18: cfg[18][0x98/4] = 0x40000; break;
        case 19: c[1] = 7; break;
        case 20: c[0x90/4] = 0x10; break;
        }
        assert(!air_peers_begin(&hold) && !writes && air_peers_restore(&hold));
    }
    for (unsigned i = 1; i <= 3; i++) {
        hold = setup();
        drop = i;
        assert(!air_peers_begin(&hold) && air_peers_restore(&hold));
        originals();
        hold = setup();
        bad_read = i;
        assert(!air_peers_begin(&hold) && air_peers_restore(&hold));
        originals();
        hold = setup();
        drop = i + 3;
        assert(air_peers_begin(&hold) && !air_peers_restore(&hold) && writes == 6);
    }
    for (unsigned i = 0; i < 2; i++) {
        hold = setup();
        pending = 1001;
        clock_failed = i;
        assert(!air_peers_begin(&hold) && delay == (i ? 1 : 1000) && air_peers_restore(&hold));
        originals();
    }
    for (unsigned i = 0; i < 4; i++) {
        hold = setup();
        assert(air_peers_begin(&hold));
        cfg[17][(unsigned[]){0,1,4,13}[i]] ^= 1;
        assert(!air_peers_check(&hold, false) && !air_peers_restore(&hold));
        assert(writes == 5 && log_bus[3] == 7 && log_bus[4] == 2);
    }
    hold = setup();
    assert(air_peers_begin(&hold));
    cfg[18][0x98/4] = 0x200000;
    assert(!air_peers_check(&hold, false) && air_peers_restore(&hold));
    originals();
    puts("air72-peers: PASS camera, WLAN, NHI, observed SSD, bounded pending, drift and reverse rollback");
}
