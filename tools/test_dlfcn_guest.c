/* The guest and host use the same loader API and test inputs. */
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    char *error = dlerror(); \
    printf("DLFCN_FAIL line=%d errno=%d %s\n", __LINE__, errno, error ? error : ""); \
    return 1; \
} } while (0)

static int imports(const char *provider, const char *client, const char *plugin) {
    /* An ordinary open must not implicitly publish its exports. */
    void *local = dlopen(provider, RTLD_NOW);
    CHECK(local && !dlsym(RTLD_DEFAULT, "srvr_add") && dlerror());
    CHECK(!dlopen(plugin, RTLD_NOW) && dlerror());
    CHECK(!dlclose(local));

    /* Let the consumer discover its sibling, then take and drop another
     * reference. The provider's data and code stay live via the edge. */
    void *h = dlopen(client, RTLD_NOW);
    CHECK(h && !dlerror());
    int (*adjust)(int) = (int (*)(int))dlsym(h, "srvr_adjust");
    int *bias = dlsym(h, "srvr_bias");
    CHECK(adjust && bias && *bias == 2 && adjust(40) == 42);
    local = dlopen(provider, RTLD_NOW);
    CHECK(local && dlsym(local, "srvr_bias") == bias && !dlclose(local));
    CHECK(!dlsym(local, "srvr_bias") && errno == EBADF && dlerror());
    *bias = -1;
    CHECK(adjust(43) == 42 && !dlclose(h));

    /* Promotion is explicit. Existing bindings retain their providers
     * even after the last public provider handle has closed. */
    local = dlopen(provider, RTLD_NOW);
    CHECK(local && dlopen(provider, RTLD_NOW | RTLD_GLOBAL) == local);
    CHECK(!dlclose(local));
    bias = dlsym(RTLD_DEFAULT, "srvr_bias");
    CHECK(bias && *bias == 2);
    h = dlopen(plugin, RTLD_NOW);
    CHECK(h && !dlclose(local));
    CHECK(!dlsym(RTLD_DEFAULT, "srvr_bias") && dlerror());
    adjust = (int (*)(int))dlsym(h, "srvr_adjust");
    CHECK(adjust && adjust(40) == 42 && !dlclose(h));
    CHECK(!dlopen(plugin, RTLD_NOW) && dlerror());
    puts("DLFCN_IMPORTS_OK");
    return 0;
}

int main(int argc, char **argv) {
    CHECK((argc == 2 || argc == 4) && argv[1][0] == '/');
    CHECK(!dlopen(NULL, RTLD_NOW) && errno == ENOSYS && dlerror() && !dlerror());
    CHECK(!dlopen("add.so", RTLD_NOW) && dlerror());
    CHECK(!dlopen(argv[1], RTLD_LAZY) && dlerror());
    CHECK(!dlopen(argv[1], RTLD_NOW | RTLD_LAZY) && dlerror());
    CHECK(!dlopen("/dev/null", RTLD_NOW) && dlerror());

    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(h && !dlerror());
    void *again = dlopen(argv[1], RTLD_NOW);
    CHECK(again == h && dlclose(again) == 0);
    CHECK(!dlsym(h, "missing_export") && dlerror() && !dlerror());
    int (*add)(int, int) = (int (*)(int, int))dlsym(h, "srvr_add");
    CHECK(add && !dlerror());
    CHECK(add(19, 23) == 42 && add(-7, 6) == -1);
    CHECK(dlclose(h) == 0);
    CHECK(dlclose(h) == -1 && dlerror());
    again = dlopen(argv[1], RTLD_NOW);
    CHECK(again && !dlsym(h, "srvr_add") && dlerror());
    CHECK(dlsym(again, "srvr_add") && !dlerror());
    CHECK(dlclose(again) == 0);
    if (argc == 4 && imports(argv[1], argv[2], argv[3])) return 1;
    puts("DLFCN_SMOKE_OK");
    return 0;
}
