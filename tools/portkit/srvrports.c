/* Source-only package builds from the trusted SrvrPorts checkout. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <srvros/sha256.h>

#ifndef PORTS
#define PORTS "/out/ports"
#endif
#ifndef PREFIX
#define PREFIX "/out/local"
#endif
#ifndef WORK
#define WORK "/build"
#endif
#ifndef SHELL
#define SHELL "/fat/bin/sh"
#endif
#ifndef CURL
#define CURL "/fat/bin/curl"
#endif
#ifndef CACHE
#define CACHE "/out/distfiles"
#endif
#ifndef TOOLPATH
#define TOOLPATH "/build/portkit-bin:/fat/bin:/"
#endif
#ifdef DUAL_WORKSPACE
#define OS_ROOT "/devkit/os"
#else
#define OS_ROOT "/out/os"
#endif
extern char **environ;

struct source { const char *name, *sha256; };
struct product { const char *name, *dest; };
struct package {
    const char *name, *version, *requires, *directory;
    const char *archive, *sha256;
    const struct source *files;
    const struct product *outputs;
    const char *origin, *max_bytes;
};
#include "catalog.h"
#define COUNT (sizeof(catalog) / sizeof(catalog[0]))

/* Keep the volatile /build volume free for the final USB export. */
#ifdef GCC_BOOTSTRAP
static const char build_root[] = "/out/sdk/prerequisites";
#else
static char build_root[] = WORK "/ports-XXXXXX";
#endif
struct pending {
    struct pending *previous;
    char path[];
};
static struct pending *created;

static void finish(int undo)
{
    while (created) {
        struct pending *item = created;
        created = item->previous;
        if (undo && unlink(item->path))
            fprintf(stderr, "srvrports: could not remove %s\n", item->path);
        free(item);
    }
}
static char download[PATH_MAX];

static void fail(const char *message, const char *detail)
{
    fprintf(stderr, "srvrports: %s: %s\n", message, detail);
    if (*download) unlink(download);
    finish(1);
    exit(1);
}

static const struct package *lookup(const char *name)
{
    for (size_t i = 0; i < COUNT; ++i)
        if (!strcmp(name, catalog[i].name)) return &catalog[i];
    fail("unknown package", name);
    return NULL;
}

static void join(char *path, const char *root, const char *file)
{
    int n = snprintf(path, PATH_MAX, "%s/%s", root, file);
    if (n < 0 || n >= PATH_MAX) fail("path too long", file);
}

static void directory(const char *path)
{
    struct stat st;
    if (mkdir(path, 0755) && (errno != EEXIST || lstat(path, &st) || !S_ISDIR(st.st_mode)))
        fail("cannot create directory", path);
}

/* The root was created by the caller. Create nested parents for catalog
 * files, treating a conflicting directory entry as a hard failure. */
static void parents(char *path, const char *root)
{
    char *part = path + strlen(root) + 1;
    for (;;) {
        char *slash = strchr(part, '/');
        if (slash) *slash = 0;
        if (!*part || !strcmp(part, ".") || !strcmp(part, ".."))
            fail("invalid catalog path", path);
        if (!slash) return;
        directory(path);
        *slash = '/';
        part = slash + 1;
    }
}

static int run(char **args)
{
    pid_t pid;
    int status;
    fflush(stdout);
    if (posix_spawn(&pid, args[0], NULL, NULL, args, environ)) fail("cannot run", args[0]);
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) fail("wait failed", args[0]);
    }
    if (!WIFEXITED(status)) fail("command terminated", args[0]);
    return WEXITSTATUS(status);
}

static void execute(char **args)
{
    if (run(args)) fail("command failed", args[0]);
}

static int create(const char *path, int executable, int installing)
{
    struct pending *item = NULL;
    if (installing) {
        item = malloc(sizeof(*item) + strlen(path) + 1);
        if (!item) fail("cannot reserve rollback entry", path);
        strcpy(item->path, path);
    }
    int fd = open(path, O_WRONLY | O_EXCL | O_CREAT, executable ? 0755 : 0644);
    if (fd < 0) {
        free(item);
        fail("cannot create new file", path);
    }
    if (item) {
        item->previous = created;
        created = item;
    }
    return fd;
}

