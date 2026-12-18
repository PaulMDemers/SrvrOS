#include <assert.h>
#include <stdio.h>
#include "../kernel/src/drivers/bcm57765_probe.c"

static struct bcm_packet_memory memory;

void console_printf(const char *format, ...) {
    (void)format;
}

static const struct pci_device devices[] = {
    {.device=28, .vendor_id=0x8086, .device_id=0x1c10, .class_code=6, .subclass=4, .header_type=1},
    {.device=28, .function=1, .vendor_id=0x8086, .device_id=0x1c12, .class_code=6, .subclass=4, .header_type=1},
    {.bus=2, .vendor_id=0x14e4, .device_id=0x16b4, .bar={0xa040000c,0,0xa041000c}},
    {.bus=2, .function=1, .vendor_id=0x14e4, .device_id=0x16bc, .bar={0xa042000c}},
    {.bus=3, .vendor_id=0x14e4, .device_id=0x4331, .bar={0xa0600004}},
};
static uint32_t pci_config[sizeof devices / sizeof devices[0]][64];
static unsigned pci_writes;
static bool fail_sdxc_fence;

uint64_t pci_device_count(void) { return sizeof devices / sizeof devices[0]; }
const struct pci_device *pci_device_at(uint64_t index) { return &devices[index]; }

uint32_t pci_read_config32(const struct pci_device *p, uint8_t offset) {
    assert(p >= devices && p < devices + pci_device_count());
    if (p->bus && (pci_config[p->bus - 2][0x18 / 4] & 0xffffffu) != 0x010100u * p->bus)
        return UINT32_MAX;
    return pci_config[p - devices][offset / 4];
}

uint16_t pci_read_config16(const struct pci_device *p, uint8_t offset) {
    return pci_read_config32(p, offset & ~3u) >> ((offset & 2u) * 8);
}

uint8_t pci_read_config8(const struct pci_device *p, uint8_t offset) {
    return pci_read_config32(p, offset & ~3u) >> ((offset & 3u) * 8);
}

void pci_write_config32(const struct pci_device *p, uint8_t offset, uint32_t value) {
    if (p == &devices[2] && offset == HOST_CONTROL) {
        assert(!(pci_config[2][1] & PCI_BUS_MASTER) && !(value & 1));
    } else {
        assert((pci_config[0][1] & 7) == 0 && (pci_config[1][1] & 7) == 0);
        if (p->bus) assert((p == &devices[2] || p == &devices[3] || p == &devices[4]) && (pci_config[p - devices][1] & 7) == 0);
    }
    pci_writes++;
    pci_config[p - devices][offset / 4] = value;
}

void pci_write_config16(const struct pci_device *p, uint8_t offset, uint16_t value) {
    if (offset == PCI_COMMAND && !p->bus && (value & PCI_BUS_MASTER)) {
        for (unsigned i = 2; i < pci_device_count(); i++) assert(!(pci_config[i][1] & PCI_BUS_MASTER));
        assert(pci_config[0][0x18 / 4] == 0x20200 && pci_config[1][0x18 / 4] == 0x30300);
    }
    pci_writes++;
    if (fail_sdxc_fence && p == &devices[3]) return;
    unsigned shift = (offset & 2u) * 8;
    uint32_t *reg = &pci_config[p - devices][offset / 4];
    *reg = (*reg & ~(0xffffu << shift)) | ((uint32_t)value << shift);
}

static void s3_test_reset_routing(void) {
    for (unsigned i = 0; i < 2; i++) {
        pci_config[i][1] = 0;
        pci_config[i][0x18 / 4] = 0;
        pci_config[i][0x20 / 4] = 0;
        pci_config[i][0x24 / 4] = 0x00010001;
    }
    pci_config[2][0x10 / 4] = pci_config[2][0x18 / 4] = 0xc;
    pci_config[2][HOST_CONTROL / 4] = 0x40580003;
    pci_config[2][1] = pci_config[3][1] = pci_config[4][1] = 6;
}

