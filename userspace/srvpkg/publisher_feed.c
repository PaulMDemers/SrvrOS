/* The signed envelope is itself the durable high-water mark. Keep it even
 * after expiry: installed release bans must survive a disconnected refresh. */
#define _DEFAULT_SOURCE
#include "repository.h"
#include "vendor/monocypher-ed25519.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

struct feed {
    const char *body;
    unsigned char authority[32];
    char issued[21], expires[21], origin[REPO_ORIGIN];
    uint32_t sequence;
};

static int64_t stamp(const char *value) {
    const char *format = "0000-00-00T00:00:00Z";
    unsigned part[6] = {0}, field = 0;
    for (unsigned i = 0; i < 20; ++i) {
        if (format[i] != '0') {
            if (value[i] != format[i]) return -1;
            ++field;
        } else {
            if (value[i] < '0' || value[i] > '9') return -1;
            part[field] = part[field] * 10 + value[i] - '0';
        }
    }
    unsigned y = part[0], m = part[1], d = part[2];
    unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (y < 1970 || !m || m > 12 || part[3] > 23 || part[4] > 59 || part[5] > 59) return -1;
    if (!(y % 4) && (y % 100 || !(y % 400))) ++days[1];
    if (!d || d > days[m - 1]) return -1;
    --y;
    int64_t n = y * 365 + y / 4 - y / 100 + y / 400 + d;
    for (unsigned i = 1; i < m; ++i) n += days[i - 1];
    return ((n * 24 + part[3]) * 60 + part[4]) * 60 + part[5];
}

static int parse(const char *text, int system, struct feed *out, int fresh) {
    struct srv_publisher_selection selection;
    if (!srv_package_policy_select(text, system, NULL, &selection)) return 0;
    out->body = srv_package_policy_body(text);
    if (out->body == text) return 1;
    const char *sig = text + sizeof(SRV_FEED_PREFIX) - 1;
    const char *msg = strchr(sig, '\n') + 1;
    const char *domain = "srvpkg-update-v1 ";
    if (msg - sig != 129 || strncmp(msg, domain, strlen(domain))) return 0;
    const char *key = msg + strlen(domain);
    unsigned char signature[64];
    if (out->body - key < 110 || key[64] != ' ' || !package_unhex(sig, signature, 64) ||
        !package_unhex(key, out->authority, 32) ||
        crypto_ed25519_check(signature, out->authority, (const unsigned char *)msg, strlen(msg))) return 0;
    const char *seq = key + 65, *end = strchr(seq, ' ');
    char number[11];
    if (!end || end - seq > 10 || out->body - end < 45 || end[21] != ' ' || end[42] != ' ') return 0;
    memcpy(number, seq, end - seq);
    number[end - seq] = 0;
    out->sequence = repo_version_number(number);
    memcpy(out->issued, end + 1, 20);
    memcpy(out->expires, end + 22, 20);
    int64_t start = stamp(out->issued), stop = stamp(out->expires);
    if (!out->sequence || start < 0 || stop <= start || stop - start > 7 * 86400) return 0;
    size_t n = out->body - end - 44;
    if (n >= sizeof(out->origin)) return 0;
    memcpy(out->origin, end + 43, n);
    if (strncmp(out->origin, "https://", 8) || !repo_origin_valid(out->origin)) return 0;
    char now[21];
    return !fresh || (repo_utc_now(now) && strcmp(now, out->issued) >= 0 && strcmp(now, out->expires) < 0);
}

int repo_feed_valid(const char *text, int system, int fresh) {
    struct feed feed = {0};
    return parse(text, system, &feed, fresh);
}

/* Only an explicitly authenticated local enrollment may replace the authority. */
int repo_feed_follows(const char *old, const char *next, int system, int manual, int fresh) {
    struct feed prior = {0}, candidate = {0};
    if (!parse(old, system, &prior, 0) || !parse(next, system, &candidate, fresh) ||
        strncmp(candidate.body, prior.body, strlen(prior.body))) return 0;
    if (!prior.sequence) return manual;
    if (!strcmp(old, next)) return 1;
    return candidate.sequence > prior.sequence && strcmp(candidate.issued, prior.issued) >= 0 &&
        !strcmp(candidate.origin, prior.origin) &&
        (manual || !memcmp(candidate.authority, prior.authority, 32));
}

