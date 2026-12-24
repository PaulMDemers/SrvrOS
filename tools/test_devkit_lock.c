/* Run the developer libc lock against Linux futex wait/wake semantics. */
#define _GNU_SOURCE
#include <assert.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>

static unsigned wakes;
static long srv_futex_wait(uint32_t *p, unsigned value, uint64_t timeout) {
    assert(timeout == 0);
    return syscall(SYS_futex, p, FUTEX_WAIT_PRIVATE, value, NULL, NULL, 0);
}
static long srv_futex_wake(uint32_t *p, unsigned count) {
    __atomic_add_fetch(&wakes, 1, __ATOMIC_RELAXED);
    return syscall(SYS_futex, p, FUTEX_WAKE_PRIVATE, count, NULL, NULL, 0);
}
#include "devkit/lock.h"

static int lock, total;
static void *worker(void *arg) {
    for (int i = 0; i < 25000; ++i) {
        devkit_lock(&lock);
        ++total;
        devkit_unlock(&lock);
    }
    return arg;
}
int main(void) {
    alarm(30);
    devkit_lock(&lock);
    devkit_unlock(&lock);
    assert(!wakes);
    pthread_t threads[4];
    devkit_lock(&lock);
    for (int i = 0; i < 4; ++i) assert(!pthread_create(threads+i, NULL, worker, NULL));
    while (__atomic_load_n(&lock, __ATOMIC_ACQUIRE) != 2) sched_yield();
    devkit_unlock(&lock);
    for (int i = 0; i < 4; ++i) assert(!pthread_join(threads[i], NULL));
    assert(total == 100000 && wakes && !lock);
    return 0;
}
