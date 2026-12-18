/* MacBookPro8,1 routing qualified by the two native root-port traces. */
enum {
    S3_PCI_FORWARDING = 7,
    S3_PCI_BRIDGE_BUSES = 0x18,
    S3_PCI_BRIDGE_IO = 0x1c,
    S3_PCI_BRIDGE_CONTROL = 0x3e,
    S3_PCI_SECONDARY_RESET = 1 << 6,
    S3_PCIE_ROOT_CAP = 0x40,
    S3_PCIE_PM_CAP = 0xa0,
    S3_PCIE_DLL_ACTIVE = 1 << 13,
};

/* Bus numbers, memory base/limit, prefetchable window, and upper I/O. */
static const uint8_t wired_s3_route_registers[] = { 0x18, 0x20, 0x24, 0x28, 0x2c, 0x30 };

static struct {
    struct wired_s3_port {
        const struct pci_device *pci;
        uint32_t routing[sizeof wired_s3_route_registers];
        uint16_t io, command;
    } ports[2];
    const struct pci_device *ethernet, *sdxc, *wifi, *active;
    uint32_t bars[4];
    uint16_t command, sdxc_command;
    unsigned bar_count;
} wired_s3_pci;

static bool wired_s3_port_link(const struct pci_device *p) {
    if (!p || pci_read_config32(p, 0) != ((uint32_t)p->device_id << 16 | 0x8086u) ||
        pci_read_config8(p, S3_PCIE_ROOT_CAP) != 0x10 || pci_read_config8(p, S3_PCIE_PM_CAP) != 1)
        return false;
    uint16_t link = pci_read_config16(p, S3_PCIE_ROOT_CAP + 0x12);
    return link != UINT16_MAX && (link & S3_PCIE_DLL_ACTIVE) &&
        !(pci_read_config16(p, S3_PCIE_PM_CAP + 4) & PM_STATE) &&
        !(pci_read_config16(p, S3_PCI_BRIDGE_CONTROL) & S3_PCI_SECONDARY_RESET);
}

static bool network_s3_pci_save(const struct pci_device *active) {
    wired_s3_pci.sdxc_command = 0;
    wired_s3_pci.ports[0].pci = wired_s3_pci.ports[1].pci = NULL;
    wired_s3_pci.ethernet = wired_s3_pci.sdxc = wired_s3_pci.wifi = wired_s3_pci.active = NULL;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *p = pci_device_at(i);
        if (!p->bus && p->device == 28 && p->function <= 1 && p->vendor_id == 0x8086 &&
            p->device_id == (p->function ? 0x1c12 : 0x1c10) && p->class_code == 6 &&
            p->subclass == 4 && (p->header_type & 0x7f) == 1)
            wired_s3_pci.ports[p->function].pci = p;
        if (p->bus != 2 && p->bus != 3) continue;
        if (p->bus == 2 && !p->device && !p->function &&
            pci_read_config32(p, 0) == 0x16b414e4u) wired_s3_pci.ethernet = p;
        else if (p->bus == 2 && !p->device && p->function == 1 &&
            pci_read_config32(p, 0) == 0x16bc14e4u) wired_s3_pci.sdxc = p;
        else if (p->bus == 3 && !p->device && !p->function &&
            pci_read_config32(p, 0) == 0x433114e4u) wired_s3_pci.wifi = p;
        else return false;
    }
    if (!wired_s3_pci.ethernet || !wired_s3_pci.sdxc || !wired_s3_pci.wifi ||
        (active != wired_s3_pci.ethernet && active != wired_s3_pci.wifi)) return false;
    for (unsigned i = 0; i < 2; i++) {
        struct wired_s3_port *port = &wired_s3_pci.ports[i];
        const struct pci_device *p = port->pci;
        if (!wired_s3_port_link(p)) return false;
        port->command = pci_read_config16(p, PCI_COMMAND);
        port->io = pci_read_config16(p, S3_PCI_BRIDGE_IO);
        for (unsigned j = 0; j < sizeof wired_s3_route_registers; j++)
            port->routing[j] = pci_read_config32(p, wired_s3_route_registers[j]);
        if (port->command == UINT16_MAX || !(port->command & PCI_MEMORY) ||
            (port->routing[0] & 0xffffffu) != 0x010100u * (i + 2)) return false;
    }

    wired_s3_pci.command = pci_read_config16(active, PCI_COMMAND);
    if ((wired_s3_pci.command & (PCI_MEMORY | PCI_BUS_MASTER)) != PCI_MEMORY) return false;
    wired_s3_pci.bar_count = active == wired_s3_pci.ethernet ? 4 : 2;
    for (unsigned i = 0; i < wired_s3_pci.bar_count; i++) {
        wired_s3_pci.bars[i] = pci_read_config32(active, 0x10 + 4 * i);
        if (wired_s3_pci.bars[i] != active->bar[i]) return false;
    }
    wired_s3_pci.active = active;
    return true;
}

static bool wired_s3_set_command(const struct pci_device *p, uint16_t command) {
    if (pci_read_config16(p, PCI_COMMAND) != command) pci_write_config16(p, PCI_COMMAND, command);
    return pci_read_config16(p, PCI_COMMAND) == command;
}

