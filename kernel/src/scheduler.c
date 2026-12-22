#ifdef SRVROS_PRO121_JITTER
#include "arch/x86_64/pro121_jitter.h"
#endif
#include <srvros/syscall_numbers.h>
#include "capture_gate_timing_state.h"
#include <srvros/ap_probe.h>
#include <srvros/console.h>
#include <srvros/serial.h>
#include <srvros/halt.h>
#include <srvros/latency.h>
#include <srvros/fpu.h>
#include <srvros/pmm.h>
#include <srvros/process.h>
#include <srvros/scheduler.h>
#include <srvros/commit_wait_timing.h>
#include <srvros/idle_audit.h>
#ifdef SRVROS_AIR71_CPU_WAKE
#include "air71_cpu_wake.h"
struct tick_observation air71_tick;
#endif
#include <srvros/scheduler_abi.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#include "root_lifetime.h"
#include "root_scope.h"

#include <stddef.h>
#include <stdint.h>

#define SCHEDULER_INITIAL_THREADS 32
#define SCHEDULER_STORAGE_BUDGET (32ull * 1024 * 1024)
#define SCHEDULER_STACK_SIZE 131072
#define SCHEDULER_STACK_MIN_PHYSICAL 0x100000ull
#define SCHEDULER_PREEMPT_QUANTUM_TICKS 2

enum thread_state {
    THREAD_UNUSED,
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_BLOCKED,
    THREAD_DEAD,
    THREAD_QUARANTINED,
};

struct scheduler_context {
    uint64_t rbx;
    uint64_t rbp;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;
    uint64_t rsp;
    uint64_t rip;
};

struct scope_owner {
    struct root_scope *top;
    uint64_t pins;
};

struct thread {
#ifdef SRVROS_PRO121_COMBINED_VM
    bool loan_cancel;
#endif
    struct scope_owner temporary;
    enum thread_state state;
    const char *name;
    uint64_t identity;
    scheduler_thread_fn entry;
    scheduler_wait_condition_fn io_eligible;
    bool process_entry_pending;
#ifdef SRVROS_AIR71_CPU_WAKE
    bool one_tick_sleep, usb_wait;
#endif
    void *arg;
    void *user_context;
    uint64_t io_syscall;
#ifdef SRVROS_PRO121_JITTER
    uint64_t order_open_at,combined_ready,combined_selected,combined_acquired;
    uint64_t open_ready,open_selected;
    unsigned combined_request,combined_frame;
#ifdef SRVROS_PRO121_SURFACE250
    unsigned surface_token;
#endif
#endif
    struct launch_gate_context launch_context;
    bool io_user_safe;
    bool io_gate_waiting;
    void *user_thread_context;
    struct fpu_state *user_fpu;
    uint64_t user_fs_base;
    uint64_t address_space;
    uint64_t image_generation;
    uint64_t resume_address_space;
    /* One binding pin spans READY, RUNNING and BLOCKED, including
     * temporary kernel CR3 continuations. A saved CR3 never owns it. */
    uint64_t root_generation, resume_generation;
    uint64_t kernel_stack_top;
    uint8_t *stack;
    uint64_t stack_physical;
    struct fpu_state kernel_fpu;
    struct scheduler_context context;
    struct scheduler_wait_queue *blocked_queue;
    /* Retained across wake-to-READY, cleared before this continuation runs.
     * Distinguishes a parked syscall from arbitrary preempted safe work. */
    struct scheduler_wait_queue *memory_park_queue;
    uint64_t blocked_deadline_ticks;
    uint64_t switches;
    uint64_t sampled_ticks;
    uint64_t account_at;
    uint64_t ready_at;
    unsigned ready_kind;
    bool ready_excluded;
    bool account_user;
    uint64_t timeout_wakes, signal_wakes;
    struct {
        struct srv_sched_trace out;
        uint64_t since,deadline,wake_tick,reason,exclusions;
        unsigned active,state; /* 0 running, 1 blocked, 2 ready */
    } trace;
};

void scheduler_context_switch(struct scheduler_context *old_context, struct scheduler_context *new_context);
uint64_t gdt_default_kernel_stack_top(void);
void gdt_set_kernel_stack(uint64_t stack_top);

/* Stable records: context/FPU pointers survive growth and suspended switches.
 * Only spawn allocates, under CPU0 IRQ exclusion like kernel-stack allocation.
 * Dead stacks remain charged until reuse; quarantined stacks are never reused.
 * Dynamic record chunks stay resident at the high-water mark until reboot. */
#define SCHEDULER_CHUNKS ((SCHEDULER_STORAGE_BUDGET / SCHEDULER_STACK_SIZE + SCHEDULER_INITIAL_THREADS - 1) / SCHEDULER_INITIAL_THREADS)
#define SCHEDULER_MAX_THREADS (SCHEDULER_CHUNKS * SCHEDULER_INITIAL_THREADS)
#define SCHEDULER_CHUNK_FRAMES ((sizeof(struct thread) * SCHEDULER_INITIAL_THREADS + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE)
#ifdef SRVROS_PRO121_COMBINED_VM
#include "arch/x86_64/pro121_cpu.h"
/* Fixed affinity. No remote access to another CPU's queue or saved stacks. */
static struct thread bootstrap_threads[2][SCHEDULER_INITIAL_THREADS];
static struct cpu_scheduler {
    struct thread *chunks[SCHEDULER_CHUNKS];
    uint64_t capacity, bytes, current, next, quantum, preemptions, samples, switches, idle;
    bool ready, in_switch;
} cpu_queues[2] = {
    {.chunks={bootstrap_threads[0]},.capacity=SCHEDULER_INITIAL_THREADS,.idle=UINT64_MAX},
    {.chunks={bootstrap_threads[1]},.capacity=SCHEDULER_INITIAL_THREADS,.idle=UINT64_MAX}
};
#define LOCAL_QUEUE (cpu_queues[guest_cpu()])
#define thread_chunks LOCAL_QUEUE.chunks
#define thread_capacity LOCAL_QUEUE.capacity
#define thread_storage_bytes LOCAL_QUEUE.bytes
#define current_thread LOCAL_QUEUE.current
#define next_identity LOCAL_QUEUE.next
#define initialized LOCAL_QUEUE.ready
#define switching LOCAL_QUEUE.in_switch
#define preempt_tick_accumulator LOCAL_QUEUE.quantum
#define preemption_count LOCAL_QUEUE.preemptions
#define scheduler_samples LOCAL_QUEUE.samples
#define context_switches LOCAL_QUEUE.switches
#define idle_thread LOCAL_QUEUE.idle
#else
static struct thread threads[SCHEDULER_INITIAL_THREADS];
static struct thread *thread_chunks[SCHEDULER_CHUNKS] = { threads };
static uint64_t thread_capacity=SCHEDULER_INITIAL_THREADS;
static uint64_t thread_storage_bytes;
#endif
static uint64_t thread_storage_budget=SCHEDULER_STORAGE_BUDGET;
static struct thread *thread_at(uint64_t index) {
    return &thread_chunks[index/SCHEDULER_INITIAL_THREADS][index%SCHEDULER_INITIAL_THREADS];
}
static void detach_wait(struct thread *thread) {
    if(thread->blocked_queue && thread->blocked_queue->waiters)
        thread->blocked_queue->waiters--;
    thread->blocked_queue=NULL;
    thread->blocked_deadline_ticks=0;
}
#ifndef SRVROS_PRO121_COMBINED_VM
static uint64_t current_thread;
static uint64_t next_identity=2;
static bool initialized;
static bool switching;
#endif
static bool io_services_enabled;
static uint64_t io_owner, io_depth, io_service_at, io_scope_started;
static void *io_private_image;
static struct scheduler_wait_queue io_waiters;
static uint64_t io_gate_pending;
static uint64_t io_gate_cursor;
#ifdef SRVROS_PRO121_JITTER
#include "arch/x86_64/pro121_startup.inc"
#endif
#define IO_OBSERVE_ROWS 8
#define IO_OBSERVE_MIN_US 100000
struct io_owner_sample {
    uint64_t seq, identity, pid, start, end, exclusions;
    char name[32];
};
static struct {
    bool enabled;
    uint64_t scopes, long_scopes, invalid;
    struct io_owner_sample active, rows[IO_OBSERVE_ROWS];
} io_observed;
struct io_gate_sample {
    uint64_t pid, identity, syscall, owner_pid, owner_identity, owner_seq, start, end;
};
static struct {
    uint64_t total;
    unsigned count;
    struct io_gate_sample rows[IO_OBSERVE_ROWS],exit_worst;
} io_gates;
/* Retain the longest completed waits, not just the rotating tail. Initial owner
 * is a correlation anchor: ownership may change while the caller is parked. */
static void io_gate_record(struct io_gate_sample v) {
    if(!io_observed.enabled || v.end<v.start || v.end-v.start<IO_OBSERVE_MIN_US)return;
    io_gates.total++;
    /* Long storage waits must not evict the exit attribution we are testing. */
    if(v.syscall==SYS_EXIT && (!io_gates.exit_worst.end ||
       v.end-v.start>io_gates.exit_worst.end-io_gates.exit_worst.start))io_gates.exit_worst=v;
    unsigned slot=io_gates.count;
    if(slot<IO_OBSERVE_ROWS)io_gates.count++;
    else {
        slot=0;
        for(unsigned i=1;i<IO_OBSERVE_ROWS;i++)
            if(io_gates.rows[i].end-io_gates.rows[i].start<io_gates.rows[slot].end-io_gates.rows[slot].start)slot=i;
        if(v.end-v.start<=io_gates.rows[slot].end-io_gates.rows[slot].start)return;
    }
    io_gates.rows[slot]=v;
}
/* At most eight concurrently observed waits, all explicitly enabled capture
 * workers. CPU0 IRQ exclusion protects metadata; hooks never schedule or grant
 * eligibility. Fixed slots retain no stack/user pointers. */
#define CAPTURE_GATE_ACTIVE 8u
static struct {
    struct capture_gate_summary *summary;
    struct capture_gate_wait wait;
    struct capture_gate_owner owner;
    uint64_t identity,index,phase_at;
    unsigned phase;
} capture_gates[CAPTURE_GATE_ACTIVE];
static unsigned capture_gate_active;
static void capture_gate_owner_begin(unsigned i,uint64_t now) {
    const struct thread *owner=thread_at(io_owner);
    capture_gates[i].owner=(struct capture_gate_owner){.thread=owner->identity,
        .pid=process_pid(owner->user_context),.syscall=owner->io_syscall,
        .scope_start_us=io_scope_started,.overlap_start_us=now};
    struct capture_gate_counts *c=&capture_gates[i].wait.counts;
    capture_gate_add(c,&c->scopes,1);
}
static void capture_gate_owner_end(unsigned i,uint64_t now) {
    struct capture_gate_owner *o=&capture_gates[i].owner;
    struct capture_gate_wait *w=&capture_gates[i].wait;
    if(!o->thread || !o->scope_start_us || o->scope_start_us>o->overlap_start_us || now<o->overlap_start_us) {
        w->counts.invalid=1;return;
    }
    o->scope_end_us=o->overlap_end_us=now;
    uint64_t us=now-o->overlap_start_us;
    capture_gate_add(&w->counts,&w->counts.owned_us,us);
    if(!w->owner.thread || us>w->owner.overlap_end_us-w->owner.overlap_start_us) {
        /* Sample the exact selected owner while its content observer is still
         * live, before the backend returns to content retirement. This fixed
         * copy cannot allocate, log, yield or affect admission. */
        if(o->syscall==SYS_SYNC)
            sync_timing_gate_snapshot(o->pid,o->scope_start_us,now,&o->sync);
        w->owner=*o;
    }
    *o=(struct capture_gate_owner){0};
}
static void capture_gate_owner_edge(bool begin) {
    if(!capture_gate_active)return;
    uint64_t now=timer_monotonic_us();
    for(unsigned i=0;i<CAPTURE_GATE_ACTIVE;i++)if(capture_gates[i].summary) {
        if(begin)capture_gate_owner_begin(i,now);else capture_gate_owner_end(i,now);
    }
}
static void capture_gate_state(struct thread *t,unsigned phase) {
    if(!capture_gate_active)return;
    for(unsigned i=0;i<CAPTURE_GATE_ACTIVE;i++)if(capture_gates[i].summary && capture_gates[i].identity==t->identity) {
        uint64_t now=timer_monotonic_us();
        struct capture_gate_counts *c=&capture_gates[i].wait.counts;
        capture_gate_phase(c,capture_gates[i].phase,capture_gates[i].phase_at,now);
        if(phase==1) {if(capture_gates[i].phase!=0)c->invalid=1;capture_gate_add(c,&c->blocks,1);}
        if(phase==0 && capture_gates[i].phase!=0) {
            if(capture_gates[i].phase!=2)c->invalid=1;
            capture_gate_add(c,&c->dispatches,1);
        }
        capture_gates[i].phase=phase;capture_gates[i].phase_at=now;
    }
}
static void capture_gate_exclusion(struct thread *t) {
    if(!capture_gate_active)return;
    for(unsigned i=0;i<CAPTURE_GATE_ACTIVE;i++)if(capture_gates[i].summary && capture_gates[i].identity==t->identity) {
        struct capture_gate_counts *c=&capture_gates[i].wait.counts;capture_gate_add(c,&c->exclusions,1);
    }
}
static unsigned capture_gate_start(struct capture_gate_summary *summary) {
    if(!summary)return CAPTURE_GATE_ACTIVE;
    if(!initialized || switching || !timer_reference_ready() || current_thread>=thread_capacity || summary->active) {
        summary->total.invalid=1;return CAPTURE_GATE_ACTIVE;
    }
    for(unsigned i=0;i<CAPTURE_GATE_ACTIVE;i++)if(!capture_gates[i].summary) {
        uint64_t now=timer_monotonic_us();
        capture_gates[i]=(__typeof__(capture_gates[i])){.summary=summary,
            .identity=thread_at(current_thread)->identity,.index=current_thread,
            .phase_at=now,.wait={.start_us=now}};
        summary->active=1;capture_gate_active++;
        if(io_depth)capture_gate_owner_begin(i,now);
        return i;
    }
    summary->total.invalid=1;return CAPTURE_GATE_ACTIVE;
}
static void capture_gate_finish(unsigned i) {
    if(i==CAPTURE_GATE_ACTIVE)return;
    uint64_t now=timer_monotonic_us();
    struct capture_gate_wait *w=&capture_gates[i].wait;
    capture_gate_phase(&w->counts,capture_gates[i].phase,capture_gates[i].phase_at,now);
    w->end_us=now;
    if(io_depth || capture_gates[i].owner.thread || capture_gates[i].identity!=thread_at(current_thread)->identity || capture_gates[i].phase!=0)
        w->counts.invalid=1;
    struct capture_gate_summary *s=capture_gates[i].summary;
    capture_gate_complete(s,w);s->active=0;
    capture_gates[i]=(__typeof__(capture_gates[i])){0};capture_gate_active--;
}
static void yield_to(uint64_t preferred);
static void io_gate_request(struct thread *thread) {
    if(!thread->io_gate_waiting) { thread->io_gate_waiting=true;io_gate_pending++; }
}
static void io_gate_leave(struct thread *thread) {
    if(thread->io_gate_waiting) { thread->io_gate_waiting=false;io_gate_pending--; }
}
/* Register before the next owner can acquire I/O, not only after a selection
 * has already excluded this continuation. This reserves a quiescent turn; it
 * never makes an unsafe thread eligible while ownership is active. */
