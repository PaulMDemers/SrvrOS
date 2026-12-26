#include "pro121_efi_import.h"
#ifdef PRO121_VTD_PAIR
#include "pro121_efi_pair.h"
#endif
#include <limine.h>
#include <stddef.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>

extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;
__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request system_request = {
    .id=LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_file_request file_request = {
    .id=LIMINE_EXECUTABLE_FILE_REQUEST_ID
};
#ifdef PRO121_EFI_AGENTS
#include "pro121_efi_agents.h"
#include <srvros/console.h>
static struct agent_report original;
#include "pro121_efi_routes.inc"
#include "pro121_efi_wake.h"
static bool storage_present(bool synthetic) {
    unsigned matches=0;
    for(unsigned i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d)return false;
        const unsigned rid=((unsigned)d->bus<<8)|(d->device<<3)|d->function;
        if(rid!=(synthetic?0xfa:0x400))continue;
        if(d->vendor_id!=(synthetic?0x8086:0x144d) ||
           d->device_id!=(synthetic?0x2922:0xa801) || d->class_code!=1 ||
           d->subclass!=6 || d->prog_if!=1 || d->revision!=(synthetic?2:1))return false;
        matches++;
    }
    return matches==1;
}
bool pro121_kernel_wake(const struct pro121_reader *reader) {
    /* The VM enumerates PCI during save. Native enumeration precedes wake. */
    if(routes.magic!=PRO121_MEDIA || (!reader->synthetic && !storage_present(false)))return false;
    return reader->synthetic==routes.panel.synthetic && pro121_read_wake(reader,&kernel_wake);
}
bool pro121_providers_complete(void) {
    if(storage_profile(routes.magic) && !storage_present(routes.panel.synthetic))return false;
    if(wake_profile(routes.magic) && !valid_wake(&kernel_wake))return false;
    return providers_complete(&routes,&original);
}
void pro121_print_agents(void) {
    print_routes();
    console_printf("pro121-agents: version=1 checked=%u released=%u gops=%u grants=0\n",
        (uint64_t)original.checked,(uint64_t)original.released,(uint64_t)original.gops);
    static const unsigned rid[]={16,24,216};
    for(unsigned i=0;i<3;i++) {
        const struct agent_row *r=original.rows+i;
        console_printf("pro121-agent: rid=%u present=%u id=%u command=%u entries=%u opens=%u modes=%u drivers=%u children=%u exclusive=%u shared=%u\n",
            (uint64_t)rid[i],(uint64_t)r->present,(uint64_t)r->id,(uint64_t)r->command,
            (uint64_t)r->entries,(uint64_t)r->opens,(uint64_t)r->modes,(uint64_t)r->drivers,
            (uint64_t)r->children,(uint64_t)r->exclusive,(uint64_t)r->shared);
        console_printf("pro121-interface: rid=%u protocols=%u entries=%u managing=%u gops=%u gop_entries=%u gop_managing=%u\n",
            (uint64_t)rid[i],(uint64_t)r->protocols,(uint64_t)r->clients,(uint64_t)r->managers,
            (uint64_t)r->gops,(uint64_t)r->gop_entries,(uint64_t)r->gop_managers);
    }
}
#endif
struct boot_stamp {
    uint64_t format, address, release, start, exited;
#ifdef PRO121_EFI_AGENTS
    struct agent_report agents;
    struct route_report routes;
    uint8_t padding[4096-40-sizeof(struct agent_report)-sizeof(struct route_report)];
#else
    uint8_t padding[4096-40];
#endif
};
static struct boot_stamp boot;

/* Only the exact release directory loaded by the sibling Limine is valid. */
uint64_t pro121_loader_release(void) {
    const struct limine_executable_file_response *r=file_request.response;
    if (!r || r->revision || !r->executable_file || !r->executable_file->path) return 0;
    const char *p=r->executable_file->path;
    static const char prefix[]="/EFI/srvros/", suffix[]="/srvros.elf";
    for (unsigned i=0;i<sizeof(prefix)-1;i++) if (*p++!=prefix[i]) return 0;
    uint64_t id=0;
    for (unsigned i=0;i<16;i++) {
        char c=*p++;
        if (c>='0' && c<='9') id=id*16+(c-'0');
        else if (c>='a' && c<='f') id=id*16+(c-'a'+10);
        else return 0;
    }
    for (unsigned i=0;i<sizeof(suffix);i++) if (*p++!=suffix[i]) return 0;
    return id;
}

