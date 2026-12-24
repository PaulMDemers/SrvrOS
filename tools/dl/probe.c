#include <dlfcn.h>
#include <pthread.h>
#include <srvros/dl.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { char *why = dlerror(); \
    printf("dlprobe failed at %d: %s (%s)\n", __LINE__, #x, why ? why : "no diagnostic"); return 1; } } while (0)
#define DIR "/fat/apps/invoice.app/"
#define LIB DIR "libprices.so"
#define CONSUMER DIR "consumer.so"
typedef int (*Price)(int, int, int);
static unsigned events;
static void record_event(int n) { events = 10 * events + n; }
void *srvros_dl_export(const char *name) {
    return !strcmp(name, "record_event") ? (void *)&record_event : NULL;
}

static void *worker(void *arg) {
    if (dlerror() || dlsym(RTLD_DEFAULT, "worker_missing")) return arg;
    char *error = dlerror();
    if (!error || !strstr(error, "worker_missing") || dlerror()) return arg;
    void *lib = dlopen(LIB, RTLD_NOW);
    if (!lib || lib != arg || dlclose(lib)) return arg;
    return NULL;
}

int main(void) {
    CHECK(!dlerror() && !dlopen(LIB, RTLD_LAZY | RTLD_NOW));
    CHECK(dlerror() && !dlerror());
    CHECK(!dlopen(DIR "invalid.so", RTLD_NOW) && dlerror());
    CHECK(!dlopen(DIR "missing/libprices.so", RTLD_NOW) && dlerror());
    CHECK(!dlopen(DIR "broken.so", RTLD_NOW) && dlerror());
    CHECK(!events);
    void *main = dlopen(NULL, RTLD_NOW);
    CHECK(main && dlsym(main, "record_event") == (void *)&record_event && !dlclose(main));
    void *lib = dlopen(LIB, RTLD_LAZY);
    CHECK(lib && events == 12);
    Price price = (Price)dlsym(lib, "price_cents");
    CHECK(price && price(3, 2, 75) == 825);
    int *scale = dlsym(lib, "unit_scale");
    CHECK(scale && *scale == 100);
    Dl_info info;
    CHECK(dladdr((void *)price, &info) && info.dli_saddr == (void *)price);
    CHECK(!strcmp(info.dli_sname,"price_cents") && !strcmp(info.dli_fname, LIB));
    CHECK(!dlsym(RTLD_DEFAULT, "price_cents") && dlerror());
    CHECK(!dlopen(CONSUMER, RTLD_NOW) && dlerror());
    CHECK(!dlsym(lib, "parent_missing"));
    pthread_t thread;
    void *result;
    CHECK(!pthread_create(&thread, NULL, worker, lib) && !pthread_join(thread, &result) && !result);
    char *error = dlerror();
    CHECK(error && strstr(error, "parent_missing") && !dlerror());
    void *again = dlopen(DIR "./libprices.so", RTLD_NOW | RTLD_GLOBAL);
    CHECK(again == lib && events == 12);
    CHECK(dlsym(RTLD_DEFAULT, "price_cents") == (void *)price);
    void *consumer = dlopen(CONSUMER, RTLD_NOW);
    CHECK(consumer && !dlclose(lib) && !dlclose(again) && events == 12);
    int (*cost)(void) = dlsym(consumer, "cost");
    CHECK(cost && cost() == 1300 && !dlclose(consumer));
    CHECK(events == 1234 && !dladdr((void *)price, &info));
    CHECK(!dlsym(lib, "price_cents") && dlerror());
    CHECK(dlclose(lib) == -1 && dlerror());
    for (int i = 0; i < 8; i++) {
        events = 0;
        void *next = dlopen(LIB, RTLD_NOW);
        CHECK(next && next != lib && events == 12 && !dlclose(next) && events == 1234);
    }
    puts("dlprobe: binding, visibility, rollback, thread errors and unload passed");
    return 0;
}
