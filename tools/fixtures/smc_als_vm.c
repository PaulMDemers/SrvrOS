/* Test-only synthetic SMC transport for an explicitly built QEMU image.
 * It is never compiled into ordinary kernel or native hardware profiles. */
#include <srvros/smc_transport.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include <stddef.h>
#include <stdint.h>

static struct {
    uint8_t status,command,key[4],reply[32];
    unsigned args,length,read_index,als_metadata,als_values,fan_reads,write_keys;
    bool held;
} vm;

static bool key_is(const char *s) {
    for(unsigned i=0;i<4;i++)if(vm.key[i]!=(uint8_t)s[i])return false;
    return true;
}
static void report(const char *phase) {
    console_printf("smc-als-vm: phase=%s metadata=%u values=%u fan_reads=%u write_keys=%u at_us=%u\n",
        phase,(uint64_t)vm.als_metadata,(uint64_t)vm.als_values,
        (uint64_t)vm.fan_reads,(uint64_t)vm.write_keys,timer_monotonic_us());
}
static uint8_t vm_status(void *ctx) { (void)ctx;return vm.status; }
static uint8_t vm_read(void *ctx) {
    (void)ctx;
    if(vm.status!=5 || vm.read_index>=vm.length)return 0;
    uint8_t value=vm.reply[vm.read_index++];
    if(vm.read_index==vm.length) {
        vm.status=0;
        if(key_is("ALV0"))report(vm.command==0x13?"metadata-complete":"value-complete");
    }
    return value;
}
static void vm_command(void *ctx,uint8_t value) {
    (void)ctx;
    if(value==0x11) { vm.write_keys++;report("WRITE-KEY-REFUSED");vm.status=4;return; }
    if(vm.status || (value!=0x10 && value!=0x13)) { report("unexpected-command");vm.status=4;return; }
    vm.command=value;vm.args=vm.read_index=vm.length=0;vm.status=12;
    for(unsigned i=0;i<sizeof(vm.reply);i++)vm.reply[i]=0;
}
static void vm_argument(void *ctx,uint8_t value) {
    (void)ctx;
    if(vm.args<4) { vm.key[vm.args++]=value;vm.status=4;return; }
    if(vm.args++!=4 || !value || value>32) { report("bad-argument");vm.status=4;return; }
    vm.length=value;
    if(key_is("FNum") && vm.command==0x13 && value==6) {
        const uint8_t b[]={1,'u','i','8',' ',0x80};for(unsigned i=0;i<6;i++)vm.reply[i]=b[i];
    } else if(key_is("FNum") && vm.command==0x10 && value==1)vm.reply[0]=1;
    else if(key_is("F0Ac") && vm.command==0x13 && value==6) {
        const uint8_t b[]={2,'f','p','e','2',0x80};for(unsigned i=0;i<6;i++)vm.reply[i]=b[i];
    } else if(key_is("F0Ac") && vm.command==0x10 && value==2) {
        vm.fan_reads++;vm.reply[0]=0x23;vm.reply[1]=0xa0; /* 2280000 millirpm */
    } else if(key_is("ALV0") && vm.command==0x13 && value==6) {
        vm.als_metadata++;
        vm.reply[0]=vm.als_metadata<=2?6:10;
        vm.reply[1]='{';vm.reply[2]=vm.als_metadata==5?'x':'a';
        vm.reply[3]='l';vm.reply[4]='v';vm.reply[5]=0x80;
    } else if(key_is("ALV0") && vm.command==0x10 &&
              ((vm.als_metadata<=2 && value==6) || (vm.als_metadata>=3 && value==10))) {
        vm.als_values++;
        if(vm.als_metadata==1)vm.reply[2]=2;
        else if(vm.als_metadata==2)vm.reply[2]=180;
        else if(vm.als_metadata==3) { vm.reply[6]=0;vm.reply[7]=148; } /* 37 << 2 */
        else if(vm.als_metadata==4) { vm.reply[6]=14;vm.reply[7]=16; } /* 900 << 2 */
        else if(vm.als_metadata==6) {
            vm.held=true;vm.status=4;report("held-value");return;
        } else { report("unexpected-value-read");vm.status=4;return; }
    } else { report("unexpected-key");vm.status=4;return; }
    vm.status=5;
}
bool smc_vm_fixture_io(struct smc_io *io,unsigned *expected_fans) {
    if(!io || !expected_fans)return false;
    vm=(typeof(vm)){0};
    *io=(struct smc_io){&vm,vm_status,vm_read,vm_command,vm_argument};
    *expected_fans=1;
    console_write("smc-als-vm: fixture=1 synthetic=1 fan_count=1\n");
    return true;
}
