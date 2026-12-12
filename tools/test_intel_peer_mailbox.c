#include <assert.h>
#include <stdio.h>
#include <srvros/intel_peer_dma_tables.h>
#include <stdbool.h>
#include <srvros/vmm.h>

#define LIMINE_MEMMAP_ACPI_NVS 3
#define PEER_PCH_PMBASE 0x1800
static void console_printf(const char *fmt, ...) { assert(fmt); }
struct limine_memmap_entry { uint64_t base, length, type; };
struct limine_memmap_response { uint64_t entry_count; struct limine_memmap_entry **entries; };
static struct { struct limine_memmap_response *response; } memmap_request;
struct pci_device { unsigned unused; };
struct peer_pch_sample {
    uint64_t end, trap[4];
    unsigned pmcon, smi_enable, smi_status, trap_status;
};
static struct {
    struct peer_pch_sample pch[2];
    unsigned stage, switch_step;
    struct { unsigned writes; } pci, remap;
    struct { struct vmm_alias_ram ranges[1]; unsigned count; } ram;
} peer_trial;
struct edp_requester_sample { unsigned asls, swsci; };
static struct {
    struct { bool guard_mailbox; unsigned guard_stage; } live;
    struct edp_requester_sample requester;
    uint64_t guard_epoch;
} peer_graphics;
static struct {
    struct { struct { struct pci_device *gpu, *pch; } common; } backing;
} edp_session;
static unsigned fault;
static bool peer_pch_decode(const struct pci_device *d) { return d && fault != 1; }
static unsigned pci_read_config16(const struct pci_device *d, unsigned offset)
{ assert(d && offset == 0xa0); return fault == 2 ? 0 : 0x12e4; }
static unsigned inl(unsigned port) { assert(port == 0x1830); return fault == 3 ? 0 : 0x33; }
static unsigned pci_read_config32(const struct pci_device *d, unsigned offset)
{
    assert(d && (offset == 0xfc || offset == 0xe8));
    if (offset == 0xfc) return fault == 4 ? 0x8ad04190 : 0x8ad03190;
    return fault == 5 ? 0x8001 : 0x8000;
}
static bool edp_held(void *p) { return p == &edp_session && fault != 6; }
#include "../kernel/src/drivers/intel_peer_mailbox.inc"

#define PEER_ROOT 5
struct edp_adapter { struct { struct { uint64_t cr3; } common; } backing; };
static struct vmm_unmapped_detail peer_guard_conflict;
static unsigned scans;
static bool peer_display_held(void) { return fault != 7; }
bool vmm_diagnostic_page_aliases(uint64_t root, uint64_t physical, unsigned bits,
    const struct vmm_alias_ram *ram, unsigned count, unsigned *matches, struct vmm_unmapped_detail *leaf)
{
    assert(root == 4096 && bits == 39 && ram == peer_trial.ram.ranges && count == 1);
    assert(physical == 0x8ad03000 + (scans % 3) * 4096);
    ++scans;
    *matches = 1;
    leaf->physical = physical;
    return scans != 5;
}
#include "../kernel/src/drivers/intel_peer_conflict.inc"

static void conflict_test(void)
{
    struct edp_adapter a = {.backing.common.cr3=4096};
    peer_trial.ram.count = 1;
    peer_trial.stage = PEER_ROOT;
    peer_conflict_scan(&a, 0);
    peer_guard_conflict.walk.reason = VMM_ALIAS_PRESENT;
    peer_guard_conflict.physical = 0x8ad04000;
    peer_trial.remap.writes = 1;
    peer_conflict_scan(&a, 0);
    assert(!scans && !peer_conflict[0].valid);
    peer_trial.remap.writes = 0;
    peer_conflict_scan(&a, 0);
    assert(scans == 3 && peer_conflict[0].leaf.physical == 0x8ad04000);
    for(unsigned i=1; i<=3; ++i) assert(peer_conflict[i].valid && peer_conflict[i].hits == 1);
    peer_conflict_scan(&a, 1);
    assert(scans == 5 && peer_conflict[4].valid && !peer_conflict[5].valid && !peer_conflict[6].valid);
    assert(!peer_conflict[5].hits && !peer_conflict[5].leaf.physical);
    peer_conflict_report();
    puts("PASS admission conflict retained, three pages scanned, incomplete second scan marked");
}

int main(void)
{
    struct limine_memmap_entry region = {0x8ad03000, 12288, 3};
    struct limine_memmap_entry *entries[] = {&region, &region};
    struct limine_memmap_response map = {1, entries};
    struct pci_device gpu, pch;
    edp_session.backing.common.gpu = &gpu;
    edp_session.backing.common.pch = &pch;
    assert(peer_mailbox_route() && !peer_mailbox.checks && !peer_mailbox_nvs());
    peer_graphics.live.guard_mailbox = true;
    memmap_request.response = &map;
    assert(peer_mailbox_nvs());
    map.entry_count = 2;
    assert(!peer_mailbox_nvs());
    map.entry_count = 1;
    --region.length;
    assert(!peer_mailbox_nvs());
    ++region.length;
    region.type = 0;
    assert(!peer_mailbox_nvs());
    region.type = 3;
    assert(!peer_mailbox_route());
    peer_mailbox.nvs = true;
    assert(!peer_mailbox_route());
    peer_trial.pch[0] = (struct peer_pch_sample){.end=1,.pmcon=0x12e4,.smi_enable=0x33};
    for (fault = 1; fault <= 6; ++fault) assert(!peer_mailbox_route());
    fault = 0;
    assert(!peer_mailbox.checks && peer_mailbox_route() && !peer_mailbox_close());
    peer_trial.pch[1] = peer_trial.pch[0];
    assert(peer_mailbox_close());
    for (unsigned i = 0; i < 4; ++i) {
        peer_trial.pch[1].trap[i] = 1;
        assert(!peer_mailbox_close());
        peer_trial.pch[1].trap[i] = 0;
    }
    ++peer_trial.pch[1].smi_status;
    assert(!peer_mailbox_close());
    peer_mailbox_report();
    conflict_test();
    puts("PASS OpRegion bounds, firmware route changes, SMI and trap drift");
}
