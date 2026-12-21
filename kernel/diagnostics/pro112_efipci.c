/* Release and mapping checks adapted from pro121_efi_import.c. */
#include <srvros/console.h>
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
/* Only the exact release directory loaded by the sibling Limine is valid. */
static uint64_t loader_release(void) {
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
    uint64_t magic, address, release, valid;
    uint32_t rp, link, command, device, ep_link, final, header, ue, ce, extended;
#ifdef SRVROS_PRO112_EFILOG
    uint32_t selector[3], words[2][4], complete;
#endif
};
#ifdef SRVROS_PRO112_EFILOG
#define PCI_MAGIC 0x112bc43600000002ull
_Static_assert(sizeof(struct record)==120 && offsetof(struct record,selector)==72 &&
               offsetof(struct record,words)==84, "EFI log ABI");
#else
#define PCI_MAGIC 0x112bc43600000001ull
_Static_assert(sizeof(struct record)==72, "EFI observer ABI");
#endif
static struct config_entry directory[1024];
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

static unsigned inspect(struct record *out) {
    const struct limine_efi_system_table_response *efi=system_request.response;
    const struct limine_hhdm_response *h=hhdm_request.response;
    if (!efi || efi->revision || !h || !h->offset || (h->offset&4095) ||
        (uint64_t)efi->address<h->offset) return 1;
    struct system_table s;
    const void *system=mapped((uint64_t)efi->address-h->offset,sizeof(s),LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!system || system!=efi->address) return 1;
    sample(&s,system,sizeof(s));
    if (!exited(&s)) return 2;
    if (!s.count || s.count>1024) return 3;
    size_t bytes=s.count*sizeof(directory[0]);
    const void *table=mapped(s.entries,bytes,LIMINE_MEMMAP_RESERVED_MAPPED);
    if (!table) return 3;
    sample(directory,table,bytes);
    uint64_t pa=0;
    for (size_t i=0;i<s.count;i++) {
        const struct config_entry *e=&directory[i];
        if (e->guid_lo!=0x45174d5cced7ab12ull || e->guid_hi!=0x883b472677ad7182ull) continue;
        if (pa || !e->address) return 4;
        pa=e->address;
    }
    if (pa<0x100000 || pa>=0x7b800000 || (pa&4095)) return 5;
    const struct record *r=mapped(pa,4096,LIMINE_MEMMAP_ACPI_NVS);
    if (!r || !pmm_frame_has_tag(pa,PMM_FRAME_RESERVED)) return 6;
    sample(out,r,sizeof(*out));
    if (!same(out,r+1,sizeof(*out)) || !same(out,r,sizeof(*out)) ||
        !same(directory,table,bytes) || !same(&s,system,sizeof(s))) return 7;
    if (out->magic!=PCI_MAGIC || out->address!=pa ||
        !out->release || out->release!=loader_release() || out->valid>1 ||
        out->extended>1 || (out->extended && out->header!=0x13c10001) ||
        (!out->extended && (out->ue || out->ce))) return 8;
#ifdef SRVROS_PRO112_EFILOG
    if (out->complete>1 || (out->complete && (!out->valid || !out->extended))) return 9;
    for (unsigned i=0;i<3;i++)
        if (out->selector[i]!=out->selector[0] || (out->selector[i]&4095) ||
            (!out->complete && out->selector[i])) return 9;
    for (unsigned i=0;i<4;i++)
        if (out->words[0][i]!=out->words[1][i] || out->words[0][i]==UINT32_MAX ||
            (!out->complete && out->words[0][i])) return 9;
#endif
    return 0;
}

#ifdef SRVROS_PRO112_AERLOG
static struct record observed;
bool pro112_efi_matches(uint32_t rp) {
    const struct record *r=&observed;
    return r->valid && r->extended && r->rp==rp && r->final==rp &&
        r->link==0x70110043 && r->command==0x08100006 && r->device==0x123c10 &&
        r->ep_link==0x10110143 && r->ue==0x8000 && r->ce==0x2000;
}
#endif

void pro112_efipci_report(void) {
    struct record r={0};
    unsigned error=inspect(&r);
    if (error) {
        console_printf("pro112-efipci: rejected=%u\n",(uint64_t)error);
        return;
    }
#ifdef SRVROS_PRO112_AERLOG
#ifdef SRVROS_PRO112_EFILOG
    console_printf("pro112-efilog: complete=%u before=%x between=%x after=%x writes=0 attach=0\n",
        (uint64_t)r.complete,(uint64_t)r.selector[0],(uint64_t)r.selector[1],(uint64_t)r.selector[2]);
    if (r.complete)
        for (unsigned i=0;i<2;i++)
            console_printf("pro112-efilog: copy=%u dw0=%x dw1=%x dw2=%x dw3=%x\n",
                (uint64_t)i,(uint64_t)r.words[i][0],(uint64_t)r.words[i][1],
                (uint64_t)r.words[i][2],(uint64_t)r.words[i][3]);
    if (r.complete) observed=r;
#else
    observed=r;
#endif
#endif
    console_printf("pro112-efipci: release=%x valid=%u rp=%x link=%x command=%x device=%x ep_link=%x final=%x header=%x ue=%x ce=%x extended=%u\n",
        r.release,r.valid,(uint64_t)r.rp,(uint64_t)r.link,(uint64_t)r.command,
        (uint64_t)r.device,(uint64_t)r.ep_link,(uint64_t)r.final,(uint64_t)r.header,
        (uint64_t)r.ue,(uint64_t)r.ce,(uint64_t)r.extended);
}
