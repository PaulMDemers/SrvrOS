/* Included only by the alternate AHCI object. One generated Q35 image,
 * one port and one request lock protect the verification buffers. */
#define VM_DISK_SECTORS 626688u
#define VM_DATA_START 559104u
#define VM_DATA_END 624640u

static struct ahci_disk *vm_target;

static bool vm_controller(const struct pci_device *device) {
    uint32_t a, b, c, d;
    __asm__ volatile ("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x40000000u), "c"(0));
    /* TCGTCGTCGTCG and the emulated ICH9 AHCI controller. */
    return b == 0x54474354 && c == 0x43544743 && d == 0x47435447 &&
        device->vendor_id == 0x8086 && device->device_id == 0x2922;
}

static bool vm_string(const uint8_t *field, unsigned size, const char *expected) {
    for (unsigned i = 0; i < size; i++) {
        if (field[i ^ 1] != (*expected ? *expected++ : ' ')) return false;
    }
    return !*expected;
}

static bool vm_admit(struct ahci_disk *disk) {
    static const struct block_gpt_expected layout[] = {
        {{0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b}, 2048, VM_DATA_START-1},
        {{0xa2,0xa0,0xd0,0xeb,0xe5,0xb9,0x33,0x44,0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7}, VM_DATA_START, VM_DATA_END-1}
    };
    static uint8_t primary[34 * AHCI_SECTOR_SIZE], backup[33 * AHCI_SECTOR_SIZE];
    struct block_device raw = {.private_data = disk};
    if (vm_target || disk->sectors != VM_DISK_SECTORS || !disk->flush_command ||
        !vm_string(disk->io_buffer + 54, 40, "QEMU HARDDISK") ||
        !vm_string(disk->io_buffer + 20, 20, "SRVROS-VERIFY-01")) {
        console_write("ahci-verify: refused identity\n");
        return false;
    }
    if (!ahci_read(&raw, 0, primary, sizeof(primary)) ||
        !ahci_read(&raw, VM_DISK_SECTORS * AHCI_SECTOR_SIZE - sizeof(backup), backup, sizeof(backup)) ||
        !block_gpt_verify_pair512(primary, backup, disk->sectors, layout, 2)) {
        console_write("ahci-verify: refused GPT\n");
        return false;
    }
    vm_target = disk;
    console_write("ahci-verify: admitted Q35 data partition\n");
    return true;
}

static bool vm_allowed(struct ahci_disk *disk, uint8_t cmd, uint64_t lba, uint16_t n, bool write) {
    if (disk->probe_partition || disk->air62_read_only || disk->port_index || disk->failed) return false;
    if (!write && cmd == ATA_CMD_IDENTIFY) return !vm_target && !n && !lba;
    if (!write && cmd == ATA_CMD_READ_DMA_EXT)
        return n && n <= AHCI_IO_PAGE_BYTES / AHCI_SECTOR_SIZE && lba < disk->sectors && n <= disk->sectors - lba;
    if (disk != vm_target || disk->sectors != VM_DISK_SECTORS) return false;
    if (!write) return !n && !lba && cmd && cmd == disk->flush_command;
    return cmd == ATA_CMD_WRITE_DMA_EXT && n && n <= AHCI_IO_PAGE_BYTES / AHCI_SECTOR_SIZE &&
        lba >= VM_DATA_START && lba < VM_DATA_END && n <= VM_DATA_END - lba;
}

static bool vm_write_locked(struct ahci_disk *disk, uint64_t offset, const uint8_t *src,
    uint64_t length, const struct ahci_request *request) {
    static uint8_t expected[AHCI_IO_PAGE_BYTES];
    const uint64_t end = VM_DATA_END * AHCI_SECTOR_SIZE;
    if (disk != vm_target || offset < VM_DATA_START * AHCI_SECTOR_SIZE ||
        offset > end || length > end - offset) return false;

    while (length) {
        uint64_t lba = offset / AHCI_SECTOR_SIZE;
        unsigned skip = offset % AHCI_SECTOR_SIZE;
        unsigned chunk = length > AHCI_IO_PAGE_BYTES ? AHCI_IO_PAGE_BYTES : length;
        if (skip || chunk < AHCI_SECTOR_SIZE) {
            if (chunk > AHCI_SECTOR_SIZE - skip) chunk = AHCI_SECTOR_SIZE - skip;
            if (!issue_command_locked(disk, ATA_CMD_READ_DMA_EXT, lba, 1, false, request)) return false;
        } else {
            chunk -= chunk % AHCI_SECTOR_SIZE;
        }
        unsigned sectors = (skip + chunk + AHCI_SECTOR_SIZE - 1) / AHCI_SECTOR_SIZE;
        unsigned bytes = sectors * AHCI_SECTOR_SIZE;
        for (unsigned i = 0; i < chunk; i++) disk->io_buffer[skip+i] = src[i];
        for (unsigned i = 0; i < bytes; i++) expected[i] = disk->io_buffer[i];
        if (!issue_command_locked(disk, ATA_CMD_WRITE_DMA_EXT, lba, sectors, true, request) ||
            !issue_command_locked(disk, disk->flush_command, 0, 0, false, request)) goto failed;
        for (unsigned i = 0; i < bytes; i++) disk->io_buffer[i] = ~expected[i];
        if (!issue_command_locked(disk, ATA_CMD_READ_DMA_EXT, lba, sectors, false, request)) goto failed;
        for (unsigned i = 0; i < bytes; i++) {
            if (disk->io_buffer[i] != expected[i]) goto failed;
        }
        console_printf("ahci-verify: verified lba=%u sectors=%u\n", lba, (uint64_t)sectors);
        offset += chunk;
        src += chunk;
        length -= chunk;
    }
    return true;
failed:
    if (!disk->failed) {
        disk->failed = true;
        block_invalidate(disk->block);
        failed_commands++;
    }
    console_write("ahci-verify: verification failed, disk offline\n");
    return false;
}
