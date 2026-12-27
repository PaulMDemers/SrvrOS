// Shared by the SDK probe and the native Node addon. All money is in cents.
#include <limits>
#include <stdexcept>

extern "C" void quote_event(int) __attribute__((weak));
static void event(int value) {
    if (quote_event) quote_event(value);
}
struct Service {
    Service() { event(1); }
    ~Service() { event(4); }
};
static Service service;
struct Rates {
    ~Rates() { event(3); }
};
struct Session {
    int cleanups = 0;
    ~Session() { event(2); }
};

extern "C" {
alignas(64) thread_local int quote_sequence = 100;
static thread_local Session session;

int quote_cleanups() { return session.cleanups; }

int quote_total(int count, int cents) {
    static Rates rates;
    struct Attempt {
        ~Attempt() { ++session.cleanups; }
    } attempt;
    ++quote_sequence;
    if (count <= 0 || cents <= 0) throw std::invalid_argument("positive quantity and price required");
    if (count > std::numeric_limits<int>::max() / cents) throw std::overflow_error("invoice overflow");
    return count * cents;
}
}
