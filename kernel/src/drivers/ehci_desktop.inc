/* One kernel I/O worker owns both captured topcase endpoints. */
static enum ehci_monitor_state desktop_trackpad_state(void *arg) {
    (void)arg;
    return __atomic_load_n(&desktop_trackpad.state, __ATOMIC_ACQUIRE);
}

static bool desktop_trackpad_eligible(void *arg) {
    enum ehci_monitor_state state = desktop_trackpad_state(arg);
    return state == EHCI_MONITOR_RUNNING || state == EHCI_MONITOR_STOPPING;
}

static bool desktop_trackpad_due(void *arg) {
    return desktop_trackpad_state(NULL) != EHCI_MONITOR_RUNNING || timer_ticks() >= *(const uint64_t *)arg;
}

static bool release_desktop_trackpad(void) {
    struct ehci_desktop_trackpad *session = &desktop_trackpad;
    struct ehci_control_path *path = &session->path;
    if (!disable_periodic(path) || !schedules_idle(path) || !restore_trackpad_mode(path)) {
        if (!session->failure) session->failure = "feature mode restoration failed";
    }
    if (!retire_control_path(session->device, path->op, true)) return false;
    __asm__ volatile ("mfence" : : : "memory");
    pmm_free_frame(path->physical);
    pmm_free_frame(session->frame_list);
    pmm_free_frame(session->transfer_page);
    bool restored = set_command_bits(session->device, PCI_COMMAND_MEMORY, session->memory_command);

    /* These are non-global kernel pages. The I/O worker runs on the kernel
     * root, and user roots share the high-half tables. Unpublish with local
     * interrupts disabled after the controller has stopped touching DMA. */
    uint64_t flags, removed;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    bool unmapped = vmm_unmap_page_in_space(session->root, EHCI_MMIO_WINDOW, &removed) && removed == session->page;
    if (flags & (1u << 9)) __asm__ volatile ("sti" : : : "memory");
    return restored && unmapped;
}

/* Only the attended display trial collects this. Keep input delivery
 * synchronous and defer all printing until the endpoints have retired.
 * Include both edges in the sample-spacing bound, but only count motion
 * and contact changes strictly between release and re-press. */
static void trace_desktop_button(const struct apple_trackpad_frame *frame,
    const struct trackpad_motion *motion, uint64_t now) {
    struct ehci_desktop_trackpad *s = &desktop_trackpad;
    unsigned n = s->button_edges;
    if (n && n < EHCI_BUTTON_EDGES && !s->last_button) {
        struct ehci_button_edge *up = &s->edges[n - 1];
        uint64_t gap = now - s->last_sample_us;
        if (gap > up->max_gap_us) up->max_gap_us = gap;
        if (!frame->button) {
            up->lifts += frame->count == 0;
            up->multi += frame->count > 1;
            up->moves += motion->dx != 0 || motion->dy != 0;
        }
    }
    s->last_sample_us = now;
    if (frame->button == s->last_button) return;
    s->last_button = frame->button;
    s->button_edges++;
    if (n < EHCI_BUTTON_EDGES)
        s->edges[n] = (struct ehci_button_edge){
            .at_us = now, .report = s->reports, .contacts = frame->count,
            .raw = frame->button, .delivered = motion->buttons, .malformed = s->malformed};
}

static void desktop_trackpad_pointer(struct trackpad_pointer *pointer, const struct apple_trackpad_frame *frame) {
    struct trackpad_motion motion;
    unsigned speed, options;
    mouse_trackpad_get_settings(&speed, &options);
    uint8_t previous = pointer->buttons;
    uint64_t now = timer_monotonic_us();
    bool changed = trackpad_pointer_timed(pointer, frame, true, false, now,
        speed, (options & SRV_POINTER_ACCELERATION) != 0, false, &motion);
    if (desktop_trackpad.trace_buttons)
        trace_desktop_button(frame, &motion, now);
    desktop_trackpad.drag_rebases += motion.drag_rebased;
    if (!changed)
        return;
    if (previous && motion.palm_suppressed) {
        mouse_cancel_trackpad();
        desktop_trackpad.pointer_cancels++;
        return;
    }
    mouse_inject_trackpad_scroll(motion.dx, motion.dy, motion.wheel_x, motion.wheel_y, motion.buttons);
    bool moving = motion.dx != 0 || motion.dy != 0;
    bool held = moving && (previous & motion.buttons & 1u);
    desktop_trackpad.motion += moving;
    desktop_trackpad.held_motion += held;
    desktop_trackpad.steered_motion += held && motion.two_finger_drag;
    desktop_trackpad.scroll += motion.wheel_x != 0 || motion.wheel_y != 0;
    if (motion.buttons != previous) {
        if (motion.buttons & 1u) desktop_trackpad.presses++;
        else if (previous & 1u) desktop_trackpad.releases++;
    }
}

