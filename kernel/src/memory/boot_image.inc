/* Immutable boot-lifetime view. Install a single previously unused upper
 * root entry before any user roots exist. The module keeps owning every
 * prefix frame. The read-only tail aliases one page, never a disk buffer. */
#include "../boot_image.h"
#define BOOT_IMAGE_BASE (FILE_AREA_START - (1ull << 39))
static _Alignas(PAGE_SIZE) const uint8_t boot_zero_page[PAGE_SIZE];

static uint64_t boot_table(void) {
    uint64_t frame = pmm_alloc_frames_above_tagged(1, VMM_PAGE_TABLE_MIN_PHYSICAL, PMM_FRAME_PAGE_TABLE);
    if (frame) zero_page(pmm_phys_to_virt(frame));
    return frame;
}

const uint8_t *vmm_boot_image(const uint8_t *prefix, uint64_t stored) {
    uint64_t start = (uintptr_t)prefix, offset = start & (PAGE_SIZE - 1);
    unsigned index = pml4_index(BOOT_IMAGE_BASE);
    if (!kernel_pml4 || address_space_count || kernel_pml4[index] ||
        !prefix || !stored || stored >= BOOT_IMAGE_BYTES || start > UINT64_MAX - stored ||
        ((start + stored) & (PAGE_SIZE - 1)) || !reserved_mutation_enter(RESERVED_ROOT,0,0,0,0))
        return NULL;

    uint64_t zero, top = 0, directory = 0, *pd = NULL, *pt = NULL;
    const uint64_t flags = VMM_PAGE_PRESENT | VMM_PAGE_NO_EXECUTE;
    if (!vmm_virt_to_phys_in_space(kernel_cr3, (uintptr_t)boot_zero_page, &zero)) goto fail;
    top = boot_table();
    if (!top) goto fail;
    directory = boot_table();
    if (!directory) goto fail;
    uint64_t *pdpt = pmm_phys_to_virt(top);
    pdpt[0] = directory | flags;
    pd = pmm_phys_to_virt(directory);
    for (uint64_t pos = 0; pos < offset + BOOT_IMAGE_BYTES; pos += PAGE_SIZE) {
        if (!pt_index(pos)) {
            uint64_t table = boot_table();
            if (!table) goto fail;
            pd[pd_index(pos)] = table | flags;
            pt = pmm_phys_to_virt(table);
        }
        uint64_t frame = zero;
        if (pos < offset + stored &&
            !vmm_virt_to_phys_in_space(kernel_cr3, start - offset + pos, &frame)) goto fail;
        pt[pt_index(pos)] = frame | flags;
    }
    /* Pre-set Accessed so the first CPU walk cannot diverge from a
     * process's copy of the kernel PML4. No new translations existed. */
    kernel_pml4[index] = top | flags | (1ull << 5);
    reserved_mutation_leave();
    return (const uint8_t *)(BOOT_IMAGE_BASE + offset);
fail:
    if (pd) {
        for (unsigned i = 0; i < ENTRIES_PER_TABLE; ++i)
            if (pd[i]) pmm_free_frame(pd[i] & PAGE_MASK);
        pmm_free_frame(directory);
    }
    if (top) pmm_free_frame(top);
    reserved_mutation_leave();
    return NULL;
}
