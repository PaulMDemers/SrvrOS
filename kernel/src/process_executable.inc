/* One optional owner per virtual page below the mmap arena. A different
 * executable at the same address, a changed page, or a frame outside the
 * index's range falls back to private backing. The VFS identity is only
 * a lookup hint: never dereference it or assume a stable file generation.
 * The index holds no spare frames. RSS still counts each mapped page. */
struct executable_page {
    uintptr_t source;
    uint32_t frame;
    uint32_t refs;
};
static struct executable_page executable_pages[USER_MMAP_BASE / PAGE_SIZE];
static uint64_t executable_frames, executable_refs, executable_peak_saved;

static void executable_count_reference(void) {
    uint64_t saved = ++executable_refs - executable_frames;
    if (saved > executable_peak_saved) executable_peak_saved = saved;
}

void process_executable_status(void) {
#if !defined(SRVROS_PROCESS_HOST_TEST) || defined(SRVROS_PRESSURE_HOST_TEST)
    console_printf("memory: launch_refused=%u cache_returned_frames=%u user_page_retries=%u\n",
        pressure_denied, pressure_cache_pages, pressure_retries);
#endif
    uint64_t irq = process_irq_save();
    uint64_t frames = executable_frames, refs = executable_refs, peak = executable_peak_saved;
    process_irq_restore(irq);
    console_printf("elf: frames=%u refs=%u peak_saved=%u pages\n", frames, refs, peak);
}

/* SrvrOS schedules on a single CPU. Hold IRQ exclusion for at most one
 * page comparison. Never allocate or service another process in this span.
 * Take the reference before map_image_frame can yield to another loader. */
static uint64_t executable_lookup(uint64_t page, uintptr_t source, const uint8_t *data) {
    struct executable_page *slot = &executable_pages[page / PAGE_SIZE];
    uint64_t irq = process_irq_save();
    uint64_t physical = 0;
    if (slot->refs && slot->source == source && slot->refs < UINT32_MAX) {
        physical = (uint64_t)slot->frame * PAGE_SIZE;
        const uint8_t *bytes = pmm_phys_to_virt(physical);
        for (unsigned i = 0; i < PAGE_SIZE; i += sizeof(uint64_t)) {
            uint64_t a, b;
            __builtin_memcpy(&a, bytes + i, sizeof(a));
            __builtin_memcpy(&b, data + i, sizeof(b));
            if (a != b) { physical = 0; break; }
        }
        if (physical) {
            slot->refs++;
            executable_count_reference();
        }
    }
    process_irq_restore(irq);
    return physical;
}

static void executable_publish(struct process_mapping *m, uintptr_t source) {
    struct executable_page *slot = &executable_pages[m->virtual_address / PAGE_SIZE];
    uint64_t frame = m->physical_address / PAGE_SIZE;
    uint64_t irq = process_irq_save();
    /* Another loader could have won while we allocated the private page. */
    if (!slot->refs && frame <= UINT32_MAX) {
        *slot = (struct executable_page){source, (uint32_t)frame, 1};
        m->flags |= PROCESS_MAPPING_EXEC;
        executable_frames++;
        executable_count_reference();
    }
    process_irq_restore(irq);
}

static bool executable_retain(const struct process_mapping *m) {
    struct executable_page *slot = &executable_pages[m->virtual_address / PAGE_SIZE];
    uint64_t irq = process_irq_save();
    bool valid = slot->refs && slot->refs < UINT32_MAX &&
                 (uint64_t)slot->frame * PAGE_SIZE == m->physical_address;
    if (valid) {
        slot->refs++;
        executable_count_reference();
    }
    process_irq_restore(irq);
    return valid;
}

static void executable_release(uint64_t page, uint64_t physical) {
    struct executable_page *slot = &executable_pages[page / PAGE_SIZE];
    uint64_t irq = process_irq_save();
    if (slot->refs && (uint64_t)slot->frame * PAGE_SIZE == physical) {
        executable_refs--;
        if (!--slot->refs) {
            *slot = (struct executable_page){0};
            executable_frames--;
            pmm_free_frame(physical);
        }
    }
    process_irq_restore(irq);
}
