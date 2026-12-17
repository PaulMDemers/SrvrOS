/* Host-only synthetic input to the existing confined encoder. No native I/O.
 * Match allocation counts only. Deliberate holes expose overbroad mappings. */
#include <srvros/intel_peer_dma_tables.h>
#include <stdio.h>

enum { PAGE = 4096, PAGES = 64, USB = 57, AUDIO = 189 };
static _Alignas(PAGE) uint64_t arena[PAGES * PAGE / sizeof(uint64_t)];

int main(void)
{
    const struct intel_peer_dma_layout layout = {
        .arena = arena, .arena_physical = 0x1000000, .arena_pages = PAGES,
        .scanout_begin = 0x4000000, .scanout_end = 0x6080000,
    };
    struct intel_peer_dma_span spans[USB + AUDIO];
    for (unsigned i = 0; i < USB + AUDIO; i++) {
        const unsigned j = i < USB ? i : i - USB;
        uint64_t address = (i < USB ? 0x21e0000 : 0x29e0000) + j * 2 * PAGE;
        spans[i] = (struct intel_peer_dma_span){
            .begin = address, .end = address + PAGE, .requester = i < USB ? 0xa0 : 0xd8,
            .access = i < USB ? 1 + j % 3 : INTEL_PEER_DMA_READ,
        };
    }
    size_t pages = intel_peer_dma_build(&layout, spans, USB + AUDIO);
    return !pages || fwrite(arena, PAGE, pages, stdout) != pages;
}
