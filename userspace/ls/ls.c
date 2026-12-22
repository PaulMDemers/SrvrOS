#include <srvros/cli.h>
#include <srvros/sys.h>

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define LS_CHILD_MAX 64
#define LS_NAME_MAX 64

static int seen(char names[LS_CHILD_MAX][LS_NAME_MAX], size_t count, const char *name) {
    for (size_t i = 0; i < count; i++) {
        if (cli_streq(names[i], name)) {
            return 1;
        }
    }
    return 0;
}

static void remember(char names[LS_CHILD_MAX][LS_NAME_MAX], size_t *count, const char *name) {
    if (*count >= LS_CHILD_MAX || seen(names, *count, name)) {
        return;
    }
    cli_copy(names[*count], LS_NAME_MAX, name);
    (*count)++;
}

static void print_entry(const char *name, uint64_t size, int dir, int long_format) {
    if (long_format) {
        cli_puts(dir ? "d " : "- ");
        cli_putn(size);
        cli_puts(" ");
    }
    cli_puts(name);
    if (dir) {
        cli_puts("/");
    }
    cli_puts("\n");
}

static int path_is_directory(const char *path) {
    struct srv_stat info;
    return srv_stat(path, &info) == 0 && info.type == 1;
}

static int hidden_name(const char *name) {
    return name[0] == '.';
}

static void trim_trailing_slashes(char *path) {
    size_t len = cli_strlen(path);
    while (len > 1 && path[len - 1] == '/') {
        path[--len] = '\0';
    }
}

static void build_prefix(char *prefix, size_t capacity, const char *target) {
    if (cli_streq(target, "/")) {
        cli_copy(prefix, capacity, "/");
    } else {
        cli_join_path(prefix, capacity, target, "");
    }
}

static int list_target(const char *target_arg, int long_format, int all, int directory_only, int show_header) {
    char target[CLI_PATH_MAX];
    char prefix[CLI_PATH_MAX];
    char path[CLI_PATH_MAX];
    char names[LS_CHILD_MAX][LS_NAME_MAX];
    size_t name_count = 0;
    uint64_t size = 0;
    int found = 0;
    int target_is_dir = 0;

    const char *pwd = getenv("PWD");
    cli_normalize_path(target, sizeof(target), pwd != 0 && pwd[0] != '\0' ? pwd : "/", target_arg);
    trim_trailing_slashes(target);
    build_prefix(prefix, sizeof(prefix), target);

    if (show_header) {
        cli_puts(target);
        cli_puts(":\n");
    }
    target_is_dir = path_is_directory(target);
    if (directory_only) {
        struct srv_stat info;
        if (srv_stat(target, &info) == 0) {
            print_entry(target, info.size, target_is_dir, long_format);
            return 0;
        }
    }
    if (!target_is_dir) {
        struct srv_stat info;
        if (srv_stat(target, &info) == 0) {
            print_entry(target, info.size, 0, long_format);
            return 0;
        }
    }

    for (uint64_t i = 0;; i++) {
        long result = srv_list(i, path, sizeof(path), &size);
        if (result <= 0) {
            break;
        }
        if (cli_streq(path, target)) {
            found = 1;
            continue;
        }
        if (!cli_starts_with(path, prefix)) {
            continue;
        }

        const char *rest = path + cli_strlen(prefix);
        char child[LS_NAME_MAX];
        size_t child_len = 0;
        int dir = 0;
        while (rest[child_len] != '\0' && rest[child_len] != '/' && child_len + 1 < sizeof(child)) {
            child[child_len] = rest[child_len];
            child_len++;
        }
        child[child_len] = '\0';
        if (child[0] == '\0') {
            continue;
        }
        if (!all && hidden_name(child)) {
            continue;
        }
        dir = rest[child_len] == '/';
        if (!dir) {
            dir = path_is_directory(path);
        }
        if (dir) {
            if (!seen(names, name_count, child)) {
                print_entry(child, 0, 1, long_format);
                remember(names, &name_count, child);
            }
        } else {
            print_entry(child, size, 0, long_format);
        }
        found = 1;
    }
    if (!found) {
        cli_puts("ls: not found: ");
        cli_puts(target);
        cli_puts("\n");
        return 1;
    }
    return 0;
}

/* Read each timestamp once before sorting. Keep the original spelling
 * of file operands and reserve headings for directory contents. */
struct listed_entry {
    char *name;
    struct timespec modified;
    uint64_t inode;
    uint64_t size;
    int directory;
};

struct entry_list {
    struct listed_entry *items;
    size_t count;
    size_t capacity;
};

static int compare_time(const void *left, const void *right) {
    const struct listed_entry *a = left;
    const struct listed_entry *b = right;
    if (a->modified.tv_sec != b->modified.tv_sec) {
        return a->modified.tv_sec > b->modified.tv_sec ? -1 : 1;
    }
    if (a->modified.tv_nsec != b->modified.tv_nsec) {
        return a->modified.tv_nsec > b->modified.tv_nsec ? -1 : 1;
    }
    return strcmp(a->name, b->name);
}

static void free_list(struct entry_list *list) {
    for (size_t i = 0; i < list->count; ++i) {
        free(list->items[i].name);
    }
    free(list->items);
}

