/* Keep room for initial toolkit buffers after the ELF, TLS and stack have
 * actually been mapped. This is a point-in-time admission check, not a
 * reservation. Shared pages are charged only once by the frame allocator.
 * Ordinary commands must remain usable to inspect and relieve pressure. */
#if !defined(SRVROS_PROCESS_HOST_TEST) || defined(SRVROS_PRESSURE_HOST_TEST)
static uint64_t pressure_denied, pressure_cache_pages, pressure_retries;
static uint64_t reclaim_clean_run(void);

static uint64_t launch_margin(const char *path) {
    if (!path) return 0;
    for (const char *p = path; *p; ++p) {
        if (*p != '.' || !path_under_prefix(p, ".app/Contents/bin")) continue;
        /* One maximum-size shared buffer pool for a toolkit client.
         * Leave one additional user stack for other desktop programs. */
        return process_path_equal(p, ".app/Contents/bin/client") ?
            (16ull << 20) / PAGE_SIZE : USER_STACK_PAGES;
    }
    return 0;
}

/* Only a gated loader may evict cache entries. Keep service turns between
 * batches and recheck supply after every turn. A private attempt cannot
 * wait on the filesystem or disturb another owner's cache. */
static bool pressure_supply(uint64_t goal, bool private_build) {
    if (!goal || pmm_supply().user >= goal) return true;
    if (private_build) return false;
    uint64_t budget = goal;
    while (budget) {
        uint64_t available = pmm_supply().user;
        if (available >= goal) return true;
        uint64_t want = goal - available;
        if (want > budget) want = budget;
        uint64_t freed = reclaim_clean_run();
        if (freed) pressure_cache_pages += freed;
        else freed = heap_trim(PROCESS_USER_PAGE_MIN_PHYSICAL, want > 16 ? 16 : want);
        if (!freed) break;
        budget -= freed > budget ? budget : freed;
        process_service_checkpoint();
    }
    return pmm_supply().user >= goal;
}

static bool launch_memory_ok(const char *path, bool private_build) {
    uint64_t needed = launch_margin(path);
    if (pressure_supply(needed, private_build)) return true;
    ++pressure_denied;
    if (!private_build)
        console_printf("memory: launch refused user_free=%u required=%u frames\n", pmm_supply().user, needed);
    return false;
}
#endif