static void io_ready_request(struct thread *thread) {
    if(io_services_enabled && thread->state==THREAD_READY &&
       (!io_depth || thread!=thread_at(io_owner)) &&
       (thread->user_context ? !thread->io_user_safe : !thread->io_eligible))
        io_gate_request(thread);
}
#ifndef SRVROS_PRO121_COMBINED_VM
static uint64_t preempt_tick_accumulator;
static uint64_t preemption_count;
static uint64_t sampled_ticks;
#define scheduler_samples sampled_ticks
static uint64_t context_switches;
static uint64_t idle_thread=UINT64_MAX;
#endif
static bool s3_parked;

static uint64_t irq_save(void) {
#ifdef SRVROS_SCHEDULER_HOST_TEST
    return scheduler_test_irq_save();
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static void irq_restore(uint64_t flags) {
#ifdef SRVROS_SCHEDULER_HOST_TEST
    scheduler_test_irq_restore(flags);
#else
    if ((flags & (1ull << 9)) != 0) {
        __asm__ volatile ("sti" : : : "memory");
    }
#endif
}

#include "launch_gate_trace.inc"

/* CPU0, IRQs masked. Track completed READY intervals across all workers
 * during workspace observation. First dispatch and idle are not samples.
 * A gate rejection marks overlap only, never the duration of the exclusion. */
struct ready_summary {
    uint64_t count,total,over_4ms,over_16ms,excluded,invalid;
    uint64_t worst,identity,end,worst_excluded;
};
static struct {
    struct ready_summary by_kind[3]; /* reschedule, signal, timeout */
    uint64_t searches,slots,misses;
} runqueue;

static void ready_start(struct thread *t,unsigned kind,uint64_t at) {
    t->ready_kind=kind+1;
    t->ready_at=at;
    t->ready_excluded=false;
}

static void ready_finish(struct thread *t,uint64_t now) {
    if(!t->ready_kind)return;
    struct ready_summary *v=&runqueue.by_kind[t->ready_kind-1];
    t->ready_kind=0;
    if(now<t->ready_at) {v->invalid++;return;}
    uint64_t elapsed=now-t->ready_at;
    v->count++;
    v->total+=elapsed;
    v->excluded+=t->ready_excluded;
    v->over_4ms+=elapsed>4000;
    v->over_16ms+=elapsed>16000;
    if(v->count==1 || elapsed>v->worst) {
        v->worst=elapsed;
        v->identity=t->identity;
        v->end=now;
        v->worst_excluded=t->ready_excluded;
    }
}

bool scheduler_io_observe_reset(void) {
    uint64_t flags=irq_save();
    if(!initialized || switching || io_depth || !timer_reference_ready()) {
        irq_restore(flags);return false;
    }
    io_observed=(__typeof__(io_observed)){.enabled=true};
    io_gates=(__typeof__(io_gates)){0};
    runqueue=(__typeof__(runqueue)){0};
    for(uint64_t i=0;i<thread_capacity;i++)thread_at(i)->ready_kind=0;
    launch_trace_reset();
    irq_restore(flags);return true;
}
static void io_observe_begin(void) {
    if(!io_observed.enabled)return;
    const struct thread *t=thread_at(current_thread);
    struct io_owner_sample *v=&io_observed.active;
    *v=(struct io_owner_sample){.seq=++io_observed.scopes,
        .identity=t->identity,.pid=process_pid(t->user_context),.start=io_service_at};
    const char *name=t->name?t->name:"unknown";
    unsigned i=0;
    for(;i<sizeof(v->name)-1 && name[i];i++) {
        unsigned char c=(unsigned char)name[i];v->name[i]=c>32 && c<127?(char)c:'_';
    }
    v->name[i]=0;
    sync_commit_owner_begin(v->seq,v->identity,v->pid,t->io_syscall,v->start,v->name);
}
/* No retained caller pointers or extra clock reads. A peer turn runs from
 * dispatch until the next real context switch, even across no-op yields. */
static struct {
    bool active,invalid;
    uint64_t since;
    struct scheduler_peer_turn longest;
} peer_watch;

bool scheduler_peer_begin(void) {
    if(!io_depth || io_owner!=current_thread || peer_watch.active || switching)return false;
    peer_watch=(__typeof__(peer_watch)){.active=true};
    return true;
}

static void peer_switch(uint64_t old,uint64_t now) {
    if(old!=io_owner) {
        if(!peer_watch.since || now<peer_watch.since)peer_watch.invalid=true;
        else if(now-peer_watch.since>peer_watch.longest.elapsed_us)
            peer_watch.longest=(struct scheduler_peer_turn){
                thread_at(old)->identity,peer_watch.since,now-peer_watch.since};
    }
    peer_watch.since=now;
}

bool scheduler_peer_end(struct scheduler_peer_turn *out) {
    if(!out || !io_depth || io_owner!=current_thread || !peer_watch.active || switching)return false;
    peer_watch.active=false;
    *out=peer_watch.longest;
    return !peer_watch.invalid;
}

static void io_observe_end(void) {
    peer_watch.active=false;
    if(!io_observed.enabled || !io_observed.active.seq)return;
    struct io_owner_sample *v=&io_observed.active;
    v->end=timer_monotonic_us();
    sync_commit_owner_end(v->seq,v->identity,v->start,v->end);
    if(v->end<v->start)io_observed.invalid++;
    else if(v->end-v->start>=IO_OBSERVE_MIN_US) {
        io_observed.rows[io_observed.long_scopes%IO_OBSERVE_ROWS]=*v;
        io_observed.long_scopes++;
    }
    *v=(struct io_owner_sample){0};
}
void scheduler_print_io_owners(void) {
    struct io_owner_sample rows[IO_OBSERVE_ROWS];
    struct io_gate_sample gates[IO_OBSERVE_ROWS+1];
    uint64_t flags=irq_save();
    if(!io_observed.enabled || io_depth) {irq_restore(flags);return;}
    const __typeof__(runqueue) rq=runqueue;
    uint64_t capacity=thread_capacity;
    uint64_t at=timer_monotonic_us(),scopes=io_observed.scopes,
        total=io_observed.long_scopes,invalid=io_observed.invalid;
    unsigned count=total<IO_OBSERVE_ROWS?(unsigned)total:IO_OBSERVE_ROWS;
    for(unsigned i=0;i<count;i++)rows[i]=io_observed.rows[(total-count+i)%IO_OBSERVE_ROWS];
    unsigned gate_count=io_gates.count;uint64_t gate_total=io_gates.total;
    for(unsigned i=0;i<gate_count;i++)gates[i]=io_gates.rows[i];
    bool exit_retained=false;
    for(unsigned i=0;i<gate_count;i++)if(gates[i].identity==io_gates.exit_worst.identity &&
        gates[i].start==io_gates.exit_worst.start && gates[i].end==io_gates.exit_worst.end)exit_retained=true;
    if(io_gates.exit_worst.end && !exit_retained)gates[gate_count++]=io_gates.exit_worst;
    irq_restore(flags);
    /* No allocation, console output or device operations occur in recording. */
    console_printf("scheduler-scan: version=1 at_us=%u searches=%u slots=%u misses=%u capacity=%u\n",
        at,rq.searches,rq.slots,rq.misses,capacity);
    static const char *const kind[]={"reschedule","signal","timeout"};
    for(unsigned i=0;i<3;i++) {
        const struct ready_summary *v=&rq.by_kind[i];
        console_printf("scheduler-ready: version=1 at_us=%u kind=%s count=%u total_us=%u over_4ms=%u over_16ms=%u excluded=%u invalid=%u max_us=%u thread=%u end_us=%u max_excluded=%u\n",
            at,kind[i],v->count,v->total,v->over_4ms,v->over_16ms,v->excluded,v->invalid,
            v->worst,v->identity,v->end,v->worst_excluded);
    }
    console_printf("io-owner-snapshot: version=1 at_us=%u scopes=%u long_scopes=%u retained=%u overwritten=%u invalid=%u min_us=%u\n",
        at,scopes,total,(uint64_t)count,total-count,invalid,(uint64_t)IO_OBSERVE_MIN_US);
    for(unsigned i=0;i<count;i++) {
        const struct io_owner_sample *v=&rows[i];
        console_printf("io-owner: version=1 snapshot_us=%u seq=%u thread=%u pid=%u name=%s start_us=%u end_us=%u elapsed_us=%u exclusions=%u\n",
            at,v->seq,v->identity,v->pid,v->name,v->start,v->end,v->end-v->start,v->exclusions);
    }
    console_printf("io-gate-snapshot: version=1 at_us=%u total=%u retained=%u min_us=%u\n",at,gate_total,(uint64_t)gate_count,(uint64_t)IO_OBSERVE_MIN_US);
    for(unsigned i=0;i<gate_count;i++) {
        const struct io_gate_sample *v=&gates[i];
        console_printf("io-gate: version=1 snapshot_us=%u pid=%u thread=%u syscall=%u initial_owner_pid=%u initial_owner_thread=%u initial_owner_seq=%u start_us=%u end_us=%u elapsed_us=%u\n",
            at,v->pid,v->identity,v->syscall,v->owner_pid,v->owner_identity,v->owner_seq,v->start,v->end,v->end-v->start);
    }
    console_printf("io-owner-snapshot-end: version=1 at_us=%u retained=%u\n",at,(uint64_t)count);
}

/* Opt-in observations only: never influence eligibility, wakeups or selection. */
static void trace_ready(struct thread *t,uint64_t reason) {
#ifdef SRVROS_PRO121_JITTER
    if(order.active && reason) {
        t->combined_ready=pro121_startup_stamp();
        t->combined_selected=0;
    }
#endif
    capture_gate_state(t,2);
    bool observe=reason && io_observed.enabled;
    if(!observe && !t->trace.active)return;
    uint64_t now=timer_monotonic_us();
    if(observe)ready_start(t,(unsigned)reason,now);
    if(!t->trace.active)return;
    if(now<t->trace.since) {t->trace.out.invalid++;return;}
    if(t->trace.state==1)t->trace.out.blocked_us+=now-t->trace.since;
    else if(t->trace.state!=0) {t->trace.out.invalid++;return;}
    t->trace.state=2;t->trace.since=now;t->trace.reason=reason;
    t->trace.wake_tick=timer_ticks();t->trace.exclusions=0;
    if(reason==1)t->trace.out.signals++;
    if(reason==2) {
        t->trace.out.timeouts++;
        uint64_t late=t->trace.wake_tick>=t->trace.deadline?t->trace.wake_tick-t->trace.deadline:0;
        if(late>t->trace.out.late_ticks)t->trace.out.late_ticks=late;
    }
}
static void trace_run(struct thread *t,uint64_t now) {
    if(!t->trace.active || !t->trace.state)return;
    if(t->trace.state!=2 || now<t->trace.since) {t->trace.out.invalid++;return;}
    uint64_t ready=now-t->trace.since;
    t->trace.out.ready_us+=ready;t->trace.out.dispatches++;
    if(ready>t->trace.out.max_ready_us) {
        t->trace.out.max_ready_us=ready;t->trace.out.wake_us=t->trace.since;
        t->trace.out.run_us=now;t->trace.out.wake_tick=t->trace.wake_tick;
        t->trace.out.deadline_tick=t->trace.deadline;t->trace.out.reason=t->trace.reason;
        t->trace.out.ready_exclusions=t->trace.exclusions;
    }
    t->trace.state=0;t->trace.since=now;t->trace.deadline=0;
}
bool scheduler_trace(unsigned operation,struct srv_sched_trace *out) {
    if(!out || operation>SRV_SCHED_TRACE_END)return false;
    uint64_t flags=irq_save();
    if(!initialized || switching || thread_at(current_thread)->state!=THREAD_RUNNING) {
        irq_restore(flags);return false;
    }
    struct thread *t=thread_at(current_thread);
    if(operation==SRV_SCHED_TRACE_BEGIN) {
        if(t->trace.active) {irq_restore(flags);return false;}
        t->trace.out=(struct srv_sched_trace){.version=SRV_SCHED_TRACE_VERSION,
            .start_us=timer_monotonic_us(),.start_tick=timer_ticks()};
        t->trace.active=1;t->trace.state=0;t->trace.since=t->trace.out.start_us;
        t->trace.deadline=t->trace.wake_tick=t->trace.reason=t->trace.exclusions=0;
    } else {
        if(!t->trace.active) {irq_restore(flags);return false;}
        if(t->trace.state)t->trace.out.invalid++;
        t->trace.out.end_us=timer_monotonic_us();t->trace.out.end_tick=timer_ticks();
        if(t->trace.out.end_us<t->trace.out.start_us || t->trace.out.end_tick<t->trace.out.start_tick)
            t->trace.out.invalid++;
        t->trace.active=0;
    }
    *out=t->trace.out;irq_restore(flags);return true;
}

static void account_current_at(uint64_t now) {
    struct thread *thread=thread_at(current_thread);
    if(thread->user_context && now>=thread->account_at)
        process_account_cpu(thread->user_context,thread->user_thread_context,
            thread->account_user,now-thread->account_at);
    thread->account_at=now;
}
void scheduler_account_now(void) {
    uint64_t flags=irq_save();
    if(initialized) account_current_at(timer_monotonic_us());
    irq_restore(flags);
}
static void account_transition(bool user) {
    uint64_t flags=irq_save();
    if(initialized) {
        account_current_at(timer_monotonic_us());
        thread_at(current_thread)->account_user=user;
    }
    irq_restore(flags);
}
void scheduler_account_kernel_enter(void) { account_transition(false); }

static uint64_t thread_kernel_stack_top(const struct thread *thread) {
    if (thread->kernel_stack_top != 0) {
        return thread->kernel_stack_top;
    }
    if (thread->stack != NULL) {
        return ((uint64_t)thread->stack + SCHEDULER_STACK_SIZE) & ~0xfull;
    }
    return gdt_default_kernel_stack_top();
}

static uint64_t thread_address_space(const struct thread *thread) {
    if (thread->address_space != 0) {
        return thread->address_space;
    }
    return vmm_kernel_address_space();
}

static bool thread_root_valid(const struct thread *t) {
    if (!t->address_space || t->address_space==vmm_kernel_address_space())
        return !t->root_generation;
    return vmm_root_pinned(t->address_space,t->root_generation);
}

static struct scope_owner *scope_binding(uint64_t caller,uint64_t kernel,uint64_t *generation) {
    if (switching || current_thread>=thread_capacity) return NULL;
    struct thread *t=thread_at(current_thread);
    if (caller!=kernel) {
        if (!initialized || !caller || t->address_space!=caller || !t->root_generation ||
            !thread_root_valid(t)) return NULL;
        *generation=t->root_generation;
    }
    return &t->temporary;
}
#define scope_irq_save irq_save
#define scope_irq_restore irq_restore
#include "root_scope.inc"
#undef scope_irq_save
#undef scope_irq_restore

static void release_thread_root(struct thread *t) {
    /* A cancelled continuation will never run its stack cleanup. Never
     * dereference the discarded stack or unpin another thread's root. */
    if (t->temporary.top && t->state!=THREAD_DEAD) __builtin_trap();
    while (t->temporary.pins) {
        if (!vmm_root_unpin(t->address_space,t->root_generation)) __builtin_trap();
        t->temporary.pins--;
    }
    t->temporary.top=NULL;
    if (t->root_generation && !vmm_root_unpin(t->address_space,t->root_generation))
        __builtin_trap();
    t->root_generation=t->resume_generation=0;
    t->address_space=t->resume_address_space=0;
}

/* IF stays clear until the context switch. Only the permanent kernel
 * root or this thread's pinned user root can be saved and restored. */
static bool admit_switch(struct thread *old,struct thread *next,uint64_t current) {
    uint64_t kernel=vmm_kernel_address_space();
    uint64_t dest=next->resume_address_space ? next->resume_address_space : thread_address_space(next);
    uint64_t generation=next->resume_address_space ? next->resume_generation : next->root_generation;
    if (!thread_root_valid(old) || !thread_root_valid(next) ||
        (current!=kernel && current!=old->address_space) ||
        (dest!=kernel && (dest!=next->address_space || generation!=next->root_generation)))
        return false;
#ifdef SRVROS_PRO121_SCHEDULE_VM
    extern bool window_select(uint64_t,uint64_t);
    if (!window_select(next->identity,dest)) return false;
#endif
    return vmm_switch_pinned(dest,generation);
}

static uint64_t read_fs_base(void) {
#ifdef SRVROS_SCHEDULER_HOST_TEST
    return scheduler_test_read_fs();
#else
    uint32_t low;
    uint32_t high;
    __asm__ volatile ("rdmsr" : "=a"(low), "=d"(high) : "c"(0xC0000100u));
    return ((uint64_t)high << 32) | low;
#endif
}

static void write_fs_base(uint64_t value) {
#ifdef SRVROS_SCHEDULER_HOST_TEST
    scheduler_test_write_fs(value);
#else
    uint32_t low = (uint32_t)value;
    uint32_t high = (uint32_t)(value >> 32);
    __asm__ volatile ("wrmsr" : : "c"(0xC0000100u), "a"(low), "d"(high) : "memory");
#endif
}

static struct fpu_state *thread_user_fpu(struct thread *thread) {
    if (thread == NULL || thread->user_context == NULL) {
        return NULL;
    }
    return thread->user_fpu;
}

static bool io_thread_allowed(uint64_t index) {
    struct thread *thread = thread_at(index);
    bool allowed=io_depth == 0 || index == io_owner ||
        (thread->user_context != NULL && thread->io_user_safe &&
         thread->user_context != (io_private_image?io_private_image:thread_at(io_owner)->user_context)) ||
        (thread->user_context == NULL && thread->io_eligible != NULL &&
         thread->io_eligible(thread->arg));
    /* Fresh process threads and post-exit kernel continuations have no syscall
     * waiter. Remember their actual READY exclusion too; otherwise a continuous
     * writer can reacquire the gate before their first/last kernel turn. */
    if(!allowed && thread->state==THREAD_READY) {
        io_gate_request(thread);
        capture_gate_exclusion(thread);
        if(thread->ready_kind)thread->ready_excluded=true;
        if(io_observed.enabled && io_observed.active.seq)io_observed.active.exclusions++;
        if(thread->trace.active) {thread->trace.out.exclusions++;thread->trace.exclusions++;}
    }
    return allowed;
}

void scheduler_enable_io_services(void) {
    uint64_t flags = irq_save();
    io_services_enabled = initialized;
    irq_restore(flags);
}

bool scheduler_io_active(void) { return io_depth != 0; }
bool scheduler_io_busy(void) { return io_depth != 0 && io_owner != current_thread; }
bool scheduler_io_process_independent(void *process) {
    if(!initialized || !io_services_enabled || switching || !process || thread_capacity>4096 ||
       current_thread>=thread_capacity || (io_depth && io_owner>=thread_capacity))return false;
    struct thread *caller=thread_at(current_thread);
    if(caller->state!=THREAD_RUNNING || caller->user_context!=process || caller->user_thread_context ||
       !caller->io_user_safe || vmm_current_address_space()!=thread_address_space(caller))return false;
    if(io_depth && (io_owner==current_thread || io_private_image==process ||
                   thread_at(io_owner)->user_context==process))return false;
    for(uint64_t i=0;i<thread_capacity;i++)if(i!=current_thread) {
        struct thread *t=thread_at(i);
        if(t->state!=THREAD_UNUSED && t->state!=THREAD_DEAD && t->user_context==process)return false;
    }
    return true;
}

/* This proof is only for bounded, IRQ-masked, callback-free memory retirement
 * on CPU0. It grants no service/yield window and never changes a foreign gate.
 * A helper may run while the main dispatcher is parked in an audited safe
 * entry; a sibling's unsafe continuation or same-process gate must refuse. */
bool scheduler_io_process_helper_memory(void *process,struct scheduler_wait_queue *parked) {
    if(!initialized || !io_services_enabled || switching || !process || !parked || thread_capacity>4096 ||
       current_thread>=thread_capacity || (io_depth && io_owner>=thread_capacity))return false;
    struct thread *caller=thread_at(current_thread);
    if(caller->state!=THREAD_RUNNING || caller->user_context!=process || !caller->user_thread_context ||
       !caller->io_user_safe || vmm_current_address_space()!=thread_address_space(caller))return false;
    if(io_depth && (io_owner==current_thread || io_private_image==process ||
                   thread_at(io_owner)->user_context==process))return false;
    for(uint64_t i=0;i<thread_capacity;i++)if(i!=current_thread) {
        struct thread *t=thread_at(i);
        if(t->state==THREAD_UNUSED || t->state==THREAD_DEAD || t->user_context!=process)continue;
        if((t->state!=THREAD_BLOCKED && t->state!=THREAD_READY) ||
           t->memory_park_queue!=parked || !t->io_user_safe ||
           thread_address_space(t)!=thread_address_space(caller))return false;
    }
    return true;
}

/* Only for IF0, callback-free private child construction or checked final
 * retirement. Other same-image continuations must be audited safe or parked
 * inside the ordinary I/O admission wait, before resuming mutable work. The
 * exact park marker is cleared on dispatch. None may run during the operation. This never grants a service window. */
uint64_t scheduler_io_process_atomic_reason(void *process) {
    if(!initialized || !io_services_enabled || switching || !process || thread_capacity>4096 ||
       current_thread>=thread_capacity)return LAUNCH_ATOMIC_STATE;
    if(!io_depth || io_owner>=thread_capacity || io_owner==current_thread)return LAUNCH_ATOMIC_NO_FOREIGN;
    if(io_private_image==process || thread_at(io_owner)->user_context==process)return LAUNCH_ATOMIC_SAME_IMAGE;
    struct thread *caller=thread_at(current_thread);
    if(caller->state!=THREAD_RUNNING || caller->user_context!=process || !caller->io_user_safe)return LAUNCH_ATOMIC_CALLER;
    if(vmm_current_address_space()!=thread_address_space(caller))return LAUNCH_ATOMIC_ROOT;
    for(uint64_t i=0;i<thread_capacity;i++)if(i!=current_thread) {
        struct thread *t=thread_at(i);
        if(t->state==THREAD_UNUSED || t->state==THREAD_DEAD || t->user_context!=process)continue;
        bool parked=t->memory_park_queue==&io_waiters;
        if((t->state!=THREAD_READY && t->state!=THREAD_BLOCKED) || (!t->io_user_safe && !parked))return LAUNCH_ATOMIC_SIBLING;
        if(thread_address_space(t)!=thread_address_space(caller))return LAUNCH_ATOMIC_SIBLING_ROOT;
    }
    return LAUNCH_ATOMIC_OK;
}
bool scheduler_io_process_atomic(void *process) {
    return scheduler_io_process_atomic_reason(process)==LAUNCH_ATOMIC_OK;
}

void scheduler_io_request_turn(void) {
    uint64_t flags=irq_save();
    if(initialized && io_services_enabled && !switching && scheduler_io_busy() &&
       thread_at(current_thread)->state==THREAD_RUNNING)
        io_gate_request(thread_at(current_thread));
    irq_restore(flags);
}

bool scheduler_io_process_retired(void *process) {
    if(!initialized || !io_services_enabled || switching || !process || thread_capacity>4096 ||
       (io_depth && (io_owner>=thread_capacity || io_private_image==process || thread_at(io_owner)->user_context==process)))return false;
    for(uint64_t i=0;i<thread_capacity;i++) {
        struct thread *t=thread_at(i);
        if(t->state!=THREAD_UNUSED && t->state!=THREAD_DEAD && t->user_context==process)return false;
    }
    return true;
}

bool scheduler_io_begin(void) {
    if (!initialized || !io_services_enabled || switching) return false;
    if (io_depth != 0 && io_owner != current_thread) return false;
    if (io_depth++ == 0) {
        io_owner = current_thread;io_private_image=NULL;
        io_service_at=timer_monotonic_us();io_scope_started=io_service_at;latency_owner_begin();
        capture_gate_owner_edge(true);
        io_observe_begin();
    }
#ifdef SRVROS_PRO121_JITTER
    if(order.active && io_depth==1) {
        combined.scopes++;
        if(thread_at(current_thread)->io_syscall==SYS_OPEN_MODE)
            thread_at(current_thread)->combined_acquired=pro121_startup_stamp();
    }
    startup_edge(START_ACQUIRE,current_thread);
#endif
    return true;
}

bool scheduler_io_begin_process_image(void *image) {
    if(!initialized || !io_services_enabled || switching || io_depth || !image ||
       !thread_at(current_thread)->user_context || image==thread_at(current_thread)->user_context ||
       thread_at(current_thread)->state!=THREAD_RUNNING ||
       vmm_current_address_space()!=thread_address_space(thread_at(current_thread)))return false;
    for(uint64_t i=0;i<thread_capacity;i++) {
        struct thread *t=thread_at(i);
        if(t->state!=THREAD_UNUSED && t->state!=THREAD_DEAD && t->user_context==image)return false;
    }
    if(!scheduler_io_begin())return false;
    io_private_image=image;return true;
}

void scheduler_io_end(void) {
    if (!io_depth || io_owner != current_thread) return;
    --io_depth;
#ifdef SRVROS_PRO121_JITTER
    if(order.active && !io_depth)combined_release();
    startup_edge(START_RELEASE,current_thread);
#endif
    if (!io_depth) {
        capture_gate_owner_edge(false);
        io_observe_end();
        io_private_image=NULL;latency_owner_end(); scheduler_wake_all(&io_waiters);
#ifdef SRVROS_PRO121_JITTER
        startup_handoff(false);
#endif
    }
}

void scheduler_io_syscall(uint64_t number) {
    uint64_t flags=irq_save();
    if(initialized) {
        thread_at(current_thread)->io_syscall=number;
#ifdef SRVROS_PRO121_JITTER
        if(order.active && (number==SYS_OPEN_MODE || number==SYS_OPEN)) {
            struct thread *t=thread_at(current_thread);
            t->order_open_at=pro121_startup_stamp();
            t->open_ready=t->combined_ready;
            t->open_selected=t->combined_selected;
        }
#endif
        if(launch_trace_configured)thread_at(current_thread)->launch_context=(struct launch_gate_context){0};
    }
    irq_restore(flags);
}
void scheduler_io_set_user_safe(bool safe) {
    uint64_t flags=irq_save();
    if (initialized) thread_at(current_thread)->io_user_safe=safe;
    irq_restore(flags);
}

#ifdef SRVROS_SCHEDULER_HOST_TEST
/* Test fixture for read-only RFLAGS observation; irq_save/restore unchanged. */
static uint64_t scheduler_test_rflags;
#endif
/* This is the copied fixed-metadata classifier for one IRQ-masked raw write
 * entry, not permission to execute a mutable or yielding continuation. IDT has
 * not yet restored io_user_safe; the actual append helper rechecks the existing
 * stronger mutation predicate after entry admission. */
bool scheduler_io_entry_process_independent(void *process) {
    uint64_t flags;
#ifdef SRVROS_SCHEDULER_HOST_TEST
    flags=scheduler_test_rflags;
#else
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags) : : "memory");
#endif
    if((flags & (1ull<<9)) || !initialized || !io_services_enabled || switching || !process ||
       thread_capacity>4096 || current_thread>=thread_capacity || (io_depth && io_owner>=thread_capacity))return false;
    const struct thread *caller=thread_at(current_thread);
    if(caller->state!=THREAD_RUNNING || caller->user_context!=process || caller->user_thread_context ||
       caller->account_user || caller->io_syscall!=SYS_WRITE ||
       vmm_current_address_space()!=thread_address_space(caller))return false;
    if(io_depth && (io_owner==current_thread || io_private_image==process ||
                   thread_at(io_owner)->user_context==process))return false;
    for(uint64_t i=0;i<thread_capacity;i++)if(i!=current_thread) {
        const struct thread *t=thread_at(i);
        if(t->state!=THREAD_UNUSED && t->state!=THREAD_DEAD && t->user_context==process)return false;
    }
    return true;
}

