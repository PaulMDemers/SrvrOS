#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <exception>
#include <cerrno>
#include <limits.h>
#include <mutex>
#include <system_error>
#include <stdexcept>
#include <thread>
#include <vector>

static void check(bool condition, int line) {
    if (condition) return;
    const char *why = dlerror();
    std::printf("exception probe failed at %d (%s)\n", line, why ? why : "no diagnostic");
    std::fflush(stdout);
    std::abort();
}
#define CHECK(x) check((x), __LINE__)

static std::atomic<int> events;
static void event(int value) {
    int old = events.load();
    while (!events.compare_exchange_weak(old, old * 10 + value)) {}
}
extern "C" void *srvros_dl_export(const char *name) {
    return std::strcmp(name, "quote_event") ? nullptr : (void *)&event;
}

static int drops;
struct Guard {
    ~Guard() { if (std::uncaught_exceptions()) ++drops; }
};
__attribute__((noinline)) static void throw_nested() {
    Guard g;
    try {
        Guard inner;
        throw std::runtime_error("nested");
    } catch (const std::exception &) {
        throw;
    }
}
static void static_checks() {
    std::exception_ptr saved;
    try { throw_nested(); }
    catch (...) { saved = std::current_exception(); }
    CHECK(saved && drops == 2 && !std::uncaught_exceptions());
    try { std::rethrow_exception(saved); }
    catch (const std::runtime_error &e) { CHECK(!std::strcmp(e.what(), "nested")); }
    bool caught = false;
    try { (void)std::vector<int>{1}.at(2); }
    catch (const std::out_of_range &) { caught = true; }
    CHECK(caught);
    std::puts("exceptions: nested rethrow, exception_ptr and RAII passed");
}

static void thread_checks() {
    std::mutex gate;
    std::thread threads[PTHREAD_THREADS_MAX-1];
    bool caught = false;
    {
        std::lock_guard<std::mutex> hold(gate);
        for (auto &thread : threads)
            thread = std::thread([&] { std::lock_guard<std::mutex> wait(gate); });
        try {
            std::thread excess([] {});
            excess.join();
        } catch (const std::system_error &error) {
            caught = error.code().value() == EAGAIN;
        }
    }
    for (auto &thread : threads) thread.join();
    CHECK(caught);
    std::thread retry([] {});
    retry.join();
    std::puts("exceptions: recovered from thread exhaustion");
}

static void dynamic_checks() {
    events = 0;
    void *lib = dlopen("/fat/bin/libquote.so", RTLD_NOW);
    CHECK(lib && events == 1);
    auto quote = reinterpret_cast<int (*)(int,int)>(dlsym(lib, "quote_total"));
    auto cleanups = reinterpret_cast<int (*)()>(dlsym(lib, "quote_cleanups"));
    auto sequence = static_cast<int *>(dlsym(lib, "quote_sequence"));
    CHECK(quote && cleanups && sequence && *sequence == 100 && !((uintptr_t)sequence % 64));
    *sequence = 900;
    std::atomic<int> ready{0};
    std::atomic<bool> release{false};
    auto job = [&] {
        auto local = static_cast<int *>(dlsym(lib, "quote_sequence"));
        CHECK(local && local != sequence && *local == 100 && !((uintptr_t)local % 64));
        CHECK(quote(4, 250) == 1000 && *local == 101);
        bool caught = false;
        try { (void)quote(0, 1); }
        catch (const std::logic_error &e) { caught = !std::strcmp(e.what(), "positive quantity and price required"); }
        CHECK(caught && *local == 102 && cleanups() == 2);
        ++ready;
        while (!release.load()) std::this_thread::yield();
        CHECK(*local == 102);
    };
    std::thread first(job), second(job);
    while (ready.load() != 2) std::this_thread::yield();
    CHECK(*sequence == 900 && events == 1);
    CHECK(dlclose(lib) == 0 && events == 1);
    Dl_info info;
    CHECK(dladdr((void *)quote, &info));
    release = true;
    first.join();
    second.join();
    CHECK(events == 12234 && !dladdr((void *)quote, &info));
}

int main() {
    std::puts("exceptions: start");
    static_checks();
    thread_checks();
    for (int i = 0; i < 3; ++i) dynamic_checks();
    std::puts("exceptions: cross-library catch, TLS isolation and deferred unload passed");
    return 0;
}
