enum {
    SDXC_PATH_BYTES = 255,
    SDXC_ENTRY_LIMIT = 128,
    SDXC_FILE_LIMIT = 65536,
    SDXC_FILE_BUDGET = 262144,
    SDXC_MOUNT_READ_BUDGET_US = 90000000,
    SDXC_SCRATCH_IO_BUDGET_US = 120000000,
    SDXC_SCRATCH_BLOCK_LIMIT = 4096,
};

static bool sdxc_read_device(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    struct sdxc_pio *io = device->private_data;
    uint64_t lba = offset / SDXC_BLOCK_BYTES;
    if (io->read_failed || offset % SDXC_BLOCK_BYTES || length != SDXC_BLOCK_BYTES ||
        lba >= device->block_count || lba > UINT32_MAX) return false;
    bool ok = timer_monotonic_us() < io->io_deadline &&
        sdxc_read_sector(io, (uint32_t)lba, buffer);
    io->read_failed = !ok;
    return ok;
}

static bool sdxc_write_device(struct block_device *device, uint64_t offset, const void *buffer, uint64_t length) {
    struct sdxc_pio *io = device->private_data;
    uint64_t lba = offset / SDXC_BLOCK_BYTES;
    if (io->read_failed || io->write_failed || offset % SDXC_BLOCK_BYTES || length != SDXC_BLOCK_BYTES ||
        lba < io->first_write_lba || lba - io->first_write_lba >= io->write_lbas || lba > UINT32_MAX) return false;
    bool ok = io->writes < SDXC_SCRATCH_BLOCK_LIMIT && timer_monotonic_us() < io->io_deadline &&
        sdxc_write_sector(io, (uint32_t)lba, buffer);
    io->write_failed = !ok;
    return ok;
}

static bool sdxc_flush_device(struct block_device *device) {
    struct sdxc_pio *io = device->private_data;
    /* Default-speed SD has no enabled optional write cache. Each CMD24
     * completes programming before the device reports ready for data. */
    return !io->programming && !io->write_failed && sdxc_card_ready(io);
}

static bool sdxc_mount_listing(const char *mountpoint) {
    unsigned entries = 0, files_read = 0;
    uint64_t bytes_read = 0;
    for (uint64_t index = 0; index < vfs_count(); index++) {
        const struct vfs_node *node = vfs_node_at(index);
        if (!node || !node->used) continue;
        const char *prefix = mountpoint, *path = node->path;
        while (*prefix && *prefix == *path) {
            prefix++;
            path++;
        }
        if (*prefix || *path != '/') continue;
        path++;
        uint64_t path_length = 0;
        while (path_length <= SDXC_PATH_BYTES && path[path_length]) path_length++;
        if (!path_length || path_length > SDXC_PATH_BYTES || entries == SDXC_ENTRY_LIMIT) {
            console_write("pro81-sdxc-mount: directory listing exceeds trial bounds\n");
            return false;
        }
        char name[2 * SDXC_PATH_BYTES + 1];
        sdxc_hex((const uint8_t *)path, path_length, name);
        bool file = node->type == VFS_NODE_FILE;
        uint64_t size = file ? node->size : 0;
        console_printf("pro81-sdxc-entry: type=%s bytes=%u path_hex=%s\n", file ? "file" : "dir", size, name);
        entries++;
        if (!file || size > SDXC_FILE_LIMIT) continue;
        if (size > SDXC_FILE_BUDGET - bytes_read) {
            console_write("pro81-sdxc-mount: file reads exceed trial budget\n");
            return false;
        }
        const uint8_t *data = NULL;
        uint64_t length = 0;
        bool read = vfs_read_all(node, &data, &length);
        if (read && length == size) {
            char hex[65];
            sdxc_digest(data, length, hex);
            console_printf("pro81-sdxc-file: bytes=%u sha256=%s path_hex=%s\n", length, hex, name);
            bytes_read += length;
            files_read++;
        }
        vfs_release_data(node, data);
        if (!read || length != size) return false;
    }
    console_printf("pro81-sdxc-mount: entries=%u file_reads=%u file_bytes=%u\n",
        (uint64_t)entries, (uint64_t)files_read, bytes_read);
    return true;
}

