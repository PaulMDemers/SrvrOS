#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <pthread.h>
#include <stdlib.h>

namespace std {
namespace regex_constants {
enum error_type {
    error_collate = 0,
};
}

namespace _LIBCPP_ABI_NAMESPACE {
[[noreturn]] void __libcpp_verbose_abort(const char *format, ...) {
    if (format != nullptr) {
        va_list args;
        va_start(args, format);
        fputs("libc++ abort: ", stderr);
        vfprintf(stderr, format, args);
        fputc('\n', stderr);
        va_end(args);
    }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wframe-address"
    fprintf(stderr, "libc++ abort ra: %p %p %p\n",
        __builtin_return_address(0),
        __builtin_return_address(1),
        __builtin_return_address(2));
#pragma clang diagnostic pop
    abort();
}
}

[[noreturn]] void __throw_bad_array_new_length() {
    abort();
}

[[noreturn]] void __throw_bad_cast() {
    abort();
}

[[noreturn]] void __throw_bad_function_call() {
    abort();
}

[[noreturn]] void __throw_invalid_argument(const char *) {
    abort();
}

[[noreturn]] void __throw_length_error(const char *) {
    abort();
}

[[noreturn]] void __throw_logic_error(const char *) {
    abort();
}

[[noreturn]] void __throw_out_of_range(const char *) {
    abort();
}

[[noreturn]] void __throw_out_of_range_fmt(const char *, ...) {
    abort();
}

[[noreturn]] void __throw_regex_error(regex_constants::error_type) {
    abort();
}

[[noreturn]] void __throw_system_error(int) {
    abort();
}

size_t _Hash_bytes(const void *data, size_t length, size_t seed) {
    const unsigned char *bytes = (const unsigned char *)data;
    size_t hash = seed != 0 ? seed : (size_t)1469598103934665603ull;
    for (size_t i = 0; i < length; i++) {
        hash ^= (size_t)bytes[i];
        hash *= (size_t)1099511628211ull;
    }
    return hash;
}
}

