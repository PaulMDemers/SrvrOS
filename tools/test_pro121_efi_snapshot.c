/* Exercise the native window's load and cleanup on an aligned RAM page.
 * No privileged instruction, PCI operation or mapping reaches hardware. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define PRO121_EFI_HOST_TEST
#include "../kernel/diagnostics/pro121_efi_native.c"
#include "../kernel/diagnostics/pro121_efi_fixture.h"
#ifdef PRO121_FIRST
#include "../kernel/src/drivers/pro121_wake_policy.h"
#endif

enum fault { CLEAN, BUSY, MAP, ATTRIBUTE, UNMAP, WRONG, LEAK, DEVICE,
    FENCE, MISSING, OBSERVER_ALIAS, STAMP_ALIAS, RING, LAST, FIRST_DRIFT, DRIFT, SMI, CPU };
static enum fault fault;
#ifdef PRO121_FIRST
static unsigned alias_page;
#endif
static uint64_t physical;
static unsigned pass,samples;
static struct pci_device fake;
#ifdef PRO121_PSR_DRY
static bool quiet_bank;
#endif
bool intel_boot_check(unsigned client,const struct pci_device *p) {
    assert(p==&fake && client==INTEL_BOOT_OBSERVER);
    return true;
}
bool intel_bdw_bcs_port_sealed(void) { return true; }
bool vmm_diagnostic_sole_kernel_root(uint64_t r) { return r==root && r==4096; }
uint32_t pci_read_config32(const struct pci_device *p,uint8_t off) {
    assert(p==&fake);
    if (fault==DEVICE && off==0x2c) return 0;
#ifdef PRO121_PSR_DRY
    if (quiet_bank && off==4) return 0x00900007;
#endif
    return model_config(off);
}
bool vmm_virt_to_phys_in_space(uint64_t r,uint64_t va,uint64_t *pa) {
    assert(r==root && va==WINDOW);
    *pa=physical;
    return physical!=0;
}
bool vmm_kernel_mmio_pat3_matches(uint64_t r,uint64_t va,uint64_t pa,unsigned bits,bool write) {
    assert(r==root && va==WINDOW && pa==physical && bits==39 && !write);
    return fault!=ATTRIBUTE;
}
bool vmm_unmap_page_in_space(uint64_t r,uint64_t va,uint64_t *old) {
    assert(r==root && va==WINDOW && physical);
    if (fault==UNMAP) return false;
    *old=physical+(fault==WRONG ? 4096 : 0);
    if (fault!=LEAK) physical=0;
    return true;
}
bool vmm_map_page_in_space(uint64_t r,uint64_t va,uint64_t pa,uint64_t flags) {
    assert(!physical && r==root && va==WINDOW && !(pa&4095));
    assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH));
    if (fault==MAP) return false;
    physical=pa;
    unsigned off=pa-BAR;
    if (off==0x800000) pass++;
    if (off==0x100000 || off>=0x800000) {
        assert(model.words(off,off==0x100000?64:1024,simulated));
        if (off==0x100000 && fault==FENCE) simulated[2]=1;
        if (off==0x808000 && fault==MISSING) simulated[62]=0;
        if (off==0x810000 && fault==OBSERVER_ALIAS) simulated[0]=0x200001;
        if (off==0x810000 && fault==STAMP_ALIAS) simulated[0]=0x201001;
#ifdef PRO121_FIRST
        if (off==0x810000 && alias_page) simulated[0]=0x90001001u+4096*alias_page;
#endif
        if (off==0x81f000 && fault==RING) simulated[2*(16111%512)]^=4096;
        if (off==0xfff000 && fault==LAST) simulated[1022]=0;
        if (off==0xfff000 && ((fault==FIRST_DRIFT && pass==1) ||
                              (fault==DRIFT && pass==2))) simulated[1022]^=2;
    } else {
#ifdef PRO121_AUX
        for (unsigned i=0;i<4096;i+=4) if (pro121_aux_offset(off+i))
            assert(model.words(off+i,1,&simulated[i/4]));
#ifdef PRO121_PSR_DRY
        if (quiet_bank) {
            if (off==0x64000) {
                simulated[0x834/4]=0x03030307;
                simulated[0x838/4]=0;
            }
            if (off==0x44000) {
                simulated[0x200/4]=0;
                simulated[0x460/4]=simulated[0x468/4]=simulated[0x46c/4]=0;
                simulated[0x464/4]=0xbbf88000;
            }
            if (off==0x6f000) simulated[0x844/4]=0;
        }
#endif
#endif
        const unsigned regs[]={0x6001c,0x70180,0x70188,0x7019c,0x701a4,0x701ac,0x71180,0x72180};
        for (unsigned i=0;i<8;i++) if ((regs[i]&~4095u)==off)
            assert(model.words(regs[i],1,&simulated[(regs[i]&4095)/4]));
    }
    return true;
}
static bool sample_cpu(uint32_t *id,uint32_t *smi) {
    samples++;
    *smi=5+(fault==SMI && samples==2);
    *id=fault==CPU && samples==4;
    return true;
}
volatile struct limine_executable_cmdline_request executable_cmdline_request;
bool pmm_frames_have_tag(uint64_t pa,uint64_t count,enum pmm_frame_tag tag) {
    return tag==PMM_FRAME_DMA && pa>=4096 && pa+count*4096<=4096*769;
}
static void return_inputs(void) {
#ifdef PRO121_AUX
    char line[]=PRO121_AUX_PREFIX "0123456789abcdef";
#elif defined(PRO121_FIRST)
    char line[]=PRO121_FIRST_PREFIX "0123456789abcdef";
#else
    char line[]="srvros.storage=ram srvros.pro121-efi=observe srvros.workspace-volume=8adf57e0 "
                "srvros.pro121-return=once srvros.desktop-release=0123456789abcdef";
#endif
    struct limine_executable_cmdline_response response={.cmdline=line};
    executable_cmdline_request.response=&response;
    assert(recipe(0x0123456789abcdef) && !recipe(1));
#ifdef PRO121_FIRST
    assert(p121_recipe(line) && !p121_recipe(NULL));
    const char *bad[]={
#ifdef PRO121_LINEAR
                       "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=compare "
                       "srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=0123456789abcdef",
#endif
#if defined(PRO121_COMPARE) || defined(PRO121_LINEAR)
                       "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=stream "
                       "srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=0123456789abcdef",
#endif
#ifdef PRO121_STREAMLINED
                       "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=init "
                       "srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=0123456789abcdef",
                       "srvros.storage=ram srvros.pro121-efi=observe srvros.pro121-bcs=first "
                       "srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=0123456789abcdef",
#endif
                       "",PRO121_FIRST_PREFIX "0123456789abcdef extra",
                       PRO121_FIRST_PREFIX "0123456789abcde",
                       PRO121_FIRST_PREFIX "0123456789abcdeG",
                       "srvros.storage=ram srvros.pro121-efi=observe srvros.workspace-volume=8adf57e0 "
                       "srvros.pro121-return=once srvros.desktop-release=0123456789abcdef"};
    for (unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) {
        response.cmdline=(char *)bad[i];
        assert(!recipe(0x0123456789abcdef) && !p121_recipe(bad[i]));
    }
    response.cmdline=line;
#endif
    line[0]=0;
    assert(!recipe(0x0123456789abcdef));
    executable_cmdline_request.response=NULL;
    assert(!recipe(0x0123456789abcdef));
    assert(!usb_range(0,1) && !usb_range(1,1) && !usb_range(4096,0));
    assert(!usb_range(4096,769) && !usb_range(1ull<<39,1) && !usb_range(769*4096,1));
    assert(usb_range(4096,2) && !usb_range(8192,1));
    assert(usb_range(3*4096,766) && !usb_range(4096,1));
}
#ifdef PRO121_FIRST
/* Compare a second RAM image against the real paired survey. For every
 * candidate omitted 4 KiB block, change one flag outside the ring. */
