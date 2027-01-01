#ifndef SRVROS_MEMORY_PRESSURE_H_USER
#define SRVROS_MEMORY_PRESSURE_H_USER

/* Call with srv_user_memory_available(). Keep caches small until a second
 * toolkit pool fits. Older kernels return a negative unsupported result. */
static inline int srv_memory_pressure_update(int low, long available) {
    if (available < 0) return 0;
    return available < (low ? 32L : 16L) * 1024 * 1024;
}

#endif