static bool valid_user_worker_stack_extent(uint64_t physical,uint64_t base);
static uint64_t worker_stack_view(uint64_t physical,const void *backing);

bool scheduler_observe_user_return(struct scheduler_user_return_observation *out) {
    uint64_t flags;
#ifdef SRVROS_SCHEDULER_HOST_TEST
    flags=scheduler_test_rflags;
#else
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags) : : "memory");
#endif
    /* The scheduler is CPU0-only. This is not an SMP synchronization proof. */
    if (!out || (flags & (1ull << 9)) || !initialized || switching ||
        current_thread >= thread_capacity || io_depth) return false;
    const struct thread *thread=thread_at(current_thread);
    if (thread->state != THREAD_RUNNING || !thread->identity || !thread->user_context || !thread->image_generation ||
        !thread->address_space || thread->address_space != vmm_current_address_space() ||
        thread->io_user_safe || thread->account_user || !thread->user_fpu) return false;
    *out=(struct scheduler_user_return_observation){
        .thread_identity=thread->identity,
        .process=thread->user_context,
        .user_thread=thread->user_thread_context,
        .address_space=thread->address_space,.image_generation=thread->image_generation,
        .user_fpu=thread->user_fpu,
        .kernel_fpu=(struct fpu_state *)&thread->kernel_fpu,
        .user_fs_base=thread->user_fs_base,
        .kernel_stack_top=thread->kernel_stack_top ? thread->kernel_stack_top :
            (thread->stack ? ((uint64_t)thread->stack+SCHEDULER_STACK_SIZE)&~0xfull : 0),
    };
    return true;
}