static void cancel_desktop_pointer(struct trackpad_pointer *pointer) {
    struct trackpad_motion motion;
    if (trackpad_pointer_cancel(pointer, &motion)) mouse_cancel_trackpad();
}

static void observe_desktop_queue(struct ehci_desktop_queue_trace *trace, const struct ehci_control_path *path,
    const volatile struct ehci_trackpad_dma *dma, uint32_t token) {
    if (!desktop_trackpad.trace) return;
    sample_trackpad_queue(&trace->last, path, &dma->qh, token, dma->qh.overlay.token);
    trace->schedule_base = path->op[EHCI_PERIODICLISTBASE];
    trace->command = path->op[EHCI_USBCMD];
    trace->status = path->op[EHCI_USBSTS];
    const volatile uint32_t *frames = pmm_phys_to_virt(desktop_trackpad.frame_list);
    trace->frame_link = frames[(trace->last.last_frame >> 3) % EHCI_FRAME_ENTRIES];
    if (trace->completions < EHCI_TRACKPAD_TRACE_COUNT) {
        struct ehci_desktop_request_sample *sample = &trace->first[trace->completions];
        sample->last_us = timer_monotonic_us() - desktop_trackpad.activated_us;
        if (!sample->queue.polls) sample->first_us = sample->last_us;
        sample_trackpad_queue(&sample->queue, path, &dma->qh, token, dma->qh.overlay.token);
    }
}

static void complete_desktop_queue(struct ehci_desktop_queue_trace *trace, unsigned length, unsigned report_id) {
    if (!desktop_trackpad.trace) return;
    unsigned request = trace->completions++;
    if (request < EHCI_TRACKPAD_TRACE_COUNT) {
        trace->first[request].length = length;
        trace->first[request].report_id = report_id;
        trace->first[request].completed = true;
    }
}

static const char *resume_desktop_mode_attempt(struct ehci_control_path *path,
    struct ehci_desktop_mode_attempt *attempt, const char *failure, uint64_t retry_completed) {
    struct ehci_trackpad_recovery *recovery = &path->report->trackpad.recovery;
    attempt->control_error = failure;
    attempt->waited_us = recovery->waited_us;
    attempt->switch_us = recovery->switch_us;
    attempt->mode_at_reset = recovery->mode_at_reset;
    attempt->mode_before_retry = recovery->mode_before_retry;
    attempt->polling_normal = false;
    if (failure && !schedules_idle(path)) return failure;
    if (!enable_periodic(path)) return "periodic resume after mode retry failed";
    recovery->resumed = true;
    attempt->resumed_at_us = desktop_trackpad.retry_activated_us = timer_monotonic_us();
    if (retry_completed) recovery->mode_to_active_us = attempt->resumed_at_us - retry_completed;
    return NULL;
}

static bool desktop_normal_poll_done(const struct ehci_desktop_mode_attempt *attempt, uint64_t now) {
    uint64_t elapsed = now - attempt->normal_completed_us;
    return elapsed >= EHCI_DESKTOP_NORMAL_POLL_US ||
        (attempt->normal_status && elapsed >= EHCI_TRACKPAD_MODE_RETRY_US);
}

static const char *finish_desktop_normal_poll(struct ehci_control_path *path,
    struct ehci_desktop_mode_attempt *attempt) {
    if (!disable_periodic(path) || !schedules_idle(path)) return "queue pause after normal mode polling failed";
    uint64_t retry_completed = 0;
    const char *failure = retry_trackpad_wellspring(path, attempt->normal_completed_us, &retry_completed);
    return resume_desktop_mode_attempt(path, attempt, failure, retry_completed);
}

