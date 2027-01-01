#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#define SRVROS_NET_PREPARED_WORKER_HOST_TEST 1
#include "../kernel/src/net.c"
static jmp_buf done;
void console_printf(const char *fmt,...) { (void)fmt;assert(0); }
static unsigned polls,waits;
static bool fallback,wake_ready,missed,adaptive;
static bool allow_wait(void) { return true; }
static uint64_t clock_ticks=100;
bool net_device_rx_wake_ready(void) { return wake_ready; }
uint64_t timer_ticks(void) { return clock_ticks; }
void *kmalloc(size_t n) { (void)n;assert(0);return NULL; }
void kfree(void *p) { (void)p;assert(0); }
void process_tcp_wake(uint64_t handle) { (void)handle;assert(0); }
bool net_device_send(const uint8_t *frame,uint16_t length) { (void)frame;(void)length;assert(0);return false; }
void scheduler_yield(void) { assert(fallback);longjmp(done,1); }
void scheduler_wake_all(struct scheduler_wait_queue *q) { assert(q==&rx_wait_queue); }
bool scheduler_wait(struct scheduler_wait_queue *q,scheduler_wait_condition_fn ready,void *arg) {
    assert(q==&normal_worker_wait && !ready(arg));
    longjmp(done,3);
}
uint64_t net_device_poll(uint64_t budget,bool verbose) {
    assert(budget==32 && !verbose);polls++;
    if(missed && polls==4) { assert(clock_ticks==150);longjmp(done,2); }
    if(polls==1) return 32; /* A nonempty budget drains without sleeping. */
    if(polls==2) { net_notify_rx();return 0; } /* IRQ races with empty poll. */
    return 0;
}
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn ready,void *arg,uint64_t deadline) {
    assert(q==&rx_wait_queue && deadline==clock_ticks+(wake_ready?50:adaptive?3:1));waits++;
    if(waits==1) { assert(polls==2 && ready(arg));return true; }
    assert(polls==3 && !ready(arg));
    if(fallback) return false;
    if(missed) { /* Timer expiry permits another poll even with no notification. */
        clock_ticks=deadline;assert(!ready(arg));return true;
    }
    if(adaptive)net_request_poll();else net_notify_rx();
    assert(ready(arg));longjmp(done,1);
}
int main(void) {
    int parked=setjmp(done);
    if(!parked)net_worker(NULL);
    assert(parked==3 && !polls && !waits);
    worker_started=true;
    if(!setjmp(done)) net_worker(NULL);
    assert(polls==3 && waits==2 && rx_worker_packets==32 && rx_worker_empty_polls==2);
    polls=waits=0;fallback=true;
    if(!setjmp(done)) net_worker(NULL);
    assert(polls==3 && waits==2);
    fallback=false;wake_ready=true;polls=waits=0;
    if(!setjmp(done)) net_worker(NULL);
    assert(polls==3 && waits==2);
    missed=true;polls=waits=0;
    int result=setjmp(done);if(!result)net_worker(NULL);
    assert(result==2 && clock_ticks==150 && polls==4 && waits==2);
    wake_ready=false;missed=false;polls=waits=0;
    if(!setjmp(done))net_worker(NULL); /* Readiness loss restores one-tick fallback. */
    assert(polls==3 && waits==2);
    normal_worker_connection=bounded_connection.active=bounded_connection.resident=true;
    bounded_connection.quiet=allow_wait;
    bounded_connection.epoch=7;
    ipv4_lease=(struct ipv4_lease){.epoch=7,.renew=1000000,.last=949999};
    assert(resident_quiet());
    ipv4_lease.last++;
    assert(!resident_quiet());
    ipv4_lease.last=0;
    ipv4_lease.sent=true;assert(!resident_quiet());ipv4_lease.sent=false;
    ipv4_lease.expired=true;assert(!resident_quiet());ipv4_lease.expired=false;
    ipv4_lease.epoch=6;assert(!resident_quiet());ipv4_lease.epoch=7;
    dns_query_active=true;assert(!resident_quiet());dns_query_active=false;
    udp_sockets[0].used=true;assert(!resident_quiet());udp_sockets[0].used=false;
    tcp_connections[0].refs=1;assert(!resident_quiet());tcp_connections[0].refs=0;
    adaptive=true;polls=waits=0;
    uint64_t irq=rx_irq_wakeups;
    if(!setjmp(done))net_worker(NULL);
    assert(polls==3 && waits==2 && rx_irq_wakeups==irq+1);
    bounded_connection.quiet=NULL;assert(!resident_quiet());
    puts("net-worker: PASS provider-dependent deadlines, receive wake, empty-poll race, missed-event recovery and readiness/scheduler fallback");
}
