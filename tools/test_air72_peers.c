#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pci.h>
#include <srvros/timer.h>
#include "../kernel/src/arch/x86_64/air72_peers.inc"
static bool xhci_air72_wake_halted(const struct pci_device *, bool *);
#include "../kernel/src/arch/x86_64/air72_pci_wake.inc"

static struct pci_device dev[26];
static uint32_t cfg[26][64];
static unsigned count, writes, log_bus[8], drop, pending, delay, bad_read;
static bool clock_failed;
static unsigned usb_fault, usb_commands, assignments, probes, revocations;
static bool xhci_air72_wake_halted(const struct pci_device *p, bool *layout) {
    assert(p==dev+3 && (cfg[3][1]&0xfbff)==2 && cfg[3][4]==AIR_USB_BAR && !cfg[3][5]);
    assert(!probes++);
    if (usb_fault==28) cfg[3][1]|=4;
    *layout=usb_fault!=11 && usb_fault!=37;
    return *layout && usb_fault!=12 && usb_fault!=36;
}
void pci_write_config32(const struct pci_device *p, uint8_t off, uint32_t value) {
    assert(p==dev+3 && off==16 && value==AIR_USB_BAR && cfg[3][4]==4 && !cfg[3][5]);
    assert(!(cfg[3][1]&7) && !assignments++);
    if (usb_fault!=7) cfg[3][4]=value;
}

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
    if (p==dev+3) {
        uint16_t before=cfg[3][1];
        assert(off==4 && !(value&~0x402u) && (before&0x400)==(value&0x400));
        if (before&4) {
            assert((before^value)==4 && !revocations++ && !assignments && !probes && !usb_commands);
            if (usb_fault!=25) cfg[3][1]=0x100000|value;
            if (usb_fault==26) cfg[3][4]^=0x10000;
            return;
        }
        assert(before==(value^2u));
        assert(cfg[3][4]==AIR_USB_BAR && !cfg[3][5] && ++usb_commands<=2);
        if (usb_fault!=10 && !(usb_fault==17 && !value)) cfg[3][1]=0x100000|value;
        return;
    }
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

