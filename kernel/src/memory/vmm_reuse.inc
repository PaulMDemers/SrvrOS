/* Called only on the local CPU. Never accept a caller-supplied CPU bit.
 * The experimental transport uses physical xAPIC IDs 0..63, no PCID. */
static unsigned tlb_cpu(void) {
#ifdef SRVROS_VMM_HOST_TEST
#ifdef SRVROS_VMM_REUSE_TEST
    return test_cpu;
#else
    return 0;
#endif
#else
    uint32_t a,b,c,d;
    uint64_t cr4;
    __asm__ volatile("mov %%cr4,%0":"=r"(cr4));
    if (cr4 & (1ull<<17)) return 64;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    return b>>24;
#endif
}

static uint64_t remote_bit(void) {
    unsigned cpu=tlb_cpu();
    return cpu && cpu<64 ? 1ull<<cpu : 0;
}

/* Enroll before using shared mappings. Reload CR3 on re-entry to evict
 * any non-global translations from an earlier membership interval. */
bool vmm_tlb_online(void) {
    uint64_t bit=remote_bit();
    if (!bit || !retirement_masked() || read_cr3()!=kernel_cr3) return false;
    uint64_t irq=writer_enter();
    bool ok=!pending.sequence && !(online_cpus & bit) && !reserved_guard.owner;
    if (ok) {
        write_cr3(kernel_cr3);
        online_cpus |= bit;
    }
    writer_leave(irq);
    return ok;
}

/* Keep membership and CR3 publication in the same critical section as
 * the invalidation snapshot. A departing CPU switches back first but
 * stays counted until its interrupted continuation has returned. */
bool vmm_tlb_enter(uint64_t root,uint64_t generation) {
    uint64_t bit=remote_bit();
    if (!bit || !retirement_masked() || read_cr3()!=kernel_cr3 ||
        !reserved_mutation_enter(RESERVED_ROOT,root,0,0,0)) return false;
    uint64_t irq=writer_enter();
    struct address_space_record *r=matching_root(root,generation);
    bool ok=r && !r->draining && !pending.sequence && (online_cpus & bit) && !(private_cpus & bit);
    if (ok) {
        private_cpus |= bit;
        r->remote |= bit;
        write_cr3(root);
    }
    writer_leave(irq);
    reserved_mutation_leave();
    return ok;
}

bool vmm_tlb_depart(uint64_t root,uint64_t generation) {
    uint64_t bit=remote_bit();
    if (!bit || !retirement_masked() || read_cr3()!=kernel_cr3) return false;
    uint64_t irq=writer_enter();
    struct address_space_record *r=matching_root(root,generation);
    bool ok=r && (r->remote & bit) && !(pending.waiting & bit);
    if (ok) {
        write_cr3(kernel_cr3);
        r->remote &= ~bit;
        private_cpus &= ~bit;
    }
    writer_leave(irq);
    return ok;
}

/* Only a quiesced CPU about to park can leave the shared set. */
bool vmm_tlb_offline(void) {
    uint64_t bit=remote_bit();
    if (!bit || !retirement_masked() || read_cr3()!=kernel_cr3) return false;
    uint64_t irq=writer_enter();
    bool ok=(online_cpus & bit) && !(private_cpus & bit) && !(pending.waiting & bit);
    if (ok) {
        write_cr3(kernel_cr3);
        online_cpus &= ~bit;
    }
    writer_leave(irq);
    return ok;
}

bool vmm_tlb_pending(struct vmm_invalidation *out) {
    if (!out) return false;
    uint64_t irq=writer_enter();
    *out=pending;
    writer_leave(irq);
    return out->sequence!=0;
}

