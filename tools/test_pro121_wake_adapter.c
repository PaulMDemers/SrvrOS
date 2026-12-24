/* Run each case as a fresh boot. Only the register pages, platform and
 * clock are synthetic. Use the real Pro adapter and shared access core. */
#if defined(PRO121_STREAM_VM) || defined(PRO121_PAT_VM)
#include <stddef.h>
/* Keep fixture symbols distinct from the guest's real USB and EFI paths. */
#define bootloader_info_request stream_mock_bootloader_info_request
#define executable_cmdline_request stream_mock_executable_cmdline_request
#define pci_device_count stream_mock_pci_device_count
#define pci_device_at stream_mock_pci_device_at
#define pci_read_config32 stream_mock_pci_read_config32
#define pci_read_config16 stream_mock_pci_read_config16
#define pci_read_config8 stream_mock_pci_read_config8
#define vmm_virt_to_phys_in_space stream_mock_vmm_virt_to_phys_in_space
#define vmm_map_page_in_space stream_mock_vmm_map_page_in_space
#define vmm_unmap_page_in_space stream_mock_vmm_unmap_page_in_space
#define vmm_diagnostic_kernel_alias stream_mock_vmm_diagnostic_kernel_alias
#define pro121_first_ready stream_mock_pro121_first_ready
_Noreturn void pro121_stream_failure(const char *);
#define assert(e) do { if(!(e))pro121_stream_failure(#e "\n"); } while(0)
#define memcpy __builtin_memcpy
#define memcmp __builtin_memcmp
#else
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#endif
#include <limine.h>
#include <srvros/vmm.h>
#include <srvros/intel_gt_preflight.h>
#include <srvros/intel_gt_firmware.h>
#include <srvros/intel_ggtt_invalidate.h>
static uint32_t pages[17][1024];
#define BACKING_VA ((uintptr_t)pages)
static uint64_t phys[17],flags[17],clock_us;
static unsigned fault_case;
static uint32_t *mock_bcs;
static uint64_t now(void *ctx) {
    (void)ctx;
    if(clock_us==2000 && fault_case==13) {
        mock_bcs[0x38/4]=0;
        mock_bcs[0x3c/4]=0;
    }
    return ++clock_us;
}
static bool p121_irq_off(void){return true;}
#include <srvros/pci.h>
#include "../kernel/src/arch/x86_64/io.h"
struct backing {struct {uint64_t cr3; const struct pci_device *pch,*gpu;} common;};
struct pro121_gt {
    struct backing *a;
    struct display_access_token token;
    unsigned asls,swsci,retired,view;
    bool nvs,firmware,uncertain;
};
static bool p121_gt_live(struct pro121_gt *g){return display_access_held(&g->token);}
#define p121_gt_guard p121_gt_live
#define p121_gt_endpoint(g,ep) ((void)(ep),p121_gt_live(g))
#define p121_gt_page_ok(g,p) ((void)(p),p121_gt_live(g))
#define backing_range_reserved(p,n) ((p)>=0xc0000000ull)
static void mock_printf(const char *fmt,...) {
#if defined(PRO121_STREAM_VM) || defined(PRO121_PAT_VM)
    (void)fmt;
#else
    if(!getenv("PRO121_REPORT"))return;
    va_list ap;
    va_start(ap,fmt);
    for(;*fmt;fmt++) {
        if(*fmt!='%')putchar(*fmt);
        else {
            assert(fmt[1]=='u');
            printf("%llu",(unsigned long long)va_arg(ap,uint64_t));
            fmt++;
        }
    }
    va_end(ap);
#endif
}
#define console_printf mock_printf
volatile struct limine_bootloader_info_request bootloader_info_request;
volatile struct limine_executable_cmdline_request executable_cmdline_request;
static const struct pci_device config[]={{.device=0},{.device=3},{.device=31},{.device=2}};
static unsigned smi_reads;
uint64_t pci_device_count(void){return 4;}
const struct pci_device *pci_device_at(uint64_t i){return &config[i];}
uint32_t pci_read_config32(const struct pci_device *p,uint8_t reg) {
    if(p==config && !reg)return 0x16048086;
    if(p==config+1) {
        if(!reg)return 0x160c8086;
        if(reg==8)return 0x04030009;
        if(reg==0x2c)return fault_case==18?0x011b106b:0x013f106b;
        if(reg==0x10)return 0xc1810004;
        if(reg==0x14)return 0;
    }
    if(p==config+2 && !reg)return 0x9cc38086;
    if(p==config+2 && reg==0x40)return fault_case==20?0x1800:0x1801;
    if(p==config+3 && reg==0xe8)return 0x8000;
    if(p==config+3 && reg==0xa4)return 0x03060013;
    assert(p==config+3 && reg==0xa8);
    return fault_case==13?256:0;
}
uint16_t pci_read_config16(const struct pci_device *p,uint8_t reg) {
    if(p==config+1 && reg==4)return 6;
    assert(p==config+2 && reg==0xa0);
    return 0;
}
uint8_t pci_read_config8(const struct pci_device *p,uint8_t reg) {
    if(p==config && reg==0x54)return 32;
    assert(p==config+2 && reg==0x44);
    return 128;
}
static uint32_t mock_inl(uint16_t port) {
    assert(port==0x1830+(smi_reads%2)*4);
    smi_reads++;
    if(fault_case==17 && smi_reads==3)pages[1][0x204/4]=1;
    return fault_case==19 && smi_reads==4?UINT32_MAX:0;
}
#define inl mock_inl
#ifdef PRO121_FIRST
/* Isolate the final EFI binding gate from the earlier backing gate. */
enum { MISSING_BACKING=21, REJECTED_BINDING=22 };
static unsigned binding_checks;
bool pro121_first_ready(void){
    binding_checks++;
    return fault_case!=REJECTED_BINDING;
}
#endif
#ifdef SRVROS_PRO121_HELD
static unsigned point,cut;
static bool survey_point(unsigned n) {
    assert(n==++point && n<=3 && p121_irq_off());
    return cut!=n;
}
#endif
#ifdef SRVROS_PRO121_PAT
#include "../kernel/src/drivers/pro121_pat.h"
static unsigned views,checks[2];
static bool p121_pat_before(const struct pro121_gt *g) {
    (void)g;
    struct x86_cache_snapshot s={
        .cpu={{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x11000,39,0x10000},
        .status=CACHE_OBSERVED,.def_type=0x800,.pat=0x0000010500070406ull};
    if(cut==4)s.cpu.cr0=0;
    if(cut==5)s.pat|=7u<<24;
    if(cut==6)s.def_type=0x806;
    return p121_pat_uc(&s);
}
static bool p121_pat_unique(struct pro121_gt *g,uint64_t va) {
    (void)g;
    assert(va>BACKING_VA && (va-BACKING_VA)/4096<17);
    unsigned i=(va-BACKING_VA)/4096;
    assert(phys[i]==P121_PAT_PAGE && flags[i]==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_WRITE_THROUGH));
    return cut!=7+views++;
}
static bool p121_pat_survey(unsigned n);
#endif
#define SRVROS_PRO121_TIMELINE
#include "../kernel/src/drivers/pro121_wake.inc"
_Static_assert(P121_SA_STATUS==INTEL_GGTT_INVALIDATE_REGISTER,"wrong System Agent offset");

