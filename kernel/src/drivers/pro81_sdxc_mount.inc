enum {
    SDXC_PATH_BYTES = 255,
    SDXC_ENTRY_LIMIT = 128,
    SDXC_FILE_LIMIT = 65536,
    SDXC_FILE_BUDGET = 262144,
    SDXC_MOUNT_READ_BUDGET_US = 90000000,
};

static bool sdxc_read_device(struct block_device *device, uint64_t offset, void *buffer, uint64_t length) {
    struct sdxc_pio *io = device->private_data;
    uint64_t lba = offset / SDXC_BLOCK_BYTES;
    if (io->read_failed || offset % SDXC_BLOCK_BYTES || length != SDXC_BLOCK_BYTES ||
        lba >= device->block_count || lba > UINT32_MAX) return false;
    bool ok = timer_monotonic_us() < io->read_deadline &&
        sdxc_read_sector(io, (uint32_t)lba, buffer);
    io->read_failed = !ok;
    return ok;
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

static bool sdxc_mount_partition(struct sdxc_pio *io, uint64_t sectors, bool *storage_retired) {
    const char *mountpoint = "/sdxc";
    io->read_deadline = timer_monotonic_us() + SDXC_MOUNT_READ_BUDGET_US;
    struct block_device *card = block_register("sdxc0", SDXC_BLOCK_BYTES, sectors, sdxc_read_device, NULL, io);
    if (!card) return false;
    struct block_device *partition = block_register_mbr_partitions(card) == 1 ? block_find("sdxc0p1") : NULL;
    bool mounted = partition && block_parent(partition) == card && !partition->write && !partition->flush &&
        exfat_mount_boot_image(mountpoint, partition);
    bool read_only = mounted && !exfat_is_writable(mountpoint);
    console_printf("pro81-sdxc-mount: mounted=%u read_only=%u\n", (uint64_t)mounted, (uint64_t)read_only);
    bool listed = read_only && sdxc_mount_listing(mountpoint);
    bool unmounted = mounted && exfat_unmount(mountpoint);
    block_invalidate(card);
    bool offline = !block_device_online(card) && (!partition || !block_device_online(partition));
    *storage_retired = (!mounted || unmounted) && offline;
    console_printf("pro81-sdxc-mount: unmounted=%u block_offline=%u\n", (uint64_t)unmounted, (uint64_t)offline);
    return listed && unmounted && offline;
}
