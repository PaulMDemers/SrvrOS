#pragma once

struct system_table {
    uint64_t signature;
    uint32_t revision, size, crc, reserved;
    uint64_t vendor;
    uint32_t firmware_revision, padding;
    uint64_t console[6], runtime, boot, count, entries;
};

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

static bool covered(uint64_t pa, uint64_t bytes, uint64_t type) {
    const struct limine_memmap_response *m=memmap_request.response;
    if (!pa || !bytes || (pa&7) || pa>UINT64_MAX-bytes ||
        !m || !m->entries || m->entry_count>4096) return false;
    unsigned count=0;
    for (uint64_t i=0;i<m->entry_count;i++) {
        const struct limine_memmap_entry *e=m->entries[i];
        if (!e || !e->length || e->base>UINT64_MAX-e->length) return false;
        if (pa+bytes<=e->base || pa>=e->base+e->length) continue;
        if (type!=e->type || pa<e->base || pa+bytes>e->base+e->length) return false;
        count++;
    }
    return count==1;
}

/* Limine base revision 6 gives the system table in the HHDM. Embedded
 * pointers are physical. Require one covering descriptor and verify every
 * translation, including both pages of a straddling table. */
static const void *mapped(uint64_t pa, uint64_t bytes, uint64_t type) {
    uint64_t offset=hhdm_request.response->offset;
    if (!covered(pa,bytes,type) || offset>UINT64_MAX-(pa+bytes-1)) return NULL;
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