static const char *desktop_trackpad_poll(struct ehci_control_path *path, struct ehci_trackpad_dma *dma,
    struct trackpad_pointer *pointer, unsigned *slot, uint64_t *last_report) {
    const volatile struct ehci_trackpad_dma *progress = dma;
    uint32_t token = progress->slots[*slot].td.token;
    observe_desktop_queue(&desktop_trackpad.trackpad_trace, path, progress, token);
    uint32_t status = path->op[EHCI_USBSTS];
    if ((token & EHCI_TD_ERROR) || (status & (EHCI_STS_HALTED | EHCI_STS_HOST_ERROR)) ||
        !(status & EHCI_STS_PERIODIC) || !(path->op[EHCI_PORTSC] & EHCI_PORT_CONNECTED))
        return "interrupt queue stopped";
    unsigned attempts = desktop_trackpad.mode_attempts;
    struct ehci_desktop_mode_attempt *previous = attempts ? &desktop_trackpad.attempts[attempts - 1] : NULL;
    bool normal_poll = previous && previous->polling_normal;
    if (token & EHCI_TD_ACTIVE) {
        uint64_t now = timer_monotonic_us();
        if (pointer->buttons && now - *last_report >= 1000000u) cancel_desktop_pointer(pointer);
        /* The overlay stays controller-owned. Pausing PSE here does not
         * modify the pending request or its data toggle. */
        if (normal_poll && desktop_normal_poll_done(previous, now)) return finish_desktop_normal_poll(path, previous);
        return NULL;
    }

    unsigned residual = (token >> EHCI_TD_BYTES_SHIFT) & EHCI_TD_BYTES_MASK;
    if (residual > trackpad_endpoint.length) return "invalid interrupt residual";
    __asm__ volatile ("mfence" : : : "memory");
    unsigned length = trackpad_endpoint.length - residual;
    struct ehci_trackpad_capture *capture = &path->report->trackpad;
    unsigned next = *slot ^ 1u;
    uint32_t retired = capture->first_td + *slot * sizeof(dma->slots[0]);
    uint32_t dummy = capture->first_td + next * sizeof(dma->slots[0]);
    if (!trackpad_queue_parked(progress, next, retired, dummy)) return "queue did not park at the inactive dummy";
    const uint8_t *data = dma->slots[*slot].data;
    complete_desktop_queue(&desktop_trackpad.trackpad_trace, length, length ? data[0] : 0);
    struct apple_trackpad_frame frame;
    desktop_trackpad.completions++;
    int decoded = apple_trackpad_decode_type(EHCI_TRACKPAD_TYPE, data, length, &frame);
    uint64_t now = timer_monotonic_us();
    if (normal_poll) {
        previous->normal_reports++;
        previous->normal_status |= length == 2 && data[0] == 0x60 && data[1] == 0x02;
    } else if (previous) {
        if (!previous->first_reply_completion) {
            previous->first_reply_completion = desktop_trackpad.completions;
            previous->first_reply_us = now - previous->resumed_at_us;
            previous->first_reply_length = length;
            previous->first_reply_id = length ? data[0] : 0;
        }
        if (decoded > 0 && !previous->first_valid_us) previous->first_valid_us = now - previous->resumed_at_us;
    }

    /* A lone legacy reply can be buffered at the switch. Give native frames
     * a full second to arrive before treating another legacy reply as stuck. */
    bool legacy = !normal_poll && !desktop_trackpad.reports && length == 8 && data[0] == 0x02;
    desktop_trackpad.legacy_reports += legacy;
    bool retry = !desktop_trackpad.reports && length == 8 &&
        (!attempts || (legacy && attempts < EHCI_DESKTOP_RECOVERY_ATTEMPTS &&
            now - desktop_trackpad.retry_activated_us >= EHCI_DESKTOP_RECOVERY_INTERVAL_US));
    const char *mode_failure = NULL;
    struct ehci_desktop_mode_attempt *attempt = NULL;
    if (retry) {
        capture->last_eight_byte_sample = trackpad_report_word(data);
        capture->recovery = (struct ehci_trackpad_recovery){0};
        attempt = &desktop_trackpad.attempts[desktop_trackpad.mode_attempts++];
        attempt->trigger = capture->last_eight_byte_sample;
        attempt->trigger_completion = desktop_trackpad.completions;
        capture->recovery.attempted = true;
        if (!disable_periodic(path) || !schedules_idle(path)) return "queue pause for mode retry failed";
        mode_failure = retry_trackpad_normal(path, &attempt->normal_completed_us);
        attempt->polling_normal = !mode_failure;
        attempt->control_error = mode_failure;
        attempt->mode_at_reset = capture->recovery.mode_at_reset;
        if (mode_failure && !schedules_idle(path)) return mode_failure;
        if (!trackpad_queue_parked(progress, next, retired, dummy)) return "parked queue changed during mode retry";
    } else if (!normal_poll && decoded > 0) {
        desktop_trackpad.reports++;
        *last_report = now;
        desktop_trackpad_pointer(pointer, &frame);
    } else if (!normal_poll && decoded < 0 && !legacy) {
        /* Sample only retired requests, before the buffer can be reused. */
        unsigned sample = desktop_trackpad.malformed++;
        if (sample < EHCI_DESKTOP_MALFORMED_SAMPLES) {
            struct ehci_desktop_frame_sample *trace = &desktop_trackpad.malformed_samples[sample];
            trace->observed_us = now;
            trace->previous_valid_us = *last_report;
            trace->retry_activated_us = desktop_trackpad.retry_activated_us;
            trace->qtd_token = token;
            trace->overlay_token = progress->qh.overlay.token;
            trace->frame_index = path->op[EHCI_FRINDEX] & EHCI_FRINDEX_MASK;
            trace->completion = desktop_trackpad.completions;
            trace->length = length;
            for (unsigned i = 0; i < length; i++) trace->bytes[i] = data[i];
        }
        cancel_desktop_pointer(pointer);
    } else if (!normal_poll && !legacy) desktop_trackpad.ignored++;

    park_trackpad_qtd(&dma->slots[*slot].td);
    publish_trackpad_qtd(&dma->slots[next].td, retired,
        dummy + offsetof(struct ehci_trackpad_slot, data), trackpad_endpoint.length);
    *slot = next;
    if (normal_poll && desktop_normal_poll_done(previous, now)) return finish_desktop_normal_poll(path, previous);
    if (attempt) {
        if (!attempt->polling_normal) return resume_desktop_mode_attempt(path, attempt, mode_failure, 0);
        if (!enable_periodic(path)) return "periodic resume for normal mode polling failed";
    }
    return NULL;
}

