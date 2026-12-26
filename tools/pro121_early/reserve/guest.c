/* Disposable Q35 kernel. The fixture binds a fixed list of pages and their
 * expected bytes into both images, independently of the guest memory map. */
#include <limine.h>
#include <srvros/pmm.h>
#include <srvros/latency.h>
#include <srvros/halt.h>

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_memmap_request memmap_request;
__asm__(".pushsection .rodata\npeer_bytes:\n.incbin \"build/tests/pro121-reserve/peer\"\n.popsection");
extern const uint8_t peer_bytes[11 * 4096];

static const uint64_t root = 0x120000000ull;
static uint64_t page(unsigned i) { return root + (i == 11 ? 255 : i) * 4096; }
static void say(const char *s)
{
    while (*s) __asm__ volatile("outb %0, $0xe9" :: "a"(*s++));
}
static _Noreturn void finish(const char *s)
{
    say(s);
    __asm__ volatile("outl %0, $0xf4" :: "a"(16u));
    for (;;) __asm__ volatile("cli; hlt");
}

void console_printf(const char *s, ...) { (void)s; }
void console_write(const char *s) { (void)s; }
void halt_forever(void) { finish("unexpected allocator halt\n"); }
void latency_enter(enum latency_site site) { (void)site; }
void latency_leave(enum latency_site site) { (void)site; }

static bool covered(const struct limine_memmap_response *m)
{
    if (!m || m->revision || !m->entries || !m->entry_count || m->entry_count > 2048) return false;
    unsigned hits[12] = {0};
    uint64_t end = 0;
    for (uint64_t i = 0; i < m->entry_count; ++i) {
        const struct limine_memmap_entry *e = m->entries[i];
        if (!e || e->base < end || !e->length || e->length > UINT64_MAX - e->base) return false;
        end = e->base + e->length;
        for (unsigned j = 0; j < 12; ++j) {
            uint64_t pa = page(j);
            if (pa >= end || pa + 4096 <= e->base) continue;
            if (e->type != LIMINE_MEMMAP_ACPI_NVS || pa < e->base || pa + 4096 > end) return false;
            ++hits[j];
        }
    }
    for (unsigned j = 0; j < 12; ++j) if (hits[j] != 1) return false;
    return true;
}

static bool unchanged(uint64_t offset)
{
    for (unsigned j = 0; j < 12; ++j) {
        const volatile uint8_t *ptr = (const volatile uint8_t *)(offset + page(j));
        for (unsigned k = 0; k < 4096; ++k)
            if (ptr[k] != (j == 11 ? 0 : peer_bytes[4096 * j + k])) return false;
    }
    return true;
}

void kmain(void)
{
    __asm__ volatile("cli");
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) || !hhdm_request.response)
        finish("unsupported guest\n");
    struct limine_memmap_response *m = memmap_request.response;
    uint64_t offset = hhdm_request.response->offset;
    if (!covered(m)) finish("kernel: refused map before PMM\n");
    if (!unchanged(offset)) finish("kernel: refused bytes before PMM\n");
    say("kernel: 12 NVS bytes intact before PMM\n");
    pmm_init(m, offset);
    // Consume the gap exactly, leaving the interrupt page at the next boundary.
    for (unsigned i = 11; i < 255; ++i) {
        const uint64_t pa = pmm_alloc_frames_above(1, root);
        if (pa != page(0) + i * 4096) finish("allocator gap mismatch\n");
        *(volatile uint8_t *)(offset + pa) = 0xa5;
    }
    uint64_t next = pmm_alloc_frames_above(1, root);
    if (next <= page(11) || !covered(m) || !unchanged(offset)) finish("allocator overlap\n");
    for (unsigned j = 0; j < 12; ++j)
        if (!pmm_frames_have_tag(page(j), 1, PMM_FRAME_RESERVED)) finish("tag lost\n");
    finish("kernel: 245 allocations outside tables, 12 pages intact grants=0\n");
}