#ifdef SRVROS_PRO121_PAT
static bool p121_pat_survey(unsigned n) {
    assert(n<=1 && point==1+2*n);
    unsigned k=++checks[n];
    uint32_t *page=pages[P_TLB+1];
    if(cut==9 && !n && k==3)return false;
    if(cut==10 && n && k==5)return false;
    if(cut==11 && !n && k==4)page[0xe4/4]^=1;
    if(cut==12 && n && k==5)page[0xe0/4]^=1;
    if(cut==13 && n && k==1)page[0xe4/4]^=1;
    if(cut==14 && !n && k==3)clock_us+=1001;
    return true;
}
#endif

static unsigned slot(uint64_t root,uint64_t va) {
    unsigned i=(va-BACKING_VA)/4096;
    assert(root==1 && i>=1 && i<=P_COUNT && va==p121_va(i-1));
    return i;
}
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *pa) {
    *pa=phys[slot(root,va)];return *pa!=0;
}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t f) {
    unsigned i=slot(root,va);
    assert(!phys[i] && (f&VMM_PAGE_NO_EXECUTE) && !!(f&VMM_PAGE_WRITABLE)==(i==P_REQ+1));
#ifdef SRVROS_PRO121_PAT
    assert(!!(f&VMM_PAGE_WRITE_THROUGH)==(pa==P121_PAT_PAGE));
#endif
    if(fault_case==1 && i==P_ENGINE+2)return false;
    phys[i]=pa;flags[i]=f;return true;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *pa) {
    unsigned i=slot(root,va);
    if(fault_case==4 && i==P_REQ+1)return false;
    *pa=phys[i];phys[i]=0;return true;
}
bool vmm_diagnostic_kernel_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t count,
        unsigned bits,struct vmm_alias_observation *leaf,struct vmm_range_observation *detail) {
    unsigned i=slot(root,va);
    assert(phys[i]==pa && count==1 && bits==39 && !detail);
    *leaf=(struct vmm_alias_observation){.pages=1,.leaf_sizes=1,.no_execute=1,
        .writable=!!(flags[i]&VMM_PAGE_WRITABLE),.pat_index=(flags[i]>>3)&3};
    unsigned request=pages[P_REQ+1][(INTEL_GT_REQUEST&4095)/4]&1;
    if(fault_case!=2)pages[P_ACK+1][(INTEL_GT_ACK&4095)/4]=request;
    if(fault_case==3 && request)pages[P_FW+1][0x200/4]=1;
    return true;
}
#ifdef PRO121_INIT_AUDIT
#include "pro121_observation_ram.inc"
#if defined(PRO121_CONSOLIDATION_TEST) && !defined(PRO121_LINEAR)
#include "pro121_consolidation.inc"
#endif
#else
static void protect_ring(void) {
    static uint64_t pt[1048576];
    struct scanout_interval other={0};
    const uint64_t base=0x80000000,end=0x84000000;
    assert(!p121_ring_held() && !intel_bdw_bcs_port_sealed());
    assert(intel_bdw_bcs_port_claim(&other));
    assert(!p121_reserve_ring() && !p121_ring_serial);
    assert(intel_bdw_bcs_port_lend(&other,pt));
    assert(!p121_reserve_ring() && intel_bdw_bcs_port_lent(&other,pt));
    assert(intel_bdw_bcs_port_return(&other,pt) && intel_bdw_bcs_port_release(&other));
    assert(p121_reserve_ring() && p121_reserve_ring());
    scanout_interval_release(&p121_ring);
    assert(p121_ring_held());
    for(unsigned i=16111;i<16127;i++) {
        pt[i]=(base+4096ull*(i+1))|1;
        assert(!scanout_interval_claim(&other,0xc0000000,0xb0000000,0x10000000,
            P121_RING_FENCE,(struct scanout_space_range){i,1}));
    }
    assert(!scanout_interval_claim_driver(&other,pt,0xc0000000,0xb0000000,0x10000000,
        P121_RING_FENCE,(struct scanout_space_range){8704,7423}));
    assert(scanout_interval_claim(&other,0xc0000000,0xb0000000,0x10000000,
        P121_RING_FENCE,(struct scanout_space_range){8704,7407}));
    scanout_interval_release(&other);
    assert(!p121_ring_backing(pt,16127,base,end));
    for(unsigned i=16111;i<16127;i++) {
        pt[i]^=4096;
        assert(!p121_ring_backing(pt,1048576,base,end));
        pt[i]^=4096;
    }
    p121_ring_verified=p121_ring_backing(pt,1048576,base,end);
    assert(p121_ring_verified);
}

