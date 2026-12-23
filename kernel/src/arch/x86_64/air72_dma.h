#ifndef SRVROS_AIR72_DMA_H
#define SRVROS_AIR72_DMA_H
#include <srvros/intel_dma_observe.h>

static bool air_dma_untranslated(const struct intel_dma_io *io) {
    struct intel_dma_sample s[2]={0};
    for (unsigned i=0;i<2;i++) {
        struct intel_dma_protection_sample p;
        if (!intel_dma_read_endpoint(&s[i],io) || (s[i].after & (1u<<31)) ||
            !intel_dma_read_protection(&p,&s[i],io) || p.enable_after) return false;
    }
    return s[0].after==s[1].after && s[0].root==s[1].root;
}
#endif
