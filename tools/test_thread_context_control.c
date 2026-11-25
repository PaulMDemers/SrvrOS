/* Exercise the real process ticket handlers with a resident mock thread set.
 * cc -std=c11 -Wall -Wextra -Werror -Ishared/include -Ikernel/include \
 *   tools/test_thread_context_control.c kernel/src/arch/x86_64/signal_context.c \
 *   -o /tmp/test_thread_context_control && /tmp/test_thread_context_control
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <srvros/syscall_numbers.h>
#include <srvros/thread_context.h>

#include "../kernel/src/arch/x86_64/fpu_trap.h"
#include "../kernel/src/arch/x86_64/signal_context.h"

enum { PROCESS_MAX_USER_THREADS = 4, PROCESS_CONTEXT_PEERS = PROCESS_MAX_USER_THREADS + 1 };

enum process_context_phase {
    PROCESS_CONTEXT_FREE,
    PROCESS_CONTEXT_REQUESTED,
    PROCESS_CONTEXT_HELD,
    PROCESS_CONTEXT_RETIRED,
};

struct process_context_request {
    enum process_context_phase phase;
    uint64_t ticket, requester_tid, requester_identity, target_tid, target_identity;
    struct srv_thread_context_v1 snapshot;
};

struct process_context_wait {
    uint64_t identity;
    struct srv_thread_context_v1 snapshot;
};

struct process_user_thread {
    bool active;
    uint64_t tid, tls_thread_pointer;
};

struct process {
    struct { uint32_t uid; } credentials;
    bool main_thread_exited, thread_context_enabled;
    uint64_t image_generation, next_thread_id, tls_thread_pointer;
    struct process_user_thread user_threads[PROCESS_MAX_USER_THREADS];
    struct process_context_request context_requests[PROCESS_CONTEXT_PEERS];
    struct process_context_wait context_waits[PROCESS_CONTEXT_PEERS];
};

struct process_signal_owner {
    struct process *process;
    struct process_user_thread *worker;
    struct { uint64_t public_tid, scheduler_identity; } identity;
};

static struct process subject;
static struct process_signal_owner current;
static struct mock_thread {
    bool passive, held;
} threads[PROCESS_CONTEXT_PEERS];
static bool irq_masked;
static bool owner_authenticated;
static unsigned holds, releases, image_releases;
static void (*on_yield)(void);

static struct process *process_current(void) {
    return current.process;
}

static struct process_user_thread *process_current_user_thread(void) {
    return current.worker;
}

static const struct process_user_thread *process_find_user_thread(const struct process *p,
    uint64_t tid) {
    for (unsigned i = 0; i < PROCESS_MAX_USER_THREADS; ++i)
        if (p->user_threads[i].tid == tid) return &p->user_threads[i];
    return NULL;
}

static uint64_t process_irq_save(void) {
    bool previous = irq_masked;
    irq_masked = true;
    return previous;
}

static void process_irq_restore(uint64_t previous) {
    assert(irq_masked);
    irq_masked = previous != 0;
}

static bool process_signal_current_owner(struct process_signal_owner *owner) {
    assert(irq_masked);
    if (!owner_authenticated) return false;
    *owner = current;
    return true;
}

bool fpu_snapshot_user_trap(const struct isr_frame *frame, struct fpu_user_snapshot *out) {
    assert(irq_masked && frame);
    memset(out->bytes, 0xa6, sizeof(out->bytes));
    return true;
}

static void scheduler_io_wait(void) {
}

static uint64_t identity_for(uint64_t tid) {
    return 100 + tid;
}

static bool scheduler_thread_context_hold(void *process, void *worker,
    uint64_t image, uint64_t identity, bool is_current) {
    assert(irq_masked && process == &subject && image == subject.image_generation);
    assert(identity >= identity_for(1) && identity <= identity_for(PROCESS_CONTEXT_PEERS));
    uint64_t tid = identity - identity_for(1) + 1;
    assert(worker == (tid == 1 ? NULL : &subject.user_threads[tid - 2]));
    assert((identity == current.identity.scheduler_identity) == is_current);
    struct mock_thread *thread = &threads[tid - 1];
    assert(!thread->held);
    if (!is_current && !thread->passive) return false;
    thread->held = true;
    ++holds;
    return true;
}

static void scheduler_thread_context_release(void *process, uint64_t image, uint64_t identity) {
    assert(irq_masked && process == &subject && image == subject.image_generation);
    if (!identity) ++image_releases;
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS; ++i) {
        if (!identity || identity == identity_for(i + 1)) {
            if (identity) assert(threads[i].held);
            if (threads[i].held) ++releases;
            threads[i].held = false;
        }
    }
}

static void scheduler_yield(void) {
    assert(irq_masked && on_yield);
    on_yield();
}

static bool process_should_exit_current(void) {
    return false;
}

static int process_current_kill_status(void) {
    return 0;
}

static _Noreturn void process_exit(int status) {
    (void)status;
    __builtin_trap();
}

#include "../kernel/src/process_thread_context.inc"

static const struct isr_frame frame = {
    .cs = 0x23, .ss = 0x1b, .rflags = 0x202,
    .rip = 0x401000, .rsp = 0x700018, .r12 = 0x502000,
};

static void select_tid(uint64_t tid) {
    assert(tid && tid <= PROCESS_CONTEXT_PEERS);
    current = (struct process_signal_owner) {
        .process = &subject,
        .worker = tid == 1 ? NULL : &subject.user_threads[tid - 2],
        .identity = { .public_tid = tid, .scheduler_identity = identity_for(tid) },
    };
}

static int64_t control(uint64_t operation, uint64_t value) {
    bool previous = irq_masked;
    int64_t result = process_thread_context_control(operation, value, NULL, NULL);
    assert(irq_masked == previous);
    return result;
}

static uint64_t request_peer(uint64_t tid) {
    int64_t ticket = control(SRV_THREAD_CONTEXT_REQUEST, tid);
    assert(ticket > 0);
    return (uint64_t)ticket;
}

static void reset_subject(void) {
    subject = (struct process) {
        .image_generation = 9, .next_thread_id = PROCESS_CONTEXT_PEERS + 1,
        .tls_thread_pointer = 0x810000,
    };
    for (unsigned i = 0; i < PROCESS_MAX_USER_THREADS; ++i)
        subject.user_threads[i] = (struct process_user_thread) {
            .active = true, .tid = i + 2, .tls_thread_pointer = 0x820000 + 0x1000 * i,
        };
    memset(threads, 0, sizeof(threads));
    holds = releases = image_releases = 0;
    irq_masked = false;
    owner_authenticated = true;
    on_yield = NULL;
    select_tid(1);
    assert(control(SRV_THREAD_CONTEXT_REQUEST, 2) == SRV_ERR_NOTSUP);
    subject.credentials.uid = 1000;
    assert(control(SRV_THREAD_CONTEXT_ENABLE, 0) == SRV_ERR_PERM);
    subject.credentials.uid = 0;
    assert(control(SRV_THREAD_CONTEXT_ENABLE, 0) == 0);
}

static void make_passive(uint64_t tid) {
    struct process_signal_owner before = current;
    select_tid(tid);
    process_thread_context_wait_entry(&frame);
    assert(process_context_has_wait_snapshot(&subject));
    threads[tid - 1].passive = true;
    current = before;
}

static bool copy_snapshot(void *out, const void *source, uint64_t length) {
    assert(irq_masked && out && length == sizeof(struct srv_thread_context_v1));
    memcpy(out, source, (size_t)length);
    return true;
}

static bool reject_copy(void *out, const void *source, uint64_t length) {
    assert(irq_masked && !out && source && length == sizeof(struct srv_thread_context_v1));
    return false;
}

static void check_snapshot(uint64_t ticket, uint64_t tid) {
    struct srv_thread_context_v1 snapshot = {0};
    assert(process_thread_context_control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket,
        &snapshot, copy_snapshot) == 0);
    assert(snapshot.size == sizeof(snapshot) && snapshot.version == SRV_THREAD_CONTEXT_VERSION);
    assert(snapshot.target_tid == tid && snapshot.ticket == ticket && snapshot.context.token == ticket);
    assert(snapshot.fs_base == subject.user_threads[tid - 2].tls_thread_pointer);
    assert(snapshot.context.rip == frame.rip && snapshot.context.rsp == frame.rsp);
    assert(snapshot.context.r12 == frame.r12 && snapshot.context.rflags == frame.rflags);
    for (unsigned i = 0; i < sizeof(snapshot.context.fpu); ++i)
        assert(snapshot.context.fpu[i] == 0xa6);
}

static void test_owner_and_multiple_peers(void) {
    reset_subject();
    make_passive(2);
    uint64_t first = request_peer(2);
    assert(threads[1].held && holds == 1);
    assert(control(SRV_THREAD_CONTEXT_REQUEST, 2) == SRV_ERR_BUSY);

    select_tid(3);
    assert(control(SRV_THREAD_CONTEXT_REQUEST, 1) == SRV_ERR_BUSY);
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, first) == SRV_ERR_PERM);
    assert(control(SRV_THREAD_CONTEXT_RESUME, first) == SRV_ERR_PERM);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, first) == SRV_ERR_PERM);

    select_tid(1);
    current.identity.scheduler_identity += 50;
    assert(control(SRV_THREAD_CONTEXT_CANCEL, first) == SRV_ERR_PERM);
    assert(control(SRV_THREAD_CONTEXT_REQUEST, 3) == SRV_ERR_BUSY);
    select_tid(1);

    make_passive(3);
    uint64_t second = request_peer(3);
    assert(second > first && threads[1].held && threads[2].held && holds == 2);
    assert(control(SRV_THREAD_CONTEXT_RESUME, first) == 0);
    assert(!threads[1].held && threads[2].held && releases == 1);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, second) == 0);
    assert(!threads[2].held && releases == 2);
}

static void test_cancel_and_no_late_hold(void) {
    reset_subject();
    uint64_t ticket = request_peer(2);
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket) == SRV_ERR_AGAIN);
    assert(control(SRV_THREAD_CONTEXT_RESUME, ticket) == SRV_ERR_AGAIN);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, ticket) == 0);
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket) == SRV_ERR_NOENT);

    make_passive(2);
    select_tid(2);
    irq_masked = true;
    process_thread_context_user_return(&frame);
    irq_masked = false;
    assert(!process_context_has_wait_snapshot(&subject));
    assert(!threads[1].held && holds == 0 && releases == 0);

    select_tid(1);
    uint64_t next = request_peer(2);
    assert(next > ticket && control(SRV_THREAD_CONTEXT_CANCEL, next) == 0);
}

static void test_passive_copyout_rollback(void) {
    reset_subject();
    uint64_t ticket = request_peer(2);
    make_passive(2);
    threads[1].passive = false;
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket) == SRV_ERR_AGAIN);
    assert(holds == 0 && releases == 0);
    threads[1].passive = true;
    assert(process_thread_context_control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket,
        NULL, reject_copy) == SRV_ERR_FAULT);
    assert(!threads[1].held && holds == 1 && releases == 1);
    assert(control(SRV_THREAD_CONTEXT_RESUME, ticket) == SRV_ERR_AGAIN);

    check_snapshot(ticket, 2);
    assert(threads[1].held && holds == 2 && releases == 1);
    assert(process_thread_context_control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket,
        NULL, reject_copy) == SRV_ERR_FAULT);
    assert(threads[1].held && holds == 2 && releases == 1);
    assert(control(SRV_THREAD_CONTEXT_RESUME, ticket) == 0);
    assert(!threads[1].held && releases == 2);
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, ticket) == SRV_ERR_NOENT);
}

static uint64_t current_return_ticket;

static void resume_current_from_controller(void) {
    assert(current.identity.public_tid == 2 && threads[1].held);
    select_tid(1);
    check_snapshot(current_return_ticket, 2);
    assert(control(SRV_THREAD_CONTEXT_RESUME, current_return_ticket) == 0);
    select_tid(2);
}

static void test_current_user_return(void) {
    reset_subject();
    current_return_ticket = request_peer(2);
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, current_return_ticket) == SRV_ERR_AGAIN);
    on_yield = resume_current_from_controller;
    select_tid(2);
    irq_masked = true;
    process_thread_context_user_return(&frame);
    assert(irq_masked);
    irq_masked = false;
    assert(!threads[1].held && holds == 1 && releases == 1);
    select_tid(1);
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, current_return_ticket) == SRV_ERR_NOENT);
}

static void test_retirement_and_image_release(void) {
    reset_subject();
    make_passive(3);
    make_passive(4);
    uint64_t retired = request_peer(2);
    uint64_t first = request_peer(3);
    uint64_t second = request_peer(4);
    uint64_t pending = request_peer(5);
    irq_masked = true;
    assert(process_context_retire_thread(&subject, 2));
    subject.user_threads[0].active = false;
    assert(control(SRV_THREAD_CONTEXT_SNAPSHOT, retired) == SRV_ERR_SRCH);
    assert(control(SRV_THREAD_CONTEXT_RESUME, retired) == SRV_ERR_SRCH);
    assert(control(SRV_THREAD_CONTEXT_REQUEST, 2) == SRV_ERR_SRCH);
    assert(holds == 2 && releases == 0);
    assert(!process_context_retire_thread(&subject, 1));
    process_context_retire_image(&subject);
    irq_masked = false;

    assert(!subject.thread_context_enabled && image_releases == 1 && releases == 2);
    for (unsigned i = 0; i < PROCESS_CONTEXT_PEERS; ++i) {
        assert(!threads[i].held);
        assert(!subject.context_waits[i].identity);
    }
    assert(control(SRV_THREAD_CONTEXT_ENABLE, 0) == 0);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, retired) == SRV_ERR_NOENT);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, first) == SRV_ERR_NOENT);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, second) == SRV_ERR_NOENT);
    assert(control(SRV_THREAD_CONTEXT_CANCEL, pending) == SRV_ERR_NOENT);
}

int main(void) {
    test_owner_and_multiple_peers();
    test_cancel_and_no_late_hold();
    test_passive_copyout_rollback();
    test_current_user_return();
    test_retirement_and_image_release();
    puts("thread-context control: owner, cancellation, copyout and retirement passed");
    return 0;
}