extern "C" {

uintptr_t __stack_chk_guard = 0x736276726f73534bull;
unsigned char __libc_single_threaded;
void *__libc_stack_end;

void __stack_chk_fail(void) {
    abort();
}

void __cxa_pure_virtual(void) {
    abort();
}

void __cxa_deleted_virtual(void) {
    abort();
}

struct cxa_record {
    void (*destructor)(void *);
    void *arg;
    void *dso;
    cxa_record *next;
};
static cxa_record *cxa_head;
static pthread_mutex_t cxa_lock = {};
static pthread_once_t cxa_once = PTHREAD_ONCE_INIT;
static int cxa_ready;
static void cxa_check(int result) { if (result) abort(); }
void __cxa_finalize(void *dso_handle);
static void cxa_exit(void) { __cxa_finalize(nullptr); }
static void cxa_init(void) { cxa_ready = (atexit(cxa_exit) == 0); }

int __cxa_atexit(void (*destructor)(void *), void *arg, void *dso_handle) {
    if (!destructor || pthread_once(&cxa_once, cxa_init) || !cxa_ready) return -1;
    auto *record = static_cast<cxa_record *>(malloc(sizeof(cxa_record)));
    if (!record) return -1;
    cxa_check(pthread_mutex_lock(&cxa_lock));
    *record = {destructor, arg, dso_handle, cxa_head};
    cxa_head = record;
    cxa_check(pthread_mutex_unlock(&cxa_lock));
    return 0;
}

void __cxa_finalize(void *dso_handle) {
    for (;;) {
        cxa_check(pthread_mutex_lock(&cxa_lock));
        auto **link = &cxa_head;
        while (*link && dso_handle && (*link)->dso != dso_handle)
            link = &(*link)->next;
        auto *entry = *link;
        if (entry) *link = entry->next;
        cxa_check(pthread_mutex_unlock(&cxa_lock));
        if (!entry) return;
        // A destructor may register another callback or recursively finalize.
        auto record = *entry;
        free(entry);
        record.destructor(record.arg);
    }
}

// Run before pthread keys, including libc++'s thread-exit notification key.
// Pop before invoking the callback so another registration is drained too.
static thread_local cxa_record *tls_head;
void __srvros_cxx_tls_drain(void) {
    while (tls_head) {
        auto record = *tls_head;
        free(tls_head);
        tls_head = record.next;
        record.destructor(record.arg);
    }
}

int __cxa_thread_atexit(void (*destructor)(void *), void *arg, void *dso_handle) {
    if (!destructor) return -1;
    auto *record = static_cast<cxa_record *>(malloc(sizeof(cxa_record)));
    if (!record) return -1;
    *record = {destructor, arg, dso_handle, tls_head};
    tls_head = record;
    return 0;
}

static pthread_mutex_t cxx_guard_mutex = {};
static pthread_cond_t cxx_guard_cond = PTHREAD_COND_INITIALIZER;
int __cxa_guard_acquire(uint64_t *guard) {
    unsigned char *bytes = (unsigned char *)guard;
    if (__atomic_load_n(bytes, __ATOMIC_ACQUIRE)) return 0;
    cxa_check(pthread_mutex_lock(&cxx_guard_mutex));
    while (bytes[1] && !__atomic_load_n(bytes, __ATOMIC_ACQUIRE))
        cxa_check(pthread_cond_wait(&cxx_guard_cond, &cxx_guard_mutex));
    int acquire = !__atomic_load_n(bytes, __ATOMIC_ACQUIRE);
    if (acquire) bytes[1] = 1;
    cxa_check(pthread_mutex_unlock(&cxx_guard_mutex));
    return acquire;
}
void __cxa_guard_release(uint64_t *guard) {
    unsigned char *bytes = (unsigned char *)guard;
    cxa_check(pthread_mutex_lock(&cxx_guard_mutex));
    __atomic_store_n(bytes, 1, __ATOMIC_RELEASE);
    bytes[1] = 0;
    cxa_check(pthread_cond_broadcast(&cxx_guard_cond));
    cxa_check(pthread_mutex_unlock(&cxx_guard_mutex));
}
void __cxa_guard_abort(uint64_t *guard) {
    unsigned char *bytes = (unsigned char *)guard;
    cxa_check(pthread_mutex_lock(&cxx_guard_mutex));
    bytes[1] = 0;
    cxa_check(pthread_cond_broadcast(&cxx_guard_cond));
    cxa_check(pthread_mutex_unlock(&cxx_guard_mutex));
}

void __assert_fail(const char *assertion, const char *file, unsigned int line, const char *function) {
    (void)assertion;
    (void)file;
    (void)line;
    (void)function;
    abort();
}

int __popcountdi2(unsigned long long value) {
    int count = 0;
    while (value != 0) {
        count += (int)(value & 1ull);
        value >>= 1;
    }
    return count;
}

typedef unsigned __int128 srvros_tu_int;

srvros_tu_int __udivmodti4(srvros_tu_int numerator, srvros_tu_int denominator, srvros_tu_int *remainder) {
    if (denominator == 0) {
        abort();
    }
    srvros_tu_int quotient = 0;
    srvros_tu_int partial = 0;
    for (int bit = 127; bit >= 0; bit--) {
        partial = (partial << 1) | ((numerator >> bit) & 1u);
        if (partial >= denominator) {
            partial -= denominator;
            quotient |= ((srvros_tu_int)1u << bit);
        }
    }
    if (remainder != nullptr) {
        *remainder = partial;
    }
    return quotient;
}

srvros_tu_int __udivti3(srvros_tu_int numerator, srvros_tu_int denominator) {
    return __udivmodti4(numerator, denominator, nullptr);
}

srvros_tu_int __umodti3(srvros_tu_int numerator, srvros_tu_int denominator) {
    srvros_tu_int remainder = 0;
    (void)__udivmodti4(numerator, denominator, &remainder);
    return remainder;
}

}
