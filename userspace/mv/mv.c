#include <srvros/cli.h>
#include <srvros/sys.h>

#include <stdlib.h>

static char buffer[2048];

static int stat_type(const char *path, uint64_t *type_out) {
    struct srv_stat info;
    if (srv_stat(path, &info) < 0) {
        return 0;
    }
    if (type_out != 0) {
        *type_out = info.type;
    }
    return 1;
}

static int path_is_dir(const char *path) {
    uint64_t type = 0;
    return stat_type(path, &type) && type == 1;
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

static int copy_path(char *out, size_t capacity, const char *path) {
    if (cli_strlen(path) >= capacity) {
        return 0;
    }
    cli_copy(out, capacity, path);
    return 1;
}

static int copy_file(const char *source, const char *dest) {
    int in_fd = (int)srv_open(source);
    int out_fd;

    if (in_fd < 0) {
        cli_puts("mv: cannot open source ");
        cli_puts(source);
        cli_puts("\n");
        return 1;
    }
    struct srv_stat src;
    if (srv_fstat(in_fd, &src) < 0) {
        srv_close(in_fd);
        cli_puts("mv: cannot inspect source\n");
        return 1;
    }
    out_fd = (int)srv_open_mode(dest, SRV_OPEN_WRITE | SRV_OPEN_CREATE | SRV_OPEN_TRUNC |
        SRV_OPEN_PERMISSIONS | ((src.mode & 0777) << SRV_OPEN_MODE_SHIFT));
    if (out_fd < 0) {
        srv_close(in_fd);
        cli_puts("mv: cannot open dest ");
        cli_puts(dest);
        cli_puts("\n");
        return 1;
    }

    for (;;) {
        long count = srv_read(in_fd, buffer, sizeof(buffer));
        if (count < 0) {
            srv_close(in_fd);
            srv_close(out_fd);
            cli_puts("mv: read failed\n");
            return 1;
        }
        if (count == 0) {
            break;
        }
        if (srv_write(out_fd, buffer, (size_t)count) != count) {
            srv_close(in_fd);
            srv_close(out_fd);
            cli_puts("mv: write failed\n");
            return 1;
        }
    }
    srv_close(in_fd);
    if (srv_close(out_fd) < 0) {
        cli_puts("mv: close failed\n");
        return 1;
    }
    if (srv_unlink(source) != 0) {
        cli_puts("mv: copied but cannot remove source\n");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    char target[CLI_PATH_MAX];
    int first_path = 1;
    int status = 0;
    int source_count;
    int target_is_dir;

    if (argc > 1 && cli_is_help_arg(argv[1])) {
        cli_puts("usage: mv [-f] <source>... <dest>\n");
        return 0;
    }
    while (first_path < argc && argv[first_path][0] == '-' && argv[first_path][1] != '\0') {
        if (cli_is_option_terminator(argv[first_path])) {
            first_path++;
            break;
        }
        if (cli_streq(argv[first_path], "--force")) {
            first_path++;
            continue;
        }
        for (size_t i = 1; argv[first_path][i] != '\0'; i++) {
            if (argv[first_path][i] != 'f') {
                cli_puts("usage: mv [-f] <source>... <dest>\n");
                return 1;
            }
        }
        first_path++;
    }
    source_count = argc - first_path - 1;
    if (source_count < 1) {
        cli_puts("usage: mv [-f] <source>... <dest>\n");
        return 1;
    }
    const char *pwd = getenv("PWD");
    cli_normalize_path(target, sizeof(target), pwd != 0 && pwd[0] != '\0' ? pwd : "/", argv[argc - 1]);
    target_is_dir = path_is_dir(target);

    if (source_count > 1 && !target_is_dir) {
        cli_puts("mv: target is not a directory: ");
        cli_puts(argv[argc - 1]);
        cli_puts("\n");
        return 1;
    }

    for (int i = first_path; i < argc - 1; i++) {
        char source[CLI_PATH_MAX];
        char dest[CLI_PATH_MAX];
        uint64_t source_type = 0;

        cli_normalize_path(source, sizeof(source), pwd != 0 && pwd[0] != '\0' ? pwd : "/", argv[i]);
        if (!stat_type(source, &source_type)) {
            cli_puts("mv: not found: ");
            cli_puts(argv[i]);
            cli_puts("\n");
            status = 1;
            continue;
        }
        if (target_is_dir) {
            if (!cli_join_path(dest, sizeof(dest), target, base_name(source))) {
                cli_puts("mv: destination path too long\n");
                status = 1;
                continue;
            }
        } else {
            if (!copy_path(dest, sizeof(dest), target)) {
                cli_puts("mv: destination path too long\n");
                status = 1;
                continue;
            }
        }

        long result = srv_rename(source, dest);
        if (result == 0) {
            continue;
        }
        /* A refused rename must never turn into a copy and unlink. */
        if (result != SRV_ERR_XDEV || source_type == 1) {
            cli_puts("mv: cannot move ");
            cli_puts(argv[i]);
            cli_puts("\n");
            status = 1;
            continue;
        }
        status |= copy_file(source, dest);
    }
    return status;
}
