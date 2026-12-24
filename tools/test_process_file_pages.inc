/* The process-only fixtures model the kernel window with host allocations.
 * Physical identity and partial growth rollback use test_vmm_file_pages.c. */
uint8_t *vmm_file_extend(uint64_t slot,const uint8_t *data,uint64_t old_size,uint64_t size) {
    assert(slot<PROCESS_MAX_WRITE_FILES+PROCESS_MAX_READ_FILES+CACHE_SLOTS && old_size<size);
    uint8_t *next=kmalloc(size);
    if(!next)return NULL;
    if(old_size) {
        memcpy(next,data,old_size);
        kfree((void *)data);
    }
    memset(next+old_size,0,size-old_size);
    return next;
}
void vmm_file_release(const uint8_t *data,uint64_t size) {
    assert(size && !(size%PAGE_SIZE));
    kfree((void *)data);
}