static bool desktop_keyboard_has_key(const uint8_t report[EHCI_KEYBOARD_REPORT]) {
    for (unsigned i = 2; i < EHCI_KEYBOARD_REPORT; i++) {
        if (report[i] > 3) return true;
    }
    return false;
}

static void desktop_keyboard_report(const uint8_t *data, unsigned length, struct keyboard_hid_state *state) {
    if (length != EHCI_KEYBOARD_REPORT || data[1]) {
        desktop_trackpad.keyboard_invalid++;
        return;
    }
    for (unsigned i = 2; i < EHCI_KEYBOARD_REPORT; i++) {
        if (data[i] && data[i] <= 3) {
            desktop_trackpad.keyboard_invalid++;
            break; /* The HID decoder cancels repeat without generating false key releases. */
        }
    }
    bool was_down = desktop_keyboard_has_key(state->previous_report);
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    keyboard_inject_hid_report(data, state);
    if (flags & (1u << 9)) __asm__ volatile ("sti" : : : "memory");
    bool down = desktop_keyboard_has_key(state->previous_report);
    desktop_trackpad.keyboard_reports++;
    desktop_trackpad.keyboard_presses += !was_down && down;
    desktop_trackpad.keyboard_releases += was_down && !down;
}

static const char *desktop_keyboard_poll(struct ehci_control_path *path, struct ehci_trackpad_dma *dma, uint32_t physical,
    struct keyboard_hid_state *state, unsigned *slot) {
    const volatile struct ehci_trackpad_dma *progress = dma;
    uint32_t token = progress->slots[*slot].td.token;
    observe_desktop_queue(&desktop_trackpad.keyboard_trace, path, progress, token);
    if (token & EHCI_TD_ERROR) return "keyboard interrupt transfer error";
    if (!(token & EHCI_TD_ACTIVE)) {
        unsigned residual = (token >> EHCI_TD_BYTES_SHIFT) & EHCI_TD_BYTES_MASK;
        if (residual > keyboard_endpoint.length) return "invalid keyboard interrupt residual";
        __asm__ volatile ("mfence" : : : "memory");
        unsigned next = *slot ^ 1u;
        uint32_t first = physical + offsetof(struct ehci_trackpad_dma, slots);
        uint32_t retired = first + *slot * sizeof(dma->slots[0]);
        uint32_t dummy = first + next * sizeof(dma->slots[0]);
        if (!trackpad_queue_parked(progress, next, retired, dummy)) return "keyboard queue did not park";
        unsigned length = keyboard_endpoint.length - residual;
        complete_desktop_queue(&desktop_trackpad.keyboard_trace, length, 0);
        desktop_keyboard_report(dma->slots[*slot].data, length, state);
        park_trackpad_qtd(&dma->slots[*slot].td);
        publish_trackpad_qtd(&dma->slots[next].td, retired,
            dummy + offsetof(struct ehci_trackpad_slot, data), keyboard_endpoint.length);
        *slot = next;
    }
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    keyboard_repeat_hid(state, timer_monotonic_us());
    if (flags & (1u << 9)) __asm__ volatile ("sti" : : : "memory");
    return NULL;
}

