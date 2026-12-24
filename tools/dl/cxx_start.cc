// Startup linking must publish the executable's unwind information before
// use, and retain the provider through the main thread's last destructor.
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <thread>
#include <dlfcn.h>

extern "C" int quote_total(int, int);
extern "C" int quote_cleanups();
// Interpose the provider's default sequence with the executable's TLS.
extern "C" {
alignas(64) thread_local int quote_sequence = 700;
}
static unsigned events;
extern "C" void quote_event(int n) {
    events = events * 10 + n;
    if (n == 4) {
        if (events != 1234) std::abort();
        std::puts("startup: TLS, local static and global destruction passed");
    }
}

int main() {
    if (events != 1) return 1;
    if (dlsym(RTLD_DEFAULT, "quote_sequence") != &quote_sequence) return 5;
    std::thread worker([] {
        if (dlsym(RTLD_DEFAULT, "quote_sequence") != &quote_sequence ||
            quote_sequence != 700) std::abort();
        quote_sequence = 800;
    });
    worker.join();
    if (quote_sequence != 700) return 6;
    try {
        (void)quote_total(-1, 2);
        return 2;
    } catch (const std::invalid_argument &) {
        if (quote_cleanups() != 1) return 3;
    }
    if (quote_total(2, 175) != 350) return 4;
    if (quote_sequence != 702) return 7;
    std::puts("startup: imported C++ exception caught");
    return 0;
}