static void test_s3_routing(void) {
    for (unsigned i = 0; i < pci_device_count(); i++) {
        pci_config[i][0] = (uint32_t)devices[i].device_id << 16 | devices[i].vendor_id;
        pci_config[i][1] = i < 2 ? 7 : 6;
    }
    for (unsigned i = 0; i < 2; i++) {
        pci_config[i][0x18 / 4] = 0x010100u * (i + 2);
        pci_config[i][0x40 / 4] = 0x10;
        pci_config[i][0x50 / 4] = 0x70110000;
        pci_config[i][0xa0 / 4] = 1;
    }
    pci_config[0][0x20 / 4] = 0xa070a070;
    pci_config[0][0x24 / 4] = 0xa041a041;
    pci_config[1][0x20 / 4] = 0xa060a060;
    pci_config[1][0x24 / 4] = 0x0001fff1;
    pci_config[2][1] = 0x402;
    pci_config[2][0x10 / 4] = 0xa040000c;
    pci_config[2][0x18 / 4] = 0xa041000c;
    pci_config[2][HOST_CONTROL / 4] = 0x405802ba;
    pci_config[2][0xac / 4] = pci_config[3][0xac / 4] = pci_config[4][0xd0 / 4] = 0x10;
    const struct bcm_packet nic = {.pci=&devices[2], .bar=0xa0400000};
    for (unsigned wake = 0; wake < 2; wake++) {
        assert(network_s3_pci_save(nic.pci));
        pci_config[3][1] = 6;
        pci_config[3][4] = 0xa042000c;
        assert(!pro81_network_s3_include_sdxc());
        pci_config[3][1] = 2;
        assert(pro81_network_s3_include_sdxc());
        pci_config[3][4] = 0xc;
        uint32_t host = pci_read_config32(nic.pci, HOST_CONTROL);
        s3_test_reset_routing();
        assert(pci_read_config32(nic.pci, 0) == UINT32_MAX);
        assert(network_s3_pci_restore(nic.pci));
        assert(pci_config[3][1] == 2 && pci_config[3][4] == 0xa042000c);
        assert(pci_config[0][1] == 7 && pci_config[1][1] == 7 && pci_config[2][1] == 0x402);
        assert(pci_config[2][0x10 / 4] == 0xa040000c && pci_config[2][0x18 / 4] == 0xa041000c);
        assert(packet_restore_host_control(nic.pci, host));
        assert(pci_config[2][HOST_CONTROL / 4] == 0x405802ba);
    }
    pci_config[4][1] = PCI_MEMORY;
    pci_config[4][0x10 / 4] = 0xa0600004;
    assert(network_s3_pci_save(&devices[4]));
    s3_test_reset_routing();
    pci_config[4][0x10 / 4] = 4;
    assert(network_s3_pci_restore(&devices[4]));
    assert(pci_config[4][1] == PCI_MEMORY && pci_config[4][0x10 / 4] == 0xa0600004);
    assert(!pci_config[2][1]);
    pci_config[2][1] = 0x402;
    pci_config[2][0x10 / 4] = 0xa040000c;
    pci_config[2][0x18 / 4] = 0xa041000c;
    assert(network_s3_pci_save(nic.pci));
    s3_test_reset_routing();
    fail_sdxc_fence = true;
    assert(!network_s3_pci_restore(nic.pci));
    assert(!pci_config[0][1] && !pci_config[1][1] && pci_config[2][0x10 / 4] == 0xc);
    pci_config[1][0x18 / 4] = 0x40400;
    unsigned prior_writes = pci_writes;
    assert(!network_s3_pci_restore(nic.pci) && pci_writes == prior_writes);
    assert(!packet_restore_host_control(nic.pci, UINT32_MAX) && pci_writes == prior_writes);
    puts("bcm57765-s3-pci: PASS two routing restores, downstream DMA fence before forwarding, failed fence and foreign route refusals");
}

int main(void) {
    /* Hardware TX can wrap and complete multiple submitted descriptors. */
    struct bcm_packet tx = { .memory = &memory, .tx_seen = 510, .tx_post = 1 };
    memory.status.tx_consumer = 0;
    packet_tx_reap(&tx);
    assert(tx.sent == 2 && tx.tx_seen == 0 && !tx.fault);
    memory.status.tx_consumer = 2;
    packet_tx_reap(&tx);
    assert(tx.fault && tx.tx_seen == 0 && tx.sent == 2);

    /* A standard-ring result uses its original slot until it is returned. */
    struct bcm_packet rx = { .memory = &memory, .rx_seen = 511, .rx_post = 63 };
    memory.status.rx_producer = 0;
    memory.returned[511] = (struct bcm_rx_bd){ .index_length = 64, .cookie = RX_COOKIE | 511u };
    const uint8_t *frame;
    uint16_t length;
    assert(packet_receive(&rx, &frame, &length));
    assert(frame == memory.rx_data[511] && length == 60 && rx.received == 1);
    memory.returned[511].index_length = 16;
    assert(packet_receive(&rx, &frame, &length));
    assert(!frame && !length && rx.dropped == 1);
    memory.returned[511].cookie = RX_COOKIE | 2u;
    assert(!packet_receive(&rx, &frame, &length) && rx.fault);

    rx.fault = false;
    memory.status.rx_producer = RX_POSTED;
    assert(!packet_receive(&rx, &frame, &length) && rx.fault);
    puts("bcm57765-packet: PASS TX wrap and progress bounds, RX wrap, length/FCS, cookie and posted bound");
    test_s3_routing();
}
