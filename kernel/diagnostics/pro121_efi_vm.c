#ifdef PRO121_CPU_PARK
#include "pro121_cpu.h"
#endif
/* VM-only SrvrOS entry. No device startup, display attachment or live MMIO. */
#include "pro121_efi_import.h"
#ifdef PRO121_VTD_PAIR
#include "pro121_efi_pair.h"
#endif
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
#ifdef PRO121_WAKE_SURVEY
#include "pro121_efi_wake.h"
#endif
#include <srvros/vmm.h>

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

#ifdef PRO121_VTD_PAIR
// Match the independent legacy mock's high dwords. No guest MMIO.
static uint32_t pair_model(void *ctx,unsigned off) {
    unsigned *count=ctx;
    (*count)++;
    switch(off) {
    case 28:return 0x41000000;
    case 0:return 0x10;
    case 8:return 0x20660462;
    case 12:return 0xd2008c;
    case 16:return 0xf010da;
    case 20:return 0;
    case 32:return 0x123000;
    case 36:return 1;
    case 184:return 0x456007;
    case 188:return 2;
    default:return UINT32_MAX;
    }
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
#ifdef PRO121_VTD_PAIR
        unsigned count=0;
        if(!pro121_pair_sample(pair_model,&count,0x100123000ull,0x41000000) ||
           count!=30 || !pro121_pair_ready())finish("VT-d comparison refused\n");
#endif
#ifdef PRO121_WAKE_SURVEY
        if (!pro121_kernel_wake(&model)) finish("wake sample refused\n");
#endif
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
    x=expected;
    x.release=2;
    if (pro121_efi_import(&x,pro121_ticks())!=PRO121_EFI_BINDING ||
        pro121_efi_import(&expected,pro121_ticks())!=PRO121_EFI_CONSISTENT) finish("release or recheck refused\n");
    trace("PRO121 kernel import synthetic=1 rejects=9 grants=0\n");
    save(&expected,result);
}
