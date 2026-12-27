#ifndef PRO121_CACHE_TARGETS_H
#define PRO121_CACHE_TARGETS_H
#include <srvros/vmm.h>

/* All queries must have disjoint physical spans. In the RAM rehearsal
 * the first slot ends 64 entries into GGTT page 136. The second starts
 * 128 entries into that same page. Include the complete page once. */
enum { CACHE_GROUPS=3, CACHE_TARGET_PAGES=18+17+2 };
static bool cache_targets(unsigned group,struct vmm_physical_span q[2]) {
    if(group>=CACHE_GROUPS)return false;
    if(group==2) {
        q[0]=(struct vmm_physical_span){0xc0004000,1};
        q[1]=(struct vmm_physical_span){0xc0101000,1};
        return true;
    }
    static const unsigned first[2][2]={{131072,139264},{65536,69760}};
    for(unsigned i=0;i<2;i++) {
        unsigned page=first[group][i]/512;
        unsigned end=(first[group][i]+4160+511)/512;
        q[i]=(struct vmm_physical_span){0xc0800000ull+4096ull*page,end-page};
        if(q[i].pages!=9)return false;
    }
    uint64_t end=q[0].physical+4096ull*q[0].pages;
    if(group==1) {
        if(q[1].physical+4096!=end)return false;
        q[1].physical=end;
        --q[1].pages;
    }
    return end<=q[1].physical;
}
#endif