static void desktop_trackpad_worker(void *arg) {
    struct ehci_control_path *path = arg;
    struct ehci_trackpad_dma *dma = pmm_phys_to_virt(desktop_trackpad.transfer_page);
    uint32_t keyboard_queue = (uint32_t)desktop_trackpad.transfer_page + sizeof(*dma);
    struct trackpad_pointer pointer = {0};
    struct keyboard_hid_state keyboard = {0};
    struct scheduler_wait_queue wake = {0};
    unsigned slot = 0, keyboard_slot = 0;
    uint64_t last_report = 0;
    while (desktop_trackpad_state(NULL) == EHCI_MONITOR_RUNNING) {
        uint64_t poll_us = latency_clock();
        if (poll_us) latency_input_poll(poll_us);
        desktop_trackpad.failure = desktop_trackpad_poll(path, dma, &pointer, &slot, &last_report);
        if (!desktop_trackpad.failure)
            desktop_trackpad.failure = desktop_keyboard_poll(path, dma + 1, keyboard_queue, &keyboard, &keyboard_slot);
        else
            observe_desktop_queue(&desktop_trackpad.keyboard_trace, path, dma + 1, dma[1].slots[keyboard_slot].td.token);
        if (desktop_trackpad.failure) break;
        uint64_t due = timer_ticks() + 1;
        if (!scheduler_wait_timeout(&wake, desktop_trackpad_due, &due, due)) scheduler_yield();
    }
    cancel_desktop_pointer(&pointer);
    uint64_t flags;
    const uint8_t released_keys[EHCI_KEYBOARD_REPORT] = {0};
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    keyboard_inject_hid_report(released_keys, &keyboard);
    if (flags & (1u << 9)) __asm__ volatile ("sti" : : : "memory");
    bool released = release_desktop_trackpad();
    __atomic_store_n(&desktop_trackpad.state, released ? EHCI_MONITOR_RELEASED : EHCI_MONITOR_UNSAFE,
        __ATOMIC_RELEASE);
}

bool ehci_desktop_trackpad_start(bool trace) {
    uint64_t root = vmm_kernel_address_space();
    enum ehci_monitor_state state = desktop_trackpad_state(NULL);
    bool restarting = scheduler_s3_parked() && state == EHCI_MONITOR_RELEASED;
    if ((state != EHCI_MONITOR_UNUSED && !restarting) || !timer_reference_ready() ||
        !desktop_ehci_root(root)) return false;
    const struct pci_device *device = captured_topcase_controller();
    if (!device) {
        console_write("ehci-desktop: captured trackpad controller absent\n");
        return false;
    }
    if (restarting) desktop_trackpad = (struct ehci_desktop_trackpad){0};
    struct ehci_probe_report *report = &desktop_trackpad.report;
    desktop_trackpad.trace = trace;
    bool reusable = probe_controller(device, root, EHCI_BOOT_DESKTOP_TRACKPAD, report, 0, NULL);
    if (!desktop_trackpad.frame_list) {
        if (!reusable || (report->reset_halted && !report->access_retired))
            desktop_trackpad.state = EHCI_MONITOR_UNSAFE;
        const char *reason = desktop_trackpad.failure ? desktop_trackpad.failure :
            report->stopped.operation ? report->stopped.operation : report->result;
        console_printf("ehci-desktop: trackpad unavailable (%s)\n", reason);
        log_transfer_failure(&report->transfer_failure);
        return false;
    }
    desktop_trackpad.state = EHCI_MONITOR_RUNNING;
    if (!scheduler_spawn_io_service("ehci-topcase", desktop_trackpad_worker, &desktop_trackpad.path,
            desktop_trackpad_eligible)) {
        desktop_trackpad.failure = "topcase worker could not start";
        desktop_trackpad.state = release_desktop_trackpad() ? EHCI_MONITOR_RELEASED : EHCI_MONITOR_UNSAFE;
        return false;
    }
    console_printf("ehci-desktop: trackpad ready endpoint=0x81 frames-per-8=7 address=%u active-us=%u\n",
        (uint64_t)report->trackpad_target.address, report->trackpad.mode_to_active_us);
    console_printf("ehci-desktop-keyboard: ready endpoint=0x83 interval-ms=%u shared-tt=1\n",
        (uint64_t)keyboard_endpoint.interval);
    if (trace) {
        const struct ehci_trackpad_dma *dma = pmm_phys_to_virt(desktop_trackpad.transfer_page);
        console_printf("ehci-desktop-schedule: frame-list=%x trackpad=%x keyboard=%x\n", desktop_trackpad.frame_list,
            desktop_trackpad.transfer_page, desktop_trackpad.transfer_page + sizeof(*dma));
        console_printf("ehci-desktop-schedule: trackpad-qh=%x trackpad-caps=%x keyboard-qh=%x keyboard-caps=%x\n",
            (uint64_t)dma[0].qh.endpoint, (uint64_t)dma[0].qh.capabilities,
            (uint64_t)dma[1].qh.endpoint, (uint64_t)dma[1].qh.capabilities);
    }
    return true;
}

