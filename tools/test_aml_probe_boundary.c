/* Exercise the actual native adapter's allocation and snapshot boundary. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "../ports/srvros/uacpi/kernel/probe.c"
#include "../ports/srvros/uacpi/kernel/pro81_sleep_aml.c"
static unsigned allocated,frees;
static bool fail_alloc;
static uint8_t firmware[256];
static struct pci_device device={.bus=0,.device=31,.function=3};
static bool delay_ok;
static uint64_t delay_us, elapsed_us;
static unsigned yields, sleep_markers;
static enum pro81_wake_checkpoint last_sleep_marker;
static void trace_sleep(enum pro81_wake_checkpoint marker) {
    if (sleep_markers % 2 == 0) assert(marker == PRO81_WAK_PNOT_SLEEP_ENTER);
    sleep_markers++;
    last_sleep_marker = marker;
}
bool timer_delay_us(uint64_t delay) {
    delay_us = delay;
    if (delay_ok) elapsed_us += delay;
    return delay_ok;
}
uint64_t timer_monotonic_us(void) { return elapsed_us; }
void scheduler_yield(void) { yields++; }
void *kmalloc(size_t size) { if(fail_alloc)return NULL;void *p=malloc(size);if(p)allocated++;return p; }
void kfree(void *p) { if(p) frees++;free(p); }
void console_printf(const char *fmt,...) { (void)fmt; }
void *pmm_phys_to_virt(uint64_t address) { assert(address==0x1000);return firmware; }
uint64_t pci_device_count(void) { return 1; }
const struct pci_device *pci_device_at(uint64_t index) { return index?NULL:&device; }
uint32_t pci_read_config32(const struct pci_device *d,uint8_t offset) { assert(d==&device && !(offset&3));return 0x10203040+offset; }
int main(void) {
    for(unsigned n=0;n<64;n++) { void *p=uacpi_kernel_alloc(n);assert(p && !((uintptr_t)p&15));assert(heap_bytes>=n+16);uacpi_kernel_free(p);assert(!heap_bytes); }
    assert(!uacpi_kernel_alloc(SIZE_MAX) && !uacpi_kernel_alloc(HEAP_BUDGET));
    void *all=uacpi_kernel_alloc(HEAP_BUDGET-16);assert(all && heap_bytes==HEAP_BUDGET);
    assert(!uacpi_kernel_alloc(0));uacpi_kernel_free(all);
    fail_alloc=true;assert(!uacpi_kernel_alloc(12) && !heap_bytes);fail_alloc=false;
    assert(!contains(UINT64_MAX-10,10,UINT64_MAX-5,6));
    struct limine_memmap_entry entry={.base=0x1000,.length=sizeof(firmware),.type=LIMINE_MEMMAP_ACPI_NVS};
    struct limine_memmap_entry *entries[]={&entry};
    struct limine_memmap_response map={.entry_count=1,.entries=entries};memory_map=&map;
    for(unsigned i=0;i<sizeof(firmware);i++)firmware[i]=(uint8_t)i;
    uint8_t *p=uacpi_kernel_map(0x1010,8);assert(p!=UACPI_MAP_FAILED && p[0]==16 && copy_count==1);
    assert(uacpi_kernel_map(0x1014,4)==p+4 && copy_count==1);
    uacpi_kernel_mmio_write32(p,0xabcdef12);assert(uacpi_kernel_mmio_read32(p)==0xabcdef12);
    assert(firmware[16]==16 && firmware[17]==17);
    assert(uacpi_kernel_map(0x10ff,2)==UACPI_MAP_FAILED);
    assert(uacpi_kernel_map(UINT64_MAX-1,4)==UACPI_MAP_FAILED);
    assert(uacpi_kernel_map(0x1000,0)==UACPI_MAP_FAILED);
    unsigned before=denied;uacpi_kernel_mmio_write64(firmware,0);assert(denied==before+1 && firmware[1]==1);
    uacpi_handle handle=NULL;
    assert(uacpi_kernel_io_map(0x62,1,&handle)==UACPI_STATUS_DENIED);
    assert(uacpi_kernel_pci_device_open((uacpi_pci_address){.segment=1,.device=31,.function=3},&handle)==UACPI_STATUS_DENIED);
    assert(uacpi_kernel_pci_device_open((uacpi_pci_address){.device=31,.function=3},&handle)==UACPI_STATUS_OK);
    uint32_t value=0;assert(!uacpi_kernel_pci_read32(handle,0,&value) && value==0x10203040);
    assert(!uacpi_kernel_pci_write32(handle,0,0xabcdef12));assert(!uacpi_kernel_pci_read32(handle,0,&value) && value==0xabcdef12);
    assert(pci_read_config32(&device,0)==0x10203040);
    assert(uacpi_kernel_pci_write32(handle,253,0)==UACPI_STATUS_DENIED);
    assert(uacpi_kernel_pci_read32(handle,SIZE_MAX,&value)==UACPI_STATUS_DENIED);
    const struct aml_pci_dword pci_entry = {
        .address = {.bus = 0, .device = 31, .function = 3}, .offset = 0x20, .value = 0xefa1,
    };
    const struct aml_live_ops model = {.pci_snapshot = &pci_entry};
    live_ops = &model;
    uint8_t byte;
    assert(!uacpi_kernel_pci_device_open(pci_entry.address, &handle));
    assert(!uacpi_kernel_pci_read32(handle, 0x20, &value) && value == 0xefa1);
    assert(uacpi_kernel_pci_read8(handle, 0x20, &byte) == UACPI_STATUS_DENIED);
    assert(uacpi_kernel_pci_read32(handle, 0x24, &value) == UACPI_STATUS_DENIED);
    assert(uacpi_kernel_pci_write32(handle, 0x20, 1) == UACPI_STATUS_DENIED);
    assert(uacpi_kernel_pci_device_open((uacpi_pci_address){.device = 31}, &handle) == UACPI_STATUS_DENIED);
    live_ops = NULL;
    for(size_t i=0;i<copy_count;i++) kfree(copies[i].data);
    assert(!heap_bytes && allocated==frees);
    early_wake.active = true;
    early_wake.trace = trace_sleep;
    delay_ok = true;
    uint64_t before_sleep = errors;
    uacpi_kernel_sleep(100);
    assert(delay_us == 100000 && elapsed_us == 100000 && yields == 0);
    assert(sleep_markers == 2 && last_sleep_marker == PRO81_WAK_PNOT_SLEEP_COMPLETE && errors == before_sleep);
    delay_ok = false;
    uacpi_kernel_sleep(100);
    assert(elapsed_us == 100000 && yields == 0);
    assert(sleep_markers == 4 && last_sleep_marker == PRO81_WAK_PNOT_SLEEP_FAILED && errors == before_sleep + 1);
    delay_us = 0;
    uacpi_kernel_sleep(101);
    assert(delay_us == 0 && yields == 0);
    assert(sleep_markers == 6 && last_sleep_marker == PRO81_WAK_PNOT_SLEEP_FAILED && errors == before_sleep + 2);
    early_wake.active = false;
    delay_ok = true;
    uacpi_kernel_sleep(1);
    assert(delay_us == 1000 && yields == 1 && sleep_markers == 6);
    live_ops = &sleep_ops;
    sleep_aml.gnvs = firmware;
    uint8_t *tcnt = firmware + 0x29;
    *tcnt = 4;
    uint64_t before_tcnt = denied;
    for (enum aml_phase phase = AML_NONE; phase <= AML_DISARM; phase++) {
        sleep_aml.phase = phase;
        if (phase != AML_WAKE) assert(uacpi_kernel_mmio_read8(tcnt) == 0);
    }
    assert(denied == before_tcnt + 7);
    sleep_aml.phase = AML_WAKE;
    before_tcnt = denied;
    assert(uacpi_kernel_mmio_read8(tcnt) == 4);
    *tcnt = 7;
    assert(uacpi_kernel_mmio_read8(tcnt) == 7 && denied == before_tcnt);
    uacpi_kernel_mmio_write8(tcnt, 9);
    assert(*tcnt == 7 && uacpi_kernel_mmio_read16(tcnt) == 0);
    assert(uacpi_kernel_mmio_read8(tcnt - 1) == 0 && uacpi_kernel_mmio_read8(tcnt + 1) == 0);
    assert(uacpi_kernel_mmio_read16(tcnt - 1) == 0 && denied == before_tcnt + 5);
    puts("aml-boundary: PASS wake-only TCNT read, bounded early wake sleep, aligned budgeted allocations, coherent private snapshots, denied I/O and PCI write isolation");
}