bool vmm_tlb_flush(uint64_t sequence) {
    uint64_t bit=remote_bit();
    if (!bit || !retirement_masked() || !sequence) return false;
    uint64_t irq=writer_enter();
    bool ok=sequence==pending.sequence && (pending.waiting & bit);
    if (ok && pending.root!=kernel_cr3) {
        struct address_space_record *r=matching_root(pending.root,pending.generation);
        ok=r && (r->remote & bit) && (read_cr3()==r->root || read_cr3()==kernel_cr3);
    }
    if (ok) {
        /* No PCID or global private leaves. A switch back to kernel CR3
         * flushes the old private context. Shared VAs need INVLPG even
         * when interrupted in a different address space. */
        invlpg(pending.address);
        pending.waiting &= ~bit;
    }
    writer_leave(irq);
    return ok;
}

static void forget_kernel_mapping(uint64_t va) {
    for (unsigned i=0;i<kernel_mapping_count;i++) {
        if (kernel_mappings[i].virtual_address==va) {
            kernel_mappings[i]=kernel_mappings[--kernel_mapping_count];
            break;
        }
    }
}

/* The caller retains its PMM allocation and futex bookkeeping until the
 * matching retry succeeds. Keep one admission reference across BUSY so
 * guard acquisition cannot pass a removal awaiting remote completion. */
static enum vmm_retirement remove_owned_page(uint64_t root,uint64_t va,uint64_t expected,bool shared) {
    if (!retirement_masked()) return VMM_RETIRE_BUSY;
    if (!root || !is_canonical(va) || shared!=is_kernel_virtual(va) ||
        shared!=(root==kernel_cr3) || (va & (PAGE_SIZE-1)) || !expected || (expected & ~PAGE_MASK))
        return VMM_RETIRE_MISMATCH;
    if (!reserved_mutation_enter(RESERVED_REMOVE,root,va,0,0)) return VMM_RETIRE_BUSY;
    uint64_t irq=writer_enter();
    enum vmm_retirement result=VMM_RETIRE_MISMATCH;
    struct address_space_record *r=shared ? NULL : find_address_space_record(root);
    enum pmm_frame_tag tag=shared ? PMM_FRAME_GENERAL : PMM_FRAME_USER;
    uint64_t entry,size;
    bool retain=false;
    if (!shared && !r) goto out;
    uint64_t generation=r ? r->generation : 0;
    uint64_t targets=r ? r->remote : online_cpus;
    if ((online_cpus || pending.sequence) && tlb_cpu()!=0) goto out;
    if (pending.sequence) {
        if (pending.root!=root || pending.address!=va || pending.waiting) {
            result=VMM_RETIRE_BUSY;
            goto out;
        }
        if (pending.frame!=expected || pending.generation!=generation ||
            !pmm_frame_has_tag(expected,tag) || vmm_entry_for_address(root,va,&entry,&size)) goto out;
        pending=(struct vmm_invalidation){0};
        reserved_mutation_leave();
        result=VMM_RETIRED;
        goto out;
    }
    if (targets && last_sequence==UINT64_MAX) goto out;
    if (shared && !shared_parents_match(pml4_index(va),kernel_pml4[pml4_index(va)])) goto out;
    if (!vmm_entry_for_address(root,va,&entry,&size) || size!=PAGE_SIZE ||
        (entry & PAGE_MASK)!=expected || (entry & (1ull<<8)) ||
        !pmm_frame_has_tag(expected,tag) || !vmm_unmap_page_in_space_impl(root,va,NULL)) goto out;
    if (shared) {
        if ((read_cr3() & PAGE_MASK)!=root) invlpg(va);
        forget_kernel_mapping(va);
    }
    result=VMM_RETIRED;
    if (targets) {
        pending=(struct vmm_invalidation){++last_sequence,root,generation,va,expected,targets};
        retain=true;
        result=VMM_RETIRE_BUSY;
    }
out:
    writer_leave(irq);
    if (!retain) reserved_mutation_leave();
    return result;
}

enum vmm_retirement vmm_try_unmap_user_page(uint64_t root,uint64_t va,uint64_t expected) {
    return remove_owned_page(root,va,expected,false);
}

enum vmm_retirement vmm_try_unmap_shared_page(uint64_t va,uint64_t expected) {
    return remove_owned_page(kernel_cr3,va,expected,true);
}