static int add_entry(struct entry_list *list, const char *path, const char *name, int follow) {
    struct stat info;
    if ((follow ? stat(path, &info) : lstat(path, &info)) < 0) {
        perror(path);
        return 1;
    }
    if (list->count == list->capacity) {
        if (list->capacity > SIZE_MAX / 2 / sizeof(*list->items)) {
            return 1;
        }
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        struct listed_entry *items = realloc(list->items, capacity * sizeof(*items));
        if (!items) {
            perror("ls");
            return 1;
        }
        list->items = items;
        list->capacity = capacity;
    }
    struct listed_entry *entry = &list->items[list->count];
    entry->name = strdup(name);
    if (!entry->name) {
        perror("ls");
        return 1;
    }
    entry->size = info.st_size;
    entry->inode = info.st_ino;
    entry->modified = info.st_mtim;
    entry->directory = S_ISDIR(info.st_mode);
    ++list->count;
    return 0;
}

static void print_listing(const struct listed_entry *entry, int long_format, int show_inode) {
    if (show_inode) {
        cli_putn(entry->inode);
        cli_puts(" ");
    }
    print_entry(entry->name, entry->size, entry->directory, long_format);
}

static int list_directory(const char *target, int all, int follow, int long_format,
                          int by_time, int show_inode) {
    DIR *directory = opendir(target);
    if (!directory) {
        perror(target);
        return 1;
    }
    struct entry_list list = {0};
    int status = 0;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(directory);
        if (!item) {
            if (errno) {
                perror(target);
                status = 1;
            }
            break;
        }
        if (!all && hidden_name(item->d_name)) {
            continue;
        }
        char path[CLI_PATH_MAX];
        if (!cli_join_path(path, sizeof(path), target, item->d_name)) {
            cli_puts("ls: path too long\n");
            status = 1;
            continue;
        }
        status |= add_entry(&list, path, item->d_name, follow);
    }
    closedir(directory);
    if (by_time && list.count > 1) {
        qsort(list.items, list.count, sizeof(*list.items), compare_time);
    }
    for (size_t i = 0; i < list.count; ++i) {
        struct listed_entry *entry = &list.items[i];
        print_listing(entry, long_format, show_inode);
    }
    free_list(&list);
    return status;
}

static int list_operands(const char **targets, int count, int all, int follow,
                         int long_format, int directory_only, int by_time, int show_inode) {
    struct entry_list list = {0};
    int status = 0;
    for (int i = 0; i < count; ++i) {
        status |= add_entry(&list, targets[i], targets[i], follow);
    }
    if (by_time && list.count > 1) {
        qsort(list.items, list.count, sizeof(*list.items), compare_time);
    }
    for (size_t i = 0; i < list.count; ++i) {
        struct listed_entry *entry = &list.items[i];
        if (directory_only || !entry->directory) {
            print_listing(entry, long_format, show_inode);
        }
    }
    for (size_t i = 0; !directory_only && i < list.count; ++i) {
        struct listed_entry *entry = &list.items[i];
        if (!entry->directory) {
            continue;
        }
        if (count > 1) {
            cli_puts(entry->name);
            cli_puts(":\n");
        }
        status |= list_directory(entry->name, all, follow, long_format, by_time, show_inode);
    }
    free_list(&list);
    return status;
}

int main(int argc, char **argv) {
    const char *targets[16];
    int target_count = 0;
    int long_format = 0;
    int all = 0;
    int directory_only = 0;
    int by_time = 0;
    int show_inode = 0;
    int follow = 0;
    int status = 0;

    if (argc > 1 && cli_is_help_arg(argv[1])) {
        cli_puts("usage: ls [-1adl] [path ...]\n");
        cli_puts("       ls [-1adilLt] [path ...]  -i inode, -t newest first, -L follow links\n");
        return 0;
    }
    int options_done = 0;
    for (int i = 1; i < argc; i++) {
        if (!options_done && cli_is_option_terminator(argv[i])) {
            options_done = 1;
        } else if (!options_done && argv[i][0] == '-' && argv[i][1] != '\0') {
            if (cli_streq(argv[i], "--all")) {
                all = 1;
                continue;
            }
            if (cli_streq(argv[i], "--directory")) {
                directory_only = 1;
                continue;
            }
            if (cli_streq(argv[i], "--inode")) {
                show_inode = 1;
                continue;
            }
            if (cli_streq(argv[i], "--long")) {
                long_format = 1;
                continue;
            }
            if (cli_streq(argv[i], "--color") || cli_starts_with(argv[i], "--color=")) {
                continue;
            }
            for (size_t j = 1; argv[i][j] != '\0'; j++) {
                if (argv[i][j] == 'l') {
                    long_format = 1;
                } else if (argv[i][j] == 'a') {
                    all = 1;
                } else if (argv[i][j] == 'd') {
                    directory_only = 1;
                } else if (argv[i][j] == 'i') {
                    show_inode = 1;
                } else if (argv[i][j] == 't') {
                    by_time = 1;
                } else if (argv[i][j] == 'L') {
                    follow = 1;
                } else if (argv[i][j] == '1') {
                    continue;
                } else {
                    cli_puts("usage: ls [-1adl] [path ...]\n");
                    return 1;
                }
            }
        } else if (target_count < (int)(sizeof(targets) / sizeof(targets[0]))) {
            targets[target_count++] = argv[i];
        } else {
            cli_puts("ls: too many paths\n");
            return 1;
        }
    }
    if (target_count == 0) {
        targets[target_count++] = (by_time || follow || show_inode) ? "." : "/";
    }
    if (by_time || follow || show_inode) {
        return list_operands(targets, target_count, all, follow, long_format, directory_only,
                             by_time, show_inode);
    }
    for (int i = 0; i < target_count; i++) {
        if (i > 0) {
            cli_puts("\n");
        }
        if (list_target(targets[i], long_format, all, directory_only, target_count > 1) != 0) {
            status = 1;
        }
    }
    return status;
}
