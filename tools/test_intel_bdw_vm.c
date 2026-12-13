#include <srvros/intel_bdw_vm.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct bdw_vm vm;
static struct bdw_render_config config;
static _Alignas(4096) uint64_t ram[BDW_RENDER_BYTES/8];
enum { FRAME=0x1800000, CONTEXT=FRAME+1484*4096 };
static unsigned flushes;
static const char *trial;
static bool revoked;

static bool held(void *ctx)
{
    assert(ctx==&config);
    return !revoked;
}

static bool flush(void *base,uint32_t bytes)
{
    static const unsigned order[]={26,26,26,2,3,26,2,3};
    assert(vm.state==BDW_VM_BUSY && flushes<8 && base==ram+512*order[flushes] && bytes==4096);
    ++flushes;
    if (flushes==4 && !strcmp(trial,"managed-vm-loss")) revoked=true;
    if (flushes==5 && !strcmp(trial,"managed-vm-write")) ram[3*512+475]^=4096;
    if (flushes==8 && !strcmp(trial,"managed-vm-restore")) ram[26*512+16]=FRAME|27;
    return !(flushes==7 && !strcmp(trial,"managed-vm-flush"));
}

static void run(void)
{
    config=(struct bdw_render_config){CONTEXT,0xf123456789ull,65536,3};
    uint64_t d=0,first=0,second=0,pa=0;
    assert(intel_bdw_render_build(&config,ram,&d));
    assert(!intel_bdw_vm_open(&vm,&config,d,ram,FRAME+4096,&config,held,flush));
    assert(intel_bdw_vm_open(&vm,&config,d,ram,FRAME,&config,held,flush));
    assert(!intel_bdw_vm_open(&vm,&config,d,ram,FRAME,&config,held,flush));
    assert(!intel_bdw_vm_bind(&vm,0,&first) && !intel_bdw_vm_bind(&vm,1485,&first));
    assert(intel_bdw_vm_bind(&vm,1,&first) && first);
    assert(!intel_bdw_vm_close(&vm) && !intel_bdw_vm_bind(&vm,1,&second));
    struct bdw_vm_pin pins[5]={0};
    for (unsigned i=0;i<4;++i) assert(intel_bdw_vm_pin(&vm,first,&pins[i]));
    struct bdw_vm_pin stale=pins[0];
    assert(!intel_bdw_vm_pin(&vm,first,&pins[4]) && !intel_bdw_vm_unpin(&vm,&stale));
    assert(!intel_bdw_vm_translate(&vm,&stale,BDW_VM_FRAME,&pa));
    assert(!intel_bdw_vm_translate(&vm,&pins[0],BDW_VM_RESULT,&pa));
    assert(!intel_bdw_vm_translate(&vm,&pins[0],BDW_VM_FRAME+4096,&pa));
    assert(intel_bdw_vm_translate(&vm,&pins[0],BDW_VM_FRAME+4095,&pa) && pa==FRAME+4095);
    for (unsigned i=0;i<4;++i) {
        assert(!intel_bdw_vm_unbind(&vm,first));
        assert(intel_bdw_vm_unpin(&vm,&pins[i]) && !intel_bdw_vm_unpin(&vm,&pins[i]));
    }
    assert(intel_bdw_vm_unbind(&vm,first) && intel_bdw_render_verify(&config,ram,d));
    if (!intel_bdw_vm_bind(&vm,1484,&second)) {
        assert(!strcmp(trial,"managed-vm-loss") || !strcmp(trial,"managed-vm-write"));
        return;
    }
    assert(second!=first && !intel_bdw_vm_pin(&vm,first,&pins[0]));
    assert(!intel_bdw_vm_unbind(&vm,first));
    /* Decode the independently specified legacy32 PD0, PT and leaf indices. */
    assert(ram[7*512+25] == (((uint64_t)(CONTEXT+27*4096)<<32)|0x2270));
    for (unsigned i=0;i<1484;++i) {
        uint32_t va=0x20010000u+4096*i;
        uint64_t pde=ram[27*512+(va>>21)];
        assert((pde&4095)==27 && pde>=CONTEXT && pde<CONTEXT+BDW_RENDER_BYTES);
        unsigned pt=(pde-CONTEXT)>>12;
        assert(ram[pt*512+((va>>12)&511)]==((FRAME+i*4096u)|27));
    }
    assert(intel_bdw_vm_pin(&vm,second,&pins[0]));
    if (!strcmp(trial,"managed-vm-directory")) ram[27*512+257]^=4096;
    if (!strcmp(trial,"managed-vm-guard")) ram[26*512+15]=FRAME|27;
    if (!strcmp(trial,"managed-vm-owner")) ++config.marker;
    if (!strcmp(trial,"managed-vm-result")) ram[26*512+2]=FRAME|27;
    if (!intel_bdw_vm_translate(&vm,&pins[0],BDW_VM_FRAME,&pa)) {
        assert(!strcmp(trial,"managed-vm-directory") || !strcmp(trial,"managed-vm-guard") ||
               !strcmp(trial,"managed-vm-owner") || !strcmp(trial,"managed-vm-result"));
        return;
    }
    assert(pa==FRAME && intel_bdw_vm_translate(&vm,&pins[0],BDW_VM_FRAME+1484*4096-1,&pa));
    assert(pa==CONTEXT-1 && !intel_bdw_vm_translate(&vm,&pins[0],BDW_VM_FRAME+1484*4096,&pa));
    assert(intel_bdw_vm_unpin(&vm,&pins[0]));
    if (!intel_bdw_vm_unbind(&vm,second)) {
        assert(!strcmp(trial,"managed-vm-restore") || !strcmp(trial,"managed-vm-flush"));
        return;
    }
    assert(intel_bdw_vm_close(&vm) && !intel_bdw_vm_close(&vm));
    assert(!intel_bdw_vm_bind(&vm,1,&first) && intel_bdw_render_verify(&config,ram,d));
    assert(vm.binds==2 && vm.returns==2 && vm.stores==2970 && flushes==8);
}

int test_bdw_managed_vm(const char *mode)
{
    trial=mode;
    run();
    if (!strcmp(mode,"managed-vm-roundtrip")) assert(vm.state==BDW_VM_CLOSED);
    else {
        uint64_t token;
        assert(vm.state==BDW_VM_FAULT && vm.space.state==SPACE_FAULT);
        assert(!intel_bdw_vm_close(&vm) && !intel_bdw_vm_bind(&vm,1,&token));
        assert(vm.space.leases[vm.mapping.slot].use==SPACE_QUARANTINED);
    }
    printf("PASS %s\n",mode);
    return 0;
}
