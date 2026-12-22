/* RAM-only counterexamples to deriving a write lease from a quiet read trace.
 * Link the actual boot claim, blitter seal and dry observer. No device I/O. */
#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/pro121_psr_observer.h"
#include <srvros/intel_boot_claim.h>
#include <srvros/intel_bdw_bcs_port.h>

struct psr_reservation pro121_psr_slot;
static const struct pci_device gpu={
    .device=2,.vendor_id=0x8086,.device_id=0x162b,.class_code=3,
    .revision=9,.bar={0xc0000004,0,0xb000000c}
};
static const struct pro121_efi_expected boot={.nonce=1,.smi=12};
static struct psr_trace reference,actual,nested;
static struct psr_observer second;
static volatile uint32_t mask,identity;
static unsigned reads,cut,interventions;
static uint32_t smi;
enum action { NONE, REENTER, MASK_PULSE, CONSUMED, SMI, PERSISTENT };
static enum action action;

static bool safe(void) {
    return intel_boot_check(INTEL_BOOT_OBSERVER,&gpu) && intel_bdw_bcs_port_sealed();
}
static bool cpu(uint32_t *id,uint32_t *count) {
    *id=boot.cpu;
    *count=smi;
    return true;
}
static uint32_t config(unsigned off) {
    switch (off) {
    case 4: return 0x00900007;
    case 0x34: return 0x90;
    case 0x3c: return 0x100;
    case 0x90: return 0xd005;
    default: assert(0); return 0;
    }
}
static bool load(unsigned off,unsigned n,uint32_t *v) {
    assert(n==1);
    switch (off) {
    case 0x64834: *v=mask; break;
    case 0x64838: *v=identity; break;
    case 0x44464: *v=0xbbf88000; break;
    case 0x44460: case 0x44468: case 0x4446c: case 0x44200: case 0x6f844: *v=0; break;
    case 0x6f840: *v=0x04000000; break;
    default: assert(0); return false;
    }
    return true;
}
static void intervene(void) {
    static char rival;
    ++interventions;
    assert(!intel_boot_claim(INTEL_BOOT_LEGACY,&gpu));
    assert(!intel_bdw_bcs_port_claim(&rival));
    assert(!intel_bdw_bcs_port_release(&rival));
    switch (action) {
    case REENTER:
        /* A second observer has the same policy and nonce, but a distinct
         * struct, trace and port. No actual native reentry is asserted. */
        assert(intel_boot_claim(INTEL_BOOT_OBSERVER,&gpu));
        assert(!psr_observe(&second) && !nested.count);
        break;
    case MASK_PULSE: case CONSUMED:
        /* External actor in the model only. The observer has no setter. */
        mask=PSR_OPEN;
        if (action==CONSUMED) {
            identity|=7u & ~mask;
            assert(identity==7);
            identity=0; /* model an independent consumer acknowledging */
        }
        mask=PSR_INHERITED;
        break;
    case PERSISTENT: mask=PSR_OPEN; break;
    case SMI: ++smi; break;
    default: assert(0);
    }
}
static bool interleaved(unsigned off,unsigned n,uint32_t *v) {
    if (++reads==cut+1) intervene();
    return load(off,n,v);
}
static bool run(enum action what,unsigned after,struct psr_trace *trace) {
    const struct pro121_reader reader={cpu,config,interleaved,false};
    struct psr_observer observer={&reader,&boot,safe,trace};
    reads=interventions=0;
    mask=PSR_INHERITED;
    identity=0;
    smi=boot.smi;
    cut=after;
    action=what;
    bool ok=psr_observe(&observer);
    assert(interventions==(what!=NONE) && safe());
    return ok;
}
static void admit_baseline(void) {
    struct pro121_aux a={
        .samples=2,.guards=3,.irq_count=4,.begin={12,18},.end={13,19},
        .wells={0xc0000000,0xc0000000,0xc0000000,0xc0000000},
        .raw={{0x80002900,0,0,0x82010006,0x00100001,0x04000000,0xc0000000},
              {0x80002900,0,0,0x82010006,0x00100001,0x04000000,0xc0000000}}
    };
    const unsigned times[]={10,14,16,20};
    for (unsigned i=0;i<4;i++) {
        a.irq[i]=(struct pro121_irq_sample){
            .begin=times[i],.end=times[i]+1,.command=config(4),.pin=config(0x3c),
            .msi=config(0x90),.raw={PSR_INHERITED,0,0,0xbbf88000,0,0,0,0x04000000,0}
        };
    }
    assert(psr_baseline(&a,9,89,89,true));
}
int main(void) {
    admit_baseline();
    const struct pro121_reader reader={cpu,config,load,false};
    second=(struct psr_observer){&reader,&boot,safe,&nested};
    assert(intel_boot_select(INTEL_BOOT_OBSERVER));
    assert(intel_boot_claim(INTEL_BOOT_OBSERVER,&gpu));
    assert(intel_bdw_bcs_port_seal());
    assert(run(NONE,112,&reference) && reference.count==112);
    unsigned last_mask=0;
    for (unsigned i=0;i<reference.count;i++) {
        if (reference.row[i].offset==0x64834) last_mask=i+1;
        printf("pro121-psr-read: n=%u offset=%u value=%u\n",i,
               reference.row[i].offset,reference.row[i].value);
    }
    assert(last_mask==102);
    for (unsigned i=1;i<112;i++) {
        for (enum action a=REENTER;a<=CONSUMED;a++) {
            assert(run(a,i,&actual) && actual.count==reference.count);
            for (unsigned j=0;j<actual.count;j++) {
                assert(actual.row[j].offset==reference.row[j].offset);
                assert(actual.row[j].value==reference.row[j].value);
            }
        }
        assert(!run(SMI,i,&actual));
        assert(run(PERSISTENT,i,&actual)==(i>=last_mask));
    }
    puts("PASS 111 gaps: same-client reentry blocked, two external changes still invisible; SMI drift refused");
    puts("PASS last mask read=102/112, persistent changes missed=10, exclusive ownership unproved");
}