struct system_table {
    uint64_t signature;
    uint32_t revision, size, crc, reserved;
    uint64_t vendor;
    uint32_t firmware_revision, padding;
    uint64_t console[6], runtime, boot, count, entries;
};
struct config_entry { uint64_t guid_lo, guid_hi, address; };
struct record {
    uint64_t format, release, nonce, address, synthetic;
    uint32_t cpu, smi;
    struct pro121_efi_snapshot snapshot;
};
struct page {
    uint64_t marker;
    struct record initial, final;
#ifdef PRO121_VTD_PAIR
    struct pro121_vtd_wire vtd;
    uint8_t padding[4096-8-2*sizeof(struct record)-sizeof(struct pro121_vtd_wire)];
#else
    uint8_t padding[4096-8-2*sizeof(struct record)];
#endif
};
_Static_assert(sizeof(struct system_table)==120 && offsetof(struct system_table,boot)==96,"EFI x64");
_Static_assert(sizeof(struct record)==128 && offsetof(struct page,final)==136 && sizeof(struct page)==4096,"Pro wire v1");
#define FORMAT 0x3132314f42530001ull

/* Static early boot workspace. Never use firmware memory as loop bounds after
 * validating only a previous read. Sample the complete directory twice. */
static struct config_entry directory[1024];
static struct page captured;

static bool same(const void *a, const volatile void *b, size_t n) {
    const uint8_t *x=a;
    const volatile uint8_t *y=b;
    for (size_t i=0;i<n;i++) if (x[i]!=y[i]) return false;
    return true;
}
static void sample(void *a, const volatile void *b, size_t n) {
    uint8_t *x=a;
    const volatile uint8_t *y=b;
    for (size_t i=0;i<n;i++) x[i]=y[i];
}

/* Limine base revision 6 gives the system table in the HHDM. Embedded
 * pointers are physical. Require one covering descriptor and verify every
 * translation, including both pages of a straddling table. */
static const void *mapped(uint64_t pa, uint64_t bytes, uint64_t type) {
    const struct limine_memmap_response *m=memmap_request.response;
    uint64_t offset=hhdm_request.response->offset;
    if (!pa || !bytes || (pa&7) || pa>UINT64_MAX-bytes || offset>UINT64_MAX-(pa+bytes-1) ||
        !m || !m->entries || m->entry_count>4096) return NULL;
    unsigned count=0;
    for (uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if (!e || !e->length || e->base>UINT64_MAX-e->length) return NULL;
        if (pa+bytes<=e->base || pa>=e->base+e->length) continue;
        if (type!=e->type || pa<e->base || pa+bytes>e->base+e->length) return NULL;
        count++;
    }
    if (count!=1) return NULL;
    for (uint64_t p=pa&~4095ull;p<pa+bytes;p+=4096) {
        uint64_t actual;
        if ((uint64_t)pmm_phys_to_virt(p)!=offset+p ||
            !vmm_virt_to_phys(offset+p,&actual) || actual!=p) return NULL;
    }
    return pmm_phys_to_virt(pa);
}