static void print_desktop_frame_samples(void) {
    unsigned count = desktop_trackpad.malformed;
    if (count > EHCI_DESKTOP_MALFORMED_SAMPLES) count = EHCI_DESKTOP_MALFORMED_SAMPLES;
    console_printf("ehci-desktop-malformed: endpoint=0x81 samples=%u omitted=%u\n",
        (uint64_t)count, (uint64_t)(desktop_trackpad.malformed - count));
    for (unsigned i = 0; i < count; i++) {
        const struct ehci_desktop_frame_sample *sample = &desktop_trackpad.malformed_samples[i];
        uint64_t retry_us = sample->retry_activated_us;
        bool after_retry = retry_us && sample->observed_us >= retry_us;
        uint64_t phase_start = after_retry ? retry_us : desktop_trackpad.activated_us;
        console_printf("ehci-desktop-malformed: completion=%u length=%u phase=%s observed-us=%u phase-us=%u\n",
            (uint64_t)sample->completion, (uint64_t)sample->length, after_retry ? "retry" : "initial",
            sample->observed_us, sample->observed_us - phase_start);
        console_printf("ehci-desktop-malformed: completion=%u previous-valid-us=%u since-valid-us=%u frindex=%x qtd=%x overlay=%x\n",
            (uint64_t)sample->completion, sample->previous_valid_us,
            sample->previous_valid_us ? sample->observed_us - sample->previous_valid_us : 0,
            (uint64_t)sample->frame_index, (uint64_t)sample->qtd_token, (uint64_t)sample->overlay_token);
        for (unsigned offset = 0; offset < sample->length; offset += EHCI_TRACKPAD_HEX_LINE_BYTES) {
            char hex[2 * EHCI_TRACKPAD_HEX_LINE_BYTES + 1];
            unsigned bytes = sample->length - offset;
            if (bytes > EHCI_TRACKPAD_HEX_LINE_BYTES) bytes = EHCI_TRACKPAD_HEX_LINE_BYTES;
            format_trackpad_hex(hex, sample->bytes + offset, bytes);
            console_printf("ehci-desktop-malformed: completion=%u offset=%u bytes=%s\n",
                (uint64_t)sample->completion, (uint64_t)offset, hex);
        }
    }
}

static void print_desktop_queue(const char *phase, const struct ehci_periodic_endpoint *endpoint,
    const struct ehci_desktop_queue_trace *trace) {
    const struct ehci_trackpad_queue_sample *last = &trace->last;
    console_printf("ehci-desktop-queue: phase=%s endpoint=%x polls=%u completions=%u frindex=%x frame-link=%x list-base=%x\n",
        phase, (uint64_t)endpoint->address, (uint64_t)last->polls, (uint64_t)trace->completions,
        (uint64_t)last->last_frame, (uint64_t)trace->frame_link, (uint64_t)trace->schedule_base);
    console_printf("ehci-desktop-queue: phase=%s endpoint=%x cmd=%x sts=%x td=%x overlay=%x current=%x next=%x c-mask-seen=%x\n",
        phase, (uint64_t)endpoint->address, (uint64_t)trace->command, (uint64_t)trace->status,
        (uint64_t)last->td_token, (uint64_t)last->overlay_token, (uint64_t)last->current,
        (uint64_t)last->next, (uint64_t)last->c_progress);
    for (unsigned i = 0; i < EHCI_TRACKPAD_TRACE_COUNT && trace->first[i].queue.polls; i++) {
        const struct ehci_desktop_request_sample *sample = &trace->first[i];
        const struct ehci_trackpad_queue_sample *q = &sample->queue;
        console_printf("ehci-desktop-request: phase=%s endpoint=%x request=%u first-us=%u last-us=%u polls=%u complete=%u length=%u id=%x\n",
            phase, (uint64_t)endpoint->address, (uint64_t)(i + 1), sample->first_us, sample->last_us,
            (uint64_t)q->polls, (uint64_t)sample->completed, (uint64_t)sample->length, (uint64_t)sample->report_id);
        console_printf("ehci-desktop-request: phase=%s endpoint=%x request=%u first-frindex=%x last-frindex=%x td=%x overlay=%x current=%x next=%x split=%u c-mask-seen=%x\n",
            phase, (uint64_t)endpoint->address, (uint64_t)(i + 1), (uint64_t)q->first_frame, (uint64_t)q->last_frame,
            (uint64_t)q->td_token, (uint64_t)q->overlay_token, (uint64_t)q->current, (uint64_t)q->next,
            (uint64_t)q->split_seen, (uint64_t)q->c_progress);
    }
}

