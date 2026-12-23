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

int main(int argc, char **argv) {
    CHECK(argc == 2 && argv[1][0] == '/');
    CHECK(!dlopen(NULL, RTLD_NOW) && errno == ENOSYS && dlerror() && !dlerror());
    CHECK(!dlopen("add.so", RTLD_NOW) && dlerror());
    CHECK(!dlopen(argv[1], RTLD_LAZY) && dlerror());
    CHECK(!dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL) && dlerror());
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
    puts("DLFCN_SMOKE_OK");
    return 0;
}
