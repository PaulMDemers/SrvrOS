/* Host-only execution of the actual gate, with a deterministic pipe clock. */
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
struct upload_stamp { uint64_t begin,end; uint32_t line,frame,after; };
static struct {bool active,failed;struct {uint64_t cr3;} a;} upload={true,false,{1}};
static struct upload_stamp sample;
static uint64_t timer_monotonic_us(void) {return sample.begin;}
static uint64_t vmm_current_address_space(void){return 1;}
static bool upload_stamp(struct upload_stamp *s){*s=sample;return true;}
static bool upload_mode(void){return true;}
static bool console_framebuffer_muted_by(uint64_t pid){return pid==3;}
void bootlog_putc(char c){(void)c;}
#include "../kernel/src/drivers/pro121_pass.inc"

static void start(void) {
    memset(&trace121,0,sizeof(trace121));
    sample=(struct upload_stamp){100000,100001,1200,9,9};
#ifdef SRVROS_PRO121_LAUNCH
    memset(&guard121,0,sizeof guard121);
    launch_count=launch_pending=0;
    assert(!pro121_pass_command(3,5));
#endif
    assert(pro121_pass_command(3,2)==0);
}
