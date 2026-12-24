#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#define SRVROS_SYSCALL_CANCEL_HOST_TEST
#include "../kernel/src/arch/x86_64/idt.c"
static jmp_buf exited;
static uint64_t captured;
static bool safe=true;
static unsigned waits;
void scheduler_io_set_user_safe(bool value) { safe=value; }
void scheduler_io_wait(void) { assert(!safe); waits++; }
bool process_record_user_fault(uint64_t signal) { assert(!safe && waits); captured=signal; return true; }
uint64_t process_current_kill_status(void) { return 128+captured; }
void process_exit(uint64_t status) { assert(status==128+captured); longjmp(exited,1); }
void halt_forever(void) { assert(0); }
bool process_page_fault(uint64_t address,uint64_t error) {
    assert(!safe && waits==1 && address==0x12345000);return error==4;
}
int main(void) {
    struct isr_frame f={.cs=0x23};
    const struct {uint64_t vector, signal;} cases[]={{0,SRV_SIGNAL_FPE},{6,SRV_SIGNAL_ILL},
        {13,SRV_SIGNAL_SEGV},{14,SRV_SIGNAL_SEGV},{19,SRV_SIGNAL_FPE}};
    for(volatile unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);i++) {
        f.vector=cases[i].vector; safe=true; captured=0; waits=0;
        if(!setjmp(exited)) { (void)dispatch_user_fault(&f); assert(0); }
        assert(captured==cases[i].signal && waits==1);
    }
    f.vector=14;f.error_code=4;waits=0;captured=0;safe=true;
    assert(dispatch_user_fault(&f) && waits==1 && !captured);
    f.cs=0x08;f.vector=6; assert(!dispatch_user_fault(&f));
    f.cs=0x23;f.vector=2; assert(!dispatch_user_fault(&f));
    f.vector=8; assert(!dispatch_user_fault(&f));
    f.vector=18; assert(!dispatch_user_fault(&f));
    return 0;
}

void syscall_gate_trace(const struct isr_frame *frame){(void)frame;}
