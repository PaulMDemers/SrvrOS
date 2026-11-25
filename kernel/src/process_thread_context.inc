/* Included after native thread lookup and authenticated trap helpers. */
static uint64_t process_context_next_ticket;

static unsigned process_context_peer_slot(const struct process *process,
    const struct process_user_thread *worker) {
    if (!worker) return 0;
    for (unsigned i = 0; i < PROCESS_MAX_USER_THREADS; i++)
        if (&process->user_threads[i] == worker) return i + 1;
    return PROCESS_CONTEXT_PEERS;
}

static struct process_context_wait *process_context_wait_at(struct process *process,
    const struct process_user_thread *worker) {
    unsigned slot = process_context_peer_slot(process, worker);
    return slot < PROCESS_CONTEXT_PEERS ? &process->context_waits[slot] : NULL;
}

static bool process_context_has_wait_snapshot(struct process *process) {
    if (!process->thread_context_enabled) return false;
    struct process_user_thread *worker = process_current_user_thread();
    struct process_context_wait *saved = process_context_wait_at(process, worker);
    return saved && saved->identity && saved->snapshot.target_tid == (worker ? worker->tid : 1);
}

static bool process_context_capture(const struct isr_frame *frame,
    const struct process_signal_owner *owner, struct srv_thread_context_v1 *out) {
    struct fpu_user_snapshot fx;
    if (!fpu_snapshot_user_trap(frame, &fx) ||
        !signal_context_capture(&out->context, frame, fx.bytes, 0, 0, 0))
        return false;
    out->size = sizeof(*out);
    out->version = SRV_THREAD_CONTEXT_VERSION;
    out->target_tid = owner->identity.public_tid;
    out->ticket = 0;
    out->fs_base = owner->worker ? owner->worker->tls_thread_pointer : owner->process->tls_thread_pointer;
    return true;
}

static struct process_context_request *process_context_request_for_tid(struct process *process, uint64_t tid) {
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS; i++) {
        struct process_context_request *request = &process->context_requests[i];
        if ((request->phase == PROCESS_CONTEXT_REQUESTED || request->phase == PROCESS_CONTEXT_HELD) &&
            request->target_tid == tid) return request;
    }
    return NULL;
}

static void process_context_finish_capture(struct process_context_request *request,
    uint64_t identity, const struct srv_thread_context_v1 *snapshot) {
    request->snapshot = *snapshot;
    request->snapshot.ticket = request->ticket;
    request->snapshot.context.token = request->ticket;
    request->target_identity = identity;
    request->phase = PROCESS_CONTEXT_HELD;
}

/* The scheduler bit is separate from readiness and queue membership. A
 * FUTEX_WAKE or timeout can become READY without running the frozen peer. */
static void process_context_try_passive(struct process *process, struct process_context_request *request) {
    const struct process_user_thread *worker = request->target_tid == 1 ? NULL :
        process_find_user_thread(process, request->target_tid);
    if ((worker && !worker->active) || (!worker && request->target_tid != 1)) return;
    struct process_context_wait *saved = process_context_wait_at(process, worker);
    if (!saved || !saved->identity || saved->snapshot.target_tid != request->target_tid) return;
    if (scheduler_thread_context_hold(process, (void *)worker, process->image_generation,
            saved->identity, false))
        process_context_finish_capture(request, saved->identity, &saved->snapshot);
}

static void process_context_retire_image(struct process *process) {
    if (!process || !process->thread_context_enabled) return;
    scheduler_thread_context_release(process, process->image_generation, 0);
    process->thread_context_enabled = false;
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS; i++) {
        process->context_requests[i].phase = PROCESS_CONTEXT_FREE;
        process->context_waits[i].identity = 0;
    }
}

/* A departing target can be omitted from GC only after it is retired. A
 * departing controller with unresolved peers must fail the entire image. */
static bool process_context_retire_thread(struct process *process, uint64_t tid) {
    if (!process->thread_context_enabled) return true;
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS; i++) {
        struct process_context_request *request = &process->context_requests[i];
        if (request->phase == PROCESS_CONTEXT_FREE) continue;
        if (request->requester_tid == tid) {
            if (request->phase != PROCESS_CONTEXT_RETIRED) return false;
            request->phase = PROCESS_CONTEXT_FREE;
        } else if (request->target_tid == tid) {
            if (request->phase == PROCESS_CONTEXT_HELD) return false;
            request->phase = PROCESS_CONTEXT_RETIRED;
        }
    }
    return true;
}

void process_thread_context_wait_entry(const struct isr_frame *frame) {
    struct process *process = process_current();
    if (!process || !process->thread_context_enabled) return;

    /* An enabled image takes the normal I/O gate before capturing its futex
     * entry. This deliberately reuses the strict, unweakened FX proof. */
    scheduler_io_wait();
    uint64_t irq = process_irq_save();
    struct process_context_wait *saved = process_context_wait_at(process, process_current_user_thread());
    if (saved) {
        saved->identity = 0;
        struct process_signal_owner owner;
        if (process->thread_context_enabled && process_signal_current_owner(&owner) &&
            owner.process == process && process_context_capture(frame, &owner, &saved->snapshot))
            saved->identity = owner.identity.scheduler_identity;
    }
    process_irq_restore(irq);
}

