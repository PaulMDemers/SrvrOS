/* Test-only SMC controller. A separate explicitly selected VM image binds this
 * fixture; ordinary kernels and the read-only ALS fixture never link it. */
#include <srvros/smc_transport.h>
#include <srvros/smc_keyboard_trial.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include <limine.h>
#include <stddef.h>
#include <stdint.h>

extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static struct {
    unsigned scenario,args,length,read_index,writes,metadata,fan_reads,als_reads,busy_reads;
    uint8_t status,command,key[4],reply[32],payload[2],current[2];
    bool held,held_forever;
} vm;
static bool space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
static bool scenario_from_cmdline(unsigned *scenario) {
    const char prefix[]="srvros.smc-lksb-vm=";
    if(!executable_cmdline_request.response || !executable_cmdline_request.response->cmdline)return false;
    const char *p=executable_cmdline_request.response->cmdline;bool found=false;
    while(*p) {
        while(space(*p))p++;
        if(!*p)break;
        const char *begin=p;while(*p && !space(*p))p++;
        size_t n=(size_t)(p-begin),i=0;
        while(i<sizeof(prefix)-1 && i<n && begin[i]==prefix[i])i++;
        if(i==sizeof(prefix)-1) {
            if(found || n!=sizeof(prefix) || begin[i]<'0' || begin[i]>'4')return false;
            *scenario=(unsigned)(begin[i]-'0');found=true;
        }
    }
    return found;
}
static bool key_is(const char *s) {
    for(unsigned i=0;i<4;i++)if(vm.key[i]!=(uint8_t)s[i])return false;
    return true;
}
static void report(const char *phase) {
    console_printf("smc-lksb-vm: phase=%s case=%u writes=%u metadata=%u fan_reads=%u als_reads=%u current0=%u current1=%u at_us=%u\n",
        phase,(uint64_t)vm.scenario,(uint64_t)vm.writes,(uint64_t)vm.metadata,
        (uint64_t)vm.fan_reads,(uint64_t)vm.als_reads,(uint64_t)vm.current[0],
        (uint64_t)vm.current[1],timer_monotonic_us());
}
static uint8_t vm_status(void *ctx) {
    (void)ctx;
    if(vm.held) {
        if(vm.held_forever || vm.busy_reads++<4096)return 4;
        vm.held=false;vm.status=0;report("idle-after-lost-ack");
    }
    return vm.status;
}
static uint8_t vm_read(void *ctx) {
    (void)ctx;
    if(vm.status!=5 || vm.read_index>=vm.length)return 0;
    uint8_t value=vm.reply[vm.read_index++];
    if(vm.read_index==vm.length) {
        vm.status=0;
        if(key_is("LKSB") && vm.command==0x13)report("metadata-complete");
        if(key_is("ALV0") && vm.command==0x13)report("als-metadata-complete");
        if(key_is("ALV0") && vm.command==0x10)report("als-read-complete");
    }
    return value;
}
static void vm_command(void *ctx,uint8_t value) {
    (void)ctx;
    /* Count the attempted bus command before rejecting a busy controller. */
    if(value==0x11) { vm.writes++;report("write-command"); }
    if(vm.status || (value!=0x10 && value!=0x11 && value!=0x13)) {
        report("unexpected-command");vm.status=4;return;
    }
    vm.command=value;vm.args=vm.read_index=vm.length=0;vm.status=12;
    for(unsigned i=0;i<sizeof(vm.reply);i++)vm.reply[i]=0;
}
static void vm_argument(void *ctx,uint8_t value) {
    (void)ctx;
    if(vm.args<4) {
        vm.key[vm.args++]=value;vm.status=4;
        if(vm.command==0x11 && vm.args==4)
            console_printf("smc-lksb-vm: phase=write-key case=%u ordinal=%u key0=%u key1=%u key2=%u key3=%u at_us=%u\n",
                (uint64_t)vm.scenario,(uint64_t)vm.writes,(uint64_t)vm.key[0],(uint64_t)vm.key[1],
                (uint64_t)vm.key[2],(uint64_t)vm.key[3],timer_monotonic_us());
        return;
    }
    if(vm.args==4) {
        vm.args++;vm.length=value;
        if(!value || value>32) { report("bad-length");vm.status=4;return; }
        if(vm.command==0x11) {
            console_printf("smc-lksb-vm: phase=write-length case=%u ordinal=%u length=%u at_us=%u\n",
                (uint64_t)vm.scenario,(uint64_t)vm.writes,(uint64_t)value,timer_monotonic_us());
            if(!key_is("LKSB") || value!=2) {report("unexpected-write-key");vm.status=4;return;}
            vm.status=4;return;
        }
        if(key_is("FNum") && vm.command==0x13 && value==6) {
            const uint8_t b[]={1,'u','i','8',' ',0x80};for(unsigned i=0;i<6;i++)vm.reply[i]=b[i];
        } else if(key_is("FNum") && vm.command==0x10 && value==1)vm.reply[0]=1;
        else if(key_is("F0Ac") && vm.command==0x13 && value==6) {
            const uint8_t b[]={2,'f','p','e','2',0x80};for(unsigned i=0;i<6;i++)vm.reply[i]=b[i];
        } else if(key_is("F0Ac") && vm.command==0x10 && value==2) {
            vm.fan_reads++;vm.reply[0]=0x23;vm.reply[1]=0xa0;
        } else if(key_is("ALV0") && vm.command==0x13 && value==6) {
            const uint8_t b[]={6,'{','a','l','v',0x80};for(unsigned i=0;i<6;i++)vm.reply[i]=b[i];
        } else if(key_is("ALV0") && vm.command==0x10 && value==6) {
            vm.als_reads++;vm.reply[2]=42;report("als-read-start");
        } else if(key_is("LKSB") && vm.command==0x13 && value==6) {
            const uint8_t b[]={2,'{','l','k','b',0x40};for(unsigned i=0;i<6;i++)vm.reply[i]=b[i];
            if(vm.scenario==4)vm.reply[1]='x';
            vm.metadata++;
        } else { report("unexpected-read-key");vm.status=4;return; }
        vm.status=5;return;
    }
    if(vm.command!=0x11 || vm.args>6) {report("unexpected-argument");vm.status=4;return;}
    vm.payload[vm.args-5]=value;vm.args++;
    if(vm.args<7) {vm.status=4;return;}
    bool applied=!(vm.scenario==2 && vm.writes==2);
    if(applied) {vm.current[0]=vm.payload[0];vm.current[1]=vm.payload[1];}
    console_printf("smc-lksb-vm: phase=write-payload case=%u ordinal=%u command=17 key=LKSB length=2 byte0=%u byte1=%u applied=%u current0=%u current1=%u at_us=%u\n",
        (uint64_t)vm.scenario,(uint64_t)vm.writes,(uint64_t)vm.payload[0],(uint64_t)vm.payload[1],
        (uint64_t)applied,(uint64_t)vm.current[0],(uint64_t)vm.current[1],timer_monotonic_us());
    if((vm.scenario==1 && vm.writes==1) || (vm.scenario==2 && vm.writes==2)) {
        vm.held=true;vm.held_forever=vm.scenario==2;vm.busy_reads=0;vm.status=4;
        report(vm.held_forever?"restore-ack-held":"first-ack-held");return;
    }
    vm.status=0;report("write-complete");
}
bool smc_vm_fixture_io(struct smc_io *io,unsigned *expected_fans) {
    unsigned scenario;
    if(!io || !expected_fans || !scenario_from_cmdline(&scenario))return false;
    vm=(typeof(vm)){.scenario=scenario,.current={40,77}};
    *io=(struct smc_io){&vm,vm_status,vm_read,vm_command,vm_argument};*expected_fans=1;
    console_printf("smc-lksb-vm: fixture=1 synthetic=1 case=%u seed0=40 seed1=77 proven=%u\n",
        (uint64_t)scenario,(uint64_t)(scenario!=3));
    return true;
}
bool smc_vm_keyboard_binding(struct smc_keyboard_trial_binding *binding,
                             struct smc_keyboard_trial_original *original) {
    if(!binding || !original)return false;
    *binding=(struct smc_keyboard_trial_binding){.exact_identity=true,.metadata_verified=false,
        .control_semantics_verified=true,.minimum=5,.maximum=100};
    bool proven=vm.scenario!=3 && !vm.held && vm.status==0 &&
        vm.current[0]==40 && vm.current[1]==77;
    *original=(struct smc_keyboard_trial_original){.proven_and_current=proven,.bytes={40,77}};
    return true;
}
