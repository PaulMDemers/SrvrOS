/* VM-only SrvrOS entry. No device startup, display attachment or live MMIO. */
#include "pro121_efi_import.h"
#include <limine.h>
#include <srvros/arch.h>
#include <srvros/pmm.h>
#include <srvros/sha256.h>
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

/* Independently regenerate fixture.zig's register stream and all raw PTE
 * words in private RAM. No field is seeded from the received page. */
static uint64_t entries[1048576];
static struct pro121_efi_expected expected={
    .release=1, .nonce=0x121abc, .cpu=0, .smi=5, .synthetic=true,
    .live={.device=0x162b8086,.subsystem=0x013f106b,.stolen=0x90000000,.aliases=1032194}
};
static void model(void) {
    static const uint32_t words[2*(7+8+32)]={
        0,0x162b8086,8,0x03000009,0x2c,0x013f106b,0x10,0xc0000004,
        0x14,0,0x18,0xb000000c,0x1c,0,
        0x6001c,0x09ff063f,0x70180,0x98000400,0x70188,10240,0x7019c,0,
        0x701a4,0,0x701ac,0,0x71180,0,0x72180,0,
        1,0x021ff04f
    };
    sha256_digest((const uint8_t *)words,sizeof(words),expected.live.registers);
    for (unsigned i=0;i<1048576;i++) entries[i]=0x90001001ull+(i<16383 ? 4096ull*i : 0);
    sha256_digest((const uint8_t *)entries,sizeof(entries),expected.live.ggtt);
}

_Noreturn void pro121_efi_vm_start(void) {
    trace("SrvrOS importer\n");
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) || !hhdm_request.response ||
        !memmap_request.response) finish("loader refused\n");
    arch_init();
    pmm_init(memmap_request.response,hhdm_request.response->offset);
    vmm_init();
    model();
    enum pro121_efi_result result=pro121_efi_import(&expected);
    if (result==PRO121_EFI_MISSING) finish("PRO121 kernel import missing record refused grants=0\n");
    if (result!=PRO121_EFI_CONSISTENT) {
        char code[]="refused 0\n";
        code[8]+=(char)result;
        finish(code);
    }
    trace("record matched\n");
    struct pro121_efi_expected x=expected;
#define REJECT(field,reason) do { x=expected; x.field^=1; \
    if (pro121_efi_import(&x)!=PRO121_EFI_##reason) finish("wrong rejection: " #field "\n"); } while (0)
    REJECT(synthetic,BINDING);
    REJECT(nonce,BINDING);
    REJECT(cpu,BINDING);
    REJECT(smi,BINDING);
    REJECT(live.registers[0],LIVE);
    REJECT(live.ggtt[31],LIVE);
    x=expected;
    x.release=2;
    if (pro121_efi_import(&x)!=PRO121_EFI_BINDING ||
        pro121_efi_import(&expected)!=PRO121_EFI_CONSISTENT) finish("release or recheck refused\n");
    finish("PRO121 kernel import synthetic=1 rejects=7 grants=0\n");
}
