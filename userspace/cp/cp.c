#include <srvros/cli.h>
#include <srvros/sys.h>

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CP_BUFFER_SIZE 2048
#define CP_MAX_PATHS 256

static char copy_buffer[CP_BUFFER_SIZE];

enum { KEEP_MODE = 1, KEEP_OWNER = 2, KEEP_BOTH = KEEP_MODE | KEEP_OWNER };
static unsigned preserve;

static void usage(void) {
    cli_puts("usage: cp [-afpRr] [--preserve[=mode,ownership]] <source>... <dest>\n"
             "  -p  preserve access permissions and ownership\n"
             "  -a  recursive -p for regular files and directories\n");
}

static int parse_attributes(const char *arg) {
    for (;;) {
        size_t size = strcspn(arg, ",");
        if (size == 4 && !strncmp(arg, "mode", size)) {
            preserve |= KEEP_MODE;
        } else if (size == 9 && !strncmp(arg, "ownership", size)) {
            preserve |= KEEP_OWNER;
        } else {
            return 0;
        }
        if (!arg[size]) return 1;
        arg += size + 1;
    }
}

static int metadata_error(const char *path) {
    cli_puts("cp: cannot preserve requested attributes on ");
    cli_puts(path);
    cli_puts("\n");
    return 1;
}

/* Refuse an unauthorized transfer before creating or truncating anything.
 * The kernel independently authorizes every ownership and mode change. */
static int can_preserve(const struct srv_stat *src, const struct srv_stat *existing) {
    if (!preserve || !geteuid()) return 1;
    if ((preserve & KEEP_MODE) && existing && existing->uid != geteuid()) return 0;
    if (!(preserve & KEEP_OWNER)) return 1;
    uint64_t uid = existing ? existing->uid : geteuid();
    uint64_t gid = existing ? existing->gid : getegid();
    return src->uid == uid && src->gid == gid;
}

static int apply_attributes(const char *path, uint64_t device, uint64_t inode, const struct srv_stat *src, unsigned attrs) {
    struct srv_stat dst;
    if (srv_stat(path, &dst) < 0 || dst.device != device || dst.inode != inode || dst.type != src->type) return metadata_error(path);
    if ((attrs & KEEP_OWNER) && (src->uid != dst.uid || src->gid != dst.gid)) {
        if (chown(path, src->uid, src->gid) < 0) return metadata_error(path);
    }
    if ((attrs & KEEP_MODE) && (dst.mode & 07777) != (src->mode & 0777)) {
        if (srv_chmod(path, src->mode & 0777) < 0) return metadata_error(path);
    }
    return 0;
}

static int path_is_dir(const char *path) {
    struct srv_stat info;
    return srv_stat(path, &info) == 0 && info.type == 1;
}

static int looks_like_mount_root(const char *path) {
    if (path == 0 || path[0] != '/' || path[1] == '\0') {
        return 0;
    }
    for (size_t i = 1; path[i] != '\0'; i++) {
        if (path[i] == '/') {
            return 0;
        }
    }
    return 1;
}

static const char *base_name(const char *path) {
    const char *base = path;
    for (const char *cursor = path; *cursor != '\0'; cursor++) {
        if (*cursor == '/' && cursor[1] != '\0') {
            base = cursor + 1;
        }
    }
    return base;
}

static int under_root(const char *path, const char *root) {
    size_t root_length = cli_strlen(root);
    if (cli_streq(root, "/")) {
        return path[0] == '/';
    }
    if (!cli_starts_with(path, root)) {
        return 0;
    }
    return path[root_length] == '\0' || path[root_length] == '/';
}

