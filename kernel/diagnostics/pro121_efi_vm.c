/* VM-only SrvrOS entry. No device startup, display attachment or live MMIO. */
#include "pro121_efi_import.h"
#include <limine.h>
#include <srvros/arch.h>
#include <srvros/pmm.h>
#include "pro121_efi_fixture.h"
#include <srvros/vmm.h>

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

_Noreturn void pro121_efi_vm_start(void) {
    trace("SrvrOS importer\n");
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) || !hhdm_request.response ||
        !memmap_request.response) finish("loader refused\n");
    arch_init();
    pmm_init(memmap_request.response,hhdm_request.response->offset);
    vmm_init();
    struct pro121_efi_expected expected={.synthetic=true};
    model.cpu(&expected.cpu,&expected.smi);
    enum pro121_efi_result result=pro121_efi_begin(&expected,pro121_ticks());
    if (result==PRO121_EFI_READY) {
        if (!pro121_collect(&model,&expected)) finish("survey refused\n");
        result=pro121_efi_import(&expected,pro121_ticks());
    }
    if (result==PRO121_EFI_MISSING) finish("PRO121 kernel import missing record refused grants=0\n");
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
    finish("PRO121 kernel import synthetic=1 rejects=9 grants=0\n");
}
