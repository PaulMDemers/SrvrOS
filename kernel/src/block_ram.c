/* Boot-lifetime volatile disks. Never modify the immutable initramfs bytes
 * or enable writes on a physical block device. */
#include <srvros/block.h>
#include <srvros/pmm.h>
#include <srvros/heap.h>
#include <srvros/ram_copy.h>
#include <stddef.h>
#include <srvros/block_irq.h>

#define EAGER_LIMIT (128ull * 1024 * 1024)
#define BOOT_LIMIT (256ull * 1024 * 1024)
_Static_assert(BLOCK_PREPARE_PAGE_BYTES == PMM_FRAME_SIZE, "RAM metadata page size");

struct ram_copy {
    uint64_t size;
    union { uint8_t *bytes; const uint8_t *base; };
    uint64_t spare_head, spare_count, spare_target;
    /* Temporary frames belong to one outer mutation. Only the payload
     * allowance may be spent by ordinary writes. */
    uint64_t pending_head, pending_count, payload_left;
    bool growth_active;
    /* Zero selects the boot image. Reclaimed pages read as zeros even
     * when the boot image held file data at the same offset. */
    uint64_t pages[];
};
#define RECLAIMED UINT64_MAX
static const uint8_t zeros[PMM_FRAME_SIZE];
static bool private_frame(uint64_t frame) { return frame && frame != RECLAIMED; }

static bool range(struct block_device *device,uint64_t offset,uint64_t length) {
    if(!device || !device->private_data)return false;
    struct ram_copy *ram=device->private_data;
    return offset<=ram->size && length<=ram->size-offset;
}
static bool ram_read(struct block_device *device,uint64_t offset,void *data,uint64_t length) {
    if(!data || !range(device,offset,length))return false;
    struct ram_copy *ram=device->private_data;
    for(uint64_t i=0;i<length;i++)((uint8_t *)data)[i]=ram->bytes[offset+i];
    return true;
}
static bool ram_write(struct block_device *device,uint64_t offset,const void *data,uint64_t length) {
    if(!data || !range(device,offset,length))return false;
    struct ram_copy *ram=device->private_data;
    for(uint64_t i=0;i<length;i++)ram->bytes[offset+i]=((const uint8_t *)data)[i];
    return true;
}
/* Writes are already visible in this volatile copy. No persistence is claimed. */
static bool ram_flush(struct block_device *device) { return range(device,0,0); }
static struct block_device *register_copy(const char *name, const uint8_t *data,
                                          uint64_t length, uint64_t size) {
    if(!name || !data || !length || length>size || length%512)return NULL;
    struct ram_copy *ram=kmalloc(sizeof(*ram));
    if(!ram)return NULL;
    uint64_t pages=(size+PMM_FRAME_SIZE-1)/PMM_FRAME_SIZE;
    uint64_t physical=pmm_alloc_frames(pages);
    if(!physical) { kfree(ram);return NULL; }
    ram->bytes=pmm_phys_to_virt(physical);ram->size=size;
    for(uint64_t i=0;i<length;i++)ram->bytes[i]=data[i];
    for(uint64_t i=length;i<size;i++)ram->bytes[i]=0;
    struct block_device *device=block_register(name,512,size/512,ram_read,ram_write,ram);
    if(!device) { pmm_free_frame_range(physical,pages);kfree(ram);return NULL; }
    device->flush=ram_flush;
    return device;
}

struct block_device *block_register_ram_copy(const char *name,const uint8_t *data,uint64_t size) {
    if(size>EAGER_LIMIT)return NULL;
    return register_copy(name,data,size,size);
}

/* The block layer serializes these callbacks. Reserve every missing page
 * before modifying any bytes. Link unused frames through their first word
 * so a failed allocation can release them without a second allocation. */
static bool needs_page(const struct ram_copy *ram, const uint8_t *map, uint64_t i) {
    return (!map || (map[i / 8] & (1u << (i % 8)))) && !private_frame(ram->pages[i]);
}
/* A free frame stores its own link. No extra heap operation is needed on
 * exhaustion. Releasing a sidecar replenishes the next replacement. */
static void push_frame(uint64_t *head, uint64_t frame) {
    *(uint64_t *)pmm_phys_to_virt(frame) = *head;
    *head = frame;
}
static uint64_t pop_frame(uint64_t *head) {
    uint64_t frame = *head;
    *head = *(uint64_t *)pmm_phys_to_virt(frame);
    return frame;
}
static void park_frame(struct ram_copy *ram, uint64_t frame) {
    push_frame(&ram->spare_head, frame);
    ++ram->spare_count;
}
static uint64_t take_frame(struct ram_copy *ram) {
    --ram->spare_count;
    return pop_frame(&ram->spare_head);
}

/* The filesystem owner holds the mappings stable through admission.
 * Both immutable boot bytes and reclaimed zero pages still need a frame. */