static int mkdir_p(const char *path) {
    char partial[CLI_PATH_MAX];
    size_t out = 0;

    if (path == 0 || path[0] == '\0' || path_is_dir(path)) {
        return 0;
    }
    if (path[0] == '/') {
        partial[out++] = '/';
        partial[out] = '\0';
    }
    for (size_t i = path[0] == '/' ? 1 : 0;; i++) {
        char c = path[i];
        if (c == '/' || c == '\0') {
            if (out > 0 && !cli_streq(partial, "/") && !looks_like_mount_root(partial)) {
                if (srv_mkdir(partial) < 0 && !path_is_dir(partial)) {
                    return 1;
                }
            }
            while (path[i] == '/') {
                i++;
            }
            if (path[i] == '\0') {
                break;
            }
            if (out > 0 && partial[out - 1] != '/' && out + 1 < sizeof(partial)) {
                partial[out++] = '/';
                partial[out] = '\0';
            }
            i--;
            continue;
        }
        if (out + 1 >= sizeof(partial)) {
            return 1;
        }
        partial[out++] = c;
        partial[out] = '\0';
    }
    return path_is_dir(path) ? 0 : 1;
}

static int parent_dir(char *out, size_t capacity, const char *path) {
    size_t slash = 0;
    int found = 0;
    for (size_t i = 0; path[i] != '\0'; i++) {
        if (path[i] == '/') {
            slash = i;
            found = 1;
        }
    }
    if (!found) {
        cli_copy(out, capacity, ".");
        return 1;
    }
    if (slash == 0) {
        cli_copy(out, capacity, "/");
        return 1;
    }
    if (slash + 1 > capacity) {
        return 0;
    }
    for (size_t i = 0; i < slash && i + 1 < capacity; i++) {
        out[i] = path[i];
        out[i + 1] = '\0';
    }
    return 1;
}

static int copy_file(const char *source, const char *dest) {
    int in_fd = (int)srv_open(source);
    int out_fd;
    char parent[CLI_PATH_MAX];

    if (in_fd < 0) {
        cli_puts("cp: cannot open source ");
        cli_puts(source);
        cli_puts("\n");
        return 1;
    }
    if (parent_dir(parent, sizeof(parent), dest) && !cli_streq(parent, ".") && mkdir_p(parent) != 0) {
        srv_close(in_fd);
        cli_puts("cp: cannot create parent ");
        cli_puts(parent);
        cli_puts("\n");
        return 1;
    }
    struct srv_stat src, dst;
    int exists = srv_stat(dest, &dst) == 0;
    if (srv_fstat(in_fd, &src) < 0 || (exists && src.device == dst.device && src.inode == dst.inode)) {
        srv_close(in_fd);
        cli_puts("cp: cannot copy onto the same file or inspect source\n");
        return 1;
    }
    if (!can_preserve(&src, exists ? &dst : NULL)) {
        srv_close(in_fd);
        return metadata_error(dest);
    }
    /* The kernel applies the caller's creation mask only on creation.
     * Keep a new preserving copy private until the data has been written. */
    uint64_t mode = (preserve & KEEP_MODE) ? 0600 : src.mode & 0777;
    uint64_t flags = SRV_OPEN_WRITE | SRV_OPEN_TRUNC;
    if (!exists) {
        flags |= SRV_OPEN_CREATE | SRV_OPEN_EXCL | SRV_OPEN_PERMISSIONS | (mode << SRV_OPEN_MODE_SHIFT);
    }
    out_fd = (int)srv_open_mode(dest, flags);
    if (out_fd < 0) {
        srv_close(in_fd);
        cli_puts("cp: cannot open dest ");
        cli_puts(dest);
        cli_puts("\n");
        return 1;
    }

    for (;;) {
        long count = srv_read(in_fd, copy_buffer, sizeof(copy_buffer));
        if (count < 0) {
            srv_close(in_fd);
            srv_close(out_fd);
            cli_puts("cp: read failed\n");
            return 1;
        }
        if (count == 0) {
            break;
        }
        if (srv_write(out_fd, copy_buffer, (size_t)count) != count) {
            srv_close(in_fd);
            srv_close(out_fd);
            cli_puts("cp: write failed\n");
            return 1;
        }
    }
    srv_close(in_fd);
    int stat_failed = preserve && srv_fstat(out_fd, &dst) < 0;
    if (srv_close(out_fd) < 0) {
        cli_puts("cp: close failed\n");
        return 1;
    }
    if (stat_failed) return metadata_error(dest);
    return preserve ? apply_attributes(dest, dst.device, dst.inode, &src, preserve) : 0;
}

