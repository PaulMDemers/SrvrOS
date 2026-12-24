/* Private Pro11,2 observations. Never follow RTADDR, IRTA or EFI service pointers. */
#include <limine.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifndef PRO112_FWMAP_HOST
#include <srvros/console.h>
#include <srvros/pmm.h>
#include <srvros/timer.h>
#include <srvros/vmm.h>
#endif

extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;
#include "pro112_efi_read.h"

__attribute__((used, section(".limine_requests")))
volatile struct limine_efi_system_table_request pro112_system_request = {
    .id=LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_memmap_request map_request = {
    .id=LIMINE_EFI_MEMMAP_REQUEST_ID
};

struct descriptor {
    uint32_t kind, pad;
    uint64_t base, virt, pages, attrs;
};
_Static_assert(sizeof(struct descriptor)==40, "EFI descriptor v1");
static const uint64_t target[2]={0x7af7a000,0x7af7b000};

static bool select_pages(const volatile uint8_t *raw, uint64_t count, uint64_t stride,
                         struct descriptor out[2]) {
    unsigned found=0;
    for (uint64_t i=0;i<count;i++) {
        struct descriptor d;
        sample(&d,raw+i*stride,sizeof(d));
        if (!d.pages || (d.base&4095) || d.pages>(UINT64_MAX-d.base)/4096) return false;
        for (unsigned j=0;j<2;j++) {
            if (target[j]<d.base || target[j]>=d.base+d.pages*4096) continue;
            if (found&(1u<<j)) return false;
            found|=1u<<j;
            out[j]=d;
        }
    }
    return found==3;
}

struct inventory {
    struct system_table system;
    struct descriptor pages[2];
    uint64_t count, stride;
};

static unsigned inspect(struct inventory *result) {
    const struct limine_hhdm_response *h=hhdm_request.response;
    const struct limine_efi_system_table_response *s=pro112_system_request.response;
    const struct limine_efi_memmap_response *r=map_request.response;
    if (!h || !h->offset || (h->offset&4095) || !s || s->revision ||
        (uint64_t)s->address<h->offset || !r) return 1;
    for (unsigned i=0;i<2;i++)
        if (!covered(target[i],4096,LIMINE_MEMMAP_RESERVED)) return 2;
    const void *sys=mapped((uint64_t)s->address-h->offset,sizeof(result->system),
                           LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!sys || sys!=s->address) return 3;
    sample(&result->system,sys,sizeof(result->system));
    if (!exited(&result->system)) return 4;

    struct limine_efi_memmap_response copy;
    sample(&copy,r,sizeof(copy));
    uint64_t stride=copy.desc_size, bytes=copy.memmap_size;
    if (copy.revision || copy.desc_version!=1 || stride<sizeof(struct descriptor) ||
        stride>256 || (stride&7) || !bytes || bytes%stride || bytes/stride>4096 ||
        (uint64_t)copy.memmap<h->offset) return 5;
    const void *raw=mapped((uint64_t)copy.memmap-h->offset,bytes,LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE);
    if (!raw || raw!=copy.memmap) return 6;
    result->count=bytes/stride;
    result->stride=stride;
    struct descriptor again[2];
    if (!select_pages(raw,result->count,stride,result->pages) ||
        !select_pages(raw,result->count,stride,again)) return 7;
    if (!same(again,result->pages,sizeof(again)) || !same(&copy,r,sizeof(copy)) ||
        !same(&result->system,sys,sizeof(result->system))) return 8;
    return 0;
}

#ifndef PRO112_FWMAP_HOST
static bool smi_count(uint32_t *cpu, uint32_t *count) {
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0):"memory");
    if (!a || b!=0x756e6547 || d!=0x49656e69 || c!=0x6c65746e) return false;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1):"memory");
    if (a!=0x40661 || !(d&(1u<<5)) || (c&(1u<<31))) return false;
    *cpu=b>>24;
    __asm__ volatile("lfence; rdmsr; lfence":"=a"(*count),"=d"(d):"c"(0x34):"memory");
    return true;
}

static unsigned next;
static uint32_t initial_cpu, last_smi;

void pro112_fwmap_sample(unsigned phase) {
    static struct inventory first;
    struct inventory current;
    uint32_t cpu,count;
    unsigned error=9;
    if (phase!=next || !smi_count(&cpu,&count) || (phase && cpu!=initial_cpu)) goto refused;
    uint64_t us=timer_monotonic_us();
    if (!phase) initial_cpu=cpu;
    console_printf("pro112-fwmap: phase=%u cpu=%u smi=%u us=%u\n",
                   (uint64_t)phase,(uint64_t)cpu,(uint64_t)count,us);
    if (!phase || phase==4) {
        error=inspect(&current);
        if (error) goto refused;
        if (!phase) first=current;
        else if (!same(&first,&current,sizeof(first))) { error=10; goto refused; }
        console_printf("pro112-fwmap: exited=1 crc=%x count=%u stride=%u authority=none\n",
                       (uint64_t)current.system.crc,current.count,current.stride);
        for (unsigned i=0;i<2;i++) {
            const struct descriptor *d=&current.pages[i];
            console_printf("pro112-fwmap: page=%x start=%x pages=%u kind=%u attrs=%x\n",
                           target[i],d->base,d->pages,(uint64_t)d->kind,d->attrs);
        }
    }
    last_smi=count;
    next++;
    return;
refused:
    next=UINT32_MAX;
    console_printf("pro112-fwmap: refused=%u phase=%u\n",(uint64_t)error,(uint64_t)phase);
}

/* USB is already offline. Bind the last interval to the session photo. */
void pro112_fwmap_screen(void) {
    uint32_t cpu,count;
    if (next!=5 || !smi_count(&cpu,&count) || cpu!=initial_cpu) {
        console_write("EFI observation refused\n");
        return;
    }
    console_printf("EFI exit=1 cpu=%u smi=%u delta=%u us=%u\n",
                   (uint64_t)cpu,(uint64_t)count,(uint64_t)(count-last_smi),timer_monotonic_us());
}
#endif
