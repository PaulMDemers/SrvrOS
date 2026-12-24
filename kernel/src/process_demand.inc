/* CPU0 and storage-owner exclusion. Faults install only the requested
 * 4 KiB translation into the descriptor cache's 64 KiB page. A child
 * inherits the reservation and faults independently. No PTE survives
 * reuse of its backing window. */
static bool file_fault(struct process *p,uint64_t page,bool write,bool execute) {
    int64_t index=mmap_region_index_for_page(p,page);
    if (index<0) return false;
    struct process_mmap_region *view=&p->mmap_regions[index];
    if (!view->demand || !view->protection ||
        (write && (!(view->protection & SRV_PROT_WRITE) || !view->may_write)) ||
        (execute && !(view->protection & SRV_PROT_EXEC))) return false;

    struct process_file_content *c=view->shared;
    uint64_t pos=view->offset+(page-view->base);
    if (!c || c->failed || c->writeback.active || pos>=c->size) return false;
    struct cache_run *run=NULL;
    struct file_alias **head;
    const uint8_t *data;
    if (c->cached) {
        if (cache_page(c,pos,false,&run)<0) return false;
        head=&run->aliases;
        data=run->bytes+(pos-run->base);
    } else {
        /* An unlink or replacement can convert a live cache into a pinned
         * orphan. The reservation and its permissions still survive. */
        if (!c->paged) return false;
        head=&pinned_aliases;
        data=c->data+pos;
    }
    uint64_t frame;
    if (!vmm_virt_to_phys_in_space(0,(uint64_t)data,&frame)) return false;
    uint64_t flags=mmap_page_flags_for_protection(view->protection);
    if (!write) flags &= ~VMM_PAGE_WRITABLE;
    struct file_alias *a=*head;
    while (a && (a->process!=p || a->page!=page)) a=a->next;
    if (a) {
        if (a->frame!=frame) return false;
        if (!write) return true;
        if (!vmm_protect_page_in_space(p->address_space,page,flags)) return false;
    } else {
        a=kmalloc(sizeof(*a));
        if (!a) return false;
        if (!vmm_map_page_in_space(p->address_space,page,frame,flags)) {
            kfree(a);
            return false;
        }
        *a=(struct file_alias){.next=*head,.process=p,.page=page,.frame=frame};
        *head=a;
    }
    if (write) {
        if (run) run->dirty |= 1u<<((pos-run->base)/CACHE_PAGE);
        content_mutated(c);
    }
    return true;
}

/* Private faults never need I/O. With CPU0 interrupts masked the reservation,
 * PTE and tracking entry cannot change between the check and publication.
 * map_process_page_mode(false) uses the image's existing tracking storage,
 * zeroes the frame before exposure and never yields. */
static bool anonymous_page(struct process *p,uint64_t page,bool write,bool execute) {
    uint64_t protection=SRV_PROT_READ|SRV_PROT_WRITE;
    if (page<p->heap_base || page>=p->mapped_break) {
        int64_t i=mmap_region_index_for_page(p,page);
        if (i<0 || !p->mmap_regions[i].anonymous) return false;
        protection=p->mmap_regions[i].protection;
    }
    if (!protection || (write && !(protection&SRV_PROT_WRITE)) ||
        (execute && !(protection&SRV_PROT_EXEC))) return false;
    uint64_t physical;
    if (vmm_virt_to_phys_in_space(p->address_space,page,&physical)) return false;
    return map_process_page_mode(p,page,mmap_page_flags_for_protection(protection),false);
}

/* Kernel copies validate pointers before dereferencing them. Materialize
 * only absent private pages, never upgrade a resident protection fault. */
bool process_prepare_anonymous(uint64_t start,uint64_t length,bool write) {
    if (!length || start>=USER_MMAP_LIMIT || length>USER_MMAP_LIMIT-start) return false;
    struct process *p=process_current();
    if (!p || !p->address_space || p->address_space!=vmm_current_address_space()) return false;
    for (uint64_t page=start & ~(PAGE_SIZE-1);page<start+length;page+=PAGE_SIZE) {
        uint64_t irq=process_irq_save();
        bool ok=vmm_user_range_mapped(page,PAGE_SIZE,write) || anonymous_page(p,page,write,false);
        process_irq_restore(irq);
        if (!ok) return false;
    }
    return true;
}

static bool anonymous_range(struct process *p,uint64_t lo,uint64_t hi) {
    while (lo<hi) {
        int64_t i=mmap_region_index_for_page(p,lo);
        if (i<0 || !p->mmap_regions[i].anonymous) return false;
        lo=p->mmap_regions[i].base+p->mmap_regions[i].length;
    }
    return true;
}

/* MADV_DONTNEED keeps the permissions and virtual reservation. */
int64_t process_discard_pages(struct process *p,uint64_t address,uint64_t length) {
    if (!p || !length || address%PAGE_SIZE || address>=USER_MMAP_LIMIT ||
        length>USER_MMAP_LIMIT-address) return -1;
    uint64_t size=page_up(length);
    struct process_service_scope scope=process_service_begin();
    bool ok=scope.held && ((address>=p->heap_base && address+size<=p->mapped_break) ||
                          anonymous_range(p,address,address+size));
    if (ok) mmap_release_pages(p,address,size);
    process_service_end(scope);
    return ok ? 0 : -1;
}

