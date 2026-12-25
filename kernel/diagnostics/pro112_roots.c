/* Standalone Pro11,2 observer. Only read previously mapped ACPI memory.
 * Never evaluate AML or follow a HEST register or status-block address. */
#include <limine.h>
#include <srvros/console.h>
#include <srvros/pmm.h>
#include <srvros/vmm.h>

extern volatile struct limine_memmap_request memmap_request;
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_rsdp_request rsdp_request;

enum { SLOTS=128, BUDGET=0x31000, RSDP=1, SDT, FACS };
enum { OK, BAD_MAP, LIMIT, OVERLAP, INVALID, BAD_ROOT, BAD_CHILD, BAD_FADT, DRIFT };
struct entry { uint64_t pa; uint32_t length, start; };
struct snapshot {
    unsigned count, used, slots, hest, error;
    struct entry rows[SLOTS+5];
    uint8_t data[BUDGET];
};
static struct snapshot copies[2];

static uint64_t number(const uint8_t *p, unsigned n) {
    uint64_t v=0;
    for (unsigned i=0;i<n;i++) v|=(uint64_t)p[i]<<(8*i);
    return v;
}
static bool signature(const uint8_t *p,const char *s) {
    while (*s) if (*p++!=(uint8_t)*s++) return false;
    return true;
}
static bool valid_sum(const uint8_t *p,unsigned len) {
    uint8_t sum=0;
    for (unsigned i=0;i<len;i++) sum+=p[i];
    return !sum;
}

static bool fetch(uint64_t pa, unsigned n, unsigned kind, uint8_t *out) {
    const struct limine_memmap_response *m=memmap_request.response;
    const struct limine_hhdm_response *h=hhdm_request.response;
    if (!m || !m->entries || m->entry_count>4096 || !h || !h->offset || (h->offset&4095)) return false;
    /* The captured Apple RSDP ends in 0x14, so do not cast to a u64 pointer. */
    uint64_t base=kind==FACS ? 0x7ad13000 : 0x7ad5f000;
    uint64_t size=kind==FACS ? 0x40000 : 0x30000;
    uint64_t type=kind==FACS ? LIMINE_MEMMAP_ACPI_NVS : LIMINE_MEMMAP_ACPI_RECLAIMABLE;
    if (!n || n>size || pa<base || pa>base+size-n || h->offset>UINT64_MAX-(pa+n)) return false;
    unsigned matches=0;
    for (uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if (!e || !e->length || e->base>UINT64_MAX-e->length) return false;
        if (e->base>=pa+n || e->base+e->length<=pa) continue;
        if (e->type!=type || e->base!=base || e->length!=size) return false;
        matches++;
    }
    if (matches!=1) return false;
    for (uint64_t p=pa&~4095ull;p<pa+n;p+=4096) {
        uint64_t actual;
        if ((uint64_t)pmm_phys_to_virt(p)!=h->offset+p ||
            !vmm_virt_to_phys(h->offset+p,&actual) || actual!=p) return false;
    }
    const volatile uint8_t *src=(const volatile uint8_t *)(h->offset+pa);
    for (unsigned i=0;i<n;i++) out[i]=src[i];
    return true;
}

static const uint8_t *take(struct snapshot *s,uint64_t pa,unsigned kind) {
    uint8_t head[8];
    unsigned len=36;
    s->error=BAD_MAP;
    if (kind!=RSDP) {
        if (!fetch(pa,sizeof head,kind,head)) return NULL;
        len=number(head+4,4);
        if (len<36 || (kind==FACS && len!=64)) { s->error=INVALID; return NULL; }
    }
    s->error=LIMIT;
    if (len>BUDGET-s->used || s->count>=SLOTS+5) return NULL;
    s->error=OVERLAP;
    if (pa>UINT64_MAX-len) return NULL;
    for (unsigned i=0;i<s->count;i++) {
        struct entry e=s->rows[i];
        if (pa<e.pa+e.length && e.pa<pa+len) return NULL;
    }
    uint8_t *p=s->data+s->used;
    s->error=BAD_MAP;
    if (!fetch(pa,len,kind,p)) return NULL;
    s->error=INVALID;
    if (kind==RSDP) {
        if (!signature(p,"RSD PTR ") || p[15]!=2 || number(p+20,4)!=36 ||
            number(p+33,3) || !valid_sum(p,20) || !valid_sum(p,36)) return NULL;
    } else {
        for (unsigned i=0;i<8;i++) if (head[i]!=p[i]) return NULL;
        if (kind==FACS ? !signature(p,"FACS") : !valid_sum(p,len)) return NULL;
        for (unsigned i=0;i<4;i++) if (p[i]<32 || p[i]>126) return NULL;
    }
    s->rows[s->count++]=(struct entry){pa,len,s->used};
    s->used+=len;
    s->error=OK;
    return p;
}

