#ifdef PRO121_CPU_PARK
#include "pro121_cpu.h"
#endif
/* VM-only SrvrOS entry. No device startup, display attachment or live MMIO. */
#include "pro121_efi_import.h"
#include <limine.h>
#include "pro121_efi_return.h"
#include <srvros/acpi.h>
#include <srvros/heap.h>
#include <srvros/pci.h>
#include <srvros/serial.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include <srvros/arch.h>
#include <srvros/pmm.h>
#include "pro121_efi_fixture.h"
#ifdef PRO121_AUX
#include "pro121_aux.h"
#endif
#include <srvros/vmm.h>

#ifdef PRO121_ROUTING
#include "pro121_efi_routing.h"
static uint32_t route_fixture(unsigned i,unsigned off) {
    if (!off) return ((uint32_t)route_specs[i].id<<16)|0x8086;
    if (off==8) return (uint32_t)route_specs[i].cls<<16;
    if (off==12) return i>=2 ? 0x10000 : 0;
    if (off==4) return i==1 ? 0x100007 : 7;
    if (!i) {
        switch (off) {
        case 0x50:return 0x2c1;
        case 0x54:return 0x11;
        case 0x60:return 0xe0000001;
        case 0xb0:return 0x90000001;
        case 0xb4:return 0x8fe00001;
        case 0xb8:return 0x8f600001;
        case 0xbc:return 0x94000001;
        default:return 0;
        }
    }
    if (i==1) return off==0x20 ? 0x3001 : model_config(off);
    switch (off) {
    case 0x18:return (i-1)*0x10100;
    case 0x1c:return i==5 ? 0x6040 : 0xf0;
    case 0x20:return i==2 ? 0xfff0 : 0xc100c100+(i-3)*0x100010;
    case 0x24:return i==5 ? 0xd991cda1 : 0xfff0;
    default:return 0;
    }
}
#endif

extern volatile struct limine_rsdp_request rsdp_request;
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;

static void trace(const char *s) {
    while (*s) __asm__ volatile("outb %0,$0xe9"::"a"(*s++));
}
static _Noreturn void finish(const char *s) {
    trace(s);
    __asm__ volatile("outl %0,$0xf4"::"a"(16));
    for (;;) __asm__ volatile("cli; hlt");
}

#ifdef PRO121_STREAM_VM
int pro121_stream_vm(void);
_Noreturn void pro121_stream_failure(const char *message) {
    trace("stream assertion failed ");
    finish(message);
}
#endif

static bool fixture_safe(bool usb) { (void)usb;
#ifdef PRO121_CPU_PARK
    return pro121_cpu_safe();
#else
    return true;
#endif
 }

static _Noreturn void save(const struct pro121_efi_expected *x,enum pro121_efi_result result) {
    acpi_init(rsdp_request.response->address);
    heap_init();
    if (!timer_reference_init()) finish("clock refused\n");
    pci_init();
#ifdef PRO121_CPU_PARK
    pro121_cpu_run(result==PRO121_EFI_CONSISTENT);
#endif
    struct pro121_receipt receipt={.expected=x,.result=result,.release=pro121_loader_release(),
                                   .surveyed=result==PRO121_EFI_CONSISTENT};
    if (!pro121_save_receipt(&receipt,fixture_safe)) finish("save refused\n");
    trace("USB receipt saved and unmounted\n");
    arch_reboot_unattended();
}

_Noreturn void pro121_efi_vm_start(void) {
    trace("SrvrOS importer\n");
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) || !hhdm_request.response ||
        !memmap_request.response) finish("loader refused\n");
    serial_init();
    arch_init();
    console_printf("cmdline: %s\n",executable_cmdline_request.response->cmdline);
    pmm_init(memmap_request.response,hhdm_request.response->offset);
    vmm_init();
    struct pro121_efi_expected expected={.synthetic=true};
    model.cpu(&expected.cpu,&expected.smi);
    enum pro121_efi_result result=pro121_efi_begin(&expected,pro121_ticks());
    if (result==PRO121_EFI_READY) {
        if (!pro121_collect(&model,&expected)) finish("survey refused\n");
        result=pro121_efi_import(&expected,pro121_ticks());
    }
    if (result==PRO121_EFI_MISSING) {
        trace("PRO121 kernel import missing record refused grants=0\n");
        save(&expected,result);
    }
    if (result!=PRO121_EFI_CONSISTENT) {
        char code[]="refused 0\n";
        code[8]+=(char)result;
        finish(code);
    }
    trace("record matched\n");
