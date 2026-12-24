#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#define PRO112_FWMAP_HOST
static _Alignas(4096) uint8_t storage[12288];
static bool broken;
static void *pmm_phys_to_virt(uint64_t p) {
    assert(p>=4096 && p<16384);
    return storage+p-4096;
}
static bool vmm_virt_to_phys(uint64_t v, uint64_t *p) {
    *p=v-(uint64_t)storage+4096;
    return !broken || *p!=12288;
}
#include "../kernel/diagnostics/pro112_fwmap.c"

volatile struct limine_memmap_request memmap_request;
volatile struct limine_hhdm_request hhdm_request;

static void seal(struct system_table *table) {
    uint32_t crc=UINT32_MAX;
    table->crc=0;
    for (unsigned i=0;i<sizeof(*table);i++) {
        crc^=((uint8_t *)table)[i];
        for (unsigned j=0;j<8;j++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    table->crc=~crc;
}

int main(void) {
    struct limine_memmap_entry sys={4096,4096,LIMINE_MEMMAP_RESERVED_MAPPED},
        data={8192,8192,LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE},
        pages={0x7af79000,0x6c000,LIMINE_MEMMAP_RESERVED};
    struct limine_memmap_entry *entries[]={&sys,&data,&pages,&pages};
    struct limine_memmap_response map={0,3,entries};
    struct limine_hhdm_response h={0,(uint64_t)storage-4096};
    struct limine_efi_system_table_response s={0,storage};
    struct limine_efi_memmap_response r={0,storage+8192-48,96,48,1};
    memmap_request.response=&map;
    hhdm_request.response=&h;
    pro112_system_request.response=&s;
    map_request.response=&r;
    struct system_table *table=(void *)storage;
    table->signature=0x5453595320494249ull;
    table->size=sizeof(*table);
    seal(table);
    struct descriptor *a=r.memmap,*b=(void *)((uint8_t *)a+48);
    *a=(struct descriptor){.base=target[0],.pages=1};
    *b=(struct descriptor){.base=target[1],.pages=1,.kind=6,.attrs=1ull<<63};
    struct inventory v;
    assert(!inspect(&v) && v.pages[1].attrs==1ull<<63 && v.count==2 && v.stride==48);
    a->pages=2;
    assert(inspect(&v)==7);
    b->base=0x100000000;
    assert(!inspect(&v) && v.pages[0].base==v.pages[1].base);
    a->pages=1;
    assert(inspect(&v)==7);
    a->pages=2;
    b->pages=UINT64_MAX;
    assert(inspect(&v)==7);
    b->pages=1;
    b->base++;
    assert(inspect(&v)==7);
    b->base--;
    broken=true;
    assert(inspect(&v)==6);
    broken=false;
    data.type=LIMINE_MEMMAP_USABLE;
    assert(inspect(&v)==6);
    data.type=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE;
    r.memmap_size=4097*48;
    assert(inspect(&v)==5);
    r.memmap_size=97;
    assert(inspect(&v)==5);
    r.memmap_size=96;
    r.desc_size=32;
    assert(inspect(&v)==5);
    r.desc_size=48;
    r.desc_version=2;
    assert(inspect(&v)==5);
    r.desc_version=1;
    table->boot=1;
    seal(table);
    assert(inspect(&v)==4);
    table->boot=0;
    assert(inspect(&v)==4);
    seal(table);
    map.entry_count=4;
    assert(inspect(&v)==2);
    map.entry_count=3;
    pages.type=LIMINE_MEMMAP_USABLE;
    assert(inspect(&v)==2);
    pages.type=LIMINE_MEMMAP_RESERVED;
    assert(!inspect(&v));
    map_request.response=NULL;
    assert(inspect(&v)==1);
    puts("Pro11,2 EFI exit, descriptor bounds, aliases and mapped reads passed");
}
