#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <inttypes.h>
#define SRVROS_PRO112_PCI_PAIR
#include "../kernel/diagnostics/pro112_wlan.c"
#include "../kernel/diagnostics/pro112_aer.c"
static bool testing_aer, root_hidden;
static uint16_t refused;
static unsigned root_reads, endpoint_reads;

static struct pci_device devices[] = {
    {.device=28, .function=2}, {.bus=2}, {.bus=2}
};
static unsigned count = 2, reads, walks;
static bool alias, failed, drift;
static uint32_t bridge[64] = {
    [0]=0x8c148086,[1]=0x00100407,[2]=0x060400d5,[3]=0x00810040,
    [6]=0x00020200,[8]=0xa060a040,[13]=0x40,[16]=0x8010,[32]=0x9005,[36]=0xa00d,[40]=1
};
static uint32_t endpoint[64] = {
    [0]=0x43a014e4,[1]=0x08100006,[2]=0x02800003,[4]=0xa0600004,[6]=0xa0400004,
    [11]=0x0134106b,[13]=0x48,[18]=0x5801,[22]=0x6805,[26]=0x0044ac09,[43]=0x00020010,[0xd4/4]=0x400
};
uint64_t pci_device_count(void) { return count; }
const struct pci_device *pci_device_at(uint64_t i) { return &devices[i]; }
static bool emit;
static unsigned pair_reads, change_at;
void console_printf(const char *fmt, ...) {
    if (!emit) return;
    va_list args;
    va_start(args, fmt);
    while (*fmt) {
        if (*fmt != '%') putchar(*fmt);
        else {
            fmt++;
            assert(*fmt == 'x' || *fmt == 'u');
            printf(*fmt == 'x' ? "0x%016" PRIx64 : "%" PRIu64, va_arg(args, uint64_t));
        }
        fmt++;
    }
    va_end(args);
}
uint32_t pci_read_config32(const struct pci_device *d, uint8_t off) {
    assert(!(off & 3));
    reads++;
    if (d->bus && (off == 0x88 || off == 0xd4)) {
        static const unsigned order[] = {0x88,0xd4,0xd4,0x88};
        assert(d == devices + 1 && off == order[pair_reads % 4]);
        if (++pair_reads == change_at) return endpoint[off/4] ^ 1;
    }
    return (d->bus ? endpoint : bridge)[off/4];
}
bool pci_read_extended_config32(const struct pci_device *d, uint16_t off, uint32_t *v) {
    if (testing_aer) {
        assert(!(off & 3));
        assert((off >= 256 && off <= 280) || (!d->bus && off >= 300 && off <= 308));
        if (d->bus) endpoint_reads++; else root_reads++;
        *v = off == 256 ? (!d->bus && root_hidden ? 0 : 0x10001) :
            (off == 260 && drift ? 0x8000 : 0);
        return off != refused;
    }
    assert(d->bus == 2 && (off == 256 || off == 260 || off == 272));
    reads++;
    *v = off == 256 ? 1 : (drift && walks != 0);
    return !failed;
}
uint64_t vmm_kernel_address_space(void) { return 4096; }
bool vmm_diagnostic_kernel_physical_unmapped(uint64_t root, const struct vmm_physical_span *s,
        unsigned n, unsigned bits, const struct vmm_alias_ram *r, unsigned nr,
        struct vmm_alias_inventory *inv, struct vmm_unmapped_detail *why) {
    assert(root == 4096 && bits == 39 && n == 1 && nr == 1 && r->base == 4096 && inv);
    if (walks++ % 2) assert(s->physical == 0xa0400000 && s->pages == 512);
    else assert(s->physical == 0xa0600000 && s->pages == 8);
    inv->tables = 12; inv->leaves = 4321;
    if (alias && walks == 1) { why->walk.reason = VMM_ALIAS_PRESENT; return false; }
    return true;
}
static bool run(void) {
    struct limine_memmap_entry e = {.base=4096,.length=4096,.type=LIMINE_MEMMAP_USABLE}, *p=&e;
    struct limine_memmap_response m = {.entry_count=1,.entries=&p};
    walks = reads = pair_reads = 0;
    return pro112_wlan_baseline(&m);
}
int main(int argc, char **argv) {
    if (argc == 3) {
        emit = testing_aer = true;
        pro112_aer_capture(false);
        drift = argv[2][0] == '1';
        pro112_aer_capture(true);
        return 0;
    }
    if (argc == 2) {
        emit = true;
        return run() ? 0 : 1;
    }
    assert(run() && reads == 80 && walks == 4 && pair_reads == 8);
    for (change_at=1; change_at<=8; change_at++) assert(!run() && !pro112_wlan_rp03_device());
    change_at=0;
    endpoint[26]=0x0010ac09; assert(!run() && !pair_reads);
    endpoint[26]=0x0044ac09;
    endpoint[43]=0x00010010; assert(!run() && !pair_reads);
    endpoint[43]=0x00020010;
    endpoint[0x88/4]=UINT32_MAX; assert(!run() && pair_reads==1);
    endpoint[0x88/4]=1;
    endpoint[0xd4/4]=UINT32_MAX; assert(!run() && pair_reads==2);
    endpoint[0xd4/4]=0;
    assert(run() && pair_reads==8); /* Stable Ubuntu differences are evidence. */
    endpoint[0x88/4]=0;
    endpoint[0xd4/4]=0x400;
    for (unsigned i=0;i<2;i++) {
        bridge[18]=0x10000e|(i<<16);
        assert(run() && pro112_wlan_rp03_device()==bridge[18]);
    }
    count=3; assert(!run() && !reads && !pro112_wlan_rp03_device());
    count=1; assert(!run() && !reads);
    count=2; assert(!pro112_wlan_baseline(NULL) && !reads);
    endpoint[11]=0x0117106b; assert(!run() && !walks);
    endpoint[11]=0x0134106b;
    endpoint[5]=1; assert(!run() && !walks);
    endpoint[5]=0;
    endpoint[18]=0xfc01; assert(!run() && !walks);
    endpoint[18]=0x5801;
    failed=true; assert(!run() && !walks);
    failed=false; drift=true; assert(!run() && walks == 4);
    drift=false; alias=true; assert(!run() && walks == 4);
    testing_aer = true;
    pro112_aer_capture(false);
    assert(complete[0] && root_reads == 10 && endpoint_reads == 7);
    drift = true;
    pro112_aer_capture(true);
    assert(complete[1] && !samples[0][1].ue && samples[1][1].ue == 0x8000);
    struct aer_snapshot r = {0};
    root_hidden = true;
    root_reads = 0;
    assert(capture_one(devices,&r) && !r.extended && root_reads == 1);
    refused = 0x104;
    assert(!capture_one(devices+1,&r));
    endpoint[11] = 0x0117106b;
    endpoint_reads = 0;
    assert(!capture_one(devices+1,&r) && !endpoint_reads);
    puts("Pro11,2 WLAN configuration and alias guards passed");
}