static void write_all(int fd, const void *data, size_t size, const char *path)
{
    const unsigned char *p = data;
    while (size) {
        ssize_t n = write(fd, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) fail("write failed", path);
        p += n;
        size -= n;
    }
}

static int executable(const char *path)
{
    return !strncmp(path, PREFIX "/bin/", sizeof(PREFIX "/bin/")-1) ||
           !strncmp(path, PREFIX "/libexec/", sizeof(PREFIX "/libexec/")-1);
}

/* Hash and optionally copy the same bytes, including short reads. */
static void transfer(const char *src, const char *dst, int installing, char digest[65])
{
    static unsigned char buffer[32768];
    static const char hex[] = "0123456789abcdef";
    struct sha256_state hash;
    unsigned char bytes[32];
    int in = open(src, O_RDONLY);
    if (in < 0) fail("cannot read", src);
    int out = dst ? create(dst, installing && executable(dst), installing) : -1;
    sha256_start(&hash);
    for (;;) {
        ssize_t n = read(in, buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("read failed", src);
        if (!n) break;
        sha256_append(&hash, buffer, n);
        if (out >= 0) write_all(out, buffer, n, dst);
    }
    if (close(in)) fail("source close failed", src);
    if (out >= 0 && close(out)) fail("output close failed", dst);
    sha256_finish(&hash, bytes);
    for (unsigned i = 0; i < 32; i++) {
        digest[2*i] = hex[bytes[i] >> 4];
        digest[2*i+1] = hex[bytes[i] & 15];
    }
    digest[64] = 0;
}

/* Only the explicit fetch operation accesses the network. Publish verified
 * bytes to a new file and leave all pre-existing cache entries alone. */
static void fetch(const struct package *p)
{
    char url[PATH_MAX], src[PATH_MAX], hash[65];
    struct stat st;
    directory(CACHE);
    join(src, CACHE, p->archive);
    if (!stat(src, &st)) return;  /* sources() verifies the existing copy */
    if (errno != ENOENT) fail("cannot inspect cache", src);
    char temp[] = WORK "/fetch-XXXXXX";
    int fd = mkstemp(temp);
    if (fd < 0) fail("cannot create download file", WORK);
    strcpy(download, temp);
    if (close(fd)) fail("cannot close download file", download);
    join(url, p->origin, p->archive);
    char *args[] = {CURL, "-q", "-fsSL", "--proto", "=https", "--proto-redir", "=https",
                    "--connect-timeout", "30", "--max-time", "1800",
                    "--max-filesize", (char *)p->max_bytes, "-o", download, url, NULL};
    printf("fetching %s\n", url);
    int result = run(args);
    /* Match Git's bounded restart policy for interrupted transfers. Each
     * process starts a fresh verified connection and writes from byte zero. */
    for (unsigned delay = 1; delay <= 2; delay++) {
        if (result != 18 && result != 28 && result != 56) break;
        fprintf(stderr, "srvrports: curl exited %d, retrying download in %u s\n", result, delay);
        int reset = open(download, O_WRONLY | O_TRUNC);
        if (reset < 0 || close(reset)) fail("cannot clear partial download", download);
        sleep(delay);
        result = run(args);
    }
    if (result) fail("command failed", CURL);
    transfer(download, NULL, 0, hash);
    if (strcmp(hash, p->sha256)) fail("download digest mismatch", url);
    transfer(download, src, 1, hash);
    if (strcmp(hash, p->sha256)) fail("cache copy mismatch", src);
    finish(0);
    if (unlink(download)) fail("cannot remove temporary download", download);
    *download = 0;
}

static void sources(const struct package *p, char *dest)
{
    char base[PATH_MAX], src[PATH_MAX], path[PATH_MAX], hash[65];
    if (p->origin) strcpy(base, CACHE);
    else join(base, PORTS "/upstream", p->directory);
    if (p->archive) {
        join(src, base, p->archive);
        transfer(src, NULL, 0, hash);
        if (strcmp(hash, p->sha256)) fail("source digest mismatch", src);
        if (dest) {
            char list[PATH_MAX];
            char *args[6] = {WORK "/unpack", "--strip-components=1"};
            int n = 2;
            int len = snprintf(list, sizeof(list), "--files-from=" PORTS "/srvros/%s/live.files", p->name);
            if (len < 0 || (size_t)len >= sizeof(list)) fail("long file list path", p->name);
            /* External recipes require a selection. Vendored releases may
             * also supply one to keep the live workspace small. */
            const char *selection = list + sizeof("--files-from=") - 1;
            struct stat st;
            if (p->origin || !stat(selection, &st)) args[n++] = list;
            else if (errno != ENOENT) fail("cannot inspect file list", selection);
            args[n++] = src;
            args[n++] = dest;
            execute(args);
        }
    } else if (dest && mkdir(dest, 0755)) fail("cannot create source tree", dest);
    if (p->files) {
        /* Supplements to an archive are relative to the upstream tree. */
        if (p->archive) strcpy(base, PORTS "/upstream");
        for (const struct source *s = p->files; s->name; s++) {
            /* Generated source tables from the adaptation tree have their
             * own digest alongside the upstream release supplements. */
            const char *from = p->archive && !strncmp(s->name, "srvros/", 7) ? PORTS : base;
            join(src, from, s->name);
            if (dest) {
                join(path, dest, s->name);
                parents(path, dest);
            }
            transfer(src, dest ? path : NULL, 0, hash);
            if (strcmp(hash, s->sha256)) fail("source digest mismatch", src);
        }
    }
    printf("verified %s %s\n", p->name, p->version);
}

static void build(const struct package *p, char *dest)
{
    char recipe[PATH_MAX], script[PATH_MAX];
    static int started;
    if (!started) {
#ifdef GCC_BOOTSTRAP
        if (mkdir(build_root, 0700)) fail("cannot create build directory", build_root);
#else
        if (!mkdtemp(build_root)) fail("cannot create build directory", WORK);
#endif
        if (setenv("PATH", TOOLPATH, 1)) fail("cannot set PATH", TOOLPATH);
        if (setenv("SRVROS_OS", OS_ROOT, 1)) fail("cannot set SRVROS_OS", OS_ROOT);
        started = 1;
    }
    join(dest, build_root, p->name);
    sources(p, dest);
    join(recipe, PORTS "/srvros", p->name);
    join(script, recipe, "live.sh");
    if (chdir(dest)) fail("cannot enter work directory", dest);
    char *args[] = {SHELL, script, recipe, NULL};
    execute(args);
    for (const struct product *o = p->outputs; o->name; o++) {
        struct stat st;
        size_t n = strlen(o->name);
        /* Python namespace markers may legitimately be empty. */
        if (lstat(o->name, &st) || !S_ISREG(st.st_mode) ||
            (!st.st_size && (n < 3 || strcmp(o->name+n-3, ".py"))))
            fail("missing product", o->name);
    }
    printf("built %s in %s\n", p->name, dest);
}

/* The receipt is written last. Existing files, including interrupted
 * installs, are never overwritten. No directory rename is required. */
static void receipt(const struct package *p, const char *path, const char *src)
{
    char file[PATH_MAX], target[PATH_MAX], digest[65];
    /* Count the header, one SHA-256 line per product and the trailing NUL.
     * Keep large manifests off the guest stack. */
    size_t size = strlen(p->name) + strlen(p->version) + 3;
    for (const struct product *o = p->outputs; o->name; o++)
        size += 67 + strlen(o->dest);
    char *expected = malloc(size);
    if (!expected) fail("cannot allocate receipt", p->name);
    int len = snprintf(expected, size, "%s %s\n", p->name, p->version);
    if (len < 0 || (size_t)len >= size) fail("invalid version", p->name);
    for (const struct product *o = p->outputs; o->name; o++) {
        join(target, PREFIX, o->dest);
        if (src) {
            parents(target, PREFIX);
            join(file, src, o->name);
            transfer(file, target, 1, digest);
        } else {
            struct stat st;
            if (lstat(target, &st) || !S_ISREG(st.st_mode) ||
                (executable(target) && access(target, X_OK)))
                fail("invalid installed file", target);
            transfer(target, NULL, 0, digest);
        }
        int n = snprintf(expected + len, size - len, "%s  %s\n", digest, o->dest);
        if (n < 0 || (size_t)n >= size - len) fail("receipt too long", p->name);
        len += n;
    }
    if (src) {
        int fd = create(path, 0, 1);
        write_all(fd, expected, len, path);
        if (close(fd)) fail("receipt close failed", path);
        finish(0);
        printf("installed %s %s\n", p->name, p->version);
    } else {
        char *actual = malloc(size);
        FILE *f = fopen(path, "rb");
        if (!actual || !f || fread(actual, 1, size, f) != (size_t)len || ferror(f) ||
            memcmp(actual, expected, len) || fclose(f)) fail("invalid install receipt", path);
        free(actual);
        printf("checked %s %s\n", p->name, p->version);
    }
    free(expected);
}

enum action { FETCH, VERIFY, BUILD, INSTALL, CHECK };

static void process(const struct package *p, enum action action, int dependency)
{
    char path[PATH_MAX], dest[PATH_MAX];
    struct stat st;
    static enum { NEW, ACTIVE, INSPECTED, DONE } state[COUNT];
    size_t index = p - catalog;
    if (state[index] == ACTIVE) fail("dependency cycle", p->name);
    if (state[index] == DONE || (state[index] == INSPECTED && action == CHECK)) return;
    state[index] = ACTIVE;
    join(path, PREFIX "/receipts", p->name);
    int existing = action == INSTALL && !stat(path, &st);
    if (existing && !dependency) action = CHECK;
    if (p->requires) {
        char *names = strdup(p->requires), *cursor = NULL;
        if (!names) fail("cannot read dependencies", p->name);
        for (char *name = strtok_r(names, " ", &cursor); name; name = strtok_r(NULL, " ", &cursor))
            process(lookup(name), action, 1);
        free(names);
    }
    /* A receipt check alone does not populate a sibling build directory.
     * A later root may still require this installation as a build input. */
    state[index] = action == CHECK ? INSPECTED : DONE;
    if (action == FETCH && p->origin) fetch(p);
    if (action == VERIFY || action == FETCH) {
        sources(p, NULL);
        return;
    }
    if (action == CHECK || existing) receipt(p, path, NULL);
    if (action == CHECK) return;
    build(p, dest);
    if (action == INSTALL && !existing) receipt(p, path, dest);
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "list")) {
        for (size_t i = 0; i < COUNT; i++) {
            const struct package *p = &catalog[i];
            printf("%s %s", p->name, p->version);
            if (p->requires) printf(" requires %s", p->requires);
            puts("");
        }
        return 0;
    }
    enum action action;
    if (argc >= 3 && !strcmp(argv[1], "fetch")) action = FETCH;
    else if (argc >= 3 && !strcmp(argv[1], "verify")) action = VERIFY;
    else if (argc >= 3 && !strcmp(argv[1], "build")) action = BUILD;
    else if (argc >= 3 && !strcmp(argv[1], "install")) action = INSTALL;
    else if (argc >= 3 && !strcmp(argv[1], "check")) action = CHECK;
    else {
        fprintf(stderr, "usage: srvrports list | fetch|verify|build|install|check PACKAGE...\n");
        return 2;
    }
    /* Catch misspelled roots before any side effects. */
    for (int i = 2; i < argc; ++i) (void)lookup(argv[i]);
    if (action == INSTALL) {
        directory(PREFIX);
        directory(PREFIX "/receipts");
        directory(PREFIX "/bin");
        directory(PREFIX "/lib");
        directory(PREFIX "/include");
        directory(PREFIX "/licenses");
    }
    for (int i = 2; i < argc; ++i) process(lookup(argv[i]), action, 0);
    return 0;
}
