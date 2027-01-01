#include "pmm_boot_dma.h"
#include "pressure.h"
#include <srvros/console.h>
#include <srvros/halt.h>
#include <srvros/pmm.h>
#include <srvros/latency.h>

#include <stddef.h>

#define PMM_TAG_COUNT 8
#define PMM_POISON_FREE 0xcc

static uint8_t *bitmap;
static uint8_t *frame_tags;
static uint64_t tag_counts[PMM_TAG_COUNT];
static uint64_t bitmap_bytes;
static uint64_t frame_count;
static uint64_t ram_count;
static uint64_t free_count;
static uint64_t hhdm;

static struct frame_supply supply;
static uint64_t returned_heap;

/* Keep a shared lowest-free frontier plus size-specific earliest run bounds.
 * Smaller holes remain available to other sizes. Allocation cannot create an
 * earlier fit; free rewinds every affected hint to include bridging prefixes.
 * Eviction only loses the optimization, never changes first-fit semantics. */
#define PMM_SEARCH_HINTS 8
static struct { uint64_t minimum, floor; bool valid; } search_hints[PMM_SEARCH_HINTS];
static struct { uint64_t minimum, count, floor; bool valid; } run_hints[PMM_SEARCH_HINTS];
static unsigned next_search_hint,next_run_hint;
#ifdef SRVROS_PMM_HOST_TEST
static uint64_t search_steps,hint_steps;
#endif

static uint64_t irq_save(void) {
#ifdef SRVROS_PMM_HOST_TEST
    uint64_t flags = pmm_test_irq_save();
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
#endif
    latency_enter(LATENCY_PMM);
    return flags;
}

static void irq_restore(uint64_t flags) {
    latency_leave(LATENCY_PMM);
#ifdef SRVROS_PMM_HOST_TEST
    pmm_test_irq_restore(flags);
#else
    if ((flags & (1ull << 9)) != 0) {
        __asm__ volatile ("sti" : : : "memory");
    }
#endif
}

static uint64_t align_up(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

static uint64_t align_down(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1);
}

static bool bitmap_get(uint64_t frame) {
    return (bitmap[frame / 8] & (uint8_t)(1u << (frame % 8))) != 0;
}

static bool tag_valid(enum pmm_frame_tag tag) {
    return (uint64_t)tag < PMM_TAG_COUNT;
}

static void set_frame_tag(uint64_t frame, enum pmm_frame_tag tag) {
    if (frame >= frame_count || !tag_valid(tag)) {
        return;
    }

    uint8_t old_tag = frame_tags[frame];
    if (old_tag < PMM_TAG_COUNT && tag_counts[old_tag] > 0) {
        tag_counts[old_tag]--;
    }
    frame_tags[frame] = (uint8_t)tag;
    tag_counts[tag]++;
}

static void bitmap_set(uint64_t frame, bool used) {
    uint8_t mask = (uint8_t)(1u << (frame % 8));
    bool was_used = bitmap_get(frame);
    if (used != was_used) {
        uint64_t delta = used ? UINT64_MAX : 1;
        if (frame >= PMM_DEFAULT_MIN_PHYSICAL / PMM_FRAME_SIZE) supply.general += delta;
        if (frame >= VMM_PAGE_TABLE_MIN_PHYSICAL / PMM_FRAME_SIZE) supply.tables += delta;
        if (frame >= PROCESS_USER_PAGE_MIN_PHYSICAL / PMM_FRAME_SIZE) supply.user += delta;
    }

    if (used) {
        bitmap[frame / 8] |= mask;
        if (!was_used && free_count > 0) {
            free_count--;
        }
    } else {
        bitmap[frame / 8] &= (uint8_t)~mask;
        if (was_used) {
            free_count++;
        }
    }
}

/* One immutable pair per boot. Zero is never an admissible page.
 * Keep RESERVED accounting intact, including across bulk range updates. */