static void test_air_wake(void) {
    static const unsigned expected[]={
        AIR_PCI_SAME, AIR_USB_IDENTITY, AIR_USB_IDENTITY, AIR_USB_COMMAND, AIR_USB_ADDRESS,
        AIR_USB_ADDRESS, AIR_USB_ADDRESS, AIR_USB_ADDRESS, AIR_USB_DECODE, AIR_USB_DECODE,
        AIR_USB_DECODE, AIR_USB_LAYOUT, AIR_USB_HALT, AIR_PCI_COMMANDS, AIR_PCI_CHILD,
        AIR_PCI_ROOT, AIR_PCI_SAME, AIR_USB_DECODE, AIR_USB_IDENTITY, AIR_USB_IDENTITY,
        AIR_USB_DECODE, AIR_USB_IDENTITY, AIR_PCI_CHILD, AIR_USB_IDENTITY,
        42, 14, 14, 41, 14, 43, 44, 42, 13, 13, 22, 21, 24, 23, 21, 12, 13
    };
    for (usb_fault=0;usb_fault<sizeof expected/sizeof *expected;usb_fault++) {
        setup();
        usb_commands=assignments=probes=revocations=0;
        cfg[3][1]=0x100002; cfg[3][2]=0x0c033003; cfg[3][4]=dev[3].bar[0]=AIR_USB_BAR;
        cfg[3][11]=0x72708086; cfg[3][13]=0x70; cfg[3][0x70/4]=0x30001;
        for (unsigned i=0;i<AIR_FUNCTIONS;i++) {
            if (!cfg[i][0]) cfg[i][0]=((i+1)<<16)|0x8086;
            dev[i].vendor_id=cfg[i][0];
            dev[i].device_id=cfg[i][0]>>16;
            if (i>=16 && !dev[i].bus) dev[i].bus=6;
            if ((i>=8 && i<=12) || (i>=19 && i<=24)) {
                dev[i].class_code=6; dev[i].subclass=4; dev[i].header_type=1;
                cfg[i][3]=1<<16; cfg[i][1]=7;
            }
        }
        struct air_routes s={0};
        assert(air_routes_check(&s,true));
        cfg[3][1]=0x100000;
        cfg[3][4]=4;
        switch(usb_fault) {
        case 1: cfg[3][0]++; break;
        case 2: cfg[3][0x74/4]=3; break;
        case 3: cfg[3][1]|=1; break;
        case 4: cfg[3][4]=0xc2000004; break;
        case 5: cfg[3][5]=1; break;
        case 6: cfg[3][1]|=2; break;
        case 8: cfg[8][8]^=0x100000; break;
        case 9: cfg[1][1]=2; break;
        case 13: cfg[17][1]^=4; break;
        case 14: cfg[17][4]=4; break;
        case 15: cfg[2][4]=4; break;
        case 16: cfg[3][4]=AIR_USB_BAR; cfg[3][1]|=2; break;
        case 18: cfg[3][0x70/4]=0x7005; break;
        case 19: cfg[3][11]++; break;
        case 20: cfg[8][0]=UINT32_MAX; break;
        case 21: cfg[3][2]++; break;
        case 22: cfg[19][6]++; break;
        case 23: cfg[3][13]=0xff; break;
        case 24: cfg[3][1]|=4; break; /* lost BAR, DMA on */
        case 25: case 26: cfg[3][1]|=4; break; /* dropped write or moved BAR */
        case 27: cfg[3][1]|=0x406; cfg[3][4]=AIR_USB_BAR; break;
        case 28: cfg[3][1]|=6; cfg[3][4]=AIR_USB_BAR; break; /* master returns */
        case 29: cfg[3][1]|=4; cfg[2][4]=4; break;
        case 30: cfg[3][1]|=4; cfg[17][4]=4; break;
        case 31: cfg[3][1]|=6; cfg[3][4]=AIR_USB_BAR; break;
        case 32: cfg[3][1]|=5; break;
        case 33: cfg[3][1]|=0x8004; break;
        case 34: cfg[3][1]|=4; cfg[8][8]^=0x100000; break;
        case 35: cfg[3][1]|=6; break;
        case 36: case 37: cfg[3][1]|=0x404; break;
        case 38: cfg[3][1]|=4; cfg[3][4]=0xc2000004; break;
        case 39: cfg[3][1]|=4; cfg[3][0x74/4]=3; break;
        case 40: cfg[3][1]|=0xffff; break;
        }
        assert(air_wake_pci(&s)==expected[usb_fault]);
        assert(!writes);
        if (usb_fault>=24) {
            bool revoke=usb_fault<=31 || usb_fault==36 || usb_fault==37;
            bool decode=revoke && usb_fault!=25 && usb_fault!=26;
            bool temporary=decode && (usb_fault<27 || usb_fault==29 || usb_fault==30 || usb_fault>31);
            assert(revocations==revoke && probes==decode && assignments==temporary);
            assert(usb_commands==2u*temporary);
            if (revoke && usb_fault!=25 && usb_fault!=28) assert(!(cfg[3][1]&4));
            if (usb_fault==36 || usb_fault==37) assert((uint16_t)cfg[3][1]==0x400);
        } else if (!usb_fault || (usb_fault>=11 && usb_fault<=17) || usb_fault==22) {
            assert(probes==1 && assignments==(usb_fault!=16) && usb_commands==(usb_fault==16?0:2));
            assert((cfg[3][1]&7)==(usb_fault==16 || usb_fault==17 ? 2 : 0));
        } else {
            assert(!probes && assignments==(usb_fault==7 || usb_fault==10) && usb_commands==(usb_fault==10));
        }
    }
    puts("air72-pci-wake: PASS integrated xHCI master withdrawal, BAR recovery, active root conflicts, dropped writes and isolated downstream drift");
}

int main(void) {
    test_air_wake();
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
