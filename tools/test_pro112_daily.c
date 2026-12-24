#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#define console_write(s) ((void)(s))
static void console_printf(const char *fmt,...) { (void)fmt; }
#include "../kernel/diagnostics/pro112_pointer.inc"
void ptr112_ring_dump(void) {}

int main(void) {
    ptr112_record(3,1,0,1,0,1);
    assert(!ptr112_frames);
    ptr112_active=true;
    for (unsigned i=0;i<36001;i++) {
        uint64_t t=50000+16667ULL*i;
        ptr112_record(3,t,t-10000,t-5000,i,1);
        if (i>=18000 && i<21600) continue;
        ptr112_record(1,t+1,0,0,0,1u<<21);
        ptr112_record(2,t+2,t,t,ptr112_xy(-101,2),0);
    }
    assert(!ptr112_errors && !ptr112_profile && ptr112_end==10);
    assert(!ptr112_bins[5].reports && ptr112_bins[5].frames==3600);
    assert(ptr112_bins[0].inline_reports==3600 && ptr112_bins[0].large==3600);
    assert(ptr112_bins[1].queue_us==2 && ptr112_bins[1].axis==101);
    assert(ptr112_bins[10].gap_us==16667 && ptr112_bins[10].present_us==10000);
    ptr112_record(1,4000000000ULL,0,0,0,1u<<31);
    ptr112_record(3,4000000001ULL,0,0,42,0);
    assert(ptr112_end==60 && ptr112_bins[60].reports==1 && ptr112_profile==1 && ptr112_errors==1);
    ptr112_dump();
    puts("Pro11,2 sustained input summaries passed");
}