static uint64_t boot_command_frame, boot_receive_frame;

static bool boot_dma_intersects(uint64_t first, uint64_t count) {
    return boot_command_frame &&
        ((boot_command_frame >= first && boot_command_frame - first < count) ||
         (boot_receive_frame >= first && boot_receive_frame - first < count));
}

#ifdef SRVROS_PRO112_DISPLAY
#include "../../diagnostics/pro112_reserve.inc"
#endif

static bool boot_dma_pair(uint64_t command, uint64_t receive, bool install) {
    if (!command || !receive || command == receive ||
        command % PMM_FRAME_SIZE || receive % PMM_FRAME_SIZE) return false;
    uint64_t a = command / PMM_FRAME_SIZE, b = receive / PMM_FRAME_SIZE;
    uint64_t flags = irq_save();
#ifdef SRVROS_PRO112_DISPLAY
    if (display_overlap(a,1) || display_overlap(b,1)) {
        irq_restore(flags);
        return false;
    }
#endif
    bool valid = a < frame_count && b < frame_count && bitmap_get(a) && bitmap_get(b) &&
                 frame_tags[a] == PMM_FRAME_RESERVED && frame_tags[b] == PMM_FRAME_RESERVED;
    if (valid && install && !boot_command_frame) {
        boot_command_frame = a;
        boot_receive_frame = b;
    }
    bool held = valid && boot_command_frame == a && boot_receive_frame == b;
    irq_restore(flags);
    return held;
}

bool pmm_pin_boot_dma(uint64_t command, uint64_t receive) {
    return boot_dma_pair(command, receive, true);
}

bool pmm_boot_dma_held(uint64_t command, uint64_t receive) {
    return boot_dma_pair(command, receive, false);
}

static void mark_range(uint64_t base, uint64_t length, bool used) {
    uint64_t start;
    uint64_t end;

    if (used) {
        start = align_down(base, PMM_FRAME_SIZE);
        end = align_up(base + length, PMM_FRAME_SIZE);
    } else {
        start = align_up(base, PMM_FRAME_SIZE);
        end = align_down(base + length, PMM_FRAME_SIZE);
    }

    for (uint64_t address = start; address < end; address += PMM_FRAME_SIZE) {
        uint64_t frame = address / PMM_FRAME_SIZE;
        if (frame < frame_count && (used || !boot_dma_intersects(frame, 1))) {
            bitmap_set(frame, used);
            set_frame_tag(frame, used ? PMM_FRAME_RESERVED : PMM_FRAME_FREE);
        }
    }
}

static bool is_managed_type(uint64_t type) {
    return type == LIMINE_MEMMAP_USABLE ||
        type == LIMINE_MEMMAP_ACPI_RECLAIMABLE ||
        type == LIMINE_MEMMAP_ACPI_NVS ||
        type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE ||
        type == LIMINE_MEMMAP_EXECUTABLE_AND_MODULES ||
        type == LIMINE_MEMMAP_FRAMEBUFFER;
}

static uint64_t find_highest_managed_address(struct limine_memmap_response *memmap) {
    uint64_t highest = 0;

    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];
        if (!is_managed_type(entry->type)) {
            continue;
        }

        uint64_t end = entry->base + entry->length;
        if (end > highest) {
            highest = end;
        }
    }

    return highest;
}

static uint64_t count_ram_frames(struct limine_memmap_response *memmap) {
    uint64_t count = 0;
    /* Limine supplies non-overlapping physical ranges. Count actual RAM ranges,
     * not the highest physical address (a framebuffer may sit near 4 GiB). */
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        const struct limine_memmap_entry *e = memmap->entries[i];
        if (!is_managed_type(e->type) || e->type == LIMINE_MEMMAP_FRAMEBUFFER ||
            e->length > UINT64_MAX - e->base || e->base > UINT64_MAX - (PMM_FRAME_SIZE - 1)) continue;
        uint64_t first = align_up(e->base, PMM_FRAME_SIZE);
        uint64_t last = align_down(e->base + e->length, PMM_FRAME_SIZE);
        if (last > first) count += (last - first) / PMM_FRAME_SIZE;
    }
    return count;
}

