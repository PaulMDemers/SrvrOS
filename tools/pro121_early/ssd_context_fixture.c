/* Emit unpublished RAM tables only. The addresses are numbers in a model. */
#if !__STDC_HOSTED__
#error Host fixture only
#endif
#include <stdio.h>
#include <string.h>
#include <srvros/intel_peer_dma_tables.h>

static _Alignas(4096) uint64_t arena[256 * 512];

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    const struct intel_peer_dma_layout layout = {
        arena, 0x120000000ull, 256, 0x4000000, 0x5000000
    };
    const struct intel_peer_dma_span spans[] = {
        {0x74d03000, 0x74d04000, 0x400, INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE},
        {0x74d04000, 0x74d05000, 0x400, INTEL_PEER_DMA_WRITE},
        {0x76000000, 0x76001000, 0xa0, INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE}
    };
    size_t used;
    if (!strcmp(argv[1], "ssd"))
        used = intel_peer_dma_build(&layout, spans, 2);
    else if (!strcmp(argv[1], "peer"))
        used = intel_peer_dma_build(&layout, spans, 3);
    else if (!strcmp(argv[1], "identity"))
        used = intel_peer_dma_build_identity(&layout, 0x100000000ull, 0x103000000ull);
    else return 1;
    return !used || used > 255 || fwrite(arena, 4096, used, stdout) != used;
}
