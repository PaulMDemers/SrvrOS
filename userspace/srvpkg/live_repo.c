/* The boot policy binds the HTTPS origin, minimum generation and original
 * root. Revalidate each saved rotation step from that pin on every use. */
#include "repository.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_ROTATIONS 64

static char *line(char **cursor, size_t limit) {
    char *start = *cursor;
    char *end = strchr(start, '\n');
    if (!end || end == start || (size_t)(end - start) > limit) return NULL;
    *end = 0;
    *cursor = end + 1;
    return start;
}

static int trusted_file(int dir, const char *name) {
    struct stat st;
    if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    return S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 0022) ? 1 : -1;
}

static int download_text(struct repo_documents *docs, const char *path, char *out, size_t limit) {
    size_t n = repo_get(docs, path, (unsigned char *)out, limit);
    if (!n || memchr(out, 0, n) || memchr(out, '\n', n)) return 0;
    out[n] = 0;
    return 1;
}

/* All callers hold the live store lock. Use only the administrative
 * checkpoint. No profile setting or enrollment can change this floor. */
static const char *system_clock(struct live_source *src, int dir, char now[21]) {
    if (trusted_file(dir, "clock") < 0) return "Unsafe system clock checkpoint.";
    const char *error = repo_clock_check(dir, "clock", src->docs.clock_required, src->clock_action, now, 0600);
    if (!error && src->clock_action == CLOCK_ADVANCE) src->docs.clock_required = 1;
    return error;
}

const char *live_source_recheck(struct live_source *src, int dir) {
    char now[21];
    const char *error = system_clock(src, dir, now);
    if (error) return error;
    error = repo_verify_system(&src->docs, &src->catalog, now);
    if (error && src->clock_action == CLOCK_CHECK && !repo_verify_system(&src->docs, &src->catalog, "") &&
        !repo_clock_write(dir, "clock", now, 0600))
        return "Cannot save system clock checkpoint.";
    return error;
}

static const char *refresh(struct live_source *src, int dir, const char *binding,
                           uint32_t floor, uint32_t root, int rotated) {
    char *record = malloc(sizeof(src->cached));
    if (!record) return "Cannot allocate system catalog.";
    struct repo_documents next = src->docs;
    int header = snprintf(record, 96, "%s\n%u\n" CLOCK_MARKER, binding, root);
    char *cursor = record + header;
    const char *paths[] = {"metadata/timestamp.json", "metadata/snapshot.json", "metadata/targets.json"};
    const char **fields[] = {&next.timestamp, &next.snapshot, &next.targets};
    const char *error = "System repository metadata download failed.";
    for (unsigned i = 0; i < 3; ++i) {
        if (!download_text(&next, paths[i], cursor, i == 2 ? REPO_INDEX : REPO_META)) goto done;
        *fields[i] = cursor;
        cursor += strlen(cursor) + 1;
    }
    char now[21];
    if (src->docs.timestamp) {
        error = system_clock(src, dir, now);
        if (error) goto done;
    } else if (!repo_utc_now(now)) {
        error = "A working UTC clock is required.";
        goto done;
    }
    error = repo_verify_system(&next, &src->catalog, now);
    if (error) goto done;
    uint32_t version = src->catalog.version;
    int recover = src->clock_action == CLOCK_RECOVER;
    if (recover && version <= floor) {
        error = "Clock recovery requires a newer system catalog generation.";
        goto done;
    }
    if (version < floor || (version == floor && src->docs.timestamp &&
            (rotated || strcmp(next.timestamp, src->docs.timestamp)))) {
        error = "Refusing a system catalog rollback or changed generation.";
        goto done;
    }
    for (char *p = record + header; p < cursor - 1; ++p) if (!*p) *p = '\n';
    /* Only lower a mistaken floor after retiring the old catalog. */
    if (!src->docs.timestamp && !repo_clock_write(dir, "clock", now, 0600))
        error = "Cannot save system clock checkpoint.";
    else if (!repo_save(dir, record, (size_t)(cursor - record - 1), 0600))
        error = "Cannot save verified system catalog.";
    else if (recover && !repo_clock_write(dir, "clock", now, 0600))
        error = "New system catalog saved but clock recovery failed.";
    else printf("System repository generation %u, root %u, %u package(s).\n", version, root, src->catalog.count);
done:
    free(record);
    return error;
}