bool scheduler_observe_user_entry(struct scheduler_user_return_observation *out) {
    uint64_t flags;
#ifdef SRVROS_SCHEDULER_HOST_TEST
    flags=scheduler_test_rflags;
#else
    __asm__ volatile ("pushfq; popq %0" : "=r"(flags) : : "memory");
#endif
    if (!out || (flags & (1ull<<9)) || !initialized || switching || current_thread>=thread_capacity)
        return false;
    const struct thread *thread=thread_at(current_thread);
    uint64_t root=thread->address_space;
    if (thread->state!=THREAD_RUNNING || !thread->identity || !thread->user_context || !thread->image_generation ||
        !root || (root & ~0x000ffffffffff000ull) || root==vmm_kernel_address_space() ||
        root!=vmm_current_address_space() || !thread->user_fpu) return false;
    *out=(struct scheduler_user_return_observation){
        .thread_identity=thread->identity,.process=thread->user_context,.user_thread=thread->user_thread_context,
        .address_space=root,.image_generation=thread->image_generation,.user_fpu=thread->user_fpu,
        .kernel_fpu=(struct fpu_state *)&thread->kernel_fpu,.user_fs_base=thread->user_fs_base,
        .kernel_stack_top=thread->kernel_stack_top ? thread->kernel_stack_top :
            (thread->stack ? ((uint64_t)thread->stack+SCHEDULER_STACK_SIZE)&~0xfull : 0),
    };
    return true;
}

bool scheduler_observe_user_worker_stack(struct scheduler_user_worker_stack *out) {
    struct scheduler_user_return_observation observation;
    if (!out || !scheduler_observe_user_return(&observation) || !observation.user_thread) return false;
    const struct thread *thread=thread_at(current_thread);
    if (thread->kernel_stack_top || !thread->stack ||
        !valid_user_worker_stack_extent(thread->stack_physical,worker_stack_view(thread->stack_physical,thread->stack)) ||
        thread->stack!=pmm_phys_to_virt(thread->stack_physical) ||
        observation.kernel_stack_top!=(uint64_t)thread->stack+SCHEDULER_STACK_SIZE) return false;
    *out=(struct scheduler_user_worker_stack){observation.thread_identity,(uint64_t)thread->stack,
        thread->stack_physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE,observation.kernel_stack_top};
    return true;
}

void scheduler_user_enter(void) { account_transition(true);scheduler_io_set_user_safe(true); }

static bool io_available(void *arg) {
    (void)arg;
    return io_depth == 0 || io_owner == current_thread;
}

/* Gate before inspecting/mutating filesystem, descriptor or process state.
 * Waiting preserves the syscall's arguments and does not turn contention into
 * an I/O error. Nested owner operations retain their existing scope. */
void scheduler_io_wait_observed(struct capture_gate_summary *summary) {
    uint64_t flags=irq_save();
    unsigned observed=capture_gate_start(summary);
    struct io_gate_sample sample={0};struct launch_gate_context context={0};
    bool observe=io_observed.enabled && !io_available(NULL);
    if(observe) {
        const struct thread *caller=thread_at(current_thread),*owner=thread_at(io_owner);
        context=caller->launch_context;
        sample=(struct io_gate_sample){.pid=process_pid(caller->user_context),.identity=caller->identity,
            .syscall=caller->io_syscall,.owner_pid=process_pid(owner->user_context),
            .owner_identity=owner->identity,.owner_seq=io_observed.active.seq,.start=timer_monotonic_us()};
    }
    while (!io_available(NULL)) {
        struct thread *thread=thread_at(current_thread);
        io_gate_request(thread);
        if (!scheduler_wait(&io_waiters,io_available,NULL)) scheduler_yield();
    }
    io_gate_leave(thread_at(current_thread));
    if(observe){sample.end=timer_monotonic_us();io_gate_record(sample);launch_trace_gate(sample,context);}
    capture_gate_finish(observed);
    irq_restore(flags);
}

void scheduler_io_wait(void) { scheduler_io_wait_observed(NULL); }

bool scheduler_io_private_append_wait(void *process,scheduler_wait_condition_fn ready,void *arg) {
    uint64_t flags=irq_save();
    /* Retain the stronger mutation proof, including CR3, sole-main and foreign
     * owner/image exclusion. The caller revalidates its lease after every wake. */
    if(!ready || !scheduler_io_process_independent(process) ||
       thread_at(current_thread)->io_syscall!=SYS_WRITE || !scheduler_io_busy()) {
        irq_restore(flags);return false;
    }
    /* Also retain the ordinary quiescent-turn reservation. If no new suffix
     * opens, a recurring foreign writer must not starve gated fallback. */
    io_gate_request(thread_at(current_thread));
    if(!scheduler_wait(&io_waiters,ready,arg))scheduler_yield();
    io_gate_leave(thread_at(current_thread));
    irq_restore(flags);return true;
}
void scheduler_io_private_append_progress(void) {
    uint64_t flags=irq_save();
    /* This is a notification, not an eligibility grant. Ordinary queued
     * continuations remain excluded until the real owner fully unwinds. */
    scheduler_wake_all(&io_waiters);irq_restore(flags);
}

void scheduler_io_handoff(void) {
    uint64_t flags=irq_save();
#ifdef SRVROS_PRO121_JITTER
    struct handoff_row *observed=startup_handoff(true);
#endif
    if(initialized && io_services_enabled && !switching && !io_depth && io_gate_pending &&
       thread_at(current_thread)->state==THREAD_RUNNING && thread_at(current_thread)->io_user_safe) {
        /* Includes awakened waiters, READY kernel entries excluded by the gate,
         * and nonblocking reap retries. Prefer them only at this fully unwound
         * boundary, never during ordinary GUI/audio service turns. */
        /* Resume after the last admitted waiter, not after this writer.
         * A nearby recurring nohang waiter must not win every gap ahead of
         * a farther startup/exit continuation. Admission remains quiescent. */
        for(uint64_t n=1;n<=thread_capacity;n++) {
            uint64_t i=(io_gate_cursor+n)%thread_capacity;
            if(thread_at(i)->io_gate_waiting && thread_at(i)->state==THREAD_READY) {
#ifdef SRVROS_PRO121_JITTER
                if(observed)observed->target=startup_role(thread_at(i)->identity);
#endif
                yield_to(i);break;
            }
        }
    }
    irq_restore(flags);
}

#ifdef SRVROS_PRO121_JITTER
/* Relative return-site fingerprint only. The host checks all direct call
 * instructions in the pinned ELF for collisions and unsupported jumps. */