static bool exited(const struct system_table *s) {
    if (s->signature!=0x5453595320494249ull || s->size!=sizeof(*s) || s->boot || s->reserved) return false;
    for (unsigned i=0;i<6;i++) if (s->console[i]) return false;
    uint32_t crc=UINT32_MAX;
    for (unsigned i=0;i<sizeof(*s);i++) {
        if (i<16 || i>=20) crc^=((const uint8_t *)s)[i];
        for (unsigned j=0;j<8;j++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    return ~crc==s->crc;
}

static enum pro121_efi_result validate(uint64_t pa,const struct pro121_efi_expected *x,bool begin) {
    const struct record *r=&captured.final;
    if (r->format!=FORMAT || r->address!=pa || !same(r,&captured.initial,sizeof(*r)) ||
        captured.marker!=((FORMAT^pa^r->nonce^r->release)|1)) return PRO121_EFI_COPY;
    for (size_t i=0;i<sizeof(captured.padding);i++) if (captured.padding[i]) return PRO121_EFI_COPY;
    if (!x || !x->release || !x->nonce || r->release!=x->release || r->nonce!=x->nonce ||
        r->synthetic!=x->synthetic || r->cpu!=x->cpu || r->smi!=x->smi) return PRO121_EFI_BINDING;
    const struct pro121_efi_snapshot *v=&r->snapshot;
    if (!begin && !same(v,&x->initial,sizeof(*v))) return PRO121_EFI_CHANGED;
    if (v->device!=0x162b8086 || v->subsystem!=0x013f106b || v->aliases!=1032194 ||
        v->stolen<0x1000000 || v->stolen>0xac000000 || (v->stolen&0xfffff) ||
        pa>=v->stolen-0x801000 || (!begin && !same(v,&x->live,sizeof(*v)))) return PRO121_EFI_LIVE;
    return begin ? PRO121_EFI_READY : PRO121_EFI_CONSISTENT;
}

static enum pro121_efi_result inspect(struct pro121_efi_expected *x,bool begin,uint64_t now) {
    const struct limine_efi_system_table_response *efi=system_request.response;
    const struct limine_hhdm_response *h=hhdm_request.response;
    if (!efi || efi->revision || !h || !h->offset || (h->offset&4095) ||
        (uint64_t)efi->address<h->offset) return PRO121_EFI_SYSTEM;
    struct system_table s;
    const void *system=mapped((uint64_t)efi->address-h->offset,sizeof(s),LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!system || system!=efi->address) return PRO121_EFI_SYSTEM;
    sample(&s,system,sizeof(s));
    if (!exited(&s)) return PRO121_EFI_EXIT;
    if (!s.count || s.count>1024) return PRO121_EFI_TABLE;
    size_t bytes=s.count*sizeof(directory[0]);
    const void *table=mapped(s.entries,bytes,LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!table) return PRO121_EFI_TABLE;
    sample(directory,table,bytes);
    uint64_t pa=0,stamp=0;
    for (size_t i=0;i<s.count;i++) {
        const struct config_entry *e=&directory[i];
        if (e->guid_lo==0x466f07c3b8fd9072ull && e->guid_hi==0xd24b0c95156c55abull) {
            if (stamp || !e->address) return PRO121_EFI_RECORD;
            stamp=e->address;
        }
        if (e->guid_lo!=0x4303d88f8f2d300cull || e->guid_hi!=0x2168914f237e9cbaull) continue;
        if (pa || !e->address) return PRO121_EFI_RECORD;
        pa=e->address;
    }
    if (!pa && !stamp) return PRO121_EFI_MISSING;
    if (!pa || !stamp) return PRO121_EFI_RECORD;
    if (pa<0x100000 || pa>=0xac000000 || (pa&4095) || stamp!=pa+4096) return PRO121_EFI_RANGE;
    const struct page *page=mapped(pa,sizeof(*page),LIMINE_MEMMAP_ACPI_NVS);
    if (!page || !pmm_frame_has_tag(pa,PMM_FRAME_RESERVED)) return PRO121_EFI_RANGE;
    const void *witness=mapped(stamp,sizeof(boot),LIMINE_MEMMAP_ACPI_NVS);
    if (!witness || !pmm_frame_has_tag(stamp,PMM_FRAME_RESERVED)) return PRO121_EFI_RANGE;
    uint64_t marker=__atomic_load_n(&page->marker,__ATOMIC_ACQUIRE);
    sample(&captured,page,sizeof(captured));
    sample(&boot,witness,sizeof(boot));
    uint64_t release=pro121_loader_release();
    if (!release || boot.release!=release || boot.format!=FORMAT || boot.address!=pa ||
        !boot.start || boot.start>=boot.exited || boot.exited>=now ||
        now-boot.start>(1ull<<38)) return PRO121_EFI_BINDING;
    for (size_t i=0;i<sizeof(boot.padding);i++) if (boot.padding[i]) return PRO121_EFI_COPY;
    if (begin) {
        x->release=release;
        x->nonce=boot.start;
        x->exited=boot.exited;
        x->page=pa;
        x->initial=captured.final.snapshot;
    }
    if (x->release!=release || x->nonce!=boot.start || x->exited!=boot.exited || x->page!=pa)
        return PRO121_EFI_BINDING;
    enum pro121_efi_result result=validate(pa,x,begin);
    if (marker!=captured.marker || !same(&boot,witness,sizeof(boot)) || pro121_loader_release()!=release || !same(&s,system,sizeof(s)) || !same(directory,table,bytes) ||
        !same(&captured,page,sizeof(captured)) || marker!=__atomic_load_n(&page->marker,__ATOMIC_ACQUIRE))
        return PRO121_EFI_CHANGED;
#ifdef PRO121_EFI_AGENTS
    if(result==PRO121_EFI_READY || result==PRO121_EFI_CONSISTENT) {
        if(!valid_agents(&boot.agents,x->synthetic))return PRO121_EFI_COPY;
        if(panel_profile(boot.routes.magic) && boot.routes.panel.synthetic!=x->synthetic)return PRO121_EFI_COPY;
        if(!valid_routes(&boot.routes,&boot.agents))return PRO121_EFI_COPY;
        if(begin) {
            original=boot.agents;
            routes=boot.routes;
        } else if(!same(&original,&boot.agents,sizeof(original)) ||
                  !same(&routes,&boot.routes,sizeof(routes)))return PRO121_EFI_CHANGED;
    }
#endif
#ifdef PRO121_VTD_PAIR
    if ((result==PRO121_EFI_READY || result==PRO121_EFI_CONSISTENT) &&
        !pro121_pair_bind(&captured.vtd,x,begin)) return PRO121_EFI_BINDING;
#endif
    return result;
}

enum pro121_efi_result pro121_efi_begin(struct pro121_efi_expected *x,uint64_t now) {
    if (!x) return PRO121_EFI_BINDING;
    struct pro121_efi_expected scratch=*x;
    enum pro121_efi_result result=inspect(&scratch,true,now);
    if (result==PRO121_EFI_READY) *x=scratch;
    return result;
}

enum pro121_efi_result pro121_efi_import(const struct pro121_efi_expected *x,uint64_t now) {
    if (!x) return PRO121_EFI_BINDING;
    struct pro121_efi_expected scratch=*x;
    return inspect(&scratch,false,now);
}
