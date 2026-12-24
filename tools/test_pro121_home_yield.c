/* Exercise the early raw backend used by the desktop's SYS_YIELD. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_SYSCALL_POLL_HOST_TEST
#define SRVROS_PRO121_HOME_SCAN
#include "../kernel/src/arch/x86_64/syscall.c"

static unsigned markers, yields;
struct process *process_current(void) { return (struct process *)1; }
uint64_t process_pid(const struct process *p) {
    assert(p==process_current());
    return 5;
}
void pro121_home_wait_event(uint64_t pid,bool yield,uint64_t at) {
    assert(pid==5 && yield && !at && markers==yields);
    markers++;
}
void scheduler_yield(void) {
    assert(markers==yields+1);
    yields++;
}

int main(void) {
    const uint64_t args[6]={0};
    int64_t result=-1;
    assert(!signal_io_raw_backend(SYS_MONOTONIC_US,args,&result));
    assert(!markers && !yields);
    for(unsigned i=0;i<3;i++) {
        assert(signal_io_raw_backend(SYS_YIELD,args,&result));
        assert(result==0 && markers==i+1 && yields==i+1);
    }
    puts("Pro Home raw SYS_YIELD marker order PASS");
}