void process_thread_context_user_return(const struct isr_frame *frame) {
    struct process *process = process_current();
    if (!process || !process->thread_context_enabled) return;
    struct process_user_thread *worker = process_current_user_thread();
    struct process_context_wait *saved = process_context_wait_at(process, worker);
    if (saved) saved->identity = 0;
    struct process_context_request *request = process_context_request_for_tid(process, worker ? worker->tid : 1);
    if (!request || request->phase != PROCESS_CONTEXT_REQUESTED) return;

    struct process_signal_owner owner;
    struct srv_thread_context_v1 snapshot;
    if (!process_signal_current_owner(&owner) || owner.process != process ||
        !process_context_capture(frame, &owner, &snapshot) ||
        !scheduler_thread_context_hold(process, owner.worker, process->image_generation,
            owner.identity.scheduler_identity, true))
        return;

    uint64_t ticket = request->ticket;
    process_context_finish_capture(request, owner.identity.scheduler_identity, &snapshot);
    /* Already IF0. No kernel operation or user-frame modification between
     * publication and the mandatory switch away from the suspended peer. */
    do {
        scheduler_yield();
    } while (request->phase == PROCESS_CONTEXT_HELD && request->ticket == ticket);
    if (process_should_exit_current()) {
        scheduler_io_wait();
        process_exit(process_current_kill_status());
    }
}

static int64_t process_context_request_peer(const struct process_signal_owner *owner, uint64_t tid) {
    struct process *process = owner->process;
    if (!tid || tid == owner->identity.public_tid || (tid != 1 && tid >= process->next_thread_id))
        return SRV_ERR_INVAL;
    if (tid == 1) {
        if (process->main_thread_exited) return SRV_ERR_SRCH;
    } else {
        const struct process_user_thread *worker = process_find_user_thread(process, tid);
        if (!worker || !worker->active) return SRV_ERR_SRCH;
    }
    if (process_context_request_for_tid(process, tid)) return SRV_ERR_BUSY;
    struct process_context_request *request = NULL;
    /* One controller per image may hold multiple peers. Never allow a peer
     * to create a reciprocal hold against the thread that must resume it. */
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS; i++) {
        struct process_context_request *slot = &process->context_requests[i];
        if (slot->phase == PROCESS_CONTEXT_FREE) {
            if (!request) request = slot;
        } else if (slot->requester_tid != owner->identity.public_tid ||
                   slot->requester_identity != owner->identity.scheduler_identity) {
            return SRV_ERR_BUSY;
        }
    }
    if (!request) return SRV_ERR_AGAIN;
    if (process_context_next_ticket == INT64_MAX) return SRV_ERR_OVERFLOW;
    request->ticket = ++process_context_next_ticket;
    request->requester_tid = owner->identity.public_tid;
    request->requester_identity = owner->identity.scheduler_identity;
    request->target_tid = tid;
    request->target_identity = 0;
    request->phase = PROCESS_CONTEXT_REQUESTED;
    process_context_try_passive(process, request);
    return (int64_t)request->ticket;
}

static int64_t process_context_control_locked(const struct process_signal_owner *owner,
    uint64_t operation, uint64_t value, void *output, bool (*copyout)(void *, const void *, uint64_t)) {
    struct process *process = owner->process;
    if (operation == SRV_THREAD_CONTEXT_ENABLE) {
        process->thread_context_enabled = true;
        return 0;
    }
    if (!process->thread_context_enabled) return SRV_ERR_NOTSUP;
    if (operation == SRV_THREAD_CONTEXT_REQUEST) return process_context_request_peer(owner, value);
    struct process_context_request *request = NULL;
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS && !request; i++)
        if (process->context_requests[i].phase != PROCESS_CONTEXT_FREE &&
            process->context_requests[i].ticket == value) request = &process->context_requests[i];
    if (!request) return SRV_ERR_NOENT;
    if (request->requester_tid != owner->identity.public_tid ||
        request->requester_identity != owner->identity.scheduler_identity) return SRV_ERR_PERM;

    if (operation == SRV_THREAD_CONTEXT_SNAPSHOT) {
        if (request->phase == PROCESS_CONTEXT_RETIRED) return SRV_ERR_SRCH;
        bool pending = request->phase == PROCESS_CONTEXT_REQUESTED;
        if (pending) process_context_try_passive(process, request);
        if (request->phase != PROCESS_CONTEXT_HELD) return SRV_ERR_AGAIN;
        if (copyout && copyout(output, &request->snapshot, sizeof(request->snapshot))) return 0;
        if (pending) {
            scheduler_thread_context_release(process, process->image_generation, request->target_identity);
            request->target_identity = 0;
            request->phase = PROCESS_CONTEXT_REQUESTED;
        }
        return SRV_ERR_FAULT;
    }

    if (operation == SRV_THREAD_CONTEXT_RESUME && request->phase != PROCESS_CONTEXT_HELD)
        return request->phase == PROCESS_CONTEXT_RETIRED ? SRV_ERR_SRCH : SRV_ERR_AGAIN;
    if (operation != SRV_THREAD_CONTEXT_RESUME && operation != SRV_THREAD_CONTEXT_CANCEL)
        return SRV_ERR_INVAL;
    if (request->phase == PROCESS_CONTEXT_HELD)
        scheduler_thread_context_release(process, process->image_generation, request->target_identity);
    request->phase = PROCESS_CONTEXT_FREE;
    return 0;
}

int64_t process_thread_context_control(uint64_t operation, uint64_t value, void *output,
    bool (*copyout)(void *, const void *, uint64_t)) {
    uint64_t irq = process_irq_save();
    struct process_signal_owner owner;
    int64_t result = SRV_ERR_AGAIN;
    if (process_signal_current_owner(&owner)) {
        result = owner.process->credentials.uid ? SRV_ERR_PERM :
            process_context_control_locked(&owner, operation, value, output, copyout);
    }
    process_irq_restore(irq);
    return result;
}