bool process_page_fault(uint64_t address,uint64_t error) {
    /* Only user data/instruction misses and write upgrades. Never retry
     * reserved-bit, protection-key or other architectural faults. */
    if (address>=USER_MMAP_LIMIT ||
        !(error&4) || (error&~23ull) || ((error&1) && !(error&2))) return false;
    struct process *p=process_current();
    if (!p) return false;
    uint64_t page=address & ~(PAGE_SIZE-1);
    if (!(error&1)) {
        uint64_t irq=process_irq_save();
        bool resolved=anonymous_page(p,page,error&2,error&16);
        process_irq_restore(irq);
        if (resolved) return true;
    }
    if (address<USER_MMAP_BASE) return false;
    struct process_service_scope scope=process_service_begin();
    bool ok=scope.held && file_fault(p,page,error&2,error&16);
    process_service_end(scope);
    return ok;
}

static void split_view(struct process *p,struct process_mmap_region *r,uint64_t at) {
    struct process_mmap_region *tail=mmap_free_region_slot(p);
    *tail=*r;
    tail->base=at;
    tail->length-=at-r->base;
    tail->offset+=at-r->base;
    r->length=at-r->base;
    retain_region(tail);
}

/* Preflight both cuts. Relative offsets and permissions belong to the
 * reservation and must survive eviction, including PROT_NONE intervals. */
static bool protect_views(struct process *p,uint64_t lo,uint64_t hi,uint64_t prot) {
    unsigned free_slots=0,cuts=0;
    bool change=false;
    for (unsigned i=0;i<PROCESS_MAX_MMAP_REGIONS;i++) {
        struct process_mmap_region *r=&p->mmap_regions[i];
        if (!r->used) {free_slots++;continue;}
        if ((!r->demand && !r->anonymous) || r->protection==prot || r->base>=hi || r->base+r->length<=lo) continue;
        cuts+=(lo>r->base)+(hi<r->base+r->length);
        change=true;
    }
    if (!change) return true;
    if (cuts>free_slots) return false;
    forget_file_aliases(p,lo,hi);
    for (uint64_t page=lo;page<hi;) {
        int64_t i=mmap_region_index_for_page(p,page);
        if (i<0) return false;
        struct process_mmap_region *r=&p->mmap_regions[i];
        if ((r->demand || r->anonymous) && r->protection!=prot) {
            if (hi<r->base+r->length) split_view(p,r,hi);
            if (page>r->base) {
                split_view(p,r,page);
                r=&p->mmap_regions[mmap_region_index_for_page(p,page)];
            }
            r->protection=prot;
        }
        /* Rejoin compatible pieces of this reservation. V8 repeatedly
         * changes protection on moving subranges of a much larger arena. */
        if (r->anonymous && r->offset) {
            int64_t prev=mmap_region_index_for_page(p,r->base-PAGE_SIZE);
            if (prev>=0) {
                struct process_mmap_region *left=&p->mmap_regions[prev];
                if (left->anonymous && left->protection==r->protection &&
                    left->offset+left->length==r->offset) {
                    left->length+=r->length;
                    r->used=false;
                    r=left;
                }
            }
        }
        page=r->base+r->length;
        if (page>=hi && r->anonymous) {
            int64_t next=mmap_region_index_for_page(p,page);
            if (next>=0) {
                struct process_mmap_region *right=&p->mmap_regions[next];
                if (right->anonymous && right->protection==r->protection &&
                    r->offset+r->length==right->offset) {
                    r->length+=right->length;
                    right->used=false;
                }
            }
        }
    }
    return true;
}

/* Regular I/O may evict its own user buffer. Pin no cache slot across I/O.
 * Stage a bounded transfer and re-fault its destination before copyout. */
bool process_file_buffer(uint64_t start,uint64_t length) {
    if (!length || start>=USER_MMAP_LIMIT || length>UINT64_MAX-start ||
        start+length<=USER_MMAP_BASE) return false;
    struct process *p=process_current();
    if (!p) return false;
    for (unsigned i=0;i<PROCESS_MAX_MMAP_REGIONS;i++) {
        struct process_mmap_region *r=&p->mmap_regions[i];
        if (r->used && r->demand && r->base<start+length && start<r->base+r->length) return true;
    }
    return false;
}

bool process_file_prepare_buffer(uint64_t start,uint64_t length,bool write) {
    if (!length || length>65536 || length>UINT64_MAX-start) return false;
    struct process_service_scope scope=process_service_begin();
    struct process *p=process_current();
    bool ok=p && scope.held;
    for (uint64_t page=start & ~(PAGE_SIZE-1);ok && page<start+length;page+=PAGE_SIZE) {
        int64_t i=mmap_region_index_for_page(p,page);
        if (i>=0 && p->mmap_regions[i].demand) ok=file_fault(p,page,write,false);
    }
    process_service_end(scope);
    return ok;
}
