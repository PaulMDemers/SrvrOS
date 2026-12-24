/* Linux-only checks for loader cleanup, W^X and per-thread errors. */
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

static struct mapping { void *base; size_t span; } maps[16];
static unsigned reservations;
static unsigned protects, fail_at, executable;
static int refuse_close;
static int keys_full = 1;

int test_key_create(pthread_key_t *key, void (*destroy)(void *)) {
    return keys_full ? EAGAIN : pthread_key_create(key, destroy);
}

/* Only calls from the SrvrOS loader use these adapters. The loader mutex
 * serializes mapping operations. All workers use the same module. */
void *test_mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset) {
    assert(reservations < 16 && !address && protection == PROT_NONE);
    assert(flags == (MAP_PRIVATE | MAP_ANONYMOUS) && fd == -1 && !offset);
    void *base = mmap(address, length, protection, flags, fd, offset);
    assert(base != MAP_FAILED);
    if (!reservations) protects = executable = 0;
    maps[reservations++] = (struct mapping){base, length};
    return base;
}

int test_mprotect(void *address, size_t length, int protection) {
    unsigned i;
    for (i = 0; i < reservations; ++i) {
        size_t offset = (uintptr_t)address - (uintptr_t)maps[i].base;
        if (offset < maps[i].span && length <= maps[i].span - offset && !(offset % 4096))
            break;
    }
    assert(i < reservations);
    assert(!(protection & PROT_EXEC) || !(protection & PROT_WRITE));
    if (++protects == fail_at) {
        errno = ENOMEM;
        return -1;
    }
    if (protection & PROT_EXEC) ++executable;
    return mprotect(address, length, protection);
}

int test_munmap(void *address, size_t length) {
    unsigned i = 0;
    while (i < reservations && maps[i].base != address) ++i;
    assert(i < reservations && maps[i].span == length);
    if (refuse_close) {
        errno = EBUSY;
        return -1;
    }
    maps[i] = maps[--reservations];
    return munmap(address, length);
}

static void dependencies(const char *parent, const char *cycle, const char *missing,
                         const char *deep) {
    assert(!dlopen(cycle, RTLD_NOW) && errno == ELOOP && dlerror() && !reservations);
    assert(!dlopen(missing, RTLD_NOW) && errno == ENOENT && dlerror() && !reservations);
    assert(!dlopen(deep, RTLD_NOW) && errno == EMFILE && dlerror() && !reservations);
    void *root = dlopen(parent, RTLD_NOW);
    assert(root && reservations == 3);
    int (*run)(int) = (int (*)(int))dlsym(root, "srvr_entry");
    int **pointer = dlsym(root, "srvr_pointer");
    assert(run && run(40) == 42 && pointer && *pointer == dlsym(root, "srvr_bias"));
    **pointer = -3;
    assert(run(45) == 42 && !dlclose(root) && !reservations);
    unsigned transitions = protects;
    for (fail_at = 1; fail_at <= transitions; ++fail_at)
        assert(!dlopen(parent, RTLD_NOW) && errno == ENOMEM && dlerror() && !reservations);
    fail_at = 0;
}

static pthread_barrier_t barrier;

static void *worker(void *path) {
    assert(!dlerror());
    assert(!dlopen("relative.so", RTLD_NOW) && errno == ENOSYS);
    pthread_barrier_wait(&barrier);
    char *message = dlerror();
    assert(message && strstr(message, "absolute") && !dlerror());
    for (unsigned i = 0; i < 100; ++i) {
        void *h = dlopen(path, RTLD_NOW);
        assert(h);
        int (*add)(int, int) = (int (*)(int, int))dlsym(h, "srvr_add");
        assert(add && add(19, 23) == 42);
        assert(!dlclose(h) && !dlerror());
    }
    return NULL;
}

int main(int argc, char **argv) {
    assert(argc > 6);
    const char *path = argv[1];
    assert(!dlerror() && errno == EAGAIN);
    keys_full = 0;
    assert(!dlopen("relative", RTLD_NOW) && dlerror() && !dlerror());
    dependencies(argv[2], argv[3], argv[4], argv[5]);
    for (int i = 6; i < argc; ++i) {
        if (dlopen(argv[i], RTLD_NOW) || errno != ENOEXEC || !dlerror() || dlerror() || reservations) {
            fprintf(stderr, "expected malformed object rejection and cleanup for %s\n", argv[i]);
            return 1;
        }
    }
    void *h = dlopen(path, RTLD_NOW);
    assert(h && executable && protects);
    unsigned transitions = protects;
    refuse_close = 1;
    assert(dlclose(h) == -1 && errno == EBUSY && dlerror());
    assert(dlsym(h, "srvr_add") && reservations);
    refuse_close = 0;
    assert(!dlclose(h) && !reservations);
    for (fail_at = 1; fail_at <= transitions; ++fail_at)
        assert(!dlopen(path, RTLD_NOW) && errno == ENOMEM && dlerror() && !reservations);
    fail_at = 1;
    refuse_close = 1;
    assert(!dlopen(path, RTLD_NOW) && errno == ENOMEM && dlerror() && reservations);
    refuse_close = 0;
    fail_at = 0;
    h = dlopen(path, RTLD_NOW);
    assert(h && !dlclose(h) && !reservations);

    pthread_t workers[4];
    assert(!pthread_barrier_init(&barrier, NULL, 5));
    assert(!dlsym(NULL, "unknown"));
    for (unsigned i = 0; i < 4; ++i)
        assert(!pthread_create(&workers[i], NULL, worker, argv[1]));
    pthread_barrier_wait(&barrier);
    char *message = dlerror();
    assert(message && strstr(message, "global") && !dlerror());
    for (unsigned i = 0; i < 4; ++i) assert(!pthread_join(workers[i], NULL));
    assert(!pthread_barrier_destroy(&barrier));
    assert(!reservations);
    puts("DLFCN_HOST_OK");
    return 0;
}
