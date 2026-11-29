#include <srvros/pro81_sdxc.h>
#include <srvros/console.h>
#include <srvros/display_profile.h>
#include <srvros/pci.h>
#include <srvros/vmm.h>

enum {
    PCI_COMMAND = 0x04,
    PCI_MEMORY = 1 << 1,
    PCI_BAR0 = 0x10,
    PCI_SUBSYSTEM = 0x2c,
    SDHCI_PRESENT = 0x24,
    SDHCI_CAPABILITIES = 0x40,
    SDHCI_CAPABILITIES_1 = 0x44,
    SDHCI_SLOT_AND_VERSION = 0xfc,
    SDHCI_CARD_INSERTED = 1 << 16,
    SDHCI_CARD_STABLE = 1 << 17,
    SDHCI_CARD_DETECT = 1 << 18,
    SDHCI_WRITE_PROTECT_LEVEL = 1 << 19,
};

static const uint64_t window = 0xffffc001f9000000ull;

const char *pro81_sdxc_probe(void) {
    if (!display_profile_is_pro81()) {
        console_write("pro81-sdxc: refused platform identity\n");
        return "REFUSED";
    }
    const struct pci_device *slot = NULL;
    for (uint64_t i = 0; i < pci_device_count(); i++) {
        const struct pci_device *device = pci_device_at(i);
        if (device->bus == 2 && device->device == 0 && device->function == 1) {
            slot = device;
            break;
        }
    }
    if (!slot || slot->vendor_id != 0x14e4 || slot->device_id != 0x16bc ||
        slot->revision != 0x10 || slot->class_code != 0x08 || slot->subclass != 0x05 ||
        slot->prog_if != 1 || pci_read_config32(slot, PCI_SUBSYSTEM) != 0x000014e4) {
        console_write("pro81-sdxc: refused PCI identity\n");
        return "REFUSED";
    }

    uint32_t low = pci_read_config32(slot, PCI_BAR0);
    uint32_t high = pci_read_config32(slot, PCI_BAR0 + 4);
    uint16_t command = pci_read_config16(slot, PCI_COMMAND);
    uint64_t base = low & ~0xfull;
    uint64_t root = vmm_kernel_address_space(), occupied;
    if (high || (low & 0xffffu) != 0xcu || !base || command == UINT16_MAX ||
        !(command & PCI_MEMORY) || !vmm_diagnostic_sole_kernel_root(root) ||
        vmm_virt_to_phys_in_space(root, window, &occupied) ||
        !vmm_map_page_in_space(root, window, base, VMM_PAGE_CACHE_DISABLE | VMM_PAGE_NO_EXECUTE)) {
        console_printf("pro81-sdxc: refused BAR or mapping low=%x high=%x command=%x\n",
            (uint64_t)low, (uint64_t)high, (uint64_t)command);
        return "REFUSED";
    }

    const volatile uint32_t *regs = (const volatile uint32_t *)window;
    uint32_t present = regs[SDHCI_PRESENT / 4];
    uint32_t caps = regs[SDHCI_CAPABILITIES / 4];
    uint32_t caps1 = regs[SDHCI_CAPABILITIES_1 / 4];
    uint32_t slot_version = regs[SDHCI_SLOT_AND_VERSION / 4];
    uint32_t present_after = regs[SDHCI_PRESENT / 4];
    uint64_t removed;
    bool released = vmm_unmap_page_in_space(root, window, &removed) && removed == base;
    bool unchanged = command == pci_read_config16(slot, PCI_COMMAND);
    console_printf("pro81-sdxc: pci=02:00.1 bar=%x caps=%x caps1=%x slot_version=%x present=%x present_after=%x\n",
        base, (uint64_t)caps, (uint64_t)caps1, (uint64_t)slot_version,
        (uint64_t)present, (uint64_t)present_after);
    bool valid = present != UINT32_MAX && present_after != UINT32_MAX && caps && caps != UINT32_MAX &&
        slot_version != UINT32_MAX && present == present_after;
    if (valid) {
        console_printf("pro81-sdxc: inserted=%u stable=%u card_detect_level=%u write_protect_level=%u\n",
            (uint64_t)!!(present & SDHCI_CARD_INSERTED), (uint64_t)!!(present & SDHCI_CARD_STABLE),
            (uint64_t)!!(present & SDHCI_CARD_DETECT), (uint64_t)!!(present & SDHCI_WRITE_PROTECT_LEVEL));
    } else {
        console_write("pro81-sdxc: register sample unavailable or changed\n");
    }
    console_printf("pro81-sdxc: mapping_released=%u pci_unchanged=%u writes=0 card_commands=0\n",
        (uint64_t)released, (uint64_t)unchanged);
    return valid && released && unchanged ? "CAPTURED" : "INCOMPLETE";
}