static uint64_t find_bitmap_location(struct limine_memmap_response *memmap, uint64_t size) {
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];
        if (entry->type != LIMINE_MEMMAP_USABLE) {
            continue;
        }

        uint64_t candidate = entry->base < PMM_DEFAULT_MIN_PHYSICAL ? PMM_DEFAULT_MIN_PHYSICAL : entry->base;
        uint64_t base = align_up(candidate, PMM_FRAME_SIZE);
        uint64_t end = entry->base + entry->length;
        if (base < end && end - base >= size) {
            return base;
        }
    }

    return 0;
}

static void print_bitmap_location_failure(struct limine_memmap_response *memmap, uint64_t size) {
    console_printf("pmm: bitmap bytes=%u entries=%u\n", size, memmap->entry_count);
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];
        console_printf("  [%u] base=%x length=%x type=%u\n",
            i,
            entry->base,
            entry->length,
            entry->type);
    }
}

void pmm_init(struct limine_memmap_response *memmap, uint64_t hhdm_offset) {
#ifdef SRVROS_PRO112_DISPLAY
    if (display_hold.base) halt_forever();
#endif
    if (boot_command_frame) {
        console_write("pmm: reinitialization with pinned DMA buffers\n");
        halt_forever();
    }
    if (memmap == NULL || hhdm_offset == 0) {
        console_write("pmm: missing Limine memory data\n");
        halt_forever();
    }

    hhdm = hhdm_offset;
    ram_count = count_ram_frames(memmap);
    for (unsigned i = 0; i < PMM_SEARCH_HINTS; i++) search_hints[i].valid = false;
    next_search_hint = next_run_hint = 0;
    for(unsigned i=0;i<PMM_SEARCH_HINTS;i++)run_hints[i].valid=false;
    frame_count = align_up(find_highest_managed_address(memmap), PMM_FRAME_SIZE) / PMM_FRAME_SIZE;
    bitmap_bytes = align_up(frame_count, 8) / 8;

    if (frame_count > UINT64_MAX - bitmap_bytes) {
        console_write("pmm: frame metadata size overflow\n");
        halt_forever();
    }
    uint64_t metadata_bytes = bitmap_bytes + frame_count;
    uint64_t bitmap_physical = find_bitmap_location(memmap, metadata_bytes);
    if (bitmap_physical == 0) {
        print_bitmap_location_failure(memmap, metadata_bytes);
        console_write("pmm: no usable range can hold the bitmap\n");
        halt_forever();
    }

    bitmap = (uint8_t *)(bitmap_physical + hhdm);
    frame_tags = bitmap + bitmap_bytes;

    for (uint64_t i = 0; i < bitmap_bytes; i++) {
        bitmap[i] = 0xff;
    }
    free_count = returned_heap = 0;
    supply = (struct frame_supply){0};
    for (uint64_t i = 0; i < PMM_TAG_COUNT; i++) {
        tag_counts[i] = 0;
    }
    for (uint64_t i = 0; i < frame_count; i++) {
        frame_tags[i] = PMM_FRAME_RESERVED;
        tag_counts[PMM_FRAME_RESERVED]++;
    }

    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];
        if (entry->type == LIMINE_MEMMAP_USABLE) {
            mark_range(entry->base, entry->length, false);
        }
    }

    mark_range(bitmap_physical, metadata_bytes, true);

    console_printf("pmm: frames total=%u free=%u used=%u bitmap=%x bytes=%u\n",
        frame_count,
        free_count,
        pmm_used_frames(),
        bitmap_physical,
        bitmap_bytes);
}

uint64_t pmm_alloc_frame(void) {
    return pmm_alloc_frame_tagged(PMM_FRAME_GENERAL);
}

