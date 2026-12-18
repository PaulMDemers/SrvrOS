#include <stdarg.h>
#define console_printf fixture_printf
#define main exfat_fixture_main
#include "exfat_host_driver.c"
#undef main
#undef console_printf
#include <srvros/air62_efi.h>
#include <srvros/air62_ext4.h>
#include <srvros/ext4_inspect.h>
#include <srvros/sha256.h>

/* Decode the kernel formatter's 64-bit %u arguments for independent checks. */
void console_printf(const char *fmt, ...) {
    if (!strncmp(fmt, "air62-ssd-directory:", 20) || !strncmp(fmt, "air62-ssd-descriptors:", 22) ||
        !strncmp(fmt, "air62-ssd-ext4:", 15) || !strncmp(fmt, "air62-ssd-groups:", 17) ||
        !strncmp(fmt, "air62-ssd-features:", 19)) {
        va_list fields;
        va_start(fields, fmt);
        for (const char *p = fmt; *p; p++) {
            if (*p != '%') putchar(*p);
            else if (*++p == 's') fputs(va_arg(fields, char *), stdout);
            else { assert(*p == 'u'); printf("%llu", (unsigned long long)va_arg(fields, uint64_t)); }
        }
        va_end(fields);
        return;
    }
    if (strncmp(fmt, "air62-ssd-file:", 15)) return;
    va_list args;
    va_start(args, fmt);
    const char *name = va_arg(args, const char *);
    uint64_t size = va_arg(args, uint64_t);
    const char *hash = va_arg(args, char *);
    printf("%s %llu %s\n", name, (unsigned long long)size, hash);
    va_end(args);
}

static bool visit(const struct ext4_listing *list, void *arg) {
    assert(list->inode && list->size && list->first_block);
    (*(unsigned *)arg)++;
    return true;
}

static bool accept(const struct ext4_file_view *file, void *context) {
    (void)context;
    assert(file->count == (file->size + file->unit - 1) / file->unit);
    return !getenv("SRVROS_REFUSE_MAP");
}

static struct sha256_state stream;
static bool consume(const struct ext4_file_view *file, const uint8_t *data,
                    uint32_t offset, uint32_t length, void *context) {
    (void)context;
    if (!offset) sha256_start(&stream);
    assert(stream.bytes == offset && length <= 65536 && offset+length <= file->size);
    if (getenv("SRVROS_REFUSE_CONTENT")) return false;
    /* Exercise a partial SHA block even with block-aligned inspection I/O. */
    unsigned split = length < 57 ? length / 2 : 57;
    sha256_append(&stream, data, split);
    sha256_append(&stream, data + split, length - split);
    if (stream.bytes < file->size) return true;
    uint8_t hash[32];
    sha256_finish(&stream, hash);
    printf("%s %u ", file->name, file->size);
    for (unsigned i = 0; i < 32; i++) printf("%02x", hash[i]);
    putchar('\n');
    return true;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    fd = open(argv[1], O_RDONLY);
    struct stat st;
    assert(fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode));
    struct block_device d = {.used=true, .name="esp", .block_size=512,
        .block_count=st.st_size/512, .read=block_read, .write=block_write, .flush=flush};
    assert(vfs_register_directory("/"));
    uint64_t baseline = live_bytes;
    if (!strncmp(argv[2], "files-", 6)) {
        unsigned seen = 0;
        const char *names[] = {getenv("SRVROS_NAME"), getenv("SRVROS_SECOND")};
        const struct ext4_file_set set = {names, names[1] ? 2u : 1u, accept, consume};
        const char *path = getenv("SRVROS_INSPECT_PATH");
        assert(path && names[0] && !ext4_inspect_files(&d, path, visit, &seen, &set));
        d.write = NULL;
        assert(!ext4_inspect_files(&d, path, visit, &seen, &set));
        d.flush = NULL;
        assert(!read_calls && !seen);
        bool pass = !strcmp(argv[2], "files-pass");
        assert(ext4_inspect_files(&d, path, visit, &seen, &set) == pass);
        assert(!writes && !flushes && !io_depth && vfs_count() == 1 && live_bytes == baseline);
        assert(block_claim_available(&d, NULL));
        close(fd);
        return 0;
    }
    if (!strncmp(argv[2], "walk-", 5)) {
        unsigned seen = 0;
        assert(!ext4_inspect_path(&d, "/", visit, &seen));
        d.write = NULL;
        assert(!ext4_inspect_path(&d, "/", visit, &seen));
        d.flush = NULL;
        assert(!read_calls && !seen);
        const char *path = getenv("SRVROS_INSPECT_PATH");
        bool pass = !strcmp(argv[2], "walk-pass");
        if (path) {
            assert(ext4_inspect_path(&d, path, visit, &seen) == pass);
            if (pass) assert(seen);
        } else {
            assert(air62_ext4_walk(&d) == (pass ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED));
        }
        assert(!writes && !flushes && !io_depth && vfs_count() == 1 && live_bytes == baseline);
        assert(block_claim_available(&d, NULL));
        close(fd);
        return 0;
    }
    if (!strncmp(argv[2], "ext4-", 5)) {
        assert(air62_ext4_check(&d) == AHCI_PROBE_FAILED);
        d.write = NULL;
        assert(air62_ext4_check(&d) == AHCI_PROBE_FAILED);
        d.flush = NULL;
        assert(!read_calls);
        assert(air62_ext4_check(&d) == (!strcmp(argv[2], "ext4-pass") ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED));
        assert(read_calls <= 2 && read_bytes == 1024 * read_calls && !writes && !flushes);
        assert(vfs_count() == 1 && live_bytes == baseline && block_claim_available(&d, NULL));
        close(fd);
        return 0;
    }
    assert(air62_efi_check(&d) == AHCI_PROBE_FAILED);
    d.write = NULL;
    assert(air62_efi_check(&d) == AHCI_PROBE_FAILED);
    d.flush = NULL;
    for (unsigned i = 0; i < 2; i++) {
        assert(air62_efi_check(&d) == (!strcmp(argv[2], "pass") ? AHCI_PROBE_PASS : AHCI_PROBE_FAILED));
        assert(vfs_count() == 1 && !vfs_lookup("/air62esp") && block_claim_available(&d, NULL));
        assert(!writes && !flushes && !io_depth && live_bytes == baseline);
    }
    close(fd);
}