static bool wired_s3_restore_port(const struct wired_s3_port *port) {
    const struct pci_device *p = port->pci;
    /* Forwarding is off while restoring base/limit registers. The bus number
     * write opens configuration cycles to the endpoint, with DMA still gated. */
    if (pci_read_config16(p, S3_PCI_BRIDGE_IO) != port->io)
        pci_write_config16(p, S3_PCI_BRIDGE_IO, port->io);
    for (unsigned i = 1; i < sizeof wired_s3_route_registers; i++)
        pci_write_config32(p, wired_s3_route_registers[i], port->routing[i]);
    pci_write_config32(p, S3_PCI_BRIDGE_BUSES, port->routing[0]);
    for (unsigned i = 0; i < sizeof wired_s3_route_registers; i++) {
        if (pci_read_config32(p, wired_s3_route_registers[i]) != port->routing[i]) return false;
    }
    return pci_read_config16(p, S3_PCI_BRIDGE_IO) == port->io;
}

static bool wired_s3_fence_endpoint(const struct pci_device *p, uint32_t id, uint8_t pcie_cap) {
    if (pci_read_config32(p, 0) != id || pci_read_config8(p, pcie_cap) != 0x10) return false;
    uint16_t command = pci_read_config16(p, PCI_COMMAND);
    if (command == UINT16_MAX || !wired_s3_set_command(p, command & ~S3_PCI_FORWARDING)) return false;
    uint16_t status = pci_read_config16(p, pcie_cap + 0x0a);
    return status != UINT16_MAX && !(status & PCI_EXP_PENDING);
}

/* Only the desktop with an admitted, idle PIO reader requests this.
 * Its BAR shares the Ethernet bridge. Keep DMA disabled throughout. */
bool pro81_network_s3_include_sdxc(void) {
    const struct pci_device *slot = wired_s3_pci.sdxc;
    if (!wired_s3_pci.active || !slot || slot->bar[0] != 0xa042000c || slot->bar[1] ||
        pci_read_config32(slot, 0x10) != slot->bar[0] || pci_read_config32(slot, 0x14)) return false;
    uint16_t command = pci_read_config16(slot, PCI_COMMAND);
    if ((command & S3_PCI_FORWARDING) != PCI_MEMORY) return false;
    wired_s3_pci.sdxc_command = command;
    return true;
}

static bool network_s3_pci_restore(const struct pci_device *active) {
    if (!active || active != wired_s3_pci.active) return false;
    struct wired_s3_port *ports = wired_s3_pci.ports;
    for (unsigned i = 0; i < 2; i++) {
        const struct pci_device *p = ports[i].pci;
        if (!wired_s3_port_link(p)) return false;
        uint16_t command = pci_read_config16(p, PCI_COMMAND);
        uint32_t buses = pci_read_config32(p, S3_PCI_BRIDGE_BUSES);
        if ((command && command != ports[i].command) || (buses && buses != ports[i].routing[0])) return false;
    }

    bool routed = wired_s3_set_command(ports[0].pci, 0) && wired_s3_set_command(ports[1].pci, 0) &&
        wired_s3_restore_port(&ports[0]) && wired_s3_restore_port(&ports[1]);
    bool fenced = routed && wired_s3_fence_endpoint(wired_s3_pci.ethernet, 0x16b414e4u, 0xac) &&
        wired_s3_fence_endpoint(wired_s3_pci.sdxc, 0x16bc14e4u, 0xac) &&
        wired_s3_fence_endpoint(wired_s3_pci.wifi, 0x433114e4u, 0xd0);
    bool bars = fenced;
    if (fenced) {
        for (unsigned i = 0; i < wired_s3_pci.bar_count; i++) {
            uint8_t reg = 0x10 + 4 * i;
            if (pci_read_config32(active, reg) != wired_s3_pci.bars[i])
                pci_write_config32(active, reg, wired_s3_pci.bars[i]);
            bars = (pci_read_config32(active, reg) == wired_s3_pci.bars[i]) && bars;
        }
    }
    if (bars && wired_s3_pci.sdxc_command) {
        const struct pci_device *slot = wired_s3_pci.sdxc;
        uint32_t low = pci_read_config32(slot, 0x10);
        bars = (low == 0xc || low == slot->bar[0]) && !pci_read_config32(slot, 0x14);
        if (bars && low != slot->bar[0]) pci_write_config32(slot, 0x10, slot->bar[0]);
        bars = bars && pci_read_config32(slot, 0x10) == slot->bar[0] &&
            wired_s3_set_command(slot, wired_s3_pci.sdxc_command);
    }
    bool restored = bars && wired_s3_set_command(active, wired_s3_pci.command) &&
        wired_s3_set_command(ports[0].pci, ports[0].command) && wired_s3_set_command(ports[1].pci, ports[1].command);
    if (!restored) {
        /* Keep both downstream paths blocked if any readback failed. */
        (void)wired_s3_set_command(ports[0].pci, 0);
        (void)wired_s3_set_command(ports[1].pci, 0);
    }
    console_printf("pro81-network-pci: routing_restored=%u children_fenced=%u %s_bars=%u\n",
        (uint64_t)restored, (uint64_t)fenced, active == wired_s3_pci.ethernet ? "ethernet" : "wifi", (uint64_t)bars);
    return restored;
}

bool pro81_network_s3_save(const struct pci_device *active) {
    return scheduler_s3_parked() && vmm_kernel_root_current(vmm_kernel_address_space()) &&
        network_s3_pci_save(active);
}

bool pro81_network_s3_restore(const struct pci_device *active) {
    return scheduler_s3_parked() && vmm_kernel_root_current(vmm_kernel_address_space()) &&
        network_s3_pci_restore(active);
}
