/* Dedicated Air7,1 v10 observer only. BSP before drivers, IRQs off, APs
 * restricted to static mailboxes. Cooperative EFI assumption: reject an
 * SMI or drift. Never guess a command to re-enable an unknown requester. */
struct pch_bracket {
    uint64_t before,after;
    unsigned command;
};
static struct {
    const struct pci_device *dev;
    uint64_t root,anchor,begin,disable,restore,end;
    struct pch_bracket rows[16];
    unsigned count,stores,stage;
    bool mapped,owed,uncertain,complete;
} pch;

static bool pch_quiet(unsigned command) {
    struct air_audio_point s={0};
    return air_audio_command_guard(pch.dev,pch.root,true,command) &&
           air_audio_sample(&s) && s.cap==0x4401 && s.ctrl==1 && s.streams==8 &&
           !s.wake && !s.irq && !s.corb && !s.rirb && !s.position &&
           !s.run && !s.reset && !s.interrupts &&
           air_audio_command_guard(pch.dev,pch.root,true,command);
}

static bool pch_exclusive(void) {
    return joint_owner_guard(&joint) && joint.scope.state==IHG_ACTIVE &&
           !joint.inspection && !joint.wake->uncertain &&
           bootstrap_smi_count(BOOT_SMI_START)==air_boot.seed_smi;
}

static bool pch_claim(uint64_t anchor) {
    uint64_t pa;
    if(pch.stage || !anchor || !air71_wake_recipe() || result.after.subsystem!=0x011a106b ||
       !bootstrap_smi_supported() || !pch_exclusive() || pci_device_count()!=26)return false;
    pch.stage=1;
    pch.root=vmm_current_address_space();
    pch.anchor=anchor;
    pch.begin=timer_monotonic_us()-anchor;
    if(pch.begin>=550000)return false;
    for(unsigned i=0;i<26;i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d)return false;
        if(!d->bus && d->device==27 && !d->function) {
            if(pch.dev)return false;
            pch.dev=d;
        }
    }
    if(!air_audio_guard(pch.dev,pch.root,false) || vmm_virt_to_phys(AIR_PCH_VA,&pa))return false;
    pch.stage=2;
    if(!vmm_map_page(AIR_PCH_VA,AIR_PCH_PA,VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXECUTE)) {
        pch.uncertain=vmm_virt_to_phys(AIR_PCH_VA,&pa);
        return false;
    }
    pch.mapped=true;
    return pch_quiet(6) && timer_delay_us(1000) && pch_quiet(6) && pch_exclusive();
}

/* The only stores are 16-bit PCI Command at 00:1b.0, never Status.
 * A failed write readback still owes reconciliation on the common exit. */
static bool pch_restore(void) {
    if(!pch.owed)return true;
    if(!pch_quiet(2) || !pch_exclusive()) {
        if(pch.stores==1 && pch_quiet(6) && pch_exclusive()) {
            pch.owed=false; /* inhibit was not retained; reject the run */
            return false;
        }
        pch.uncertain=true;
        return false;
    }
    pch.stores++;
    pci_write_config16(pch.dev,4,6);
    if(pci_read_config16(pch.dev,4)!=6 || !pch_quiet(6) || !pch_exclusive()) {
        pch.uncertain=true;
        return false;
    }
    pch.restore=timer_monotonic_us()-pch.anchor;
    pch.owed=false;
    return true;
}

bool air_pch_before(unsigned seq,uint64_t anchor) {
    if(seq<9 || seq>24 || seq!=9+pch.count || (seq==9 && !pch_claim(anchor)) ||
       !pch.mapped || anchor!=pch.anchor || pch.uncertain)return false;
    pch.stage=seq;
    if(seq==13) {
        if(pch.stores || pch.owed || !pch_quiet(6) || !pch_exclusive() ||
           timer_monotonic_us()-anchor>=650000 || pci_read_config16(pch.dev,4)!=6)return false;
        pch.owed=true;
        pch.stores++;
        pci_write_config16(pch.dev,4,2);
        if(pci_read_config16(pch.dev,4)!=2)return false;
        pch.disable=timer_monotonic_us()-anchor;
    }
    struct pch_bracket *r=&pch.rows[pch.count];
    unsigned expected=(seq>=13 && seq<=20)?2:6;
    if(r->before || !pch_quiet(expected) || !pch_exclusive())return false;
    r->command=pci_read_config16(pch.dev,4);
    r->before=timer_monotonic_us()-anchor;
    return r->command==expected && r->before<780000;
}

bool air_pch_after(unsigned seq) {
    if(!pch.mapped || seq<9 || seq>24 || seq!=9+pch.count)return false;
    struct pch_bracket *r=&pch.rows[pch.count];
    r->after=timer_monotonic_us()-pch.anchor;
    if(!r->before || r->after-r->before>16000 || !pch_quiet(r->command) || !pch_exclusive())return false;
    pch.count++;
    return seq!=20 || pch_restore();
}

bool air_pch_close(void) {
    if(!pch.mapped)return false;
    bool clean=!pch.uncertain && pch_restore();
    uint64_t pa=0;
    if(vmm_current_address_space()!=pch.root || !vmm_virt_to_phys(AIR_PCH_VA,&pa) ||
       pa!=AIR_PCH_PA || !vmm_unmap_page(AIR_PCH_VA,&pa) || pa!=AIR_PCH_PA ||
       vmm_virt_to_phys(AIR_PCH_VA,&pa)) {
        pch.uncertain=true;
        return false;
    }
    pch.mapped=false;
    if(pch.stores && (!air_audio_guard(pch.dev,pch.root,false) || pch.owed))pch.uncertain=true;
    pch.end=timer_monotonic_us()-pch.anchor;
    pch.complete=clean && !pch.uncertain && pch.count==16 && pch.stores==2 &&
                 pch.restore>pch.disable && pch.restore-pch.disable<=150000 &&
                 pch.end<800000 && pch.end-pch.begin<=240000;
    return pch.complete;
}

bool air_pch_report(void) {
    bool safe=!pch.uncertain && !pch.owed && !pch.mapped;
    console_printf("ap-pch: v=1 stage=%u rounds=%u stores=%u safe=%u complete=%u us=%u,%u,%u,%u\n",
        (uint64_t)pch.stage,(uint64_t)pch.count,(uint64_t)pch.stores,(uint64_t)safe,
        (uint64_t)pch.complete,pch.begin,pch.disable,pch.restore,pch.end);
    for(unsigned i=0;i<pch.count;i++) {
        const struct pch_bracket *r=&pch.rows[i];
        console_printf("ap-pch: n=%u command=%u us=%u,%u\n",(uint64_t)i+9,
                       (uint64_t)r->command,r->before,r->after);
    }
    return safe;
}
