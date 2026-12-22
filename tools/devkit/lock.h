/* Internal to the developer SDK. State 0 is unlocked, 1 is held and 2
 * is held with possible waiters. Contended acquisitions keep state 2
 * so that the next unlock wakes another waiter. */
static void devkit_lock(int *word) {
    int expected = 0;
    if (__atomic_compare_exchange_n(word, &expected, 1, 0,
                                    __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    while (__atomic_exchange_n(word, 2, __ATOMIC_ACQUIRE) != 0)
        (void)srv_futex_wait((uint32_t *)word, 2, 0);
}

static void devkit_unlock(int *word) {
    if (__atomic_exchange_n(word, 0, __ATOMIC_RELEASE) == 2)
        (void)srv_futex_wake((uint32_t *)word, 1);
}
