/* Run the xHCI allocator and retained-field walker. All MMIO is mocked. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdarg.h>
#define SRVROS_XHCI_TEST_MMIO
#define SRVROS_PRO112_USBPLAN
struct xhci_device;
#ifdef SRVROS_PRO112_USBOWNER
static uint32_t xhci_test_read32(uint64_t offset);
#else
static uint32_t xhci_test_read32(uint64_t offset) { (void)offset; abort(); }
#endif
#ifdef SRVROS_PRO112_USBIDLE
#include <srvros/scheduler.h>
/* Count the actual startup requests without running a kernel thread. */
static unsigned hid_spawns, hotplug_spawns;
#define scheduler_spawn_io_service(name,fn,arg,ready) ((void)(fn),(void)(ready),++hid_spawns,true)
#define scheduler_spawn(name,fn,arg) ((void)(fn),++hotplug_spawns,true)
static unsigned bell_writes;
#ifdef SRVROS_PRO112_USBOWNER
static unsigned owner_refusals;
static void xhci_test_write32(uint64_t offset,uint32_t value);
#else
static void xhci_test_write32(uint64_t offset, uint32_t value) {
    assert(offset==8 && (value==2 || value==3));
    bell_writes++;
}
#endif
#else
static void xhci_test_write32(uint64_t offset, uint32_t value) { (void)offset; (void)value; abort(); }
#endif
static void xhci_test_control_publish(struct xhci_device *d, uint64_t addr, bool cycle) {
    (void)d; (void)addr; (void)cycle; abort();
}
#include "../kernel/src/drivers/xhci.c"

#define TEST_BASE 0x3ffff000ull
static unsigned char ram[128][PMM_FRAME_SIZE] __attribute__((aligned(PMM_FRAME_SIZE)));
static unsigned accepted, refused;
#ifdef SRVROS_PRO112_USBSPAN
static bool fixture;
static uint64_t offered=TEST_BASE;
uint64_t pmm_alloc_frames_above_tagged(uint64_t count,uint64_t minimum,enum pmm_frame_tag tag) {
    assert(minimum==0x1000000 && count==128 && tag==PMM_FRAME_DMA_PINNED);
    return offered;
}
#endif
uint64_t pmm_alloc_frames_tagged(uint64_t count, enum pmm_frame_tag tag) {
    assert(tag == PMM_FRAME_DMA_PINNED && count == 128);
    return TEST_BASE;
}
bool pmm_frames_have_tag(uint64_t addr, uint64_t count, enum pmm_frame_tag tag) {
    return addr == TEST_BASE && count == 128 && tag == PMM_FRAME_DMA_PINNED;
}
void *pmm_phys_to_virt(uint64_t address) {
    assert(address >= TEST_BASE && address-TEST_BASE < sizeof ram && !(address & 4095));
    return ram[(address-TEST_BASE)/PMM_FRAME_SIZE];
}
void pmm_free_frame_range(uint64_t address, uint64_t count) { (void)address; (void)count; abort(); }
void console_write(const char *s) { (void)s; abort(); }
void console_printf(const char *fmt, ...) {
#ifdef SRVROS_PRO112_USBSPAN
    if (fixture && (strstr(fmt,"pro112-usbspan:") || strstr(fmt,"pro112-usbevents:") || strstr(fmt,"pro112-usbidle:") || strstr(fmt,"pro112-logger:") || strstr(fmt,"pro112-usbowner:"))) {
        va_list ap;
        va_start(ap,fmt);
        for (;*fmt;fmt++) {
            if (*fmt!='%') putchar(*fmt);
            else {
                ++fmt;
                assert(*fmt=='u');
                printf("%llu",(unsigned long long)va_arg(ap,uint64_t));
            }
        }
        va_end(ap);
    }
#endif
#ifdef SRVROS_PRO112_USBOWNER
    if (strstr(fmt,"pro112-usbowner: refused")) owner_refusals++;
#endif
    if (strstr(fmt,"pro112-usbplan: phase=")) accepted++;
    if (strstr(fmt,"pro112-usbplan: refused")) refused++;
}
#ifdef SRVROS_PRO112_USBSPAN
#include "test_pro112_usb_span.inc"
#else
static bool visit(uint64_t address, uint64_t count) {
    return count == 1 && address >= TEST_BASE && address-TEST_BASE < sizeof ram;
}
int main(void) {
    struct pci_device pci = {.vendor_id=0x8086,.device_id=0x8c31,.device=20};
    xhci.pci = &pci;
    xhci.controller_owned = xhci.operational = true;
    xhci.page_size = 1;
    xhci.hcs_params2 = 16u<<27;
    pro112_usb_begin();
    assert(allocate_runtime_structures());
    for (unsigned i=0; i<8; ++i) assert(allocate_device_runtime(&xhci.devices[i]));
    struct xhci_device *d = &xhci.devices[1];
    d->present = d->configured = true;
    d->vendor_id = 0x13fe;
    d->product_id = 0x6700;
    d->storage.block = (void *)&ram;
    void *cpu;
    assert(alloc_frame_zero(&d->bulk_ep[0].ring_phys, &cpu));
    assert(alloc_frame_zero(&d->bulk_ep[1].ring_phys, &cpu));
    assert(alloc_frame_zero(&d->bulk_buffer_phys, &cpu));
    assert(alloc_frame_zero(&d->retired_ep0_ring_phys, &cpu));
    assert(alloc_frame_zero(&d->retired_interrupt_ring_phys, &cpu));
    assert(!pro121_xhci_pages(visit) && pro112_usb_retained(visit));
    pci.device_id = 0x9cb1;
    assert(pro121_xhci_pages(visit) && !pro112_usb_retained(visit));
    pci.device_id = 0x8c31;
    d->storage.failed = true;
    assert(!pro112_usb_retained(visit));
    d->storage.failed = false;
    xhci.scratchpads_allocated--;
    assert(!pro112_usb_retained(visit));
    xhci.scratchpads_allocated++;
    pro112_usb_check(0);
    assert(accepted == 1 && !refused);
    pro112_usb_check(1);
    assert(accepted == 2 && !refused);
    puts("Pro11,2 xHCI runtime and retained storage pages passed");
}
#endif