uint64_t pmm_alloc_frames(uint64_t count) {
    return pmm_alloc_frames_tagged(count, PMM_FRAME_GENERAL);
}

uint64_t pmm_alloc_frames_above(uint64_t count, uint64_t minimum_physical_address) {
    return pmm_alloc_frames_above_tagged(count, minimum_physical_address, PMM_FRAME_GENERAL);
}

uint64_t pmm_alloc_frame_tagged(enum pmm_frame_tag tag) {
    return pmm_alloc_frames_tagged(1, tag);
}

uint64_t pmm_alloc_frames_tagged(uint64_t count, enum pmm_frame_tag tag) {
    return pmm_alloc_frames_above_tagged(count, PMM_DEFAULT_MIN_PHYSICAL, tag);
}

uint64_t pmm_alloc_frames_above_tagged(uint64_t count,
    uint64_t minimum_physical_address,
    enum pmm_frame_tag tag) {
    if (count == 0 || minimum_physical_address > UINT64_MAX - (PMM_FRAME_SIZE - 1)) {
        return 0;
    }
    if (!tag_valid(tag) || tag == PMM_FRAME_FREE) {
        console_printf("pmm: invalid alloc tag=%u count=%u\n", (uint64_t)tag, count);
        halt_forever();
    }

    uint64_t flags = irq_save();
    if (count > free_count) {
        irq_restore(flags);
        return 0;
    }
    uint64_t run_start = 0;
    uint64_t run_length = 0;
    uint64_t minimum_frame = align_up(minimum_physical_address, PMM_FRAME_SIZE) / PMM_FRAME_SIZE;

    unsigned hint = 0;
    while (hint < PMM_SEARCH_HINTS &&
        (!search_hints[hint].valid || search_hints[hint].minimum != minimum_frame)) hint++;
    if (hint == PMM_SEARCH_HINTS) {
        hint = next_search_hint++ % PMM_SEARCH_HINTS;
        search_hints[hint].minimum = minimum_frame;
        search_hints[hint].floor = minimum_frame;
        search_hints[hint].valid = true;
    }
    unsigned run_hint=0;
    while(run_hint<PMM_SEARCH_HINTS && (!run_hints[run_hint].valid ||
          run_hints[run_hint].minimum!=minimum_frame || run_hints[run_hint].count!=count))run_hint++;
    if(run_hint==PMM_SEARCH_HINTS) {
        run_hint=next_run_hint++%PMM_SEARCH_HINTS;
        run_hints[run_hint].minimum=minimum_frame;run_hints[run_hint].count=count;
        run_hints[run_hint].floor=minimum_frame;run_hints[run_hint].valid=true;
    }
    minimum_frame=search_hints[hint].floor;
    if(minimum_frame<run_hints[run_hint].floor)minimum_frame=run_hints[run_hint].floor;
    /* A size-specific bound may skip smaller holes. Only a scan from the
     * shared frontier can prove that frontier safe to advance. */
    bool shared_scan=minimum_frame==search_hints[hint].floor;
    uint64_t first_free=frame_count;

    for (uint64_t frame = minimum_frame; frame < frame_count; frame++) {
#ifdef SRVROS_PMM_HOST_TEST
        search_steps++;
#endif
        /* A bounded byte-wise load avoids alignment and aliasing assumptions.
         * Dense cold prefixes need one probe per 64 frames, not per byte. */
        if(!(frame&63) && frame_count-frame>=64) {
            uint64_t byte=frame/8;
            if(bitmap[byte]==0xff && bitmap[byte+1]==0xff &&
               bitmap[byte+2]==0xff && bitmap[byte+3]==0xff &&
               bitmap[byte+4]==0xff && bitmap[byte+5]==0xff &&
               bitmap[byte+6]==0xff && bitmap[byte+7]==0xff) {
                run_length=0;frame+=63;continue;
            }
        }
        /* Skip occupied bitmap bytes without losing a free run at a boundary. */
        if ((frame & 7) == 0 && frame_count - frame >= 8 && bitmap[frame / 8] == 0xff) {
            run_length = 0;
            frame += 7;
            continue;
        }
        if (!bitmap_get(frame)) {
            if(first_free==frame_count)first_free=frame;
            if (run_length == 0) {
                run_start = frame;
            }
            run_length++;

            if (run_length == count) {
                for (uint64_t i = 0; i < count; i++) {
                    bitmap_set(run_start + i, true);
                    set_frame_tag(run_start + i, tag);
                }
                run_hints[run_hint].floor=run_start+count;
                if(shared_scan)search_hints[hint].floor=first_free==run_start?run_start+count:first_free;
                uint64_t physical = run_start * PMM_FRAME_SIZE;
                irq_restore(flags);
                return physical;
            }
        } else {
            run_length = 0;
        }
    }

    run_hints[run_hint].floor=frame_count>run_hints[run_hint].minimum?
        frame_count:run_hints[run_hint].minimum;
    if(shared_scan)search_hints[hint].floor=first_free>search_hints[hint].minimum?
        first_free:search_hints[hint].minimum;
    irq_restore(flags);
    return 0;
}

