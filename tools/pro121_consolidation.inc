/* Host-only differential experiment. No MMIO or native admission changes. */
#include <time.h>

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

static uint64_t original[P121_MAX_TABLE],copy[P121_MAX_TABLE];
static unsigned cases,accepted;
static void compare_classes(const struct intel_backing_result *b,bool expected) {
    memcpy(copy,original,sizeof(copy));
    bool grouped=pro121_stream_classes(copy,b);
    if(grouped!=expected)fprintf(stderr,"classification case %u expected %u got %u\n",
                                 cases,(unsigned)expected,(unsigned)grouped);
    assert(grouped==expected);
    assert(linear_classes(original,b)==expected);
    cases++;
    accepted+=expected;
}
static int consolidation_test(void) {
    struct intel_backing_result b={.stolen_base=0x90000000,.stolen_end=0x94000000};
    for(unsigned i=0;i<P121_MAX_TABLE;i++)original[i]=0x90001001ull+4096ull*(i<16383?i:0);
    compare_classes(&b,true);
    const unsigned index[]={0,1,4127,4128,4159,4160,16111,16126,16382,16383,
                             P121_APERTURE-1,P121_APERTURE,700000,P121_MAX_TABLE-2,P121_MAX_TABLE-1};
    for(unsigned j=0;j<sizeof(index)/sizeof(*index);j++) {
        unsigned i=index[j];
        uint64_t saved=original[i];
        bool gap=i>0 && i<16383;
        original[i]=saved^2;
        compare_classes(&b,gap);
        original[i]=saved|(1ull<<39);
        compare_classes(&b,false);
        original[i]=1ull<<63;
        compare_classes(&b,gap);
        original[i]=gap?original[0]:original[1];
        compare_classes(&b,false);
        original[i]=saved;
    }
    /* Change the whole group, including all flags, without breaking runs. */
    const uint64_t refs[]={0x90001003,0x94000001,0x93fff001,0x90000001,0x90001001};
    /* The last stolen page is already mapped by gap entry 16382. */
    for(unsigned n=0;n<5;n++) {
        original[0]=refs[n];
        for(unsigned i=16383;i<P121_MAX_TABLE;i++)original[i]=refs[n];
        compare_classes(&b,n>=3);
    }
    clock_t grouped=0,linear=0;
    for(unsigned n=0;n<5;n++) {
        memcpy(copy,original,sizeof(copy));
        clock_t start=clock();
        assert(pro121_stream_classes(copy,&b));
        clock_t middle=clock();
        assert(linear_classes(original,&b));
        grouped+=middle-start;
        linear+=clock()-middle;
    }
    printf("RAM classification matches=%u accepted=%u refused=%u mean CPU ms grouped=%.3f linear=%.3f\n",
           cases,accepted,cases-accepted,grouped*200.0/CLOCKS_PER_SEC,linear*200.0/CLOCKS_PER_SEC);
    return 0;
}