static int map_dest(char *out, size_t capacity, const char *source_root, const char *dest_root, const char *source_path) {
    size_t root_length = cli_strlen(source_root);
    if (cli_streq(source_path, source_root)) {
        cli_copy(out, capacity, dest_root);
        return 1;
    }
    return cli_join_path(out, capacity, dest_root, source_path + root_length + 1);
}

/* Enumerate actual directories, including lazy mounts and restricted local
 * sessions where the global SYS_LIST is unavailable. Parents precede children. */
struct copy_entry {
    char path[CLI_PATH_MAX];
    struct srv_stat info;
    unsigned restore;
    uint64_t dest_device, dest_inode;
};
static struct copy_entry entries[CP_MAX_PATHS + 1];

static int collect_children(const char *path, size_t *count) {
    DIR *dir = opendir(path);
    if (!dir) return 1;
    int failed = 0;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) {
            failed = errno != 0;
            break;
        }
        if (cli_streq(item->d_name, ".") || cli_streq(item->d_name, "..")) continue;
        if (*count > CP_MAX_PATHS || item->d_type == DT_LNK) {
            failed = 1;
            break;
        }
        struct copy_entry *child = &entries[*count];
        if (!cli_join_path(child->path, sizeof(child->path), path, item->d_name) ||
            srv_stat(child->path, &child->info) < 0 || child->info.type > 1) {
            failed = 1;
            break;
        }
        (*count)++;
    }
    return closedir(dir) < 0 || failed;
}

static int copy_recursive(const char *source, const char *dest) {
    char final_dest[CLI_PATH_MAX], mapped[CLI_PATH_MAX], parent[CLI_PATH_MAX];
    if (path_is_dir(dest)) {
        if (!cli_join_path(final_dest, sizeof(final_dest), dest, base_name(source))) return 1;
    } else {
        cli_copy(final_dest, sizeof(final_dest), dest);
    }
    if (under_root(final_dest, source)) {
        cli_puts("cp: cannot copy a directory into itself\n");
        return 1;
    }
    cli_copy(entries[0].path, sizeof(entries[0].path), source);
    if (srv_stat(source, &entries[0].info) < 0) return 1;
    size_t count = 1;
    for (size_t i = 0; i < count; i++) {
        if (entries[i].info.type && collect_children(entries[i].path, &count)) {
            cli_puts("cp: cannot enumerate tree, unsupported entry or recursion limit reached\n");
            return 1;
        }
    }
    if (!parent_dir(parent, sizeof(parent), final_dest) || mkdir_p(parent)) return 1;
    int status = 0;
    size_t done = 0;
    for (; done < count; done++) {
        struct copy_entry *e = &entries[done];
        e->restore = 0;
        if (!map_dest(mapped, sizeof(mapped), source, final_dest, e->path)) {
            status = 1;
            break;
        }
        if (!e->info.type) {
            status |= copy_file(e->path, mapped);
            continue;
        }
        struct srv_stat dst;
        int exists = srv_stat(mapped, &dst) == 0;
        if (!can_preserve(&e->info, exists ? &dst : NULL)) {
            status = metadata_error(mapped);
            break;
        }
        mode_t mode = (preserve & KEEP_MODE) ? 0700 : (e->info.mode & 0777) | 0700;
        if ((exists && !dst.type) || (!exists && (mkdir(mapped, mode) < 0 || srv_stat(mapped, &dst) < 0))) {
            cli_puts("cp: cannot create destination directory\n");
            status = 1;
            break;
        }
        e->dest_device = dst.device;
        e->dest_inode = dst.inode;
        e->restore = preserve;
        if (!exists && !(preserve & KEEP_MODE) && (e->info.mode & 0700) != 0700) {
            /* Remove temporary owner access without restoring masked bits. */
            e->info.mode &= dst.mode;
            e->restore |= KEEP_MODE;
        }
    }
    while (done) {
        struct copy_entry *e = &entries[--done];
        if (e->restore && map_dest(mapped, sizeof(mapped), source, final_dest, e->path))
            status |= apply_attributes(mapped, e->dest_device, e->dest_inode, &e->info, e->restore);
    }
    return status;
}

