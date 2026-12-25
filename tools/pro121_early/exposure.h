/* Exhaustive checks on a host RAM image only. A clean image cannot
 * certify that an external writer won't change a PTE after the walk. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL)
#error host-only graphics exposure check
#endif
#include <srvros/intel_ggtt_window.h>

enum { EXP_ENTRIES=1u<<20, EXP_PAGES=4160 };
struct exposure_layout {
    uint64_t gmadr;
    uint8_t msac;
    unsigned first[2];
};
static bool outside_aperture(const struct exposure_layout *layout) {
    uint64_t base,bytes;
    if(!intel_ggtt_aperture(layout->msac,layout->gmadr,&base,&bytes) ||
       base!=0xb0000000 || bytes>0x10000000)return false;
    for(unsigned i=0;i<2;i++) {
        unsigned start=layout->first[i];
        if(start%64 || start<bytes/4096 || start>EXP_ENTRIES-1-EXP_PAGES)return false;
    }
    return layout->first[0]+EXP_PAGES<=layout->first[1];
}
static bool valid_backing(const struct early_pair *p) {
    const uint64_t limit=1ull<<39;
    for(unsigned i=0;i<6;i++) {
        uint64_t a=p->physical[i/3][i%3];
        size_t size=(i%3==2?1360u:1400u)*4096u;
        if(p->bytes[i]!=size || a%4096 || a<(1ull<<32) || a>limit-size)return false;
        for(unsigned j=0;j<i;j++) {
            uint64_t b=p->physical[j/3][j%3];
            if(a<b+p->bytes[j] && b<a+size)return false;
        }
    }
    return true;
}
static bool no_extra_alias(const struct exposure_layout *layout,const struct early_pair *p,
                           const uint64_t *entries,size_t count,bool bound) {
    if(!entries || count!=EXP_ENTRIES || !outside_aperture(layout) || !valid_backing(p))
        return false;
    for(unsigned i=0;i<EXP_ENTRIES;i++) {
        uint64_t word=entries[i];
        /* The fixture uses only present, 39-bit, flag-one entries. */
        if((word&4095)!=1 || word>>39)return false;
        unsigned slot=i>=layout->first[1];
        unsigned page=i-layout->first[slot];
        if(bound && page<EXP_PAGES) {
            uint64_t pa=p->physical[slot][page/1400]+4096ull*(page%1400);
            if(word!=(pa|1))return false;
        } else if(word>=(1ull<<32)) {
            uint64_t pa=word-1;
            for(unsigned n=0;n<6;n++)
                if(pa-p->physical[n/3][n%3]<p->bytes[n])return false;
        }
    }
    return true;
}
