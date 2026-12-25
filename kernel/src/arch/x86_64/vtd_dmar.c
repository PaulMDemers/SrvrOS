#include <srvros/vtd_dmar.h>

#define COUNT(x) (sizeof(x)/sizeof((x)[0]))

static uint64_t le(const uint8_t *p,unsigned bytes) {
    uint64_t v=0;
    for (unsigned i=0;i<bytes;i++) v|=(uint64_t)p[i]<<(8*i);
    return v;
}

static bool overlaps(uint64_t a,uint64_t b,uint64_t c,uint64_t d) {
    return a<d && c<b;
}

bool vtd_dmar_unreserved(const struct vtd_dmar *d,uint64_t base,uint64_t bytes) {
    if (!d || !d->units || !bytes || !base || d->physical_bits<32 || d->physical_bits>52 ||
        d->units>COUNT(d->registers) || d->reserved_count>COUNT(d->reserved) ||
        base>UINT64_MAX-bytes || base+bytes>(1ull<<d->physical_bits)) return false;
    uint64_t end=base+bytes;
    if (overlaps(base,end,0xfee00000,0xfef00000)) return false;
    for (unsigned i=0;i<d->units;++i)
        if (overlaps(base,end,d->registers[i],d->registers[i]+4096)) return false;
    for (unsigned i=0;i<d->reserved_count;++i)
        if (overlaps(base,end,d->reserved[i].base,d->reserved[i].end)) return false;
    return true;
}

uint64_t vtd_dmar_unit(const struct vtd_dmar *d,enum vtd_scope_kind kind,uint16_t source,uint8_t id) {
    if (!d || !d->units || d->units>COUNT(d->registers) ||
        d->scope_count>COUNT(d->scopes) || (kind==VTD_PCI && id)) return 0;
    for (unsigned i=0;i<d->scope_count;++i) {
        const struct vtd_scope *s=&d->scopes[i];
        if (s->source!=source) continue;
        return s->kind==kind && s->id==id && s->unit<d->units ? d->registers[s->unit] : 0;
    }
    return kind==VTD_PCI && d->include_all ? d->registers[d->units-1] : 0;
}

static bool scope(const uint8_t *p,struct vtd_scope *s) {
    if (p[1]!=8 || p[2] || p[3] || p[6]>31 || p[7]>7) return false;
    if (p[0]==VTD_PCI ? p[4]!=0 : (p[0]!=VTD_IOAPIC && p[0]!=VTD_HPET)) return false;
    s->kind=p[0];
    s->id=p[4];
    s->source=((uint16_t)p[5]<<8)|(p[6]<<3)|p[7];
    return true;
}

static bool hardware(struct vtd_dmar *d,const uint8_t *p,size_t len) {
    if (len<16 || (len&7) || d->include_all || d->units>=COUNT(d->registers) ||
        p[4]>1 || p[5] || le(p+6,2) || (!p[4] && len==16)) return false;
    uint64_t base=le(p+8,8);
    if (!base || (base&4095) || base>>d->physical_bits ||
        (base>=0xfee00000 && base<0xfef00000)) return false;
    for (unsigned i=0;i<d->units;++i) if (base==d->registers[i]) return false;
    d->include_all=p[4];
    for (size_t off=16;off<len;off+=8) {
        struct vtd_scope s={.unit=d->units};
        if (!scope(p+off,&s) || d->scope_count>=COUNT(d->scopes) ||
            (d->include_all && s.kind==VTD_PCI)) return false;
        for (unsigned i=0;i<d->scope_count;++i) {
            const struct vtd_scope *a=&d->scopes[i];
            if (a->source==s.source || (a->kind==s.kind && a->id==s.id && s.kind!=VTD_PCI))
                return false;
        }
        d->scopes[d->scope_count++]=s;
    }
    d->registers[d->units++]=base;
    return true;
}

static bool reservation(struct vtd_dmar *d,const uint8_t *p,size_t len) {
    /* Narrow subset with one direct PCI endpoint per reservation. */
    struct vtd_scope s={0};
    if (len!=32 || le(p+4,4) || d->reserved_count>=COUNT(d->reserved) ||
        !scope(p+24,&s) || s.kind!=VTD_PCI || !vtd_dmar_unit(d,VTD_PCI,s.source,0)) return false;
    uint64_t base=le(p+8,8),end=le(p+16,8)+1;
    if ((base&4095) || (end&4095) || base>=end ||
        !vtd_dmar_unreserved(d,base,end-base)) return false;
    d->reserved[d->reserved_count++]=(struct vtd_reservation){base,end,s.source};
    return true;
}

bool vtd_dmar_parse(struct vtd_dmar *out,const uint8_t *p,size_t bytes) {
    if (!out) return false;
    *out=(struct vtd_dmar){0};
    if (!p || bytes<64 || bytes>4096 || le(p,4)!=0x52414d44 || le(p+4,4)!=bytes ||
        p[8]!=1 || p[36]<31 || p[36]>51 || p[37]>1) return false;
    uint8_t sum=0;
    for (size_t i=0;i<bytes;++i) sum+=p[i];
    if (sum || le(p+38,8) || le(p+46,2)) return false;
    struct vtd_dmar d={.physical_bits=p[36]+1,.interrupt_remapping=p[37]};
    for (size_t off=48;off<bytes;) {
        if (bytes-off<4) return false;
        size_t len=le(p+off+2,2);
        if (len>bytes-off) return false;
        switch (le(p+off,2)) {
        case 0:
            if (d.reserved_count || !hardware(&d,p+off,len)) return false;
            break;
        case 1:
            if (!reservation(&d,p+off,len)) return false;
            break;
        default: return false;
        }
        off+=len;
    }
    if (!d.units) return false;
    *out=d;
    return true;
}