/* Called with interrupts masked so the worker cannot change the snapshot. */
void ehci_desktop_trackpad_print_trace(const char *phase) {
    const struct ehci_trackpad_capture *capture = &desktop_trackpad.report.trackpad;
    console_printf("ehci-desktop-trace: phase=%s worker-state=%u failure=%s reports=%u motion=%u retry=%u resumed=%u mode-before=%x mode-write=%x retry-normal=%x retry-active=%x\n",
        phase, (uint64_t)desktop_trackpad_state(NULL), desktop_trackpad.failure ? desktop_trackpad.failure : "none",
        (uint64_t)desktop_trackpad.reports, (uint64_t)desktop_trackpad.motion, (uint64_t)capture->recovery.attempted,
        (uint64_t)capture->recovery.resumed, trackpad_report_word(capture->feature_before),
        trackpad_report_word(capture->feature_write), trackpad_report_word(capture->recovery.normal),
        trackpad_report_word(capture->recovery.wellspring));
    unsigned count = desktop_trackpad.mode_attempts;
    console_printf("ehci-desktop-recovery: phase=%s legacy=%u attempts=%u recovered=%u exhausted=%u\n",
        phase, (uint64_t)desktop_trackpad.legacy_reports, (uint64_t)count,
        (uint64_t)(count && desktop_trackpad.reports),
        (uint64_t)(count == EHCI_DESKTOP_RECOVERY_ATTEMPTS && !desktop_trackpad.reports));
    for (unsigned i = 0; i < count; i++) {
        const struct ehci_desktop_mode_attempt *attempt = &desktop_trackpad.attempts[i];
        console_printf("ehci-desktop-recovery: phase=%s attempt=%u trigger-completion=%u trigger=%x reset-read=%u retry-read=%u waited-us=%u switch-us=%u resumed=%u control=%s\n",
            phase, (uint64_t)(i + 1), (uint64_t)attempt->trigger_completion, attempt->trigger,
            (uint64_t)attempt->mode_at_reset, (uint64_t)attempt->mode_before_retry, attempt->waited_us,
            attempt->switch_us, (uint64_t)(attempt->resumed_at_us != 0),
            attempt->control_error ? attempt->control_error : "ok");
        console_printf("ehci-desktop-recovery: phase=%s attempt=%u reply-completion=%u reply-us=%u reply-length=%u reply-id=%x first-valid-us=%u\n",
            phase, (uint64_t)(i + 1), (uint64_t)attempt->first_reply_completion, attempt->first_reply_us,
            (uint64_t)attempt->first_reply_length, (uint64_t)attempt->first_reply_id, attempt->first_valid_us);
        console_printf("ehci-desktop-recovery: phase=%s attempt=%u normal-reports=%u normal-status=%u\n",
            phase, (uint64_t)(i + 1), (uint64_t)attempt->normal_reports, (uint64_t)attempt->normal_status);
    }
    print_desktop_queue(phase, &trackpad_endpoint, &desktop_trackpad.trackpad_trace);
    print_desktop_queue(phase, &keyboard_endpoint, &desktop_trackpad.keyboard_trace);
}

