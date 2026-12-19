/* Fake HHDM. Exercise the same importer and Limine requests as the VM. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro121_efi_import.c"

enum { BASE=0x200000, NVS=BASE+3*4096 };
static _Alignas(4096) unsigned char ram[4*4096];
static struct limine_hhdm_response h;
static struct limine_efi_system_table_response efi;
static struct limine_memmap_entry tables, nvs;
static struct limine_memmap_entry *regions[]={&tables,&nvs,&nvs};
static struct limine_memmap_response map;
volatile struct limine_memmap_request memmap_request;
volatile struct limine_hhdm_request hhdm_request;
static struct system_table *s;
static struct config_entry *dir;
static struct page *p;
static struct pro121_efi_expected x;
static uint64_t bad_translation;
static bool reserved, race;

void *pmm_phys_to_virt(uint64_t pa) {
    assert(pa>=BASE && pa<BASE+sizeof(ram));
    return ram+(pa-BASE);
}
bool vmm_virt_to_phys(uint64_t va,uint64_t *pa) {
    *pa=va-h.offset;
    if (*pa==bad_translation) *pa+=4096;
    return true;
}
bool pmm_frame_has_tag(uint64_t addr,enum pmm_frame_tag tag) {
    assert(addr==NVS && tag==PMM_FRAME_RESERVED);
    if (race) dir[0].address+=4096;
    return reserved;
}
static void checksum(void) {
    s->crc=0;
    unsigned crc=~0u;
    for(size_t i=0;i<sizeof(*s);i++) {
        crc^=((unsigned char *)s)[i];
        for(int j=0;j<8;j++) crc=crc&1 ? (crc>>1)^0xedb88320u : crc>>1;
    }
    s->crc=~crc;
}
static void reset(void) {
    memset(ram,0,sizeof(ram));
    h.offset=(uint64_t)ram-BASE;
    tables=(struct limine_memmap_entry){BASE,3*4096,LIMINE_MEMMAP_RESERVED_MAPPED};
    nvs=(struct limine_memmap_entry){NVS,4096,LIMINE_MEMMAP_ACPI_NVS};
    map=(struct limine_memmap_response){.entry_count=2,.entries=regions};
    hhdm_request.response=&h;
    memmap_request.response=&map;
    s=(void *)(ram+4096-48);
    efi=(struct limine_efi_system_table_response){.address=s};
    system_request.response=&efi;
    *s=(struct system_table){.signature=0x5453595320494249ull,.size=sizeof(*s),
        .count=2,.entries=BASE+8192-8};
    checksum();
    dir=pmm_phys_to_virt(s->entries);
    dir[0]=(struct config_entry){0x4303d88f8f2d300cull,0x2168914f237e9cbaull,NVS};
    p=pmm_phys_to_virt(NVS);
    x=(struct pro121_efi_expected){.release=1,.nonce=44,.cpu=3,.smi=7,
        .live={0x162b8086,0x013f106b,0x90000000,1032194,{3},{7}}};
    p->initial=p->final=(struct record){FORMAT,1,44,NVS,0,3,7,x.live};
    p->marker=(FORMAT^1^44^NVS)|1;
    reserved=true;
    bad_translation=0;
    race=false;
}
int main(void) {
    unsigned cases=0;
#define CHECK(code,...) do { reset(); __VA_ARGS__; assert(pro121_efi_import(&x)==PRO121_EFI_##code); cases++; } while(0)
    CHECK(CONSISTENT,(void)0);
    CHECK(SYSTEM,system_request.response=NULL);
    CHECK(SYSTEM,efi.revision=1);
    CHECK(SYSTEM,efi.address=(void *)-8ull);
    CHECK(SYSTEM,bad_translation=BASE+4096);
    CHECK(SYSTEM,tables.length=UINT64_MAX);
    CHECK(EXIT,s->boot=1; checksum());
    CHECK(EXIT,s->console[5]=1; checksum());
    CHECK(EXIT,s->crc^=1);
    CHECK(TABLE,s->count=1025; checksum());
    CHECK(TABLE,s->entries=UINT64_MAX-7; checksum());
    CHECK(TABLE,bad_translation=BASE+8192);
    CHECK(MISSING,dir[0].guid_hi^=1);
    CHECK(RECORD,dir[1]=dir[0]);
    CHECK(RECORD,dir[0].address=0);
    CHECK(RANGE,dir[0].address++);
    CHECK(RANGE,map.entry_count=3);
    CHECK(RANGE,nvs.type=LIMINE_MEMMAP_USABLE);
    CHECK(RANGE,reserved=false);
    CHECK(RANGE,bad_translation=NVS);
    CHECK(CHANGED,race=true);
    CHECK(COPY,p->marker=0);
    CHECK(COPY,p->final.format++);
    CHECK(COPY,p->initial.snapshot.ggtt[1]^=1);
    CHECK(COPY,p->padding[sizeof(p->padding)-1]=1);
    CHECK(BINDING,x.synthetic=true);
    CHECK(BINDING,x.smi++);
    CHECK(LIVE,x.live.registers[31]++);
    CHECK(LIVE,x.live.ggtt[0]++);
    CHECK(CONSISTENT,(void)0);
    printf("Pro EFI import PASS cases=%u grants=0\n",cases);
}