void pmm_free_frame(uint64_t physical_address) {
    pmm_free_frame_range(physical_address, 1);
}

static void return_frames(uint64_t physical_address, uint64_t count, bool heap) {
    uint64_t frame = physical_address / PMM_FRAME_SIZE;
    if ((physical_address % PMM_FRAME_SIZE) != 0 ||
        count == 0 ||
        frame >= frame_count ||
        count > frame_count - frame) {
        console_printf("pmm: invalid free address=%x count=%u\n",
            physical_address,
            count);
        halt_forever();
    }

    uint64_t flags = irq_save();
#ifdef SRVROS_PRO112_DISPLAY
    if (display_overlap(frame,count)) {
        console_write("pmm: free intersects display reservation\n");
        halt_forever();
    }
#endif
    if (boot_dma_intersects(frame, count)) {
        console_write("pmm: free intersects inherited DMA reservation\n");
        halt_forever();
    }
    for (uint64_t i = 0; i < count; i++) {
        if (!bitmap_get(frame + i)) {
            console_printf("pmm: double free frame=%u\n", frame + i);
            halt_forever();
        }
        enum pmm_frame_tag tag = (enum pmm_frame_tag)frame_tags[frame + i];
        if (tag == PMM_FRAME_RESERVED) {
            console_printf("pmm: free reserved frame=%u phys=%x\n",
                frame + i,
                (frame + i) * PMM_FRAME_SIZE);
            halt_forever();
        }
        if ((tag == PMM_FRAME_HEAP) != heap) {
            console_printf("pmm: incorrect heap ownership frame=%u phys=%x\n",
                frame + i,
                (frame + i) * PMM_FRAME_SIZE);
            halt_forever();
        }
    }
    if (heap) returned_heap += count;
    for (uint64_t i = 0; i < count; i++) {
        uint8_t *bytes = pmm_phys_to_virt((frame + i) * PMM_FRAME_SIZE);
        for (uint64_t j = 0; j < PMM_FRAME_SIZE; j++) {
            bytes[j] = PMM_POISON_FREE;
        }
        bitmap_set(frame + i, false);
        set_frame_tag(frame + i, PMM_FRAME_FREE);
    }
    /* No allocation can observe the range before IRQ restoration. Rewind
     * hints once from the earliest eligible freed frame, including prefixes. */
    for(unsigned hint=0;hint<PMM_SEARCH_HINTS;hint++) {
#ifdef SRVROS_PMM_HOST_TEST
        hint_steps++;
#endif
        if(search_hints[hint].valid && search_hints[hint].minimum<frame+count) {
            uint64_t first=frame>search_hints[hint].minimum?frame:search_hints[hint].minimum;
            if(first<search_hints[hint].floor)search_hints[hint].floor=first;
        }
        if(run_hints[hint].valid && run_hints[hint].minimum<frame+count) {
            uint64_t first=frame>run_hints[hint].minimum?frame:run_hints[hint].minimum;
            uint64_t prefix=run_hints[hint].count-1;
            uint64_t possible=first>=prefix?first-prefix:0;
            if(possible<run_hints[hint].minimum)possible=run_hints[hint].minimum;
            if(possible<run_hints[hint].floor)run_hints[hint].floor=possible;
        }
    }
    irq_restore(flags);
}