bool ehci_desktop_trackpad_stop(void) {
    enum ehci_monitor_state state = desktop_trackpad_state(NULL);
    if (state == EHCI_MONITOR_UNUSED) return true;
    state = EHCI_MONITOR_RUNNING;
    __atomic_compare_exchange_n(&desktop_trackpad.state, &state, EHCI_MONITOR_STOPPING,
        false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    uint64_t start = timer_monotonic_us();
    while ((state = desktop_trackpad_state(NULL)) == EHCI_MONITOR_STOPPING && timer_monotonic_us() - start < 1000000u)
        scheduler_yield();
    if (state == EHCI_MONITOR_STOPPING) {
        console_write("ehci-desktop: trackpad retirement timed out\n");
        return false;
    }

    const struct ehci_trackpad_capture *capture = &desktop_trackpad.report.trackpad;
    const struct ehci_trackpad_recovery *recovery = &capture->recovery;
    if (recovery->attempted) console_printf(
        "ehci-desktop: trigger=%x normal=%x retry=%x waited-us=%u switch-us=%u resumed=%u\n",
        capture->last_eight_byte_sample, trackpad_report_word(recovery->normal), trackpad_report_word(recovery->wellspring),
        recovery->waited_us, recovery->switch_us, (uint64_t)recovery->resumed);
    console_printf("ehci-desktop: reports=%u ignored=%u malformed=%u motion=%u presses=%u releases=%u mode=%s cleanup=%s error=%s\n",
        (uint64_t)desktop_trackpad.reports, (uint64_t)desktop_trackpad.ignored, (uint64_t)desktop_trackpad.malformed,
        (uint64_t)desktop_trackpad.motion, (uint64_t)desktop_trackpad.presses, (uint64_t)desktop_trackpad.releases,
        capture->mode_restored ? "restored" : "unverified", state == EHCI_MONITOR_RELEASED ? "released" : "unverified",
        desktop_trackpad.failure ? desktop_trackpad.failure : "none");
    console_printf("ehci-desktop-keyboard: reports=%u invalid=%u presses=%u releases=%u\n",
        (uint64_t)desktop_trackpad.keyboard_reports, (uint64_t)desktop_trackpad.keyboard_invalid,
        (uint64_t)desktop_trackpad.keyboard_presses, (uint64_t)desktop_trackpad.keyboard_releases);
    console_printf("ehci-desktop-gestures: scroll=%u held_motion=%u steered_motion=%u rebases=%u cancels=%u\n",
        (uint64_t)desktop_trackpad.scroll, (uint64_t)desktop_trackpad.held_motion,
        (uint64_t)desktop_trackpad.steered_motion, (uint64_t)desktop_trackpad.drag_rebases,
        (uint64_t)desktop_trackpad.pointer_cancels);
    if (desktop_trackpad.trace_buttons) {
        unsigned count = desktop_trackpad.button_edges;
        console_printf("pro81-buttons: edges=%u omitted=%u\n", (uint64_t)count,
            (uint64_t)(count > EHCI_BUTTON_EDGES ? count - EHCI_BUTTON_EDGES : 0));
        for (unsigned i = 0; i < count && i < EHCI_BUTTON_EDGES; i++) {
            const struct ehci_button_edge *e = &desktop_trackpad.edges[i];
            console_printf("pro81-button: us=%u report=%u contacts=%u raw=%u logical=%u\n",
                e->at_us, (uint64_t)e->report, (uint64_t)e->contacts,
                (uint64_t)e->raw, (uint64_t)e->delivered);
            if (!e->raw && i+1 < count && i+1 < EHCI_BUTTON_EDGES) {
                const struct ehci_button_edge *down = &desktop_trackpad.edges[i+1];
                console_printf("pro81-gap: up=%u down=%u lifts=%u multi=%u moves=%u malformed=%u max_us=%u\n",
                    (uint64_t)e->report, (uint64_t)down->report, (uint64_t)e->lifts,
                    (uint64_t)e->multi, (uint64_t)e->moves,
                    (uint64_t)(down->malformed - e->malformed), e->max_gap_us);
            }
        }
    }
    print_desktop_frame_samples();
    return state == EHCI_MONITOR_RELEASED;
}

bool ehci_desktop_trackpad_verified(void) {
    return desktop_trackpad_state(NULL) == EHCI_MONITOR_RELEASED && !desktop_trackpad.failure &&
        !desktop_trackpad.malformed && desktop_trackpad.motion && desktop_trackpad.presses && desktop_trackpad.releases &&
        !desktop_trackpad.keyboard_invalid && desktop_trackpad.keyboard_presses && desktop_trackpad.keyboard_releases;
}

bool ehci_desktop_trackpad_gestures_verified(void) {
    return desktop_trackpad_state(NULL) == EHCI_MONITOR_RELEASED &&
        desktop_trackpad.scroll && desktop_trackpad.steered_motion;
}
