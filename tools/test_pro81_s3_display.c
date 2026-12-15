#include <assert.h>
#include <limine.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <srvros/pci.h>
#include <srvros/pro81_s3_display.h>
#include <srvros/vmm.h>

enum {
    GPU_MMIO = 0xa0000000u, GTT = 0x200000, FENCE = 0x100000,
    PIPE = 0x70008, PRIMARY = 0x70180, FRAME = 0x70040, SURFACE = 0x7019c,
    TX = 0x60100, RX = 0xf000c, IIR = 0xf0014, TRANS = 0xf0008,
    PANEL = 0xc7204, PANEL_STATUS = 0xc7200, LVDS = 0xe1180,
    CPU_PWM = 0x48250, CPU_DUTY = 0x48254, PWM = 0xc8250,
    ON = 1u << 31, ACTIVE = 1u << 30,
};

static uint32_t registers[(GTT + 8192) / 4], boot_registers[(GTT + 8192) / 4];
static bool fail_fdi, training_bit, training_symbol, wrong_model;
static unsigned mappings, writes;
static const struct pci_device gpu = {.device = 2, .revision = 9};
static const struct pci_device pch = {.device = 31};
static const struct limine_framebuffer fb = {
    .address = (void *)(uintptr_t)0x10000000, .width = 1280, .height = 800,
    .pitch = 5120, .bpp = 32, .memory_model = LIMINE_FRAMEBUFFER_RGB,
    .red_mask_size = 8, .red_mask_shift = 16, .green_mask_size = 8, .green_mask_shift = 8,
    .blue_mask_size = 8, .blue_mask_shift = 0,
};

bool display_profile_is_pro81(void) { return !wrong_model; }

const struct pci_device *pci_find_by_class(uint8_t class_code, uint8_t subclass) {
    if (class_code == 3 && !subclass) return &gpu;
    if (class_code == 6 && subclass == 1) return &pch;
    return NULL;
}

uint32_t pci_read_config32(const struct pci_device *dev, uint8_t offset) {
    if (dev == &pch) {
        assert(offset == 0);
        return 0x1c498086;
    }
    assert(dev == &gpu);
    switch (offset) {
    case 0: return 0x01268086;
    case 0x2c: return 0x00db106b;
    case 0x10: return 0xa0000004;
    case 0x18: return 0x9000000c;
    default: return 0;
    }
}

uint16_t pci_read_config16(const struct pci_device *dev, uint8_t offset) {
    assert(dev == &gpu && offset == 4);
    return 7;
}

uint64_t vmm_kernel_address_space(void) { return 4096; }
bool vmm_kernel_root_current(uint64_t root) { return root == 4096; }

bool vmm_map_page(uint64_t va, uint64_t physical, uint64_t flags) {
    assert(va % 4096 == 0 && physical % 4096 == 0);
    if (physical >= GPU_MMIO + GTT) assert(!(flags & VMM_PAGE_WRITABLE));
    mappings++;
    return true;
}

static bool retire_fault;
bool vmm_unmap_page(uint64_t va, uint64_t *physical) {
    assert(mappings);
    mappings--;
    *physical = GPU_MMIO + va - 0xffffc001f3200000ull;
    return !retire_fault;
}

bool vmm_virt_to_phys(uint64_t address, uint64_t *physical) {
    *physical = 0x90000000ull + address - (uintptr_t)fb.address;
    return true;
}

void console_write(const char *text) { (void)text; }
void console_printf(const char *format, ...) { (void)format; }

uint32_t pro81_test_read(uint32_t reg) {
    assert(mappings && reg < sizeof registers);
    return registers[reg / 4];
}

void pro81_test_write(uint32_t reg, uint32_t value) {
    assert(mappings && reg < GTT);
    writes++;
    if (reg == IIR) {
        registers[reg / 4] &= ~value;
        return;
    }
    if (reg == CPU_DUTY && !(registers[CPU_PWM / 4] & ON)) return;
    registers[reg / 4] = value;
    if (reg == PIPE && (value & ON)) assert((registers[TX / 4] & (1u << 14)) && (registers[RX / 4] & (1u << 13)));
    if (reg == PRIMARY && (value & ON)) assert((registers[PIPE / 4] & ON) && (registers[FENCE / 4] & 1));
    if (reg == TRANS && (value & ON)) {
        assert(training_bit && training_symbol && (registers[0xc6014 / 4] & ON));
        assert(!(registers[PIPE / 4] & ACTIVE));
        registers[TRANS / 4] |= ACTIVE;
        registers[PIPE / 4] |= ACTIVE;
    }
    if (reg == LVDS && (value & ON) && (registers[TRANS / 4] & ACTIVE))
        registers[PANEL_STATUS / 4] |= ACTIVE;
    if (reg == PANEL) {
        if (value & 1) {
            assert(registers[PANEL_STATUS / 4] & ACTIVE);
            registers[PANEL_STATUS / 4] = ON | ACTIVE;
        } else {
            registers[PANEL_STATUS / 4] = 0;
        }
    }
    if (reg == PWM && (value & ON)) {
        assert(registers[PANEL_STATUS / 4] & ON);
        assert(registers[CPU_DUTY / 4] == 0x6ab);
    }
}

