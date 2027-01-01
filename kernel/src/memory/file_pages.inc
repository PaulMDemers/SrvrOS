/* File buffers need a linear kernel address for the filesystem and immutable
 * physical identities for user mappings. Reserve virtual space only, one
 * RAM-sized stride per content slot, rounded to whole PDPT entries. Populate
 * the prefix with individual frames. A user PTE never points into the heap.
 * This CPU0-only area is separate from HHDM, MMIO and the kernel image. */
#define FILE_AREA_START 0xffffd00000000000ull
#define FILE_AREA_END   0xfffff00000000000ull
#define FILE_GIB (1ull << 30)
static uint64_t file_roots[(FILE_AREA_END-FILE_AREA_START) >> 39];

/* New processes inherit the upper half. Publish a newly allocated supervisor
 * subtree in pre-existing roots too. Never take over a boot mapping. */
static uint64_t *file_pdpt(uint64_t va) {
    unsigned i=pml4_index(va);
    uint64_t *owner=&file_roots[i-pml4_index(FILE_AREA_START)];
    if (*owner) {
        if ((kernel_pml4[i] & PAGE_MASK)!=*owner) __builtin_trap();
        return entry_table(kernel_pml4[i]);
    }
    if (kernel_pml4[i]) return NULL;
    for (unsigned j=0;j<address_space_count;j++) {
        uint64_t *root=pmm_phys_to_virt(address_spaces[j]);
        if (root[i]) return NULL;
    }
    uint64_t *table=ensure_next_table(kernel_cr3,kernel_pml4,i,0);
    if (!table) return NULL;
    /* The CPU can first walk this subtree under any active process CR3.
     * Set the non-leaf Accessed bit before publishing copies, so a first
     * file access cannot break the scheduler's exact upper-root check.
     * No frame, permission or cache attributes change. */
    kernel_pml4[i] |= 1ull << 5;
    *owner=kernel_pml4[i] & PAGE_MASK;
    for (unsigned j=0;j<address_space_count;j++) {
        uint64_t *root=pmm_phys_to_virt(address_spaces[j]);
        root[i]=kernel_pml4[i];
    }
    return table;
}

static void file_drop_entry(uint64_t *entry) {
    uint64_t frame=*entry & PAGE_MASK;
    *entry=0;
    pmm_free_frame(frame);
}

/* Always retire from the end. The file owns entire 1 GiB subtrees so the
 * first leaf of a table is also the last to go. Keep only the shared PDPTs. */
static void file_drop_tail(uint64_t base,uint64_t keep,uint64_t size) {
    while (size>keep) {
        size-=PAGE_SIZE;
        uint64_t va=base+size;
        uint64_t *pdpt=entry_table(kernel_pml4[pml4_index(va)]);
        uint64_t *pd=entry_table(pdpt[pdpt_index(va)]);
        uint64_t *pt=entry_table(pd[pd_index(va)]);
        uint64_t frame=pt[pt_index(va)] & PAGE_MASK;
        pt[pt_index(va)]=0;
        invlpg(va);
        pmm_free_frame(frame);
        if (!pt_index(va)) {
            file_drop_entry(&pd[pd_index(va)]);
            if (!pd_index(va)) file_drop_entry(&pdpt[pdpt_index(va)]);
        }
    }
}

static bool file_add_page(uint64_t va) {
    uint64_t *pdpt=file_pdpt(va);
    if (!pdpt) return false;
    uint64_t *pd=ensure_next_table(kernel_cr3,pdpt,pdpt_index(va),0);
    if (!pd) return false;
    uint64_t *pt=ensure_next_table(kernel_cr3,pd,pd_index(va),0);
    if (pt && pt[pt_index(va)]) __builtin_trap();
    uint64_t frame=pt ? pmm_alloc_frames_above_tagged(1,PROCESS_USER_PAGE_MIN_PHYSICAL,PMM_FRAME_USER) : 0;
    if (!frame) {
        if (!pt_index(va)) {
            if (pt) file_drop_entry(&pd[pd_index(va)]);
            if (!pd_index(va)) file_drop_entry(&pdpt[pdpt_index(va)]);
        }
        return false;
    }
    zero_page(pmm_phys_to_virt(frame));
    pt[pt_index(va)]=frame|VMM_PAGE_PRESENT|VMM_PAGE_WRITABLE|VMM_PAGE_NO_EXECUTE;
    invlpg(va);
    return true;
}

uint8_t *vmm_file_extend(uint64_t slot,const uint8_t *data,uint64_t old_size,uint64_t size) {
    uint64_t stride=(pmm_ram_frames()*PAGE_SIZE+FILE_GIB-1) & ~(FILE_GIB-1);
    if (!stride || slot>=(FILE_AREA_END-FILE_AREA_START)/stride || size>stride ||
        old_size>=size || ((old_size|size)&(PAGE_SIZE-1)) ||
        (size-old_size)/PAGE_SIZE>pmm_free_frames()) return NULL;
    uint64_t base=FILE_AREA_START+slot*stride;
    if (old_size && (uint64_t)data!=base) return NULL;
    if (!reserved_mutation_enter(RESERVED_ROOT,0,0,0,0)) return NULL;
    for (uint64_t pos=old_size;pos<size;pos+=PAGE_SIZE) {
        if (!file_add_page(base+pos)) {
            file_drop_tail(base,old_size,pos);
            reserved_mutation_leave();
            return NULL;
        }
    }
    reserved_mutation_leave();
    return (uint8_t *)base;
}

void vmm_file_release(const uint8_t *data,uint64_t size) {
    uint64_t base=(uint64_t)data;
    if (base<FILE_AREA_START || base>=FILE_AREA_END || size>FILE_AREA_END-base ||
        (size&(PAGE_SIZE-1)) || !reserved_mutation_enter(RESERVED_ROOT,0,0,0,0)) __builtin_trap();
    file_drop_tail(base,0,size);
    reserved_mutation_leave();
}