static bool sdxc_create_scratch(struct block_device *card) {
    const char *path = "/sdxc/srvros-sdxc-write-test.bin";
    const struct vfs_node *reference = vfs_lookup("/sdxc/srvros-sdxc-read-test.bin");
    if (!reference || reference->type != VFS_NODE_FILE || reference->size != 12289 || vfs_lookup(path)) {
        console_write("pro81-sdxc-write: refused scratch path or missing reference file\n");
        return false;
    }
    const uint8_t *reference_data = NULL;
    uint64_t reference_length = 0;
    bool identified = vfs_read_all(reference, &reference_data, &reference_length) && reference_length == reference->size;
    if (identified) {
        char digest[65];
        const char known[] = "c6a099699874935460b1d09f3e47422375a44aef31825c4ec2ae7eab50f10a73";
        sdxc_digest(reference_data, reference_length, digest);
        for (unsigned i = 0; identified && i < sizeof known; i++) identified = digest[i] == known[i];
    }
    vfs_release_data(reference, reference_data);
    if (!identified) {
        console_write("pro81-sdxc-write: refused reference digest mismatch\n");
        return false;
    }
    uint8_t payload[4097];
    for (unsigned i = 0; i < sizeof payload; i++)
        payload[i] = (uint8_t)(i * 29u + i / 17u + 0x53u);
    char expected[65];
    sdxc_digest(payload, sizeof payload, expected);
    console_printf("pro81-sdxc-write: file=srvros-sdxc-write-test.bin bytes=%u sha256=%s\n",
        (uint64_t)sizeof payload, expected);
    bool created = fs_write_file(path, payload, sizeof payload);
    bool flushed = created && sdxc_flush_device(card);
    if (flushed) block_forget(card);
    const struct vfs_node *file = flushed ? vfs_lookup(path) : NULL;
    const uint8_t *data = NULL;
    uint64_t length = 0;
    bool matched = file && vfs_read_all(file, &data, &length) && length == sizeof payload;
    for (unsigned i = 0; matched && i < sizeof payload; i++) matched = data[i] == payload[i];
    vfs_release_data(file, data);
    console_printf("pro81-sdxc-write: created=%u flushed=%u reopened_match=%u\n",
        (uint64_t)created, (uint64_t)flushed, (uint64_t)matched);
    return matched;
}

static bool sdxc_mount_partition(struct sdxc_pio *io, uint64_t sectors, bool scratch, bool *storage_retired) {
    const char *mountpoint = "/sdxc";
    io->io_deadline = timer_monotonic_us() + (scratch ? SDXC_SCRATCH_IO_BUDGET_US : SDXC_MOUNT_READ_BUDGET_US);
    struct block_device *card = block_register("sdxc0", SDXC_BLOCK_BYTES, sectors, sdxc_read_device, NULL, io);
    if (!card) return false;
    struct block_device *partition = block_register_mbr_partitions(card) == 1 ? block_find("sdxc0p1") : NULL;
    bool mounted = false;
    if (partition && block_parent(partition) == card && !partition->write && !partition->flush) {
        if (scratch && (SDHCI32(io->regs, SDHCI_PRESENT) & SDHCI_WRITE_PROTECT_LEVEL)) {
            io->first_write_lba = partition->backing_offset / SDXC_BLOCK_BYTES;
            io->write_lbas = partition->block_count;
            card->write = sdxc_write_device;
            card->flush = sdxc_flush_device;
            mounted = block_enable_partition_writes(partition) && fs_mount_block(fs_driver_named("exfat"), mountpoint, partition, FS_CLEAN);
        } else if (!scratch) {
            mounted = fs_mount_block(fs_driver_named("exfat"), mountpoint, partition, FS_BOOT_IMAGE);
        }
    }
    bool writable = mounted && fs_is_writable(mountpoint);
    bool read_only = mounted && !writable;
    console_printf("pro81-sdxc-mount: mounted=%u read_only=%u\n", (uint64_t)mounted, (uint64_t)read_only);
    bool checked = scratch ? writable && sdxc_create_scratch(card) : read_only && sdxc_mount_listing(mountpoint);
    bool unmounted = mounted && fs_unmount(mountpoint);
    block_invalidate(card);
    bool offline = !block_device_online(card) && (!partition || !block_device_online(partition));
    *storage_retired = (!mounted || unmounted) && offline;
    console_printf("pro81-sdxc-mount: unmounted=%u block_offline=%u\n", (uint64_t)unmounted, (uint64_t)offline);
    if (scratch)
        console_printf("pro81-sdxc-write: commands=%u last_cmd=%u confirmed=%u irq=%x present=%x\n",
            (uint64_t)io->commands, (uint64_t)io->last_command, (uint64_t)io->confirmed_writes,
            (uint64_t)SDHCI32(io->regs, SDHCI_IRQ_STATUS), (uint64_t)SDHCI32(io->regs, SDHCI_PRESENT));
    return checked && unmounted && offline;
}