#ifdef PRO121_FIRST
    /* An independent RAM table stands in for the pre-wake observer. */
    static uint64_t table[1048576];
    for (unsigned i=0;i<1048576;i++)
        table[i]=0x90001001ull+(i<16383 ? i*4096ull : 0);
    if (!pro121_table_equal(table,1048576) || pro121_table_equal(table,1048575) ||
        pro121_table_equal(NULL,1048576)) finish("table bounds failed\n");
    const unsigned fault[]={0,4159,4160,16110,16111,16126,16127,1048575};
    for (unsigned i=0;i<sizeof(fault)/sizeof(*fault);i++) {
        table[fault[i]]^=1ull<<(i*8);
        if (pro121_table_equal(table,1048576)) finish("drift missed\n");
        table[fault[i]]^=1ull<<(i*8);
    }
    trace("prewake table rejects=10 hardware=0\n");
#ifdef PRO121_STREAM_VM
    if(pro121_stream_vm()!=0)finish("stream failed\n");
#ifdef PRO121_LINEAR
    trace("linear accepted=1 unchanged=1 grouped=0 rejects=5 hardware=0\n");
#elif defined(PRO121_COMPARE)
    trace("classifiers accepted=2 unchanged=1 rejects=7 hardware=0\n");
#endif
    trace("stream walks=6 points=5 enabled-empty=1 released=1 private_frames=0 hardware=0\n");
#endif
#endif
#ifdef PRO121_AUX
#ifdef PRO121_ROUTING
    static struct route_snapshot pair[2];
    if (!route_sample(&pair[0],route_fixture)) finish("routing precheck failed\n");
#endif
    struct pro121_aux aux;
    if (!pro121_aux_collect(&model,&expected,&aux) || aux.samples!=2 || aux.guards!=3)
        finish("reader sampling refused\n");
#ifdef PRO121_ROUTING
    if (!route_sample(&pair[1],route_fixture)) finish("routing postcheck failed\n");
    route_log(pair,true,true);
#endif
    pro121_aux_log(&expected,&aux,0,0,true);
#ifdef PRO121_PSR_SOURCE_VM
    bool pro121_psr_vm(const struct pro121_aux *,void (*)(const char *));
    if (!expected.synthetic || pro121_reader_blockers(&aux,expected.observed,0,0,true,true) ||
        !pro121_psr_vm(&aux,trace)) finish("PSR simulation failed\n");
#endif
#endif
    struct pro121_efi_expected x=expected;
#define REJECT(field,reason) do { x=expected; x.field^=1; \
    if (pro121_efi_import(&x,pro121_ticks())!=PRO121_EFI_##reason) finish("wrong rejection: " #field "\n"); } while (0)
    REJECT(synthetic,BINDING);
    REJECT(nonce,BINDING);
    REJECT(exited,BINDING);
    REJECT(page,BINDING);
    REJECT(cpu,BINDING);
    REJECT(smi,BINDING);
    REJECT(live.registers[0],LIVE);
    REJECT(live.ggtt[31],LIVE);
#ifdef PRO121_MAPPING_TRACE
    REJECT(mapping.first.frame[31],CHANGED);
    REJECT(mapping.last.ring[0],CHANGED);
    REJECT(loader.pitch,CHANGED);
    REJECT(kernel.frame[0],LIVE);
    REJECT(kernel.ring[31],LIVE);
    trace("mapping rejects=5\n");
#endif
    x=expected;
    x.release=2;
    if (pro121_efi_import(&x,pro121_ticks())!=PRO121_EFI_BINDING ||
        pro121_efi_import(&expected,pro121_ticks())!=PRO121_EFI_CONSISTENT) finish("release or recheck refused\n");
    trace("PRO121 kernel import synthetic=1 rejects=9 grants=0\n");
    save(&expected,result);
}