static const char *refresh(int dir, const char *name, const struct repo_documents *docs, char *old, int system) {
    struct feed prior = {0};
    if (!parse(old, system, &prior, 0) || !prior.sequence) return "Invalid installed publisher feed.";
    if (strcmp(prior.origin, docs->origin)) return system ? "System publisher feed origin changed." : NULL;
    char *next = malloc(SRV_FEED_LIMIT + 1);
    if (!next) return "Cannot allocate publisher feed.";
    int lock = -1;
    const char *error = "Publisher feed download failed.";
    size_t n = repo_get(docs, "publisher.feed", (unsigned char *)next, SRV_FEED_LIMIT);
    if (!n || memchr(next, 0, n)) goto done;
    next[n] = 0;
    error = "Invalid, stale or conflicting signed publisher feed.";
    if (!system) {
        /* Serialize only the compare-and-replace with local re-enrollment. */
        lock = openat(dir, ".policy-lock", O_RDWR | O_CREAT | O_NOFOLLOW, 0600);
        struct flock writer = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
        if (lock < 0 || fcntl(lock, F_SETLK, &writer)) {
            error = "Publisher policy is busy.";
            goto done;
        }
        if (!package_read_record(dir, name, old, SRV_FEED_LIMIT + 1)) goto done;
    }
    if (!repo_feed_follows(old, next, system, 0, 1)) goto done;
    if (strcmp(old, next)) {
        error = "Cannot commit publisher feed.";
        if (!repo_save_record(dir, name, next, n, 0600)) goto done;
#ifdef SRVPKG_HOST
        if (fsync(dir)) goto done;
#endif
        memcpy(old, next, n + 1);
        puts("Applied signed publisher policy.");
    }
    error = NULL;
done:
    if (lock >= 0) close(lock);
    free(next);
    return error;
}

const char *repo_system_feed(int dir, const struct repo_documents *docs, char *pin) {
    return refresh(dir, "publisher.feed", docs, pin, 1);
}

const char *repo_profile_feeds(const char *home, const struct repo_documents *docs) {
    if (strncmp(docs->origin, "https://", 8)) return NULL;
    int keys = srv_package_key_directory(home, 0);
    if (keys < 0) return errno == ENOENT ? NULL : "Cannot read publisher keys.";
    DIR *stream = fdopendir(keys);
    if (!stream) { close(keys); return "Cannot inspect publisher policies."; }
    char *text = NULL;
    const char *error = NULL;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry) {
            if (errno) error = "Cannot enumerate publisher pins.";
            break;
        }
        const char *name = entry->d_name;
        if (strlen(name) != 71) continue;
        if (!strcmp(name + 64, ".signed")) {
            char pin[80];
            struct stat st;
            snprintf(pin, sizeof(pin), "%.64s.policy", name);
            if (fstatat(keys, pin, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) {
                error = "Missing signed publisher policy.";
                break;
            }
            continue;
        }
        if (strcmp(name + 64, ".policy")) continue;
        if (!text) text = malloc(SRV_FEED_LIMIT + 1);
        if (!text || !package_read_record(keys, name, text, SRV_FEED_LIMIT + 1)) {
            error = "Cannot read publisher policy.";
            break;
        }
        if (strncmp(text, SRV_FEED_PREFIX, sizeof(SRV_FEED_PREFIX) - 1)) {
            if (!srv_package_feed_required(keys, name)) continue;
            error = "Missing signed publisher policy.";
            break;
        }
        error = refresh(keys, name, docs, text, 0);
        if (error) break;
    }
    free(text);
    closedir(stream);
    return error;
}

/* Query the installed identity, not a candidate from an untrusted catalog. */
int repo_revoked(const char *home, const struct srv_package_listing *item, const char *origin) {
    int keys = srv_package_key_directory(home, 0);
    if (keys < 0) return errno == ENOENT ? 0 : -1;
    char name[80];
    snprintf(name, sizeof(name), "%s.policy", item->signer);
    struct stat st;
    if (fstatat(keys, name, &st, AT_SYMLINK_NOFOLLOW)) {
        int missing = errno == ENOENT && !srv_package_feed_required(keys, item->signer);
        close(keys);
        return missing ? 0 : -1;
    }
    char *text = malloc(SRV_FEED_LIMIT + 1);
    struct srv_package_receipt receipt = {.package = item->package};
    struct srv_publisher_selection policy;
    struct feed feed = {0};
    int result = -1;
    if (text && package_read_record(keys, name, text, SRV_FEED_LIMIT + 1) &&
        parse(text, 0, &feed, 0) && srv_package_policy_select(text, 0, &receipt, &policy))
        result = policy.revoked && (!origin || !feed.sequence || !strcmp(origin, feed.origin));
    free(text);
    close(keys);
    return result;
}