static bool overlay_missing_pages(struct block_device *device, uint64_t offset, uint64_t length,
                                  uint64_t *count) {
    if (!count || !range(device, offset, length) || device->offline) return false;
    struct ram_copy *ram = device->private_data;
    uint64_t missing = 0;
    if (length) {
        uint64_t end = (offset + length + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
        for (uint64_t i = offset / PMM_FRAME_SIZE; i < end; ++i)
            missing += !private_frame(ram->pages[i]);
    }
    *count = missing;
    return true;
}

/* The mount owns this overlay across begin/end. Build the temporary list
 * privately so a large payload never requires one long IRQ-off interval.
 * Each PMM call serializes its own frame. */
static bool overlay_begin_growth(struct block_device *device, uint64_t payload, uint64_t metadata) {
    if (!range(device, 0, 0) || device->offline) return false;
    struct ram_copy *ram = device->private_data;
    uint64_t pages = (ram->size + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
    if (ram->growth_active || metadata > pages || payload > pages - metadata) return false;
    uint64_t need = payload + (metadata > ram->spare_count ? metadata - ram->spare_count : 0);
    uint64_t head = 0;
    for (uint64_t i = 0; i < need; ++i) {
        uint64_t frame = pmm_alloc_frames(1);
        if (!frame) {
            while (head) pmm_free_frame_range(pop_frame(&head), 1);
            return false;
        }
        push_frame(&head, frame);
    }
    ram->pending_head = head;
    ram->pending_count = need;
    ram->payload_left = payload;
    ram->growth_active = true;
    return true;
}
static void overlay_end_growth(struct block_device *device) {
    struct ram_copy *ram = device->private_data;
    uint64_t head = ram->pending_head;
    ram->pending_head = ram->pending_count = ram->payload_left = 0;
    ram->growth_active = false;
    while (head) pmm_free_frame_range(pop_frame(&head), 1);
}

static bool reserve_pages(struct ram_copy *ram, uint64_t first, uint64_t end,
                          const uint8_t *map, bool growth) {
    uint64_t initial_spares = ram->spare_count;
    uint64_t initial_pending = ram->pending_count, initial_payload = ram->payload_left;
    uint64_t pending = 0;
    for (uint64_t i = first; i < end; ++i) {
        if (!needs_page(ram, map, i)) continue;
        uint64_t frame;
        if (growth ? ram->pending_count > ram->payload_left : ram->payload_left != 0) {
            frame = pop_frame(&ram->pending_head);
            --ram->pending_count;
            if (!growth) --ram->payload_left;
        } else frame = pmm_alloc_frames(1);
        if (!frame && growth && ram->spare_count) frame = take_frame(ram);
        if (!frame) {
            while (pending) {
                uint64_t next = *(uint64_t *)pmm_phys_to_virt(pending);
                if (ram->spare_count < initial_spares) park_frame(ram, pending);
                else if (ram->pending_count < initial_pending) {
                    push_frame(&ram->pending_head, pending);
                    ++ram->pending_count;
                } else pmm_free_frame_range(pending, 1);
                pending = next;
            }
            ram->payload_left = initial_payload;
            return false;
        }
        *(uint64_t *)pmm_phys_to_virt(frame) = pending;
        pending = frame;
    }
    for (uint64_t i = first; i < end; ++i) {
        if (!needs_page(ram, map, i)) continue;
        uint64_t frame = pending;
        uint8_t *page = pmm_phys_to_virt(frame);
        pending = *(uint64_t *)page;
        uint64_t at = i * PMM_FRAME_SIZE;
        uint64_t available = ram->size - at;
        ram_copy(page, ram->pages[i] == RECLAIMED ? zeros : ram->base + at, available < PMM_FRAME_SIZE ? available : PMM_FRAME_SIZE);
        ram->pages[i] = frame;
    }
    return true;
}

/* Mount admission owns the volume. Use the same two-pass reservation as
 * ordinary writes so an exhausted allocator leaves every old mapping intact.
 * Cached bytes stay valid because private pages start as exact copies. */
static bool overlay_prepare_metadata(struct block_device *device, const uint8_t *map,
                                     uint64_t pages, uint64_t spare_pages) {
    if (!map || !pages || !device || !device->private_data) return false;
    struct ram_copy *ram = device->private_data;
    if (pages != (ram->size + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE) return false;
    uint64_t flags = irq_save();
    uint64_t old = ram->spare_count;
    bool ok = !device->offline && spare_pages <= pages && spare_pages >= ram->spare_target;
    while (ok && ram->spare_count < spare_pages) {
        uint64_t frame = pmm_alloc_frames(1);
        if (!frame) ok = false;
        else park_frame(ram, frame);
    }
    if (ok) ok = reserve_pages(ram, 0, pages, map, false);
    if (ok) ram->spare_target = spare_pages;
    else while (ram->spare_count > old) pmm_free_frame_range(take_frame(ram), 1);
    irq_restore(flags);
    return ok;
}

static bool overlay_prepare_growth(struct block_device *device, uint64_t offset, uint64_t length) {
    if (!length || !range(device, offset, length)) return false;
    uint64_t first = offset / PMM_FRAME_SIZE;
    uint64_t end = (offset + length + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
    uint64_t flags = irq_save();
    bool ok = !device->offline && reserve_pages(device->private_data, first, end, NULL, true);
    irq_restore(flags);
    return ok;
}

static bool overlay_transfer(struct block_device *device, uint64_t offset, uint64_t length,
                             uint8_t *out, const uint8_t *in) {
    if (!range(device, offset, length)) return false;
    struct ram_copy *ram = device->private_data;
    if (in && length) {
        uint64_t first = offset / PMM_FRAME_SIZE;
        uint64_t end = (offset + length + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
        if (!reserve_pages(ram, first, end, NULL, false)) return false;
    }
    while (length) {
        uint64_t frame = ram->pages[offset / PMM_FRAME_SIZE];
        uint8_t *page = private_frame(frame) ? pmm_phys_to_virt(frame) : NULL;
        uint64_t within = offset % PMM_FRAME_SIZE;
        uint64_t n = PMM_FRAME_SIZE - within;
        if (n > length) n = length;
        if (in) {
            ram_copy(page + within, in, n);
            in += n;
        } else {
            const uint8_t *src = page ? page + within : ram->base + offset;
            ram_copy(out, frame == RECLAIMED ? zeros : src, n);
            out += n;
        }
        offset += n;
        length -= n;
    }
    return true;
}

static bool overlay_read(struct block_device *device, uint64_t offset, void *data, uint64_t length) {
    return data && overlay_transfer(device, offset, length, data, NULL);
}
static bool overlay_write(struct block_device *device, uint64_t offset, const void *data, uint64_t length) {
    return data && overlay_transfer(device, offset, length, NULL, data);
}

/* Keep partial edge pages intact. Bound each IRQ-off interval because the
 * frame allocator poisons every byte on release. The filesystem continues
 * to own the freed range until this hint returns. */
static void overlay_reclaim(struct block_device *device, uint64_t offset, uint64_t length) {
    if (!range(device, offset, length) || !length) return;
    struct ram_copy *ram = device->private_data;
    uint64_t first = (offset + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
    uint64_t end = (offset + length) / PMM_FRAME_SIZE;
    if (offset + length == ram->size && ram->size % PMM_FRAME_SIZE) ++end;
    while (first < end) {
        uint64_t flags = irq_save();
        if (device->offline) { irq_restore(flags); return; }
        block_forget(device);
        uint64_t stop = end - first > 16 ? first + 16 : end;
        for (; first < stop; ++first) {
            uint64_t frame = ram->pages[first];
            ram->pages[first] = RECLAIMED;
            if (!private_frame(frame)) continue;
            if (ram->spare_count < ram->spare_target) park_frame(ram, frame);
            else pmm_free_frame_range(frame, 1);
        }
        irq_restore(flags);
    }
}

struct block_device *block_register_boot_ram(const char *name, const uint8_t *data, uint64_t size) {
    if (size <= EAGER_LIMIT) return block_register_ram_copy(name, data, size);
    if (!name || !data || size > BOOT_LIMIT || size % 512) return NULL;
    uint64_t pages = (size + PMM_FRAME_SIZE - 1) / PMM_FRAME_SIZE;
    struct ram_copy *ram = kmalloc(sizeof(*ram) + pages * sizeof(*ram->pages));
    if (!ram) return NULL;
    ram->spare_head = ram->spare_count = ram->spare_target = 0;
    ram->pending_head = ram->pending_count = ram->payload_left = 0;
    ram->growth_active = false;
    ram->base = data;
    ram->size = size;
    for (uint64_t i = 0; i < pages; ++i) ram->pages[i] = 0;
    struct block_device *device = block_register(name, 512, size / 512, overlay_read, overlay_write, ram);
    if (!device) { kfree(ram); return NULL; }
    device->flush = ram_flush;
    device->reclaim = overlay_reclaim;
    device->prepare_metadata = overlay_prepare_metadata;
    device->missing_pages = overlay_missing_pages;
    device->begin_growth = overlay_begin_growth;
    device->end_growth = overlay_end_growth;
    device->prepare_growth = overlay_prepare_growth;
    return device;
}

#ifdef SRVROS_SELFHOST
/* Only the allocated prefix travels on the CD. The fresh, zero-filled
 * remainder holds the compiler outputs and the next complete image. */
struct block_device *block_register_build_ram(const uint8_t *prefix,uint64_t length) {
    if(length>96ull*1024*1024)return NULL;
    return register_copy("build-ram",prefix,length,512ull*1024*1024);
}
#endif
