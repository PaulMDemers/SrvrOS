/* Per-source archive storage. The catalog and the publisher keyring remain
 * authoritative, including when every byte is read from local storage. */
#define _DEFAULT_SOURCE
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CACHE_LIMIT (96u << 20)

int repo_cache_open(int dir, const char *name, int create) {
    char path[PACKAGE_SOURCE_LENGTH + 10];
    snprintf(path, sizeof(path), "archives-%s", name);
    if (create && mkdirat(dir, path, 0700) && errno != EEXIST) return -1;
    return openat(dir, path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
}

static const char *scan(int fd, int clean, int list, const char *skip, size_t *bytes) {
    int copy = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    DIR *stream = copy < 0 ? NULL : fdopendir(copy);
    if (!stream) {
        if (copy >= 0) close(copy);
        return "Cannot read the archive cache.";
    }
    *bytes = 0;
    const char *error = NULL;
    unsigned count = 0;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(stream);
        if (!item) {
            if (errno) error = "Cannot enumerate cached archives.";
            break;
        }
        const char *name = item->d_name;
        unsigned char hash[32];
        if (strlen(name) != 64 || !package_unhex(name, hash, 32) || (skip && !strcmp(skip, name))) continue;
        struct stat st;
        if (fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) ||
            st.st_size < 0 || (uint64_t)st.st_size > SIZE_MAX - *bytes) {
            error = "Invalid cached archive.";
            break;
        }
        if (clean && unlinkat(fd, name, 0)) {
            error = "Cannot clear the archive cache.";
            break;
        }
        *bytes += st.st_size;
        ++count;
        if (list) printf("%s  %zu bytes\n", name, (size_t)st.st_size);
    }
    closedir(stream);
    if (list || clean) printf("%s %u archive(s), %zu bytes.\n", clean ? "Removed" : "Cached", count, *bytes);
    return error;
}

const char *repo_cache_manage(int dir, const char *name, int clean) {
    int fd = repo_cache_open(dir, name, 0);
    if (fd < 0) {
        if (errno != ENOENT) return "Cannot open the archive cache.";
        puts("Archive cache empty.");
        return NULL;
    }
    size_t bytes;
    const char *error = scan(fd, clean, !clean, NULL, &bytes);
    if (clean && !error && unlinkat(fd, "pending", 0) && errno != ENOENT)
        error = "Cannot remove interrupted archive download.";
    close(fd);
    return error;
}

const char *repo_cache_fetch(int fd, int offline, const struct repo_documents *source,
                            const struct repo_target *target, const char *home, struct package *pkg) {
    if (offline) {
        int file = openat(fd, target->hash, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
        if (file < 0) {
            fprintf(stderr, "Missing cached archive for %s.\n", target->package.id);
            return "Cache the package and its dependencies before going offline.";
        }
        const char *error = package_read_fd(pkg, file, target->length, home);
        if (!error) error = repo_target_matches(target, pkg);
        if (!error) printf("Using cached %s\n", target->package.id);
        return error;
    }
    size_t bytes;
    const char *error = scan(fd, 0, 0, target->hash, &bytes);
    if (error) return error;
    if (target->length > CACHE_LIMIT || bytes > CACHE_LIMIT - target->length)
        return "Archive cache full. Run srvpkg cache --clean for this source.";
    unsigned char *data = NULL;
    error = repo_download(source, target, home, pkg, &data);
    if (error) return error;
    if (!repo_save_record(fd, target->hash, (const char *)data, target->length, 0600))
        error = "Cannot retain verified package archive.";
    else printf("Cached %s %s-%u\n", target->package.id, target->package.version, target->package.revision);
    munmap(data, target->length);
    return error;
}