static void prewake_coverage(const struct pro121_reader *reader) {
    static uint64_t later[1048576];
    uint32_t data[1024];
    for(unsigned block=0;block<2048;block++) {
        assert(model_words(0x800000+4096*block,1024,data));
        memcpy(later+512*block,data,sizeof(data));
    }
    assert(pro121_table_equal(later,1048576));
    uint64_t ring[16];
    memcpy(ring,later+16111,sizeof(ring));
    for(unsigned block=0;block<2048;block++) {
        unsigned i=block*512+511;
        later[i]^=2;
        assert(!memcmp(ring,later+16111,sizeof(ring)));
        assert(!pro121_table_equal(later,1048576));
        later[i]^=2;
    }
    /* Remote aliases of both handoff pages and every ring page leave
     * all 16 local translations intact, even with the original flags. */
    uint64_t old=later[8192];
    for(unsigned i=0;i<18;i++) {
        later[8192]=i<2 ? 0x200001u+4096*i : ring[i-2];
        assert(!memcmp(ring,later+16111,sizeof(ring)));
        assert(!pro121_table_equal(later,1048576));
    }
    later[8192]=old;
    assert(pro121_table_equal(later,1048576));
    /* Exercise the native reader too. A remote ring alias must prevent
     * publication even when the original ring itself is pristine. */
    for(alias_page=16111;alias_page<16127;alias_page++) {
        struct pro121_efi_expected x={.nonce=1,.exited=2,.page=0x200000,.smi=5};
        struct pro121_efi_snapshot empty={0};
        assert(!pro121_collect(reader,&x));
        assert(!memcmp(&x.live,&empty,sizeof(empty)));
        assert(!retained && !physical && opened==closed);
    }
    alias_page=0;
    puts("Pro pre-wake comparison PASS omitted blocks=2048 remote aliases=18 hardware=0");
}
#endif