void pmm_free_frame_range(uint64_t physical, uint64_t count) {
    return_frames(physical, count, false);
}

void pmm_return_heap_frames(uint64_t physical, uint64_t count) {
    return_frames(physical, count, true);
}

struct frame_supply pmm_supply(void) {
    uint64_t flags = irq_save();
    struct frame_supply copy = supply;
    irq_restore(flags);
    return copy;
}

uint64_t pmm_ram_frames(void) { return ram_count; }

uint64_t pmm_total_frames(void) {
    return frame_count;
}

uint64_t pmm_free_frames(void) {
    return free_count;
}

uint64_t pmm_used_frames(void) {
    return frame_count - free_count;
}

uint64_t pmm_tagged_frames(enum pmm_frame_tag tag) {
    return tag_valid(tag) ? tag_counts[tag] : 0;
}

bool pmm_frames_have_tag(uint64_t pa, uint64_t count, enum pmm_frame_tag tag) {
    const uint64_t first = pa / PMM_FRAME_SIZE;
    if (!bitmap || !frame_tags || !tag_valid(tag) || (pa & (PMM_FRAME_SIZE - 1)) ||
        !count || count > 4096 || first >= frame_count || count > frame_count - first) return false;
    uint64_t flags = irq_save();
    bool result = true;
    for (uint64_t frame = first; frame < first + count; ++frame) {
        if (frame_tags[frame] != tag || bitmap_get(frame) != (tag != PMM_FRAME_FREE)) {
            result = false;
            break;
        }
    }
    irq_restore(flags);
    return result;
}

bool pmm_frame_has_tag(uint64_t pa, enum pmm_frame_tag tag) {
    return pmm_frames_have_tag(pa, 1, tag);
}

const char *pmm_tag_name(enum pmm_frame_tag tag) {
    switch (tag) {
    case PMM_FRAME_FREE:
        return "free";
    case PMM_FRAME_RESERVED:
        return "reserved";
    case PMM_FRAME_GENERAL:
        return "general";
    case PMM_FRAME_HEAP:
        return "heap";
    case PMM_FRAME_PAGE_TABLE:
        return "page-table";
    case PMM_FRAME_USER:
        return "user";
    case PMM_FRAME_KERNEL_STACK:
        return "kernel-stack";
    case PMM_FRAME_DMA:
        return "dma";
    default:
        return "unknown";
    }
}

void pmm_print_status(void) {
    struct frame_supply available = pmm_supply();
    console_printf("pmm: eligible general_1MiB=%u tables_32MiB=%u user_64MiB=%u heap_returned=%u frames\n",
        available.general, available.tables, available.user, returned_heap);
    console_printf("pmm: total=%u free=%u used=%u frames\n",
        pmm_total_frames(),
        pmm_free_frames(),
        pmm_used_frames());
    for (uint64_t i = 0; i < PMM_TAG_COUNT; i++) {
        console_printf("pmm: %s=%u\n",
            pmm_tag_name((enum pmm_frame_tag)i),
            tag_counts[i]);
    }
}

uint64_t pmm_hhdm_offset(void) {
    return hhdm;
}

void *pmm_phys_to_virt(uint64_t physical_address) {
    return (void *)(physical_address + hhdm);
}