int main(int argc, char **argv) {
    int recursive = 0;
    int force = 0;
    int first_path = 1;
    int status = 0;
    struct srv_stat info;
    char dest_path[CLI_PATH_MAX];
    int source_count;
    int dest_is_dir;

    if (argc > 1 && cli_is_help_arg(argv[1])) {
        usage();
        return 0;
    }
    while (first_path < argc && argv[first_path][0] == '-' && argv[first_path][1] != '\0') {
        if (cli_is_option_terminator(argv[first_path])) {
            first_path++;
            break;
        }
        if (cli_streq(argv[first_path], "--recursive")) {
            recursive = 1;
            first_path++;
            continue;
        }
        if (cli_streq(argv[first_path], "--force")) {
            force = 1;
            first_path++;
            continue;
        }
        if (cli_streq(argv[first_path], "--archive")) {
            recursive = 1;
            preserve = KEEP_BOTH;
            first_path++;
            continue;
        }
        if (cli_streq(argv[first_path], "--preserve")) {
            preserve = KEEP_BOTH;
            first_path++;
            continue;
        }
        if (cli_starts_with(argv[first_path], "--preserve=")) {
            if (!parse_attributes(argv[first_path] + sizeof("--preserve=") - 1)) {
                usage();
                return 1;
            }
            first_path++;
            continue;
        }
        for (size_t i = 1; argv[first_path][i] != '\0'; i++) {
            if (argv[first_path][i] == 'r' || argv[first_path][i] == 'R') {
                recursive = 1;
            } else if (argv[first_path][i] == 'f') {
                force = 1;
            } else if (argv[first_path][i] == 'p' || argv[first_path][i] == 'a') {
                preserve = KEEP_BOTH;
                if (argv[first_path][i] == 'a') recursive = 1;
            } else {
                usage();
                return 1;
            }
        }
        first_path++;
    }
    (void)force;
    source_count = argc - first_path - 1;
    if (source_count < 1) {
        usage();
        return 1;
    }
    const char *pwd = getenv("PWD");
    cli_normalize_path(dest_path, sizeof(dest_path), pwd != 0 && pwd[0] != '\0' ? pwd : "/", argv[argc - 1]);
    dest_is_dir = path_is_dir(dest_path);

    if (source_count > 1 && !dest_is_dir) {
        cli_puts("cp: target is not a directory: ");
        cli_puts(argv[argc - 1]);
        cli_puts("\n");
        return 1;
    }

    for (int i = first_path; i < argc - 1; i++) {
        char source_path[CLI_PATH_MAX];
        char dest[CLI_PATH_MAX];
        cli_normalize_path(source_path, sizeof(source_path), pwd != 0 && pwd[0] != '\0' ? pwd : "/", argv[i]);

        if (srv_stat(source_path, &info) < 0) {
            cli_puts("cp: not found: ");
            cli_puts(argv[i]);
            cli_puts("\n");
            status = 1;
            continue;
        }
        if (info.type == 1) {
            if (!recursive) {
                cli_puts("cp: is a directory: ");
                cli_puts(argv[i]);
                cli_puts("\n");
                status = 1;
                continue;
            }
            status |= copy_recursive(source_path, dest_path);
            continue;
        }

        if (dest_is_dir) {
            if (!cli_join_path(dest, sizeof(dest), dest_path, base_name(source_path))) {
                status = 1;
                continue;
            }
        } else {
            cli_copy(dest, sizeof(dest), dest_path);
        }
        status |= copy_file(source_path, dest);
    }
    return status;
}