static unsigned walk(struct snapshot *s) {
    const struct limine_hhdm_response *h=hhdm_request.response;
    const struct limine_rsdp_response *r=rsdp_request.response;
    if (!h || !r || (uint64_t)r->address<h->offset) return BAD_MAP;
    const uint8_t *rsdp=take(s,(uint64_t)r->address-h->offset,RSDP);
    if (!rsdp) return s->error;
    uint64_t slots[SLOTS];
    for (unsigned round=0;round<2;round++) {
        unsigned width=round ? 4 : 8;
        uint64_t pa=number(rsdp+(round ? 16 : 24),width);
        if (!pa) continue;
        const uint8_t *p=take(s,pa,SDT);
        if (!p) return s->error;
        unsigned bytes=number(p+4,4)-36, count=bytes/width;
        if (!signature(p,round ? "RSDT":"XSDT") || bytes%width || !count || count>SLOTS ||
            (s->slots && count!=s->slots)) return BAD_ROOT;
        for (unsigned i=0;i<count;i++) {
            uint64_t child=number(p+36+i*width,width);
            if (!child) return BAD_ROOT;
            for (unsigned j=0;j<i;j++) if (number(p+36+j*width,width)==child) return BAD_ROOT;
            if (s->slots) {
                unsigned j=0;
                while (j<count && slots[j]!=child) j++;
                if (j==count) return BAD_ROOT;
            } else slots[i]=child;
        }
        s->slots=count;
    }
    if (!s->slots) return BAD_ROOT;
    const uint8_t *fadt=NULL;
    for (unsigned i=0;i<s->slots;i++) {
        const uint8_t *p=take(s,slots[i],SDT);
        if (!p) return s->error;
        if (signature(p,"RSDT") || signature(p,"XSDT") || signature(p,"FACS") ||
            signature(p,"DSDT")) return BAD_CHILD;
        if (signature(p,"FACP")) {
            if (fadt || number(p+4,4)<148 || p[8]!=5) return BAD_FADT;
            fadt=p;
        }
        if (signature(p,"HEST")) {
            if (++s->hest!=1 || number(p+4,4)<40) return BAD_CHILD;
        }
    }
    if (!fadt) return BAD_FADT;
    for (unsigned i=0;i<2;i++) {
        uint64_t a=number(fadt+36+4*i,4), b=number(fadt+132+8*i,8);
        if (a && b && a!=b) return BAD_FADT;
        const uint8_t *p=take(s,b ? b:a,i ? SDT:FACS);
        if (!p) return s->error;
        if (i && !signature(p,"DSDT")) return BAD_FADT;
    }
    return OK;
}

static bool equal_passes(const struct snapshot *a,const struct snapshot *b) {
    if (a->count!=b->count || a->used!=b->used) return false;
    for (unsigned i=0;i<a->count;i++)
        if (a->rows[i].pa!=b->rows[i].pa || a->rows[i].length!=b->rows[i].length) return false;
    for (unsigned i=0;i<a->used;i++) if (a->data[i]!=b->data[i]) return false;
    return true;
}

void pro112_roots_once(bool fenced) {
    if (!fenced) { console_write("pro112-roots: skipped=unfenced\n"); return; }
    for (unsigned i=0;i<2;i++) {
        struct snapshot *s=&copies[i];
        unsigned rc=walk(s);
        if (!rc && i && !equal_passes(&copies[0],s)) rc=DRIFT;
        console_printf("pro112-roots: pass=%u error=%u tables=%u slots=%u bytes=%u\n",
            (uint64_t)i,(uint64_t)rc,(uint64_t)s->count,(uint64_t)s->slots,(uint64_t)s->used);
        if (rc) return;
    }
    const struct snapshot *s=&copies[0];
    for (unsigned i=0;i<s->count;i++) {
        struct entry e=s->rows[i];
        console_printf("pro112-root-table: index=%u sig=%x pa=%x length=%u\n",
            (uint64_t)i,number(s->data+e.start,4),e.pa,(uint64_t)e.length);
    }
    console_printf("pro112-roots: matched=1 hest=%u writes=0 attach=0\n",(uint64_t)s->hest);
}