static unsigned io_site(void *return_pc) {
    uint32_t x=(uint32_t)((uintptr_t)return_pc-(uintptr_t)scheduler_io_yield);
    x^=x>>16;
    return 1+((x*2654435761u)>>12);
}
static bool observed_io_yield(unsigned tag);
__attribute__((noinline)) bool scheduler_io_yield(void) {
    return observed_io_yield(io_site(__builtin_return_address(0)));
}
static bool observed_io_yield(unsigned tag) {
#else
bool scheduler_io_yield(void) {
#endif
    if (io_depth == 0 || io_owner != current_thread ||
        vmm_current_address_space() != thread_address_space(thread_at(current_thread))) return false;
    io_service_at=timer_monotonic_us();
    /* The caller restored its scheduler-recorded address space before entry.
     * Service IRQs even when there is no other eligible runnable thread. */
#ifndef SRVROS_SCHEDULER_HOST_TEST
#ifdef SRVROS_PRO121_JITTER
    unsigned graphics=window_yield(tag);
    struct yield_mark mark=pro121_yield_begin();
#endif
    __asm__ volatile ("sti; nop" : : : "memory");
    scheduler_yield();
    __asm__ volatile ("cli" : : : "memory");
#ifdef SRVROS_PRO121_JITTER
    pro121_yield_end(mark,tag,graphics);
    window_resume(tag);
    window_begin(graphics);
#endif
#endif
    return true;
}

struct io_completion_wait {
    scheduler_wait_condition_fn condition;
    void *arg;
    uint64_t deadline;
};
static bool io_completion_ready(void *arg) {
    struct io_completion_wait *wait=arg;
    return wait->condition(wait->arg) || timer_ticks()>=wait->deadline;
}
bool scheduler_io_wait_timeout(struct scheduler_wait_queue *queue,
    scheduler_wait_condition_fn condition,void *arg,uint64_t deadline_ticks) {
    uint64_t now=timer_ticks();
    if(!initialized || !io_services_enabled || switching || !queue || !condition ||
       !io_depth || io_owner!=current_thread || !now || !timer_reference_ready() ||
       deadline_ticks<=now || deadline_ticks-now>1 ||
       vmm_current_address_space()!=thread_address_space(thread_at(current_thread))) return false;
    io_service_at=timer_monotonic_us();
#ifndef SRVROS_SCHEDULER_HOST_TEST
    __asm__ volatile("sti":::"memory");
#endif
    struct io_completion_wait wait={condition,arg,deadline_ticks};
    bool waited=scheduler_wait_timeout(queue,io_completion_ready,&wait,deadline_ticks);
#ifndef SRVROS_SCHEDULER_HOST_TEST
    __asm__ volatile("cli":::"memory");
#endif
    return waited;
}

/* Per-owner budget spans commands: a sequence of individually fast transfers
 * must not avoid service windows by restarting a timer on every transfer. */
#ifdef SRVROS_PRO121_JITTER
__attribute__((noinline))
#endif
void scheduler_io_checkpoint(void) {
#ifdef SRVROS_PRO121_JITTER
    unsigned frame=thread_at(current_thread)->combined_frame;
    if(frame)combined.frames[frame-1].points++;
    window_checkpoint();
#ifdef SRVROS_PRO121_FB250
    struct pro121_slice *f=frame ? &combined.frames[frame-1].slice : NULL;
#ifdef SRVROS_PRO121_SURFACE250
    if(!frame)f=surface_checkpoint(thread_at(current_thread));
#endif
    if(f && f->active && io_depth==1 && io_owner==current_thread) {
        uint64_t elapsed=timer_monotonic_us()-f->since;
        f->checks++;
        if(elapsed>=250) {
            if(!observed_io_yield(io_site(__builtin_return_address(0)))) {
                combined.invalid++;
                return;
            }
            /* Exclude other threads' runtime from the next copy interval.
             * The ordinary per-owner clock remains managed by I/O yield. */
            f->since=timer_monotonic_us();
            if(!f->yields || elapsed<f->minimum)f->minimum=elapsed;
            f->yields++;
        }
        if(elapsed>f->maximum)f->maximum=elapsed;
        return;
    }
#endif
#endif
    if(io_depth && io_owner==current_thread && timer_monotonic_us()-io_service_at>=4000)
#ifdef SRVROS_PRO121_JITTER
        (void)observed_io_yield(io_site(__builtin_return_address(0)));
#else
        (void)scheduler_io_yield();
#endif
}

static bool has_ready_thread_except(uint64_t skipped_index) {
    for (uint64_t i = 0; i < thread_capacity; i++) {
        /* A retired service may already have released its callback context. */
        if (i != skipped_index &&
            (thread_at(i)->state == THREAD_READY || thread_at(i)->state == THREAD_RUNNING) &&
            io_thread_allowed(i)) {
            return true;
        }
    }
    return false;
}

static void scheduler_trampoline(void) {
    switching = false;
#ifndef SRVROS_PRO121_SCHEDULE_VM
    __asm__ volatile ("sti" : : : "memory");
#endif
    struct thread *thread = thread_at(current_thread);
    thread->entry(thread->arg);
    io_gate_leave(thread);
    thread->state = THREAD_DEAD;

    for (;;) {
        scheduler_yield();
    }
}

void scheduler_init(void) {
    for (uint64_t i = 0; i < thread_capacity; i++) {
        thread_at(i)->state = THREAD_UNUSED;
        thread_at(i)->io_gate_waiting=false;
    }
#ifdef SRVROS_PRO121_COMBINED_VM
    /* I/O services stay on the bootstrap processor. */
    if (!guest_cpu())
#endif
    {
        io_gate_pending=io_gate_cursor=0;
        io_private_image=NULL;
    }

    current_thread = 0;
    thread_at(0)->state = THREAD_RUNNING;
    thread_at(0)->name = "bootstrap";
    uint64_t first = 1;
#ifdef SRVROS_PRO121_COMBINED_VM
    first |= (uint64_t)guest_cpu()<<63;
#endif
    thread_at(0)->identity = first;
    next_identity = first+1;
    fpu_init_state(&thread_at(0)->kernel_fpu);
    fpu_set_current_kernel_state(&thread_at(0)->kernel_fpu);
    initialized = true;
    console_write("scheduler: timer-preemptive kernel threads ready\n");
}

/* Context switch jumps into the C trampoline rather than calling it. Provide
 * the return-address slot required by SysV AMD64: RSP is 8 mod 16 at entry. */
static uint64_t initial_thread_stack(uint64_t top) {
    uint64_t rsp=(top & ~0xfull)-8;
    *(uint64_t *)rsp=0; /* The trampoline must never return. */
    return rsp;
}

/* Validate the PMM-owned direct-map extent without rounding or repairing it. */
static bool valid_user_worker_stack_extent(uint64_t physical,uint64_t base) {
    const uint64_t physical_mask=0x000ffffffffff000ull;
    if(!physical || (physical & ~physical_mask) ||
       physical > physical_mask-(SCHEDULER_STACK_SIZE-PMM_FRAME_SIZE) ||
       !base || (base & (PMM_FRAME_SIZE-1)) ||
       base > UINT64_MAX-SCHEDULER_STACK_SIZE) return false;
    uint64_t end=base+SCHEDULER_STACK_SIZE;
    return (base >> 47)==0x1ffff && (end >> 47)==0x1ffff && !(end & 15);
}

static uint64_t worker_stack_view(uint64_t physical,const void *backing) {
#ifdef SRVROS_SCHEDULER_HOST_TEST
    return scheduler_test_stack_address(physical,backing);
#else
    (void)physical;return (uint64_t)backing;
#endif
}

static bool spawn_thread(const char *name, scheduler_thread_fn entry, void *arg,
    scheduler_wait_condition_fn io_eligible,bool user,struct fpu_state *user_fpu,uint64_t user_fs_base,uint64_t generation,uint64_t prepared) {
    if (!initialized || entry == NULL) {
        return false;
    }

    uint64_t flags=irq_save();
    if(current_thread>=thread_capacity || switching) {irq_restore(flags);return false;}
    struct thread *parent=thread_at(current_thread);
    struct process_user_binding image={0};
    if(prepared && (!scheduler_io_process_atomic(parent->user_context) || !arg ||
       !process_admit_prepared_child(parent->user_context,arg,generation,prepared,&image) ||
       !image.new_worker_allowed || !image.kernel_stack_top || !vmm_prepare_user_kernel_mappings(prepared))) {irq_restore(flags);return false;}
    if(prepared) {
        if(io_private_image==arg || thread_at(io_owner)->user_context==arg) {irq_restore(flags);return false;}
        for(uint64_t n=0;n<thread_capacity;n++) {
            struct thread *t=thread_at(n);
            if(t->state!=THREAD_UNUSED && t->state!=THREAD_DEAD && t->user_context==arg) {irq_restore(flags);return false;}
        }
    }
    if(user) {
        struct process_user_binding binding,parent_binding;
        if(!arg || !user_fpu || !generation || parent->state!=THREAD_RUNNING || !parent->identity ||
           !parent->user_context || generation!=parent->image_generation || !parent->address_space ||
           vmm_current_address_space()!=parent->address_space ||
           !process_resolve_user_binding(parent->user_context,parent->user_thread_context,generation,parent->address_space,&parent_binding) ||
           parent_binding.user_fpu!=parent->user_fpu || parent_binding.fs_base!=parent->user_fs_base ||
           (parent->user_thread_context ?
             (parent_binding.kernel_stack_top || parent->kernel_stack_top || !parent->stack ||
              !valid_user_worker_stack_extent(parent->stack_physical,worker_stack_view(parent->stack_physical,parent->stack)) ||
              parent->stack!=pmm_phys_to_virt(parent->stack_physical)) :
             (!parent_binding.kernel_stack_top || parent_binding.kernel_stack_top!=parent->kernel_stack_top)) ||
           !process_admit_user_worker(parent->user_context,arg,generation,parent->address_space,&binding) ||
           !binding.new_worker_allowed || binding.user_fpu!=user_fpu || binding.fs_base!=user_fs_base || binding.kernel_stack_top ||
           !vmm_prepare_user_kernel_mappings(parent->address_space)) {
            irq_restore(flags);return false;
        }
    }
    if(next_identity==UINT64_MAX) { irq_restore(flags);return false; }
    uint64_t i;
    for(i=1;i<thread_capacity;i++)
        if(i!=current_thread && (thread_at(i)->state==THREAD_UNUSED || thread_at(i)->state==THREAD_DEAD))break;
    bool grow=i==thread_capacity;
    if(grow && thread_capacity==SCHEDULER_MAX_THREADS) { irq_restore(flags);return false; }
    struct thread *slot=grow?NULL:thread_at(i);
    if(slot && slot->stack_physical) {
        fpu_invalidate_user_trap(&slot->kernel_fpu);
        pmm_free_frame_range(slot->stack_physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE);
        thread_storage_bytes-=SCHEDULER_STACK_SIZE;
        slot->stack_physical=0;slot->stack=NULL;
    }
    uint64_t metadata=grow?SCHEDULER_CHUNK_FRAMES*PMM_FRAME_SIZE:0;
    uint64_t needed=SCHEDULER_STACK_SIZE+metadata;
    if(thread_storage_bytes>thread_storage_budget || needed>thread_storage_budget-thread_storage_bytes) {
        irq_restore(flags);return false;
    }
    uint64_t physical=pmm_alloc_frames_above_tagged(SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE,
        SCHEDULER_STACK_MIN_PHYSICAL,PMM_FRAME_KERNEL_STACK);
    if(!physical) { irq_restore(flags);return false; }
    uint8_t *stack=pmm_phys_to_virt(physical);
    /* Host fixtures retain a real writable buffer, but use a synthetic HHDM
     * address solely to exercise the same production numeric validation. */
    uint64_t stack_view=worker_stack_view(physical,stack);
    if(!stack || (user && !valid_user_worker_stack_extent(physical,stack_view)) ||
       (!user && ((physical & (PMM_FRAME_SIZE-1)) ||
                   (uint64_t)stack > UINT64_MAX-SCHEDULER_STACK_SIZE))) {
        pmm_free_frame_range(physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE);
        irq_restore(flags);return false;
    }
    uint64_t root=user ? parent->address_space : prepared;
    uint64_t root_generation=0;
    if (root) {
        root_generation=user ? parent->root_generation : vmm_root_generation(root);
        if (!vmm_root_pin(root,root_generation)) {
            pmm_free_frame_range(physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE);
            irq_restore(flags);return false;
        }
    }
    struct thread *chunk=NULL;
    if(grow) {
        uint64_t record_physical=pmm_alloc_frames_above_tagged(SCHEDULER_CHUNK_FRAMES,
            SCHEDULER_STACK_MIN_PHYSICAL,PMM_FRAME_GENERAL);
        if(!record_physical) {
            if (root && !vmm_root_unpin(root,root_generation)) __builtin_trap();
            pmm_free_frame_range(physical,SCHEDULER_STACK_SIZE/PMM_FRAME_SIZE);
            irq_restore(flags);return false;
        }
        chunk=pmm_phys_to_virt(record_physical);
        for(unsigned n=0;n<SCHEDULER_INITIAL_THREADS;n++)chunk[n]=(struct thread){0};
        slot=&chunk[0];
    }
    *slot=(struct thread){.state=THREAD_READY,.root_generation=root_generation,.name=name,.identity=next_identity++,
        .entry=entry,.io_eligible=io_eligible,.arg=arg,.stack=stack,.stack_physical=physical,
        .context={.rsp=initial_thread_stack((uint64_t)stack+SCHEDULER_STACK_SIZE),
                  .rip=(uint64_t)scheduler_trampoline}};
    fpu_init_state(&slot->kernel_fpu);
    if(user) {
        /* Publish complete immutable entry context before making this READY
         * slot observable. No uninitialized kernel continuation is admitted. */
        slot->user_context=parent->user_context;slot->address_space=parent->address_space;slot->image_generation=generation;
        slot->user_thread_context=arg;slot->user_fpu=user_fpu;
        slot->user_fs_base=user_fs_base;slot->io_user_safe=true;
    }
    if(prepared) {
        slot->user_context=arg;slot->address_space=prepared;
        slot->image_generation=generation;slot->user_fpu=image.user_fpu;
        slot->user_fs_base=image.fs_base;slot->kernel_stack_top=image.kernel_stack_top;
        slot->io_user_safe=true;slot->process_entry_pending=true;
    }
    if(grow) {
        thread_chunks[thread_capacity/SCHEDULER_INITIAL_THREADS]=chunk;
        thread_capacity+=SCHEDULER_INITIAL_THREADS;
    }
    thread_storage_bytes+=needed;
    io_ready_request(slot);
    irq_restore(flags);return true;
}

bool scheduler_spawn(const char *name, scheduler_thread_fn entry, void *arg) {
    return spawn_thread(name, entry, arg, NULL,false,NULL,0,0,false);
}

bool scheduler_spawn_user_thread(const char *name,scheduler_thread_fn entry,void *thread,struct fpu_state *fpu,uint64_t fs_base,uint64_t generation) {
    return spawn_thread(name,entry,thread,NULL,true,fpu,fs_base,generation,false);
}

bool scheduler_spawn_io_service(const char *name, scheduler_thread_fn entry,
    void *arg, scheduler_wait_condition_fn eligible) {
    if (eligible == NULL) return false;
    return spawn_thread(name, entry, arg, eligible,false,NULL,0,0,false);
}

bool scheduler_spawn_prepared_process(const char *name,scheduler_thread_fn entry,void *process,uint64_t root,uint64_t generation) {
    if(!process || !root || !generation)return false;
    return spawn_thread(name,entry,process,NULL,false,NULL,0,generation,root);
}

static uint64_t next_ready_thread(uint64_t old_index) {
    /* Capacity grows in chunks and need not be a power of two. Walk one
     * rotation without a variable divisor on every skipped slot. */
    uint64_t candidate=old_index;
    for (uint64_t i = 1; i <= thread_capacity; i++) {
        if(++candidate==thread_capacity)candidate=0;
        struct thread *t=thread_at(candidate);
        if(candidate!=old_index && t->state==THREAD_RUNNING)t->state=THREAD_READY;
        if(candidate!=idle_thread && t->state==THREAD_READY && io_thread_allowed(candidate)) {
            if(io_observed.enabled) {runqueue.searches++;runqueue.slots+=i;}
            return candidate;
        }
    }
    if(io_observed.enabled) {
        runqueue.searches++;runqueue.slots+=thread_capacity;runqueue.misses++;
    }
    /* Idle is a fallback, never a peer that steals a runnable worker's turn. */
    if(old_index!=idle_thread && thread_at(old_index)->state==THREAD_RUNNING) return old_index;
    if(idle_thread<thread_capacity &&
       (thread_at(idle_thread)->state==THREAD_READY || thread_at(idle_thread)->state==THREAD_RUNNING)) return idle_thread;
    return old_index;
}

/* Identities are boot-monotonic; an old slot index is not authority. */
static uint64_t identity_index(uint64_t identity) {
    if(identity)for(uint64_t i=0;i<thread_capacity;i++)
        if(thread_at(i)->identity==identity)return i;
    return thread_capacity;
}
bool scheduler_service_pair_quarantined(uint64_t caller,uint64_t peer) {
    uint64_t flags=irq_save(),a=identity_index(caller),b=identity_index(peer);
    bool ok=initialized && a<thread_capacity && b<thread_capacity && a!=b &&
        thread_at(a)->state==THREAD_QUARANTINED && thread_at(b)->state==THREAD_QUARANTINED;
    irq_restore(flags);return ok;
}
static bool quarantine_pair(uint64_t caller,uint64_t peer,bool external) {
    /* The caller owns IRQ exclusion and its explicit recovery boundary. Keep
     * validation entirely before mutation; failure retains both original slots. */
    uint64_t a=identity_index(caller),b=identity_index(peer);
    if(!initialized || switching || current_thread>=thread_capacity ||
       thread_at(current_thread)->state!=THREAD_RUNNING || a==0 ||
       a>=thread_capacity || b>=thread_capacity || b==0 || a==b ||
       a==idle_thread || b==idle_thread || idle_thread>=thread_capacity ||
       (thread_at(idle_thread)->state!=THREAD_READY && thread_at(idle_thread)->state!=THREAD_RUNNING) ||
       (external ? (a==current_thread || b==current_thread ||
         (thread_at(a)->state!=THREAD_READY && thread_at(a)->state!=THREAD_BLOCKED)) :
         (a!=current_thread || thread_at(a)->state!=THREAD_RUNNING)) ||
       (thread_at(b)->state!=THREAD_READY && thread_at(b)->state!=THREAD_BLOCKED) ||
       (io_depth && (io_owner==a || io_owner==b)))return false;
    for(unsigned j=0;j<2;j++) {
        struct thread *t=thread_at(j?b:a);
        if(t->temporary.top || t->user_context || t->user_thread_context || t->address_space ||
           !t->stack || !t->stack_physical || !t->io_eligible)return false;
    }
    for(unsigned j=0;j<2;j++) {
        uint64_t i=j?b:a;struct thread *t=thread_at(i);
        detach_wait(t);io_gate_leave(t);
        t->io_eligible=NULL;t->state=THREAD_QUARANTINED;
    }
    return true;
}

bool scheduler_quarantine_service_pair(uint64_t caller,uint64_t peer) {
    return quarantine_pair(caller,peer,false);
}
bool scheduler_quarantine_noncurrent_services(uint64_t first,uint64_t second) {
    return quarantine_pair(first,second,true);
}

static void yield_to(uint64_t preferred) {
    uint64_t flags = irq_save();
    if (!initialized || switching || s3_parked) {
        irq_restore(flags);
        return;
    }

    uint64_t old_index = current_thread;
    uint64_t next_index = preferred<thread_capacity && preferred!=old_index &&
        thread_at(preferred)->state==THREAD_READY && io_thread_allowed(preferred)
        ? preferred : next_ready_thread(old_index);

    uint64_t suspended=0;
    if (next_index!=old_index) {
        suspended=vmm_current_address_space();
        if (!admit_switch(thread_at(old_index),thread_at(next_index),suspended)) {
            irq_restore(flags);
            return;
        }
    }
    /* A request is satisfied by a turn with no owner, including ordinary
     * scheduling. An allowed service turn during owned I/O does not consume it.
     * If preempted and excluded again, eligibility records a fresh request. */
    if(!io_depth && thread_at(next_index)->io_gate_waiting) {
        io_gate_cursor=next_index;
        io_gate_leave(thread_at(next_index));
    }

    if (next_index == old_index) {
        if(thread_at(old_index)->ready_kind)ready_finish(thread_at(old_index),timer_monotonic_us());
        thread_at(old_index)->memory_park_queue=NULL;
        capture_gate_state(thread_at(old_index),0);
        if(thread_at(old_index)->trace.active)trace_run(thread_at(old_index),timer_monotonic_us());
        irq_restore(flags);
        return;
    }

#ifdef SRVROS_PRO121_JITTER
    if(order.active && thread_at(next_index)->combined_ready && !thread_at(next_index)->combined_selected)
        thread_at(next_index)->combined_selected=pro121_startup_stamp();
    startup_edge(START_SELECT,next_index);
    window_event(WIN_SWITCH);
#endif
    uint64_t account_now=timer_monotonic_us();
    if(peer_watch.active)peer_switch(old_index,account_now);
    account_current_at(account_now);
    switching = true;
    struct thread *old = thread_at(old_index);
    struct thread *next = thread_at(next_index);
    if (old->state==THREAD_DEAD) release_thread_root(old);
    else {
        old->resume_address_space=suspended;
        old->resume_generation=suspended==vmm_kernel_address_space() ? 0 : old->root_generation;
    }
    if (old->user_context != NULL) {
        old->user_fs_base = read_fs_base();
    }

    if (old->state == THREAD_RUNNING) {
        if(io_observed.enabled && old_index!=idle_thread)ready_start(old,0,account_now);
        trace_ready(old,0);
        old->state = THREAD_READY;
        io_ready_request(old);
    }
    ready_finish(next,account_now);
    capture_gate_state(next,0);
    if(next->trace.active)trace_run(next,timer_monotonic_us());
    next->memory_park_queue=NULL;
    next->state = THREAD_RUNNING;
    next->switches++;
    context_switches++;
    next->account_at=account_now;
#ifdef SRVROS_AIR71_CPU_WAKE
    if (air71_counting) preidle_cancel(&air71_wakes.preidle,&air71_wakes.preidle.switched);
#endif
    current_thread = next_index;

    uint64_t old_stack_top = thread_kernel_stack_top(old);
    uint64_t next_stack_top = thread_kernel_stack_top(next);
    if (old_stack_top != next_stack_top) {
        gdt_set_kernel_stack(next_stack_top);
    }
    fpu_switch_kernel_state(&old->kernel_fpu, &next->kernel_fpu, thread_user_fpu(next));
    write_fs_base(next->user_context != NULL ? next->user_fs_base : 0);

    scheduler_context_switch(&old->context, &next->context);

    switching = false;
    irq_restore(flags);
}

void scheduler_yield(void) { yield_to(thread_capacity); }

bool scheduler_s3_park(void) {
    uint64_t flags = irq_save();
    bool parked = !(flags & (1ull << 9)) && initialized && !switching && !io_depth && !s3_parked;
    if (parked) s3_parked = true;
    irq_restore(flags);
    return parked;
}

bool scheduler_s3_parked(void) { return s3_parked; }
void scheduler_s3_unpark(void) { s3_parked = false; }

void scheduler_exit_current(void) {
    if (!initialized) {
        for (;;) {
            __asm__ volatile ("hlt");
        }
    }

    io_gate_leave(thread_at(current_thread));
    thread_at(current_thread)->state = THREAD_DEAD;
    for (;;) {
        scheduler_yield();
        __asm__ volatile ("hlt");
    }
}

void scheduler_kill_user_threads(void *process, void *except_user_thread_context) {
    if (!initialized || process == NULL) {
        return;
    }

    uint64_t flags = irq_save();
    for (uint64_t i = 0; i < thread_capacity; i++) {
        struct thread *thread = thread_at(i);
        if (thread->state == THREAD_UNUSED ||
            thread->state == THREAD_DEAD ||
            thread->user_context != process ||
            thread->user_thread_context == NULL ||
            thread->user_thread_context == except_user_thread_context) {
            continue;
        }
        fpu_invalidate_user_trap(&thread->kernel_fpu);
        detach_wait(thread);io_gate_leave(thread);
        if(i==current_thread) account_current_at(timer_monotonic_us());
        thread->account_user=false;
        thread->user_context = NULL;
        thread->user_thread_context = NULL;
        thread->user_fpu = NULL;
        thread->user_fs_base = 0;
        /* The running stack still needs its pin until switch-out. */
        thread->state = THREAD_DEAD;
        if (i!=current_thread) release_thread_root(thread);
        thread->image_generation = 0;
        thread->kernel_stack_top = 0;
    }
    irq_restore(flags);
}

bool scheduler_wait_timeout(struct scheduler_wait_queue *queue,
    scheduler_wait_condition_fn condition,
    void *arg,
    uint64_t deadline_ticks) {
    if (!initialized || queue == NULL || condition == NULL) {
        return false;
    }

    uint64_t flags = irq_save();
    if (condition(arg)) {
        irq_restore(flags);
        return true;
    }

    if (s3_parked || !has_ready_thread_except(current_thread)) {
        irq_restore(flags);
        return false;
    }

    struct thread *thread = thread_at(current_thread);
    if(thread->trace.active) {
        if(thread->trace.state)thread->trace.out.invalid++;
        thread->trace.state=1;thread->trace.since=timer_monotonic_us();
        thread->trace.deadline=deadline_ticks;thread->trace.out.blocks++;
    }
    capture_gate_state(thread,1);
    thread->state = THREAD_BLOCKED;
    thread->blocked_queue = queue;
    thread->memory_park_queue = queue;
    thread->blocked_deadline_ticks = deadline_ticks;
#ifdef SRVROS_AIR71_CPU_WAKE
    thread->usb_wait = air71_usb_wait(condition);
    thread->one_tick_sleep = air71_counting && air71_short_sleep(condition,arg);
    if (thread->one_tick_sleep) air71_wakes.waits.short_blocks++;
#endif
    queue->waiters++;
    irq_restore(flags);

    scheduler_yield();
    /* A refused selection can return immediately on the blocked stack. */
    flags=irq_save();
    bool resumed=thread->state!=THREAD_BLOCKED;
    if (!resumed) {
        detach_wait(thread);
        thread->memory_park_queue=NULL;
        thread->state=THREAD_RUNNING;
        capture_gate_state(thread,0);
        if (thread->trace.active) trace_run(thread,timer_monotonic_us());
    }
    irq_restore(flags);
    return resumed;
}

bool scheduler_wait(struct scheduler_wait_queue *queue,
    scheduler_wait_condition_fn condition,
    void *arg) {
    return scheduler_wait_timeout(queue, condition, arg, 0);
}

uint64_t scheduler_wake_count(struct scheduler_wait_queue *queue, uint64_t max_count) {
    if (!initialized || queue == NULL || max_count == 0) {
        return 0;
    }

    uint64_t flags = irq_save();
    if(!queue->waiters) { irq_restore(flags);return 0; }
    uint64_t woken=0,remaining=0;
    /* Membership belongs to the stable thread record, not a slot-sized bitmap.
     * Never let a stale queue wake a reused slot waiting on another queue. */
    for(uint64_t i=0;i<thread_capacity;i++) {
        struct thread *t=thread_at(i);
        if(t->blocked_queue!=queue)continue;
        if(t->state!=THREAD_BLOCKED) { detach_wait(t);continue; }
        if(woken<max_count) {
            trace_ready(t,1);detach_wait(t);t->state=THREAD_READY;t->signal_wakes++;woken++;
            io_ready_request(t);
        } else remaining++;
    }
    queue->waiters=remaining;
    irq_restore(flags);
    return woken;
}

void scheduler_wake_all(struct scheduler_wait_queue *queue) {
    (void)scheduler_wake_count(queue, UINT64_MAX);
}

static void wake_expired_waits(void) {
    uint64_t now = timer_ticks();
#ifdef SRVROS_AIR71_CPU_WAKE
    if (air71_tick.timer) air71_tick.now=now;
#endif
    for (uint64_t i = 0; i < thread_capacity; i++) {
        struct thread *thread = thread_at(i);
#ifdef SRVROS_AIR71_CPU_WAKE
        if (air71_tick.timer) {
            if (thread->state==THREAD_BLOCKED) {
                uint64_t deadline=thread->blocked_deadline_ticks;
                tick_deadline(&air71_tick, now, deadline, thread->one_tick_sleep);
                if (deadline>now && (!air71_tick.nearest || deadline<air71_tick.nearest)) {
                    air71_tick.nearest=deadline;
                    air71_tick.owner=thread->identity;
                }
                if (deadline && deadline<=now) {
                    if (thread->one_tick_sleep) air71_wakes.waits.short_due++;
                    if (thread->usb_wait) air71_tick.usb_due=true;
                    else if (!thread->one_tick_sleep || deadline<now) air71_tick.other_wait=true;
                }
            }
            /* No extra eligibility calls: those can change gate accounting. */
            if (i!=idle_thread && (thread->state==THREAD_READY || thread->state==THREAD_RUNNING))
                air71_tick.ready=true;
        }
#endif
        if (thread->state != THREAD_BLOCKED ||
            thread->blocked_deadline_ticks == 0 ||
            now < thread->blocked_deadline_ticks) {
            continue;
        }
#ifdef SRVROS_AIR71_CPU_WAKE
        if (air71_tick.timer && thread->blocked_deadline_ticks==air71_wakes.preidle.target &&
            thread->identity==air71_wakes.preidle.owner) air71_tick.preidle_expired=true;
        /* Only count the actual timeout path, not a matching tick alone. */
        if (air71_tick.timer && thread->blocked_deadline_ticks==air71_wakes.forecast.target &&
            thread->identity==air71_wakes.forecast.owner) air71_tick.target_expired=true;
#endif
        trace_ready(thread,2);detach_wait(thread);
        thread->state = THREAD_READY;
        thread->timeout_wakes++;
        io_ready_request(thread);
    }
}

static void preempt_tick(bool user_return) {
    if (!initialized || switching || s3_parked) {
        return;
    }

    scheduler_samples++;
    thread_at(current_thread)->sampled_ticks++;

    wake_expired_waits();
#ifdef SRVROS_AIR71_CPU_WAKE
    if (air71_tick.timer) {
        air71_tick.io=io_depth!=0 || current_thread!=idle_thread;
#if !defined(SRVROS_SCHEDULER_HOST_TEST) || defined(SRVROS_AIR71_REPEAT_TEST)
        if (air71_tick.paired) {
            air71_repeat_expiry(air71_tick.now,air71_tick.preidle_expired &&
                !air71_tick.io && !air71_tick.net && !air71_tick.ready && !preempt_tick_accumulator);
            preempt_tick_accumulator++;
        }
#endif
        tick_classify(&air71_wakes.ticks,&air71_tick);
        usb_deadline_record(&air71_wakes.usb,&air71_tick);
        forecast_tick(&air71_wakes.forecast,&air71_tick);
        preidle_tick(&air71_wakes.preidle,&air71_tick);
        air71_tick.timer=false;
    }
#endif

    if (io_depth == 0 && process_should_exit_current()) {
        process_exit(process_current_kill_status());
    }

    preempt_tick_accumulator++;
    if (preempt_tick_accumulator < SCHEDULER_PREEMPT_QUANTUM_TICKS) {
        return;
    }
    preempt_tick_accumulator = 0;
    preemption_count++;
    /* Cancellation above runs while still unsafe. From this point until the
     * yield returns the caller performs no dispatch, user copy or teardown.
     * The ordinary I/O predicate still excludes owner/private-image siblings. */
    if(user_return)thread_at(current_thread)->io_user_safe=true;
    scheduler_yield();
    if(user_return)thread_at(current_thread)->io_user_safe=false;
}
void scheduler_preempt_tick(void) { preempt_tick(false); }
void scheduler_preempt_user_return_tick(void) {
    uint64_t flags=irq_save();
    if(!initialized || switching || current_thread>=thread_capacity || thread_at(current_thread)->state!=THREAD_RUNNING) {
        irq_restore(flags);return;
    }
    const struct thread *t=thread_at(current_thread);
    bool safe=!(flags & (1ull<<9)) && t->user_context && !t->io_user_safe && !t->account_user &&
        vmm_current_address_space()==thread_address_space(t);
    preempt_tick(safe);
    irq_restore(flags);
}

static __attribute__((noreturn)) void invalid_user_binding(void) {
    serial_write("scheduler: invalid user binding\n");
    halt_forever();
}

static void bind_user_context(void *process,uint64_t address_space,uint64_t kernel_stack_top,
    struct fpu_state *explicit_fpu,uint64_t generation,bool require_fpu,bool prepared) {
    uint64_t flags=irq_save();
    if(!initialized || current_thread>=thread_capacity || switching ||
       (io_depth && io_owner!=current_thread && !prepared)) invalid_user_binding();
    struct thread *thread=thread_at(current_thread);
    struct process_user_binding binding;
    if(thread->state!=THREAD_RUNNING || !thread->identity || thread->user_thread_context || !process || !generation || !address_space ||
       !process_resolve_user_binding(process,NULL,generation,address_space,&binding) ||
       !binding.user_fpu || (require_fpu && (!explicit_fpu || explicit_fpu!=binding.user_fpu)) ||
       !kernel_stack_top || binding.kernel_stack_top!=kernel_stack_top ||
       thread->temporary.top || !vmm_prepare_user_kernel_mappings(address_space) || !thread_root_valid(thread)) invalid_user_binding();
    uint64_t pin=vmm_root_generation(address_space);
    if (!vmm_root_pin(address_space,pin)) invalid_user_binding();
    if (!vmm_switch_pinned(address_space,pin)) {
        if (!vmm_root_unpin(address_space,pin)) __builtin_trap();
        invalid_user_binding();
    }
    release_thread_root(thread);
    thread->root_generation=thread->resume_generation=pin;
    fpu_invalidate_user_trap(&thread->kernel_fpu);
    account_current_at(timer_monotonic_us());
    thread->account_user=false;
    thread->process_entry_pending=false;
    thread->user_context = process;
    thread->user_thread_context = NULL;
    thread->io_user_safe = false;
    thread->address_space = address_space;
    thread->image_generation = generation;
    thread->resume_address_space=address_space;
    thread->kernel_stack_top = kernel_stack_top;
    thread->user_fpu = binding.user_fpu;
    thread->user_fs_base = binding.fs_base;
    fpu_set_current_user_state(binding.user_fpu);
    write_fs_base(thread->user_fs_base);

    gdt_set_kernel_stack(thread_kernel_stack_top(thread));
    irq_restore(flags);
}

void scheduler_set_user_context_fpu(void *process,uint64_t address_space,uint64_t kernel_stack_top,struct fpu_state *fpu,uint64_t generation) {
    bind_user_context(process,address_space,kernel_stack_top,fpu,generation,true,false);
}
void scheduler_set_user_context(void *process,uint64_t address_space,uint64_t kernel_stack_top,uint64_t generation) {
    bind_user_context(process,address_space,kernel_stack_top,NULL,generation,false,false);
}

bool scheduler_enter_prepared_process(void *process,uint64_t root,uint64_t stack,uint64_t generation) {
    uint64_t flags=irq_save();
    if(!initialized || current_thread>=thread_capacity || switching)goto refused;
    struct thread *t=thread_at(current_thread);struct process_user_binding b;
    if(!t->process_entry_pending || !t->io_user_safe || t->user_context!=process ||
       t->user_thread_context || t->address_space!=root || t->kernel_stack_top!=stack ||
       t->image_generation!=generation || vmm_current_address_space()!=root ||
       (io_depth && !scheduler_io_process_atomic(process)) ||
       !process_resolve_user_binding(process,NULL,generation,root,&b) || !b.new_worker_allowed ||
       b.user_fpu!=t->user_fpu || b.fs_base!=t->user_fs_base || b.kernel_stack_top!=stack)goto refused;
    bind_user_context(process,root,stack,NULL,generation,false,true);
    irq_restore(flags);return true;
refused:
    irq_restore(flags);return false;
}

static void clear_user_context(bool atomic) {
    if (!initialized) {
        return;
    }

    uint64_t flags=irq_save();
    if(current_thread>=thread_capacity || switching || (io_depth && io_owner!=current_thread && !atomic)) invalid_user_binding();
    struct thread *thread = thread_at(current_thread);
    uint64_t kernel_address_space=vmm_kernel_address_space(), default_stack=gdt_default_kernel_stack_top();
    uint64_t default_view=default_stack;
#ifdef SRVROS_SCHEDULER_HOST_TEST
    default_view=scheduler_test_kernel_address(default_stack);
#endif
    if(thread->state!=THREAD_RUNNING || !thread->identity || !kernel_address_space ||
       (kernel_address_space & ~0x000ffffffffff000ull) || !default_stack || (default_stack&15) ||
       (default_view >> 47)!=0x1ffff || (default_view&15) || thread->temporary.top || !thread_root_valid(thread) ||
       !vmm_switch_pinned(kernel_address_space,0)) invalid_user_binding();
    release_thread_root(thread);
    fpu_invalidate_user_trap(&thread->kernel_fpu);
    account_current_at(timer_monotonic_us());
    thread->account_user=false;
    thread->process_entry_pending=false;
    thread->user_context = NULL;
    thread->io_user_safe = false;
    thread->user_thread_context = NULL;
    thread->user_fpu = NULL;
    thread->user_fs_base = 0;
    thread->address_space = 0;
    thread->image_generation = 0;
    thread->resume_address_space=0;
    thread->kernel_stack_top = 0;
    fpu_set_current_user_state(NULL);
    write_fs_base(0);

    gdt_set_kernel_stack(default_stack);
    irq_restore(flags);
}

void scheduler_clear_user_context(void) {clear_user_context(false);}
bool scheduler_clear_user_context_private(void *process) {
    uint64_t flags=irq_save();
    if(!scheduler_io_process_atomic(process)) {irq_restore(flags);return false;}
    clear_user_context(true);irq_restore(flags);return true;
}

void *scheduler_current_user_context(void) {
    if (!initialized) {
        return NULL;
    }
    return thread_at(current_thread)->user_context;
}

void scheduler_invalidate_current_user_trap(void) {
    uint64_t flags=irq_save();
    if(initialized && current_thread<thread_capacity)
        fpu_invalidate_user_trap(&thread_at(current_thread)->kernel_fpu);
    irq_restore(flags);
}

void *scheduler_current_user_thread_context(void) {
    if (!initialized) {
        return NULL;
    }
    return thread_at(current_thread)->user_thread_context;
}

uint64_t scheduler_thread_count(void) {
    uint64_t count = 0;
    for (uint64_t i = 0; i < thread_capacity; i++) {
        if (thread_at(i)->state != THREAD_UNUSED && thread_at(i)->state != THREAD_DEAD) {
            count++;
        }
    }
    return count;
}

uint64_t scheduler_preemptions(void) {
    return preemption_count;
}

void scheduler_print_status(void) {
    /* Copy with IRQs masked, then print outside the critical section. These
     * timer samples show where the boot CPU spends time, not process CPU time
     * or an energy estimate. Short tasks can fall between samples. */
    struct sample { char name[32]; unsigned state; uint64_t ticks, switches; };
    static struct sample sample[SCHEDULER_MAX_THREADS];
    static bool busy; /* Diagnostic scratch is never placed on a 16 KiB entry stack. */
    uint64_t flags=irq_save(),total=scheduler_samples,preemptions=preemption_count,capacity=thread_capacity;
    if(busy) { irq_restore(flags);return; }busy=true;
    uint64_t storage=thread_storage_bytes,budget=thread_storage_budget;
    for(unsigned i=0;i<capacity;i++) {
        const struct thread *t=thread_at(i);sample[i]=(struct sample){.state=t->state,.ticks=t->sampled_ticks,.switches=t->switches};
        const char *name=t->name?t->name:"unknown";
        unsigned j=0;for(;j<sizeof(sample[i].name)-1 && name[j];j++)sample[i].name[j]=name[j];
        sample[i].name[j]=0;
    }
    irq_restore(flags);
    console_printf("scheduler: capacity=%u storage_bytes=%u budget_bytes=%u\n",capacity,storage,budget);
    console_printf("scheduler: threads=%u preemptions=%u sampled_ticks=%u\n",
        scheduler_thread_count(),preemptions,total);
    for(unsigned i=0;i<capacity;i++) if(sample[i].state!=THREAD_UNUSED)
        console_printf("scheduler: thread=%u name=%s state=%u sampled_ticks=%u switches=%u\n",
            (uint64_t)i,sample[i].name,(uint64_t)sample[i].state,
            sample[i].ticks,sample[i].switches);
    flags=irq_save();busy=false;irq_restore(flags);
}

/* Diagnostic-only, one bounded CPU0 snapshot; no output while IRQs are masked.
 * Copy names as well as counters: a process may retire before printing ends.
 * Identity, not the reusable slot or name, identifies a thread lifetime. */
struct activity_sample {
    char name[32];
    uint64_t slot, identity, state, ticks, switches, timeouts, signals;
};
static unsigned activity_snapshot(struct activity_sample *out, uint64_t *at) {
    unsigned count=0;
    uint64_t flags=irq_save();
    *at=timer_monotonic_us();
    if(initialized) for(unsigned i=0;i<thread_capacity;i++) {
        const struct thread *t=thread_at(i);
        if(t->state==THREAD_UNUSED) continue;
        struct activity_sample *v=&out[count++];
        *v=(struct activity_sample){.slot=i,.identity=t->identity,.state=t->state,
            .ticks=t->sampled_ticks,.switches=t->switches,
            .timeouts=t->timeout_wakes,.signals=t->signal_wakes};
        const char *name=t->name?t->name:"unknown";
        unsigned j=0;
        for(;j<sizeof(v->name)-1 && name[j];j++) {
            unsigned char c=(unsigned char)name[j];
            v->name[j]=(c>32 && c<127)?(char)c:'_';
        }
        v->name[j]=0;
    }
    irq_restore(flags);
    return count;
}
void scheduler_print_activity(void) {
    static struct activity_sample rows[SCHEDULER_MAX_THREADS];
    static bool busy;
    uint64_t flags=irq_save();
    if(busy) { irq_restore(flags);return; }busy=true;irq_restore(flags);
    uint64_t at;
    unsigned count=activity_snapshot(rows,&at);
    console_printf("worker-snapshot: us=%u count=%u version=2\n",at,(uint64_t)count);
    for(unsigned i=0;i<count;i++) {
        const struct activity_sample *v=&rows[i];
        console_printf("worker: us=%u slot=%u id=%u name=%s state=%u ticks=%u switches=%u timeouts=%u signals=%u\n",
            at,v->slot,v->identity,v->name,v->state,v->ticks,v->switches,v->timeouts,v->signals);
    }
    console_printf("worker-snapshot-end: us=%u count=%u\n",at,(uint64_t)count);
    flags=irq_save();busy=false;irq_restore(flags);
}

void scheduler_snapshot(struct scheduler_stats *out) {
    if(!out) return;
    uint64_t flags=irq_save();
    *out=(struct scheduler_stats){scheduler_samples,
        idle_thread<thread_capacity?thread_at(idle_thread)->sampled_ticks:0,
        context_switches,preemption_count};
    irq_restore(flags);
}

static bool idle_eligible(void *arg) { (void)arg;return true; }

static struct scheduler_idle_audit idle_audit;
static bool idle_audit_active;
bool scheduler_idle_audit_start(void) {
    uint64_t flags=irq_save();
    if(idle_audit_active || !initialized || idle_thread>=thread_capacity || idle_audit.epoch==UINT64_MAX) {
        irq_restore(flags);return false;
    }
    idle_audit=(struct scheduler_idle_audit){.epoch=idle_audit.epoch+1};
    idle_audit_active=true;irq_restore(flags);return true;
}
void scheduler_idle_audit_snapshot(struct scheduler_idle_audit *out) {
    uint64_t flags=irq_save();*out=idle_audit;irq_restore(flags);
}
void scheduler_idle_audit_stop(struct scheduler_idle_audit *out) {
    uint64_t flags=irq_save();idle_audit_active=false;*out=idle_audit;irq_restore(flags);
}
static uint64_t idle_audit_enter(void) {
    if(!idle_audit_active) return 0;
    idle_audit.enters++;return idle_audit.epoch;
}
static void idle_audit_return(uint64_t epoch) {
    if(idle_audit_active && epoch && epoch==idle_audit.epoch) idle_audit.returns++;
}
/* Dedicated WB kernel storage, isolated from counters/other writers. CPU0's
 * interrupt is the wake source in this experiment; this is not an AP protocol. */
static _Alignas(64) volatile unsigned char mwait_line[64];
static struct scheduler_mwait_test mwait_test;
static bool mwait_active;
_Static_assert(SCHEDULER_MWAIT_LIMIT_US==SCHEDULER_PREEMPT_QUANTUM_TICKS*10000,
    "wakeup ceiling must remain one existing scheduler quantum");
bool scheduler_mwait_test_start(uint32_t hint) {
    uint64_t flags=irq_save();
    bool ok=(hint==0 || hint==0x10) && !mwait_active && idle_audit_active && initialized &&
        idle_thread<thread_capacity && timer_reference_ready();
    if(ok) { mwait_test=(struct scheduler_mwait_test){.epoch=idle_audit.epoch,.hint=hint};mwait_active=true; }
    irq_restore(flags);return ok;
}
void scheduler_mwait_test_stop(struct scheduler_mwait_test *out) {
    uint64_t flags=irq_save();mwait_active=false;*out=mwait_test;irq_restore(flags);
}
/* These fixed read-only registers are reachable only after the power service's
 * admitted Haswell or Air7,1 invariant-TSC gate. No inferred wrap or residency on invalid data. */
static uint64_t mwait_read(unsigned reg) {
#if defined(SRVROS_MWAIT_HOST_TEST)
    extern uint64_t scheduler_test_mwait_read(unsigned);
    return scheduler_test_mwait_read(reg);
#elif defined(SRVROS_SCHEDULER_HOST_TEST)
    (void)reg;return 0;
#else
    uint32_t a,d;__asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(reg));return a|((uint64_t)d<<32);
#endif
}
static bool mwait_step(void) {
    (void)mwait_line;
    if(!mwait_active || !idle_audit_active || mwait_test.epoch!=idle_audit.epoch) return false;
    if(mwait_test.fault || mwait_test.attempts>=SCHEDULER_MWAIT_ATTEMPTS) {
        if(mwait_test.hlt<SCHEDULER_MWAIT_ATTEMPTS)mwait_test.hlt++;
        return false;
    }
#if defined(SRVROS_AIR71_CPU_WAKE) && !defined(SRVROS_SCHEDULER_HOST_TEST)
    if (!air71_backup_ready()) { mwait_test.fault=4;return false; }
#endif
#if defined(SRVROS_MWAIT_HOST_TEST)
    extern void scheduler_test_monitor(void *);
    scheduler_test_monitor((void *)mwait_line);
#elif !defined(SRVROS_SCHEDULER_HOST_TEST)
    __asm__ volatile("monitor"::"a"(mwait_line),"c"(0),"d"(0):"memory");
#endif
    /* Recheck after MONITOR with IRQs still masked. Pending interrupts break
     * MWAIT via ECX=1, including the check-to-wait window. No unowned wake word. */
    if(has_ready_thread_except(current_thread)) {
        mwait_test.rechecks++;return true;
    }
    if(!mwait_test.attempts)mwait_test.tick_begin=timer_ticks();
    bool deep=mwait_test.hint==0x10;
#ifdef SRVROS_AP_PROBE
    bool coordinated=deep && ap_c3_active();
    uint64_t coord_start=coordinated?timer_monotonic_us():0;
    if(coordinated && !ap_c3_prepare(mwait_test.epoch,mwait_test.attempts+1,coord_start)) {
        mwait_test.fault=4;return false;
    }
#endif
    uint64_t t0=0,c0=0,p0=0,dt=0,dc=0,dp=0;
    if(deep) { t0=mwait_read(0x10);c0=mwait_read(0x3fc);p0=mwait_read(0x3f8); }
    uint64_t before=timer_monotonic_us();mwait_test.attempts++;
#if defined(SRVROS_MWAIT_HOST_TEST)
    extern void scheduler_test_mwait(uint32_t);
    scheduler_test_mwait((uint32_t)mwait_test.hint);
#elif !defined(SRVROS_SCHEDULER_HOST_TEST)
    __asm__ volatile("mwait"::"a"((uint32_t)mwait_test.hint),"c"(1):"memory"); /* Gated C1 or C3 hint. */
#endif
    uint64_t after=timer_monotonic_us();mwait_test.returns++;
    mwait_test.tick_end=timer_ticks();
    if(deep) {
        uint64_t p1=mwait_read(0x3f8),c1=mwait_read(0x3fc),t1=mwait_read(0x10);
        if(t1<=t0 || c1<c0 || p1<p0 || c1-c0>t1-t0 || p1-p0>t1-t0 ||
           UINT64_MAX-mwait_test.tsc_ticks<t1-t0 ||
           UINT64_MAX-mwait_test.core_c3_ticks<c1-c0 || UINT64_MAX-mwait_test.package_c3_ticks<p1-p0)
            mwait_test.fault=3;
        else { dt=t1-t0;dc=c1-c0;dp=p1-p0;mwait_test.tsc_ticks+=dt;mwait_test.core_c3_ticks+=dc;mwait_test.package_c3_ticks+=dp; }
    }
    if(after<before) mwait_test.fault=1;
    else {
        uint64_t elapsed=after-before;
        if(elapsed>mwait_test.max_us)mwait_test.max_us=elapsed;
        if(elapsed>SCHEDULER_MWAIT_LIMIT_US)mwait_test.fault=2;
    }
#ifdef SRVROS_AP_PROBE
    if(coordinated && !ap_c3_finish(mwait_test.attempts,coord_start,dt,dc,dp,!mwait_test.fault) && !mwait_test.fault)
        mwait_test.fault=4;
#endif
    /* Measure before pending IRQ dispatch/preemption; then let that IRQ run.
     * There are no accesses to trial state after this scheduling boundary. */
#ifndef SRVROS_SCHEDULER_HOST_TEST
    __asm__ volatile("sti; nop; cli":::"memory");
#endif
    return true;
}
#if defined(SRVROS_AIR71_CPU_WAKE) && !defined(SRVROS_SCHEDULER_HOST_TEST)
/* One unique resume address. CLI remains immediately after HLT. */
__attribute__((noinline)) static void wake_halt(void) {
    __asm__ volatile("sti; hlt; .globl air71_after_hlt\nair71_after_hlt: cli":::"memory");
}
#endif
#ifdef SRVROS_AIR71_CPU_WAKE
/* IRQs already masked. Recheck every blocked deadline without invoking
 * service eligibility callbacks or retaining a thread pointer. */
