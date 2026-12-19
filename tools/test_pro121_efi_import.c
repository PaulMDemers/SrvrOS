/* Fake HHDM. Exercise the same importer and Limine requests as the VM. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro121_efi_import.c"
#include "../kernel/diagnostics/pro121_efi_fixture.h"

enum { BASE=0x200000, NVS=BASE+3*4096 };
static _Alignas(4096) unsigned char ram[5*4096];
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
static struct boot_stamp *stamp;
static struct limine_file file;
static struct limine_executable_file_response loaded;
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
    assert((addr==NVS || addr==NVS+4096) && tag==PMM_FRAME_RESERVED);
    if (race && addr==NVS+4096) dir[0].address+=4096;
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
    nvs=(struct limine_memmap_entry){NVS,8192,LIMINE_MEMMAP_ACPI_NVS};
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
    dir[1]=(struct config_entry){0x466f07c3b8fd9072ull,0xd24b0c95156c55abull,NVS+4096};
    file.path="/EFI/srvros/0000000000000001/srvros.elf";
    loaded.executable_file=&file;
    file_request.response=&loaded;
    stamp=pmm_phys_to_virt(NVS+4096);
    *stamp=(struct boot_stamp){FORMAT,NVS,1,44,55,{0}};
    p=pmm_phys_to_virt(NVS);
    x=(struct pro121_efi_expected){.release=1,.nonce=44,.exited=55,.page=NVS,.cpu=3,.smi=7,
        .live={0x162b8086,0x013f106b,0x90000000,1032194,{3},{7}}};
    x.initial=x.live;
    p->initial=p->final=(struct record){FORMAT,1,44,NVS,0,3,7,x.live};
    p->marker=(FORMAT^1^44^NVS)|1;
    reserved=true;
    bad_translation=0;
    race=false;
}
/* Sequential views of a simulated, concurrently updated table. Two
 * ordinary fixture slots outside the display and ring can refer to the
 * same spare page. The overlap during replacement never releases it.
 * Only fixture RAM is accessed. No writes to the reader or to hardware. */
enum view { FIXED_LEFT, FIXED_RIGHT, OVERLAP };
static enum view scenario;
static unsigned left, right, target, blocks, changes;

static bool concurrent_words(unsigned offset,unsigned count,uint32_t *out) {
    if (!model_words(offset,count,out)) return false;
    if (offset<0x800000) return true;
    unsigned block=(offset-0x800000)/4096;
    assert(block==blocks%2048 && count==1024 && (left || right));
    ++blocks;
    if (block==10 && left) out[0]=left;
    if (block==14 && right) out[0]=right;
    if (scenario==OVERLAP && (block==12 || block==16)) {
        /* Alternate two states with a shared intermediate state. */
        left=right=target;
        if (block==12) right=0;
        else left=0;
        ++changes;
    }
    assert(left || right);
    return true;
}

static void continuity(void) {
    reset();
    x.synthetic=true;
    assert(model.cpu(&x.cpu,&x.smi));
    assert(pro121_collect(&model,&x));
    p->initial=p->final=(struct record){FORMAT,1,44,NVS,1,x.cpu,x.smi,x.live};
    struct pro121_reader reader=model;
    reader.words=concurrent_words;
    /* First/last pages of image, fetch tail and padding. */
    const unsigned offsets[]={0,3999,4000,4127,4128,4159};
    for (unsigned i=0;i<sizeof(offsets)/sizeof(*offsets);i++) {
        target=model_config(0x5c)+4096*(8704+1+offsets[i])+1;
        for (scenario=FIXED_LEFT;scenario<=OVERLAP;scenario++) {
            left=scenario==FIXED_LEFT ? target : 0;
            right=left ? 0 : target;
            blocks=changes=0;
            struct pro121_efi_expected sample={.synthetic=true,.cpu=x.cpu,.smi=x.smi};
            assert(pro121_efi_begin(&sample,60)==PRO121_EFI_READY);
            bool collected=pro121_collect(&reader,&sample);
            if (scenario!=OVERLAP) {
                assert(!collected && blocks==(scenario==FIXED_LEFT ? 11u : 15u));
                continue;
            }
            assert(collected && blocks==4096 && changes==4 && right==target);
            assert(pro121_efi_import(&sample,61)==PRO121_EFI_CONSISTENT);
        }
    }
    puts("Pro EFI RAM continuity PASS fixed aliases rejected=12 overlapping views consistent=6 grants=0");
}

int main(void) {
    unsigned cases=0;
#define CHECK(code,...) do { reset(); __VA_ARGS__; assert(pro121_efi_import(&x,60)==PRO121_EFI_##code); cases++; } while(0)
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
    CHECK(MISSING,dir[0].guid_hi^=1; dir[1].guid_hi^=1);
    CHECK(RECORD,dir[0].guid_hi^=1);
    CHECK(RECORD,dir[1].guid_hi^=1);
    CHECK(RANGE,dir[1].address=NVS);
    CHECK(RANGE,bad_translation=NVS+4096);
    CHECK(BINDING,stamp->exited=60);
    CHECK(BINDING,stamp->exited=44);
    CHECK(BINDING,stamp->start=45);
    CHECK(BINDING,stamp->address+=4096);
    CHECK(BINDING,stamp->release=2);
    CHECK(COPY,stamp->padding[4055]=1);
    CHECK(BINDING,file.path="/EFI/srvros/0000000000000002/srvros.elf");
    CHECK(BINDING,file.path="/EFI/srvros/0000000000000001/srvros.elf.more");
    CHECK(BINDING,file.path="/EFI/srvros/000000000000000G/srvros.elf");
    CHECK(BINDING,file_request.response=NULL);
    reset();
    x.nonce=0;
    assert(pro121_efi_begin(&x,1ull<<39)==PRO121_EFI_BINDING && !x.nonce);
    assert(pro121_efi_begin(&x,60)==PRO121_EFI_READY && x.nonce==44);
    cases+=2;
    /* A matching replacement of both EFI copies and the live state still
     * differs from the record observed at admission. */
    x.live.ggtt[4]^=1;
    p->initial.snapshot=p->final.snapshot=x.live;
    assert(pro121_efi_import(&x,61)==PRO121_EFI_CHANGED);
    cases++;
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
    continuity();
    printf("Pro EFI import PASS cases=%u grants=0\n",cases);
}