bool timer_delay_us(uint64_t us) {
    assert(us);
    if (registers[PIPE / 4] & ACTIVE) registers[FRAME / 4]++;
    if (fail_fdi || !(registers[TX / 4] & registers[RX / 4] & ON)) return true;
    unsigned tx_pattern = (registers[TX / 4] >> 28) & 3;
    unsigned rx_pattern = (registers[RX / 4] >> 8) & 3;
    if (tx_pattern == rx_pattern && tx_pattern == 0) {
        registers[IIR / 4] |= 1u << 8;
        training_bit = true;
    }
    if (tx_pattern == rx_pattern && tx_pattern == 1) {
        assert(training_bit);
        registers[IIR / 4] |= 1u << 9;
        training_symbol = true;
    }
    return true;
}

static void initialize_gop(void) {
    registers[0x41000 / 4] = ON;
    registers[PIPE / 4] = 0xc0000050;
    registers[PRIMARY / 4] = 0x98004400;
    registers[0x70188 / 4] = 5120;
    registers[0x6001c / 4] = (1279u << 16) | 799;
    registers[0x60000 / 4] = (1422u << 16) | 1279;
    registers[0x60004 / 4] = (1422u << 16) | 1279;
    registers[0x60008 / 4] = (1359u << 16) | 1327;
    registers[0x6000c / 4] = (845u << 16) | 799;
    registers[0x60010 / 4] = (845u << 16) | 799;
    registers[0x60014 / 4] = (808u << 16) | 802;
    registers[0x60030 / 4] = 0x7e120000;
    registers[0x60034 / 4] = 0x800000;
    registers[0x60040 / 4] = 0x120000;
    registers[0x60044 / 4] = 0x800000;
    registers[0xe1180 / 4] = 0x80300302;
    registers[TRANS / 4] = ON | ACTIVE;
    registers[TX / 4] = ON | (3u << 28) | (1u << 14);
    registers[RX / 4] = ON | (3u << 8) | (1u << 13) | (1u << 4);
    registers[0xc6014 / 4] = ON | (2u << 26);
    registers[0xc6200 / 4] = 0x1402;
    registers[0xc7000 / 4] = 8;
    registers[PANEL / 4] = 7;
    registers[PANEL_STATUS / 4] = ON | ACTIVE;
    registers[0xc7210 / 4] = 0x2701;
    registers[0x48250 / 4] = ON;
    registers[0x48254 / 4] = 0x6ab;
    registers[PWM / 4] = ON;
    registers[0xc8254 / 4] = 0x7100000;
    registers[FENCE / 4] = 1;
    registers[(FENCE + 4) / 4] = 0x00fff027;
    registers[(FENCE + 8) / 4] = 0x01000001;
    registers[(FENCE + 12) / 4] = 0x01fff027;
    for (unsigned i = 0; i < 1000; i++)
        registers[GTT / 4 + i] = (0x8b010000 + i * 4096) | 1;
    memcpy(boot_registers, registers, sizeof registers);
}

static void reset_display(void) {
    memset(registers, 0, GTT);
    memcpy(registers + GTT / 4, boot_registers + GTT / 4, sizeof registers - GTT);
    writes = 0;
    training_bit = training_symbol = false;
}

int main(void) {
    initialize_gop();
    assert(pro81_s3_display_capture(&fb));
    assert(!mappings && !writes);
    assert(pro81_s3_display_restore());
    assert(!mappings && !writes);

    reset_display();
    assert(pro81_s3_display_restore());
    assert(training_bit && training_symbol && registers[FENCE / 4] == 1);
    assert(!registers[(FENCE + 8) / 4]);
    assert(registers[PWM / 4] & ON);
    assert(registers[SURFACE / 4] == 0 && !mappings);

    reset_display();
    registers[GTT / 4 + 8] = 0;
    assert(!pro81_s3_display_restore() && !writes && !mappings);

    reset_display();
    registers[(FENCE + 8) / 4] = 0x00080001;
    assert(!pro81_s3_display_restore() && !writes && !mappings);

    reset_display();
    fail_fdi = true;
    assert(!pro81_s3_display_restore());
    assert(!(registers[PWM / 4] & ON) && !(registers[PRIMARY / 4] & ON) && !mappings);

    wrong_model = true;
    writes = 0;
    assert(!pro81_s3_display_restore() && !writes && !mappings);
    assert(pro81_s3_display_mappings_clean());
    wrong_model = false;
    initialize_gop();
    retire_fault = true;
    assert(!pro81_s3_display_capture(&fb) && !pro81_s3_display_mappings_clean());
    retire_fault = false;
    assert(!pro81_s3_display_capture(&fb) && !pro81_s3_display_restore() && !mappings);
    puts("pro81-s3-display: PASS ordered scanout, fence restore, sticky mapping guard and dark rollback");
}