#ifdef PRO121_AUX
static unsigned injection,reads,mode;
static bool inject(unsigned off,unsigned n,uint32_t *out) {
    if (!words(off,n,out)) return false;
    if (++reads==injection) {
        if (!mode) return false;
        *out=mode==1 ? UINT32_MAX : *out^1;
    }
    return true;
}
#ifdef PRO121_IRQ
static unsigned bad_config;
static uint32_t wrong_config(unsigned off) {
    return off==bad_config?UINT32_MAX:model_config(off);
}
#endif
#ifdef PRO121_PSR_DRY
static bool fixture_safe(void) {
    return opened==closed && !physical && admitted();
}
static uint32_t port_config(unsigned off) {
    return off==bad_config ? UINT32_MAX : config(off);
}
static void port_cases(struct pro121_reader reader,struct pro121_efi_expected *x,
                       struct pro121_aux *a) {
    const unsigned n=PRO121_AUX_MAPS;
    x->observed=1;
    assert(!psr_baseline(a,x->observed,n,n,true));
    quiet_bank=true;
    assert(pro121_aux_collect(&reader,x,a));
    assert(psr_baseline(a,x->observed,n,n,true));
    assert(!psr_baseline(a,x->observed,n,n-1,true));
    assert(!psr_baseline(a,x->observed,n,n,false));
    for (unsigned i=0;i<4;i++) {
        struct pro121_irq_sample *q=&a->irq[i];
        uint32_t *fields[]={&q->command,&q->pin,&q->msi};
        for (unsigned j=0;j<12;j++) {
            uint32_t *v=j<9 ? &q->raw[j] : fields[j-9];
            *v^=1;
            assert(!psr_baseline(a,x->observed,n,n,true));
            *v^=1;
        }
        uint64_t saved=q->end;
        q->end=q->begin;
        assert(!psr_baseline(a,x->observed,n,n,true));
        q->end=saved;
    }
    struct psr_trace trace={0};
    struct psr_observer observer={&reader,x,fixture_safe,&trace};
    unsigned start=opened;
    assert(psr_observe(&observer) && opened-start==112 && fixture_safe());
    assert(trace.count==112);
    for (unsigned i=0;i<trace.count;i++)
        printf("pro121-psr-read: n=%u offset=%u value=%u\n",i,trace.row[i].offset,trace.row[i].value);
    trace.count=0; /* Independent manual port check after the full trace. */
    uint64_t ticket=psr_reserve(&pro121_psr_slot);
    struct psr_observation binding={&observer,x->nonce};
    struct psr_port p={.self=&p,.ctx=&binding,.ticket=ticket,
                       .bound=observer_bound,.load=observer_load};
    struct psr_source s={0};
    assert(ticket && port_held(&p,ticket) && !psr_observe(&observer));
    assert(!port_io(&p).set_masked && !psr_start(&s,port_io(&p),ticket));
    x->nonce++;
    assert(!port_held(&p,p.ticket));
    x->nonce--;
    assert(psr_leave(&pro121_psr_slot,ticket,true) && !port_held(&p,ticket));
    x->synthetic=true;
    assert(!psr_observe(&observer));
    x->synthetic=false;
    for (fault=SMI;fault<=CPU;fault++) {
        samples=0;
        assert(!psr_observe(&observer) && fixture_safe());
    }
    fault=CLEAN;
    reader.config=port_config;
    const unsigned pci[]={4,0x34,0x3c,0x90};
    for (unsigned i=0;i<4;i++) {
        bad_config=pci[i];
        assert(!psr_observe(&observer));
    }
    reader.config=config;
    reader.words=inject;
    for (mode=0;mode<3;mode++) for (injection=1;injection<=112;injection++) {
        reads=0;
        assert(!psr_observe(&observer) && reads>=injection && fixture_safe());
    }
    reader.words=words;
    for (fault=MAP;fault<=LEAK;fault++) {
        assert(!psr_observe(&observer));
        if (fault>=UNMAP) {
            assert(retained && !fixture_safe() && !psr_observe(&observer));
            /* Discard the quarantined fixture, never retry through its window. */
            physical=0;
            retained=false;
            closed=opened;
        }
    }
    fault=CLEAN;
    quiet_bank=false;
    x->observed=0;
    puts("Pro PSR port PASS baseline=48 read faults=336 cleanup=5 setter=absent hardware=0");
}
#endif
static void aux_cases(struct pro121_reader reader,struct pro121_efi_expected *x) {
    struct pro121_aux a;
    assert(!allowed(0x43210,1) && !allowed(0x43214,2) && !allowed(0x45401,1));
    assert(pro121_aux_collect(&reader,x,&a) && a.guards==3 && a.samples==2);
    assert(opened==4123+PRO121_AUX_MAPS && closed==opened && !memcmp(a.raw[0],a.raw[1],sizeof(a.raw[0])));
#ifdef PRO121_IRQ
    assert(a.irq_count==4 && PRO121_AUX_MAPS==89);
    for(unsigned i=0;i<4;i++) {
        assert(a.irq[i].begin<a.irq[i].end && a.irq[i].raw[1]==1 && a.irq[i].raw[8]==37);
        assert(a.irq[i].msi==0xd005 && a.irq[i].pin==0x100);
        if(i%2)assert(a.irq[i].begin>a.end[i/2]);
        else assert(a.irq[i].end<a.begin[i/2]);
    }
    assert(!allowed(0x64830,1) && !allowed(0x64838,2) && !allowed(0x44470,1));
#ifdef PRO121_PSR_DRY
    port_cases(reader,x,&a);
#endif
    struct pro121_reader bad=reader;
    bad.config=wrong_config;
    const unsigned pci[]={4,0x34,0x3c,0x90};
    for(unsigned i=0;i<4;i++) {
        bad_config=pci[i];
        assert(!pro121_aux_collect(&bad,x,&a) && !a.irq_count && !a.samples);
    }
#endif
    reader.words=inject;
    for (mode=0;mode<3;mode++) for (injection=1;injection<=PRO121_AUX_MAPS;injection++) {
        reads=0;
        bool ok=pro121_aux_collect(&reader,x,&a);
#ifdef PRO121_IRQ
        /* guard(13), irq(9), pair half(7), irq(9), guard(13), repeat. */
        unsigned pos=injection>38?injection-38:injection;
        bool data=pos>=14 && pos<=38;
        bool mask=pos==14 || pos==17 || pos==30 || pos==33;
        assert(ok==((mode==2 && data) || (mode==1 && mask)));
        if(ok) {
            bool changed=memcmp(a.raw[0],a.raw[1],sizeof(a.raw[0]))!=0;
            for(unsigned i=1;i<4;i++)
                changed|=memcmp(a.irq[0].raw,a.irq[i].raw,sizeof(a.irq[0].raw))!=0;
            assert(changed);
        }
#else
        bool data=(injection>=14 && injection<=20) || (injection>=34 && injection<=40);
        assert(ok==(mode==2 && data));
        if (ok) assert(memcmp(a.raw[0],a.raw[1],sizeof(a.raw[0])));
#endif
        assert(!retained && !physical && opened==closed);
    }
    x->smi++;
    assert(!pro121_aux_collect(&reader,x,&a) && !a.samples);
    x->smi--;
    printf("Pro display readers PASS guarded=%u injections=%u hardware=0\n",
           PRO121_AUX_MAPS,3*PRO121_AUX_MAPS);
}
#endif
#ifdef PRO121_ROUTING
static struct srv_acpi_mcfg_allocation allocation={.present=true,.base_address=0xe0000000};
static struct pci_device devices[8];
static unsigned device_total;
static const char *backend;
uint64_t acpi_mcfg_allocation_count(void) { return 1; }
const struct srv_acpi_mcfg_allocation *acpi_mcfg_allocation_at(uint64_t i) {
    assert(!i);
    return &allocation;
}
const char *pci_config_backend_name(void) { return backend; }
uint64_t pci_device_count(void) { return device_total; }
const struct pci_device *pci_device_at(uint64_t i) {
    assert(i<device_total);
    return &devices[i];
}
static unsigned words_read,fail_word;
static uint32_t fake_route(unsigned i,unsigned off) {
    assert(i<7 && !(off&3));
    if (++words_read==fail_word) return UINT32_MAX;
    if (!off) return (uint32_t)route_specs[i].id<<16 | 0x8086;
    if (off==8) return (uint32_t)route_specs[i].cls<<16;
    if (off==12 && i>=2) return 1u<<16;
    return 0;
}
static void route_cases(void) {
    gpu=&devices[1];
    for (unsigned i=0;i<7;i++) {
        devices[i]=(struct pci_device){.device=route_specs[i].devfn>>3,
            .function=route_specs[i].devfn&7,.vendor_id=0x8086,.device_id=route_specs[i].id};
    }
    for (unsigned n=0;n<7;n++) {
        memset(route_devices,0,sizeof(route_devices));
        device_total=7;
        backend="ecam";
        allocation.start_bus=0;
        if (n==1) backend="legacy-cf8";
        if (n==2) allocation.start_bus=1;
        if (n==3) device_total=6;
        if (n==4) { device_total=8; devices[7]=devices[0]; }
        if (n==5) {
            device_total=8;
            devices[7]=(struct pci_device){.device=1,.class_code=6,.subclass=4};
        }
        if (n==6) devices[2].device_id^=1;
        assert(route_bind()==(n==0));
    }
    for (unsigned n=0;n<7;n++) for (unsigned j=0;j<4;j++) {
        struct route_snapshot s={0};
        words_read=0;
        fail_word=j+1;
        for (unsigned k=0;k<n;k++) fail_word+=route_specs[k].count;
        assert(!route_sample(&s,fake_route) && s.reads==fail_word && !s.end);
    }
    struct route_snapshot s={0};
    words_read=fail_word=0;
    assert(route_sample(&s,fake_route) && s.reads==81 && !route_sample(&s,fake_route));
    puts("PASS route binding refusals=6 identity faults=28 reads=81 hardware=0");
}
#endif
int main(void) {
#ifdef PRO121_ROUTING
    route_cases();
#endif
    return_inputs();
    root=4096;
    gpu=&fake;
    assert(!allowed(0x22030,1) && !allowed(0x1000000,1) && !allowed(0x800000,1025));
    for (fault=CLEAN;fault<=CPU;fault++) {
        physical=fault==BUSY ? 4096 : 0;
        retained=false;
        opened=closed=pass=samples=0;
        struct pro121_reader reader=hardware;
        reader.cpu=sample_cpu;
        struct pro121_efi_expected x={.nonce=1,.exited=2,.page=0x200000,.smi=5};
        struct pro121_efi_snapshot empty={0};
        bool valid=pro121_collect(&reader,&x);
        assert(valid==(fault==CLEAN));
        if (fault==FIRST_DRIFT || fault==DRIFT) assert(pass==2);
        if (valid) assert(opened==4123 && pass==2 && x.live.aliases==1032194);
        else assert(!memcmp(&x.live,&empty,sizeof(empty)));
#ifdef PRO121_FIRST
        if (valid) prewake_coverage(&reader);
#endif
#ifdef PRO121_AUX
        if (valid) aux_cases(reader,&x);
#endif
        assert(retained==(fault==UNMAP || fault==WRONG || fault==LEAK));
        if (retained) assert(opened==1 && !closed && !admitted());
        else assert(opened==closed && (fault==BUSY || !physical));
    }
    printf("Pro native reader PASS cases=%u windows=4123 hardware=0\n",CPU+1);
}
