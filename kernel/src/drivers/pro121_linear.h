#ifndef PRO121_LINEAR_H
#define PRO121_LINEAR_H
/* For this profile every interior entry must equal one stolen scratch
 * translation. The two required aperture runs and guard already establish
 * cross-region membership. Only the gap can introduce extra aliases or
 * present entries above bit 38. Invalid gap entries are permitted here,
 * leaving EFI and layout validation to their original independent gates. */
static bool linear_classes(const uint64_t *table,const struct intel_backing_result *b) {
    const uint64_t mask=0x0000007ffffff000ull;
    uint64_t ref=table[P121_APERTURE],page=ref&mask;
    if(ref>>39 || (ref&4095)!=1 || page<b->stolen_base || page>=b->stolen_end ||
       table[0]!=ref)return false;
    for(unsigned i=1;i<16383;i++) {
        uint64_t v=table[i];
        if((v&1) && (v>>39 || (v&mask)==page))return false;
    }
    for(unsigned i=16383;i<P121_MAX_TABLE;i++)
        if(table[i]!=ref)return false;
    return true;
}

#endif
