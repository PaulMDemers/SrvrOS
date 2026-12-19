/* Host-only synthetic input to the existing confined encoder. No native I/O.
 * Match allocation counts only. Deliberate holes expose overbroad mappings. */
#include <srvros/intel_peer_dma_tables.h>
#include <stdio.h>
#include <string.h>

enum { PAGE = 4096, PAGES = 64, USB = 57, AUDIO = 189 };
static _Alignas(PAGE) uint64_t arena[PAGES * PAGE / sizeof(uint64_t)];

int main(int argc, char **argv)
{
    /* Invented pages only. No addresses are taken from the replay. */
    const struct intel_peer_dma_span ssd[] = {
        {0x3100000, 0x3101000, 0x400, 3}, /* command list and byte count */
        {0x3102000, 0x3103000, 0x400, 2}, /* received FIS */
        {0x3104000, 0x3105000, 0x400, 1}, /* two distinct command tables */
        {0x3106000, 0x3107000, 0x400, 1},
        {0x3108000, 0x310a000, 0x400, 2}, /* disk read crossing a page */
        {0x310c000, 0x310d000, 0x400, 1}, /* disk write */
    };
    /* Standalone host rehearsal. Never include these spans in the
     * default, SSD or native images. Direction is from the device. */
    const struct intel_peer_dma_span wifi[] = {
        {0x3200000, 0x3201000, 0x300, INTEL_PEER_DMA_READ},  /* submission */
        {0x3201000, 0x3202000, 0x300, INTEL_PEER_DMA_WRITE}, /* completion */
        {0x3202000, 0x3203000, 0x300, INTEL_PEER_DMA_READ},  /* input */
        {0x3203000, 0x3204000, 0x300, INTEL_PEER_DMA_WRITE}, /* reply */
    };
    const struct intel_peer_dma_span *additional = ssd;
    size_t extra = 0;
    if (argc == 2 && !strcmp(argv[1], "frozen")) extra = 2;
    else if (argc == 2 && !strcmp(argv[1], "commands")) extra = sizeof ssd / sizeof *ssd;
    else if (argc == 2 && !strcmp(argv[1], "wifi-control")) {
        additional = wifi;
        extra = sizeof wifi / sizeof *wifi;
    }
    else if (argc != 1) return 2;
    const struct intel_peer_dma_layout layout = {
        .arena = arena, .arena_physical = 0x1000000, .arena_pages = PAGES,
        .scanout_begin = 0x4000000, .scanout_end = 0x6080000,
    };
    _Static_assert(sizeof wifi <= sizeof ssd, "fixture span capacity");
    struct intel_peer_dma_span spans[USB + AUDIO + sizeof ssd / sizeof *ssd];
    for (unsigned i = 0; i < USB + AUDIO; i++) {
        const unsigned j = i < USB ? i : i - USB;
        uint64_t address = (i < USB ? 0x21e0000 : 0x29e0000) + j * 2 * PAGE;
        spans[i] = (struct intel_peer_dma_span){
            .begin = address, .end = address + PAGE, .requester = i < USB ? 0xa0 : 0xd8,
            .access = i < USB ? 1 + j % 3 : INTEL_PEER_DMA_READ,
        };
    }
    for (size_t i = 0; i < extra; i++) spans[USB + AUDIO + i] = additional[i];
    size_t pages = intel_peer_dma_build(&layout, spans, USB + AUDIO + extra);
    return !pages || fwrite(arena, PAGE, pages, stdout) != pages;
}