#endif
#ifdef PRO121_PAT_VM
int pro121_pat_vm(unsigned which,char *line) {
    fault_case=which%100;
    cut=which/100;
    assert(fault_case==16 || fault_case==17);
#elif defined(PRO121_STREAM_VM)
int pro121_stream_vm(void) {
    fault_case=17;
#else
int main(int argc,char **argv) {
    assert(argc==2);
#if defined(PRO121_CONSOLIDATION_TEST) && !defined(PRO121_LINEAR)
    if(!strcmp(argv[1],"--classes"))return consolidation_test();
#endif
    fault_case=atoi(argv[1]);
#ifdef SRVROS_PRO121_HELD
    cut=fault_case/100;
    fault_case%=100;
#ifdef SRVROS_PRO121_PAT
    assert(cut<=17 && (fault_case==16 || fault_case==17));
#else
    assert(cut<=3 && (fault_case==16 || fault_case==17));
#endif
#endif
#endif
#ifdef PRO121_INIT_AUDIT
#if defined(PRO121_LINEAR) && !defined(PRO121_STREAM_VM)
    assert(fault_case<=55);
#elif defined(PRO121_COMPARE) && !defined(PRO121_STREAM_VM)
    assert(fault_case<=57);
#elif defined(PRO121_CONSOLIDATION_TEST)
    assert(fault_case<=LAST_WALK_FAULT);
#else
    assert(fault_case<=CPU_ALIAS);
#endif
    assert(p121_reserve_ring() && !p121_ring_verified);
    p121_ring_verified=ram_observation();
#ifdef PRO121_CONSOLIDATION_TEST
    if(fault_case>=DRIFT_WALK && fault_case<=LAST_WALK_FAULT)assert(injected==(fault_case<TORN_WALK?1u:2u));
#endif
    assert(p121_ring_verified==(fault_case<REMOTE_RING));
#else
    protect_ring();
#endif
#ifdef PRO121_PAT_VM
    assert(p121_recipe(line));
#elif defined(PRO121_STREAM_VM)
    char line[]=PRO121_FIRST_PREFIX "0123456789abcdef";
    assert(p121_recipe(line));
#else
    char line[600];
    assert(fgets(line,sizeof(line),stdin));
    line[strcspn(line,"\n")]=0;
    assert(p121_recipe(line));
    char bad[650];
    snprintf(bad,sizeof(bad),"%s srvros.audio=pro121",line);
    assert(!p121_recipe(bad) && !p121_recipe(line+1));
#endif
    struct limine_executable_cmdline_response cmd={.cmdline=line};
    struct limine_bootloader_info_response b={.name="Limine",.version="11.4.1"};
    struct limine_firmware_type_response efi={.firmware_type=LIMINE_FIRMWARE_TYPE_EFI64};
    executable_cmdline_request.response=&cmd;bootloader_info_request.response=&b;p121_efi.response=&efi;
    struct backing a={.common={.cr3=1,.pch=config+2,.gpu=config+3}};
    struct pro121_gt g={.a=&a,.asls=0x400000,.swsci=0x8000,.view=2,.retired=6,.nvs=true};
    struct intel_gt_preflight_result gt={.status=GTP_OBSERVED,.maps=4};
    struct intel_fw_result fw={.status=IFW_OBSERVED,.maps=2};
    for(unsigned n=0;n<2;n++){
        gt.sample[n].requests=0x10000;
        fw.sample[n].reads=INTEL_FW_WORDS;
        fw.sample[n].words[5]=pages[1][5]=0x02000000;
        fw.sample[n].words[6]=pages[1][0x58/4]=31;
    }
    if(fault_case==5)fw.sample[1].words[10]=1;
    if(fault_case==6)efi.revision=1;
    if(fault_case==7)pages[P_REQ+1][(INTEL_GT_REQUEST&4095)/4]=2;
    if(fault_case==8)pages[P_ENGINE+1][0x30/4]=UINT32_MAX;
    if(fault_case==9)line[0]='X';
    if(fault_case==10)pages[P_TLB+1][0x260/4]=2;
    if(fault_case==11)pages[P_SA+1][2]=1;
    if(fault_case==12)pages[P_PIPE+1][0x180/4]=UINT32_MAX;
    if(fault_case==14)pages[P_MSG+1][0x38/4]=UINT32_MAX;
    mock_bcs=pages[P_ENGINE+5];
    if(fault_case==15)mock_bcs[0x30/4]=UINT32_MAX;
    if(fault_case==13) {
        mock_bcs[0x38/4]=65990656;
        mock_bcs[0x3c/4]=61441;
        pages[P_TLB+1][0xd0/4]=pages[P_MSG+1][0x28/4]=0x5f;
        for(unsigned i=0;i<6;i++)pages[P_MSG+1][i]=0x10;
        pages[P_MSG+1][0x40/4]=1;
        pages[P_RESET+1][0x120/4]=3<<25;
        pages[P_THREAD+1][0x64/4]=3;
        pages[P_TLB+1][0x270/4]=1;
        pages[P_ENGINE+5][0x2d0/4]=2;
        pages[P_ENGINE+1][0x9c/4]=512;
        pages[P_PIPE+1][0x180/4]=0x80000000;
        pages[P_PIPE+1][0x19c/4]=4096;
    }
    if(fault_case==16 || fault_case==17) {
        for(unsigned i=0;i<5;i++)pages[P_ENGINE+1+i][0x234/4]=1;
        if(fault_case==17) {
            mock_bcs[0x38/4]=65990656;
            mock_bcs[0x3c/4]=61441;
        }
        pages[P_ENGINE+1][0x9c/4]=pages[P_ENGINE+5][0x9c/4]=512;
        pages[P_PIPE+1][0x180/4]=0x80000000;
    }
#ifdef SRVROS_PRO121_PAT
    uint32_t *pat=pages[P_TLB+1];
    pat[0xe0/4]=0x000a0907;
    pat[0xe4/4]=0x3b2b1b0b;
    if(cut==15)pat[0xe0/4]=0xffffffff;
    if(cut==16)pat[0xe4/4]|=0x4000;
    if(cut==17)pat[0xe0/4]=pat[0xe4/4]=0;
#endif
    struct p121_wake w={.g=&g,.fw=&fw};
    assert(display_access_acquire(123,&g.token));
#ifdef PRO121_FIRST
    if(fault_case==MISSING_BACKING)p121_ring_verified=false;
#endif
    p121_run_wake(&w,&gt);
#ifdef SRVROS_PRO121_PAT
    if(cut>=4) {
        const unsigned expected[]={0,0,0,0,8,1,7,4,8,8,1,1,2,4};
        assert(w.pat.reads==expected[cut-4] && !p121_held_receipt(&w));
        assert(!g.uncertain && w.maps==w.retired && p121_ring_held());
        if(cut<=7)assert(!w.lease.write_attempts && !w.released);
        else assert(w.released && w.lease.writes==3 && !w.lease.pinned);
        assert(display_access_release(&g.token,true));
        return 0;
    }
    if(!cut) {
        assert(p121_pat_complete(&w) && w.pat.reads==8 && w.pat.views==2);
        for(unsigned i=0;i<2;i++) {
            assert(checks[i]==6 && w.pat.raw[i][0]==0x000a0907 && w.pat.raw[i][1]==0x3b2b1b0b);
            assert(w.pat.raw[i][2]==0x3b2b1b0b && w.pat.raw[i][3]==0x000a0907);
        }
        assert(pat[0xe0/4]==0x000a0907 && pat[0xe4/4]==0x3b2b1b0b);
    }
#endif
#ifdef SRVROS_PRO121_HELD
    assert(!g.uncertain && w.maps==16 && w.retired==16 && p121_ring_held());
    if(cut) {
        assert(point==cut && !p121_held_receipt(&w));
        if(cut==1)assert(!w.lease.write_attempts && !w.released);
        else assert(w.lease.writes==3 && w.released && w.readers.samples==cut-2);
        assert(display_access_release(&g.token,true));
        return 0;
    }
    assert(point==3 && p121_held_receipt(&w));
    w.controls.busy=1;
    assert(!p121_held_receipt(&w));
    w.controls.busy=0;
    w.controls.words[0][5]=1;
    assert(!p121_held_receipt(&w));
    w.controls.words[0][5]=0;
    w.controls.geometry^=16;
    assert(!p121_held_receipt(&w));
    w.controls.geometry^=16;
    w.controls.returned=false;
    assert(!p121_held_receipt(&w));
    w.controls.returned=true;
    assert(p121_held_receipt(&w));
#endif
#ifdef PRO121_FIRST
    if(!p121_ring_verified || fault_case==REJECTED_BINDING) {
        bool late=fault_case==REJECTED_BINDING;
        assert(binding_checks==(unsigned)late && w.phase==(late?5u:0u));
        assert(w.maps==(late?P_COUNT:0u) && w.retired==w.maps && !g.uncertain);
        assert(!w.lease.write_attempts && !w.lease.writes && !w.lease.pinned);
        assert(!w.bcs_count && !w.engines.reads && !w.observed && !w.released);
        assert(p121_ring_held() && p121_initialize(&w)==P121_BLOCKED);
        assert(display_access_release(&g.token,true));
#ifdef PRO121_STREAM_VM
        pro121_stream_failure("unexpected refusal\n");
#else
        puts("pre-wake refusal verified");
        return 0;
#endif
    }
#endif
    p121_report_wake(&w);
#if defined(PRO121_FIRST) && !defined(PRO121_INIT_AUDIT)
    assert(p121_ring_held() && !intel_bdw_bcs_port_claim(&w));
    assert(!w.observed && !w.engines.reads && !w.packets && p121_initialize(&w)==P121_BLOCKED);
    enum p121_entry expected=fault_case==16?P121_DISABLED:fault_case==17?P121_FIRMWARE:P121_BLOCKED;
    assert(p121_disposition(&w,1)==expected);
    if(expected) {
        for(unsigned i=0;i<6;i++) {
            w.bcs[0].words[i]^=1;
            assert(p121_disposition(&w,1)==P121_BLOCKED);
            w.bcs[0].words[i]^=1;
        }
        w.ring_serial++;
        assert(!p121_disposition(&w,1));
        w.ring_serial--;
        w.released=false;
        assert(!p121_disposition(&w,1));
        w.released=true;
        w.lease.borrows++;
        assert(!p121_disposition(&w,1));
        w.lease.borrows--;
        w.bcs[0].begin=w.awake_us-1;
        assert(!p121_disposition(&w,1));
    }
    assert(p121_ring_held());
    if(!g.uncertain)assert(display_access_release(&g.token,true));
    return 0;
#endif
    if(fault_case>=18) {
        assert(!g.uncertain && w.maps==16 && w.retired==16);
        if(fault_case==19)assert(w.routes==1 && w.released && w.lease.writes==3);
        else assert(!w.routes && !w.lease.writes && !smi_reads);
        assert(display_access_release(&g.token,true));
        return 0;
    }
    if(fault_case==16 || fault_case==17)assert(w.routes==3 && smi_reads==6);
    assert(intel_bdw_bcs_port_sealed() && !intel_bdw_bcs_port_claim(&w));
    assert(!intel_bdw_bcs_port_release(&p121_ring) && !intel_bdw_bcs_port_lend(&p121_ring,&w));
    assert(p121_ring_held());
#ifdef PRO121_STREAM_VM
    assert(binding_checks && w.released && w.maps==16 && w.retired==16 && w.bcs_count==5);
#endif
    if(fault_case==16 || fault_case==17) {
#ifdef PRO121_STREAMLINED
        assert(w.point_ticks && w.release_ticks>w.point_ticks);
#endif
        assert(p121_initialize(&w)==(fault_case==16?P121_DISABLED:P121_FIRMWARE));
        for(unsigned i=0;i<5;i++)for(unsigned j=0;j<6;j++) {
            w.bcs[i].words[j]^=1;
            assert(p121_initialize(&w)==P121_BLOCKED);
            w.bcs[i].words[j]^=1;
        }
        w.completion.pending=1;
        assert(p121_initialize(&w)==P121_BLOCKED);
        w.completion.pending=0;
        w.engines.words[0][0][0]=8;
        assert(p121_initialize(&w)==P121_BLOCKED);
        w.engines.words[0][0][0]=0;
        w.routes--;
        assert(!p121_initialize(&w));
        w.routes++;
        p121_ring_verified=false;
        assert(!p121_initialize(&w) && p121_ring_held());
        p121_ring_verified=true;
        assert(p121_initialize(&w));
        /* A valid opposite state followed by the original is still drift. */
        w.bcs[2].words[2]^=0x03eef000;
        w.bcs[2].words[3]^=0xf001;
        p121_track_ring(&w,2);
        w.bcs[2].words[2]^=0x03eef000;
        w.bcs[2].words[3]^=0xf001;
        p121_track_ring(&w,3);
        assert(!w.inherited && !p121_initialize(&w));
        assert(p121_ring_held());
        assert(w.lease.writes==3 && !g.uncertain && display_access_release(&g.token,true));
        return 0;
    }
    assert(p121_initialize(&w)==P121_BLOCKED);
    if(fault_case==2 || fault_case==3)assert(g.uncertain && w.lease.pinned && !w.released && w.lease.writes==2);
    else if(fault_case==4)assert(g.uncertain && w.released && !w.retired);
    else {
        assert(!g.uncertain && w.maps==w.retired && display_access_release(&g.token,true));
        if(!fault_case || fault_case==8 || fault_case>=10) {
            assert(w.maps==16 && w.released && w.lease.writes==3 && w.phase==8);
            if(fault_case==15)assert(!w.bcs_count && !w.guard_count);
            assert((fault_case==8 || fault_case==15)?!w.observed:(w.observed && w.engines.reads==60));
            if(!fault_case || fault_case==13) {
                assert(w.bcs_count==5 && w.bcs[0].words[3]==(fault_case==13?61441u:0u));
                for(unsigned i=1;i<5;i++)assert(!w.bcs[i].words[3]);
                assert(w.quiet_complete && w.stamps==6 && w.guard_complete && w.guard_count==10);
                assert(w.packets==2 && w.completion.complete && w.completion.reads==92 && w.readers.samples==2);
                assert(p121_pa(&w,P_TLB)==0xc0004000 && p121_pa(&w,P_SA)==0xc0101000);
                assert(p121_pa(&w,P_PIPE+2)==0xc0072000);
                if(fault_case==13) {
                    assert(w.completion.tlb_pending==4 && w.completion.flip_wait==16);
                    assert(w.completion.parser_idle==1 && w.readers.tp[1]==256);
                    assert(w.readers.primary==1 && w.readers.mismatch==1);
                }
            } else assert(!w.completion.complete && w.readers.samples<2);
        } else assert(!w.lease.writes && !w.observed);
    }
    return 0;
}