static void preidle_predict(void) {
    struct preidle_counts *p=&air71_wakes.preidle;
    if (io_depth || current_thread!=idle_thread || switching || s3_parked) {
        preidle_cancel(p,&p->busy);
        return;
    }
    uint64_t now=timer_ticks(),nearest=0,owner=0;
    for (uint64_t i=0;i<thread_capacity;i++) {
        struct thread *t=thread_at(i);
        if (i!=idle_thread && (t->state==THREAD_READY || t->state==THREAD_RUNNING)) {
            preidle_cancel(p,&p->busy);
            return;
        }
        uint64_t due=t->blocked_deadline_ticks;
        if (t->state==THREAD_BLOCKED && due && (!nearest || due<nearest)) {
            nearest=due;
            owner=t->identity;
        }
    }
    if (p->phase!=PRE_NONE) {
        if (p->phase!=PRE_RECHECK || now!=p->target-1 || nearest!=p->target || owner!=p->owner) {
            preidle_cancel(p,&p->changed);
            return;
        }
        p->reentered++;
        p->phase=PRE_SECOND;
        return;
    }
    if (nearest<=now || nearest-now!=2 || !owner || p->tick!=now || !p->tick_us) return;
#if !defined(SRVROS_SCHEDULER_HOST_TEST) || defined(SRVROS_AIR71_REPEAT_TEST)
    if (!preempt_tick_accumulator && io_services_enabled && air71_repeat_arm(now)) {
        p->target=nearest;
        p->owner=owner;
        return;
    }
#endif
    p->issued++;
    p->target=nearest;
    p->owner=owner;
    p->start_us=p->tick_us;
    p->phase=PRE_FIRST;
    /* Only the diagnostic samples entry time, once per candidate. */
    p->entry_us=timer_monotonic_us();
    air71_plan(&p->plan,&air71_program,p->start_us,p->entry_us);
}
#endif
#ifdef SRVROS_AIR72_IDLE
#include "air72_idle.inc"
#endif
static void idle_step(void) {
    uint64_t flags=irq_save();
    if(has_ready_thread_except(current_thread)) {
        if(idle_audit_active) idle_audit.ready++;
        irq_restore(flags);scheduler_yield();return;
    }
#ifdef SRVROS_AIR72_IDLE
    if(boot_idle_step()) { irq_restore(flags);return; }
#endif
    if(mwait_step()) { irq_restore(flags);return; }
#ifdef SRVROS_AIR71_CPU_WAKE
    if (air71_counting) preidle_predict();
#endif
    /* Keep the original STI shadow and idle accounting boundary. */
    uint64_t epoch=idle_audit_enter();
#if defined(SRVROS_AIR71_CPU_WAKE) && !defined(SRVROS_SCHEDULER_HOST_TEST)
    wake_halt();
#elif !defined(SRVROS_SCHEDULER_HOST_TEST)
#ifdef SRVROS_PRO121_JITTER
    window_event(WIN_HALT);
#endif
    __asm__ volatile("sti; hlt; cli":::"memory");
#ifdef SRVROS_PRO121_JITTER
    window_event(WIN_RETURN);
#endif
#endif
    idle_audit_return(epoch);
    irq_restore(flags);
}
static void idle_worker(void *arg) {
    (void)arg;
    for(;;) idle_step();
}

bool scheduler_start_idle_worker(void) {
    if(idle_thread<thread_capacity) return true;
    if(!scheduler_spawn_io_service("idle",idle_worker,NULL,idle_eligible)) return false;
    for(uint64_t i=1;i<thread_capacity;i++) if(thread_at(i)->entry==idle_worker) {
        idle_thread=i;return true;
    }
    return false;
}

/* Monotonic lifetime identity; a recycled worker slot receives a fresh ID. */
uint64_t scheduler_current_thread_id(void) {
    uint64_t flags=irq_save();
    uint64_t id=initialized?thread_at(current_thread)->identity:0;
    irq_restore(flags);return id;
}

#ifdef SRVROS_AIR71_CPU_WAKE
#include "air71_pair.inc"
#endif