const char *live_source_open(struct live_source *src, int etc, int dir, const char *action, const char *arg) {
    int rotate = !strcmp(action, "rotate-root"), update = rotate || !strcmp(action, "update");
    int search = !strcmp(action, "search"), status = !strcmp(action, "auto-status");
    const char *file = "srvpkg-system.conf";
    if (trusted_file(etc, file) != 1 || !package_read_record(etc, file, src->policy, sizeof(src->policy)))
        return "Missing or unsafe system repository policy.";
    char *binding = src->binding;
    package_digest((unsigned char *)src->policy, strlen(src->policy), binding);
    char *cursor = src->policy;
    struct repo_documents *docs = &src->docs;
    docs->origin = line(&cursor, REPO_ORIGIN - 1);
    char *minimum = line(&cursor, 10);
    uint32_t floor = minimum ? repo_version_number(minimum) : 0;
    uint32_t initial = strlen(cursor) <= REPO_ROOT ? repo_root_version(cursor) : 0;
    if (!docs->origin || strncmp(docs->origin, "https://", 8) || !repo_origin_valid(docs->origin) ||
        !floor || !initial || strchr(cursor, '\n')) return "Invalid boot system repository policy.";
    strcpy(src->root, cursor);
    docs->root = src->root;
    uint32_t cached_root = initial;
    int cached = trusted_file(dir, "active");
    if (cached < 0) return "Unsafe system catalog.";
    if (cached) {
        if (!package_read_record(dir, "active", src->cached, sizeof(src->cached))) return "Invalid system catalog.";
        cursor = src->cached;
        char *pin = line(&cursor, 64);
        char *number = line(&cursor, 10);
        cached_root = number ? repo_version_number(number) : 0;
        docs->clock_required = !strncmp(cursor, CLOCK_MARKER, sizeof(CLOCK_MARKER) - 1);
        if (docs->clock_required) cursor += sizeof(CLOCK_MARKER) - 1;
        docs->timestamp = line(&cursor, REPO_META);
        docs->snapshot = line(&cursor, REPO_META);
        docs->targets = cursor;
        if (!pin || strcmp(pin, binding) || cached_root < initial || cached_root - initial > MAX_ROTATIONS ||
            !docs->timestamp || !docs->snapshot || !*cursor || strlen(cursor) > REPO_INDEX || strchr(cursor, '\n'))
            return "Invalid system catalog or changed boot policy.";
    } else if (!update || src->clock_action == CLOCK_RECOVER) return "Run srvpkg system update first.";
    if (update) {
        if (cached) {
            char now[21];
            const char *error = system_clock(src, dir, now);
            if (error) return error;
        } else if (trusted_file(dir, "clock") < 0) return "Unsafe system clock checkpoint.";
    }

    uint32_t requested = rotate ? repo_version_number(arg) : 0;
    if (rotate && (requested <= initial || requested - initial > MAX_ROTATIONS))
        return "Expected a system root version within 64 steps of the boot pin.";
    if (!search && !status) {
        const char *error = repo_load_ca(&src->ca, CA_READ);
        if (error) return error;
        docs->ca = src->ca;
        if (update && src->feed) {
            error = repo_system_feed(dir, docs, src->feed);
            if (error) return error;
        }
    }

    /* A saved step immediately revokes the previous root for installations,
     * even when fetching the new catalog failed. Old metadata is a floor only. */
    uint32_t current = initial;
    char candidate[REPO_ROOT + 1];
    for (;;) {
        if (cached && current == cached_root) {
            const char *error = update || status ? repo_verify_system(docs, &src->catalog, "") :
                live_source_recheck(src, dir);
            if (error) return error;
            if (src->catalog.version < floor) return "System catalog is older than the boot minimum.";
            floor = src->catalog.version;
        }
        if (current - initial == MAX_ROTATIONS) break;
        char name[32], path[48];
        snprintf(name, sizeof(name), "%u.root.json", current + 1);
        int saved = trusted_file(dir, name);
        if (!saved && current >= cached_root && current >= requested) break;
        if (saved < 0 || (!saved && current < cached_root)) return "Missing or unsafe system root history.";
        if (saved) {
            if (!package_read_record(dir, name, candidate, sizeof(candidate))) return "Invalid saved system root.";
        } else {
            snprintf(path, sizeof(path), "metadata/%s", name);
            if (!download_text(docs, path, candidate, REPO_ROOT)) return "System root download failed.";
        }
        if (!repo_root_step(src->root, candidate)) return "Invalid system root transition.";
        if (!saved && cached) {
            char now[21];
            const char *error = system_clock(src, dir, now);
            if (error) return error;
        }
        if (!saved && !repo_save_record(dir, name, candidate, strlen(candidate), 0600))
            return "Cannot retain verified system root.";
        strcpy(src->root, candidate);
        ++current;
    }
    if (rotate && requested < current) return "System root downgrade refused.";
    if (update) return refresh(src, dir, binding, floor, current, current != cached_root);
    if (current != cached_root) return "System root changed. Run srvpkg system update.";
    if (search) for (unsigned i = 0; i < src->catalog.count; ++i) {
        const struct repo_target *item = src->catalog.items + i;
        if (!arg || strstr(item->package.id, arg) || strstr(item->name, arg))
            printf("%s\t%s-%u\t%s\n", item->package.id, item->package.version, item->package.revision, item->name);
    }
    return NULL;
}
