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
#include <srvros/fs_driver.h>
#include <srvros/vfs_namespace.h>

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
    if (!strcmp(argv[2], "selected-index")) {
        struct ext4_selection item={"/index/entry",accept,NULL};
        d.write=NULL;
        d.flush=NULL;
        bool ok=ext4_mount_selected("/ssd",&d,&item,1);
        assert(ok == !getenv("SRVROS_REFUSE_MAP"));
        if (ok) {
            const struct vfs_node *n=vfs_lookup("/ssd/index/entry");
            const uint8_t *data;
            uint64_t size;
            assert(n && vfs_read_all(n,&data,&size) && size==7 && !memcmp(data,"indexed",7));
            vfs_release_data(n,data);
            assert(ext4_enable_browsing("/ssd") && vfs_prepare_directory("/ssd/index"));
            assert(!vfs_lookup("/ssd/index/up") && !vfs_lookup("/ssd/absolute"));
            assert(fs_unmount("/ssd"));
        }
        assert(vfs_count()==1 && !writes && !flushes && live_bytes==baseline && block_claim_available(&d,NULL));
        close(fd);return 0;
    }
    if (!strcmp(argv[2], "desktop") || !strcmp(argv[2], "lazy")) {
        assert(!ext4_mount_root("/ssd",&d));
        d.write=NULL;
        assert(!ext4_mount_root("/ssd",&d));
        d.flush=NULL;
        assert(!ext4_mount_selected("/ssd",&d,NULL,0));
        if (!strcmp(argv[2], "lazy")) {
            assert(ext4_mount_root("/ssd",&d) && !vfs_lookup("/ssd/seed"));
        } else {
            struct ext4_selection item={"/seed",accept,NULL};
            assert(ext4_mount_selected("/ssd",&d,&item,1));
        }
        assert(ext4_enable_desktop("/ssd"));
        assert(vfs_lookup("/ssd") && !fs_is_writable("/ssd") && vfs_prepare_directory("/ssd"));
        assert(vfs_lookup("/ssd/absolute") && vfs_lookup("/ssd/absolute")==vfs_lookup("/ssd/docs/row4199"));
        assert(vfs_link_node("/ssd/relative") && vfs_lookup("/ssd/slow")==vfs_lookup("/ssd/seed"));
        assert(vfs_lookup("/ssd/folder/back")==vfs_lookup("/ssd/seed"));
        assert(!vfs_lookup("/ssd/escape") && !vfs_lookup("/ssd/loop") && !vfs_lookup("/ssd/missing"));
        assert(!vfs_lookup("/ssd/denied") && !vfs_lookup("/ssd/private"));
        assert(vfs_prepare_directory("/ssd/docs") && vfs_count()>4200 && vfs_lookup("/ssd/folder/row0000"));
        uint64_t count=vfs_count();
        assert(vfs_prepare_directory("/ssd/docs") && count==vfs_count());
        const uint8_t *data;uint64_t size;
        const struct vfs_node *seed=vfs_lookup("/ssd/folder/back");
        assert(vfs_read_all(seed,&data,&size) && size==8 && !memcmp(data,"selected",8));
        vfs_release_data(seed,data);
        assert(!fs_write_file("/ssd/folder/back",(const uint8_t *)"x",1));
        assert(fs_unmount("/ssd") && !vfs_lookup("/ssd/absolute") && vfs_count()==1);
        assert(!writes && !flushes && !io_depth && block_claim_available(&d,NULL));
        puts("air62-desktop: PASS large index, confined absolute, relative and slow links, loops and private targets");
        close(fd);return 0;
    }
    if (!strcmp(argv[2], "general")) {
        struct ext4_selection item={"/usr/local/bin/sample",accept,NULL};
        d.write=NULL;
        d.flush=NULL;
        const char *path="/ssd/usr/local/bin/subdir/public";
        const char *dir="/ssd/usr/local/bin/subdir";
        assert(ext4_mount_selected("/ssd",&d,&item,1) && !vfs_lookup(path));
        assert(!ext4_enable_browsing("/other") && ext4_enable_browsing("/ssd"));
        assert(!vfs_lookup("/ssd/alias/local/bin/sample") && !vfs_lookup("/ssd/usr/local/bin/link"));
        assert(!vfs_lookup("/ssd/usr/local/bin/locked/child") && !vfs_lookup("/ssd/usr/local/bin/subdir/private"));
        assert(!vfs_lookup("/ssd/../usr") && !vfs_lookup("/ssd//usr") && !vfs_lookup("/ssd/ignored/nope"));
        const struct vfs_node *node=vfs_lookup(path);
        assert(node && node->size==9 && node->immutable && !ext4_selected_bytes("/ssd"));
        assert(vfs_prepare_directory(dir));
        uint64_t count=vfs_count();
        assert(vfs_prepare_directory(dir) && vfs_count()==count);
        assert(!vfs_lookup("/ssd/usr/local/bin/subdir/private") && !fs_is_writable(path));
        const uint8_t *bytes;
        uint64_t size;
        assert(!vfs_read_all(node,&bytes,&size) && !ext4_selected_bytes("/ssd"));
        assert(!unsetenv("SRVROS_FAIL_READ_OFFSET"));
        assert(vfs_read_all(node,&bytes,&size) && size==9 && !memcmp(bytes,"on demand",9));
        vfs_release_data(node,bytes);
        const struct fs_stream_ops *ops=fs_stream_for(path);
        int64_t token=ops->open_read("/ssd/usr/local/bin/subdir/alias");
        uint8_t buf[6];
        assert(token>0 && !fs_unmount("/ssd") && ops->pread(token,buf,6,3)==6 && !memcmp(buf,"demand",6));
        assert(!ops->close(token) && ext4_selected_bytes("/ssd")==15);
        assert(air62_ext4_verify_general() && ext4_selected_bytes("/ssd")==42);
        assert(vfs_prepare_directory("/ssd/usr/share/common-licenses"));
        assert(vfs_prepare_directory("/ssd/usr/share/distro-info"));
        assert(vfs_prepare_directory("/ssd") && vfs_prepare_directory("/ssd/usr"));
        assert(vfs_check_access("/ssd/usr/share/common-licenses/Artistic",1000,1000,4)==0);
        assert(vfs_check_access("/ssd/usr/share/common-licenses/Artistic",1000,1000,2)<0);
        assert(!fs_write_file(path,buf,6) && !fs_delete_file(path) && !fs_rename(path,"/ssd/else"));
        assert(fs_unmount("/ssd") && !vfs_lookup(path) && vfs_count()==1 && !writes && !flushes);
        assert(block_claim_available(&d,NULL) && !io_depth && live_bytes==baseline);
        puts("air62-general: PASS lazy I/O, hard links, public paths, write refusal and release");
        close(fd);return 0;
    }
    if (!strcmp(argv[2], "selected")) {
        struct ext4_selection items[]={{"/usr/local/bin/sample",accept,NULL},
                                       {"/usr/local/bin/sparse",accept,NULL}};
        const char *root="/ssd", *path="/ssd/usr/local/bin/sample";
        assert(!ext4_mount_selected(root,&d,items,2));
        d.write=NULL;
        assert(!ext4_mount_selected(root,&d,items,2));
        d.flush=NULL;
        for (unsigned i=0;i<5;i++) {
            items[1].path=(const char *[]) {"/usr/local/bin/link","/usr/local/bin/empty/more",
                "/usr/local/bin/absent","/usr/local/bin/sample","/alias/local/bin/sparse"}[i];
            assert(!ext4_mount_selected(root,&d,items,2));
            assert(vfs_count()==1 && !vfs_lookup(root) && block_claim_available(&d,NULL));
        }
        items[1].path="/usr/local/bin/sparse";
        assert(ext4_mount_selected(root,&d,items,2));
        assert(!vfs_check_access(root,1000,1000,5) && !vfs_check_access(path,1000,1000,4));
        assert(vfs_check_access(path,1000,1000,2)<0 && !ext4_selected_bytes(root));
        assert(!ext4_mount_selected("/ssd/other",&d,items,2) && !block_claim_available(&d,NULL));
        struct fs_info info;
        assert(fs_statfs(path,&info) && !strcmp(info.filesystem,"ext4") && info.files==2 &&
               !info.blocks_available && !fs_is_writable(root));
        assert(vfs_lookup("/ssd/usr/local/bin") && !vfs_lookup("/ssd/usr/local/bin/empty"));
        const struct vfs_node *n=vfs_lookup(path);
        assert(n && n->immutable && !(n->metadata.mode&0222) && vfs_count()==7);
        const uint8_t *data=NULL;
        uint64_t size;
        assert(vfs_read_all(n,&data,&size) && size>65536);
        uint8_t hash[32];
        sha256_digest(data,size,hash);
        for (unsigned i=0;i<32;i++) printf("%02x",hash[i]);
        putchar('\n');
        vfs_release_data(n,data);
        assert(!fs_write_file(path,hash,32) && !fs_create_directory("/ssd/new") &&
               !fs_delete_file(path) && !fs_rename(path,"/ssd/other") && !vfs_update_file_size(path,0));
        const struct fs_stream_ops *ops=fs_stream_for(path);
        assert(ops);
        int64_t token=ops->open_read("/ssd/usr/local/bin/sparse");
        assert(token>0 && !fs_unmount(root));
        uint8_t bytes[3];
        assert(ops->pread(token,bytes,3,4095)==3 && bytes[0]=='A' && !bytes[1] && !bytes[2]);
        assert(ext4_selected_bytes(root)==size+3);
        assert(!ops->close(token) && fs_unmount(root) && !ext4_selected_bytes(root));
        assert(!vfs_lookup(path) && !vfs_lookup(root) && !writes && !flushes && !io_depth &&
               vfs_count()==1 && live_bytes==baseline && block_claim_available(&d,NULL));
        close(fd);return 0;
    }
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
