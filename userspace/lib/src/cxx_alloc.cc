// Freestanding allocation fallback for clients linking only libsrvros.
// Keep this archive member separate so the SDK can select libc++ new.cpp.
#include <stddef.h>
#include <stdlib.h>

namespace std {
struct nothrow_t;
enum class align_val_t : size_t {};
}

static void *cxx_allocate(size_t size) {
    if (size == 0) {
        size = 1;
    }
    void *ptr = malloc(size);
    if (ptr == nullptr) {
        abort();
    }
    return ptr;
}

static void *cxx_allocate_nothrow(size_t size) {
    if (size == 0) {
        size = 1;
    }
    return malloc(size);
}

static void *cxx_allocate_aligned(size_t size, size_t alignment, int abort_on_fail) {
    if (size == 0) {
        size = 1;
    }
    void *ptr = nullptr;
    if (posix_memalign(&ptr, alignment, size) != 0) {
        if (abort_on_fail) {
            abort();
        }
        return nullptr;
    }
    return ptr;
}

void *operator new(size_t size) {
    return cxx_allocate(size);
}

void *operator new[](size_t size) {
    return cxx_allocate(size);
}

void *operator new(size_t size, const std::nothrow_t &) noexcept {
    return cxx_allocate_nothrow(size);
}

void *operator new[](size_t size, const std::nothrow_t &) noexcept {
    return cxx_allocate_nothrow(size);
}

void *operator new(size_t size, std::align_val_t alignment) {
    return cxx_allocate_aligned(size, (size_t)alignment, 1);
}

void *operator new[](size_t size, std::align_val_t alignment) {
    return cxx_allocate_aligned(size, (size_t)alignment, 1);
}

void *operator new(size_t size, std::align_val_t alignment, const std::nothrow_t &) noexcept {
    return cxx_allocate_aligned(size, (size_t)alignment, 0);
}

void *operator new[](size_t size, std::align_val_t alignment, const std::nothrow_t &) noexcept {
    return cxx_allocate_aligned(size, (size_t)alignment, 0);
}

void operator delete(void *ptr) noexcept {
    free(ptr);
}

void operator delete[](void *ptr) noexcept {
    free(ptr);
}

void operator delete(void *ptr, size_t) noexcept {
    free(ptr);
}

void operator delete[](void *ptr, size_t) noexcept {
    free(ptr);
}

void operator delete(void *ptr, std::align_val_t) noexcept {
    free(ptr);
}

void operator delete[](void *ptr, std::align_val_t) noexcept {
    free(ptr);
}

void operator delete(void *ptr, size_t, std::align_val_t) noexcept {
    free(ptr);
}

void operator delete[](void *ptr, size_t, std::align_val_t) noexcept {
    free(ptr);
}
