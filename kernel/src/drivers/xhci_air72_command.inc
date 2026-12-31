/* Air S3 transport recovery. Reserve a disjoint generation before sleep.
 * Both generations stay pinned, even after timeout or a failed halt.
 * Only the captured workspace port may acquire a fresh slot. */
enum { AIR_SCRATCH = 16, AIR_RINGS = 5 + AIR_SCRATCH, AIR_PAGES = AIR_RINGS + SLEEP_DISK_PAGES };
static uint64_t air_arena;

bool xhci_air72_reserve(struct xhci_sleep_ops ops) {
    if (!ops.inspect || !ops.record || air_arena || !air72_reset_armed || air72_reset_attempted ||
        !air72_usb_owner(xhci.pci,true) || required_scratchpads(xhci.hcs_params2)!=AIR_SCRATCH ||
        xhci.db_base!=0x3000) return false;
    air_arena=pmm_alloc_frames_tagged(AIR_PAGES,PMM_FRAME_DMA);
    if (!air_arena) return false;
    zero_bytes(pmm_phys_to_virt(air_arena),AIR_PAGES*PMM_FRAME_SIZE);
    sleep_source.ops=ops;
    return true;
}

static bool air72_parked_pair(struct xhci_device *d) {
    return air_recovered && sleep_input.attempted && d && !sleep_source.old &&
        !sleep_private && !sleep_pool && air_arena && xhci.dcbaa_phys==air_arena &&
        air72_reset_attempted && !air72_reset_clean && air72_reset_armed &&
        xhci.operational && air72_usb_owner(xhci.pci,true) && air72_legacy_quiet() &&
        d->storage.block && sleep_idle_check(d->storage.block,NULL,d->storage.block) &&
        sleep_topology(d,XHCI_SLEEP_AIR72,0);
}

/* Broadwell S3 experiment on the unassigned internal reader. Both
 * captured Compliance images have PRC latched. Add its acknowledgement
 * to the prior CSC-only write, including when CSC reads zero. Never
 * strobe a link change, disable a port, reset or address the reader. */
static bool air72_prepare_reader(struct xhci_device *disk) {
    if (!air72_parked_pair(disk)) return false;
    const uint64_t offset=port_offset(13); /* one-based port 14 */
    uint32_t before=op_read32(offset);
    bool selected=disk->port_id==13 && !air_had_lan &&
        (before==0x201343 || before==0x220340);
    bool stable=sleep_unassigned_port(before) && air72_usb_owner(xhci.pci,true) &&
        air72_legacy_quiet() && op_read32(offset)==before;
    uint32_t ack=stable && selected ? XHCI_PORTSC_CSC|XHCI_PORTSC_PRC : 0;
    if (ack) op_write32(offset,portsc_neutral(before)|ack);
    uint32_t after=stable ? op_read32(offset) : UINT32_MAX;
    bool verified=stable && after==(before&~ack) &&
        air72_parked_pair(disk) && op_read32(offset)==after;
    console_printf("air72-reader: port=14 before=%x csc=%u prc=%u after=%x verified=%u\n",
        (uint64_t)before,(uint64_t)!!(ack&XHCI_PORTSC_CSC),(uint64_t)!!(ack&XHCI_PORTSC_PRC),
        (uint64_t)after,(uint64_t)verified);
    return verified;
}

/* Only a fully adopted and parked pair can authorize another HCRST.
 * The live DCBAA and transfer buffers stay pinned across both cycles. */
bool xhci_air72_rearm(void) {
    uint64_t flags=event_irq_save();
    bool ok=air72_prepare_reader(sleep_input.disk);
    uint64_t next=ok?pmm_alloc_frames_tagged(AIR_PAGES,PMM_FRAME_DMA):0;
    if(next) {
        air_arena=next;
        air72_reset_attempted=false;
        sleep_input.attempted=false;
    }
    event_irq_restore(flags);
    return next!=0;
}

static void air72_fresh_rings(void) {
    /* HCRST consumed the old slots. Keep operational false so there
     * is no path from their software records to the new controller. */
    zero_bytes(pmm_phys_to_virt(air_arena),AIR_PAGES*PMM_FRAME_SIZE);
    xhci.dcbaa_phys=air_arena;
    xhci.command_ring_phys=air_arena+PMM_FRAME_SIZE;
    xhci.event_ring_phys=air_arena+2*PMM_FRAME_SIZE;
    xhci.erst_phys=air_arena+3*PMM_FRAME_SIZE;
    xhci.scratchpad_array_phys=air_arena+4*PMM_FRAME_SIZE;
    xhci.dcbaa=pmm_phys_to_virt(xhci.dcbaa_phys);
    xhci.command_ring=pmm_phys_to_virt(xhci.command_ring_phys);
    xhci.event_ring=pmm_phys_to_virt(xhci.event_ring_phys);
    xhci.erst=pmm_phys_to_virt(xhci.erst_phys);
    xhci.dcbaa[0]=xhci.scratchpad_array_phys;
    uint64_t *array=pmm_phys_to_virt(xhci.scratchpad_array_phys);
    for (unsigned i=0;i<AIR_SCRATCH;i++) array[i]=air_arena+(5+i)*PMM_FRAME_SIZE;
    xhci.erst[0]=(struct xhci_erst_entry){xhci.event_ring_phys,XHCI_EVENT_TRB_COUNT,0};
    write_link_trb(xhci.command_ring,xhci.command_ring_phys,true);
    xhci.command_enqueue=xhci.event_dequeue=0;
    xhci.command_cycle=xhci.event_cycle=true;
    __atomic_thread_fence(__ATOMIC_RELEASE);
}

static bool air72_bound(uint16_t pci,uint32_t run) {
    uint64_t intr=xhci.rt_base+XHCI_INTR0;
    return sleep_registers(pci,run) && air72_legacy_quiet() &&
        !(mmio_read32(intr+XHCI_INTR_IMAN)&2) &&
        (mmio_read32(intr+XHCI_INTR_ERSTSZ)&0xffff)==1 &&
        (sleep_read_pair(intr+XHCI_INTR_ERDP)&~15ull)==xhci.event_ring_phys+16*xhci.event_dequeue;
}

static bool air72_master(const struct pci_device *p,uint16_t command) {
    return pci_read_config32(p,0)==0x9cb18086 && pci_read_config32(p,16)==0xc1600004 &&
        !pci_read_config32(p,20) && pci_read_config16(p,4)==command;
}

enum xhci_air72_command_result xhci_air72_command(const struct pci_device *p,bool (*dma_ready)(void)) {
    if (!air72_reset_clean) return XHCI_AIR_BIND;
    air72_reset_clean=false;
    if (!air_arena || !dma_ready || !air72_reset_attempted || xhci.stopping || xhci.command_pending ||
        xhci.command_failed || xhci.sync_users || xhci.db_base!=0x3000 ||
        xhci_air72_wake(p)!=XHCI_AIR_MATCH || !air72_bindings_clear()) return XHCI_AIR_BIND;
    uint16_t paused=pci_read_config16(p,4), active=paused|4;
    air72_fresh_rings();
    if (!dma_ready() || !air72_usb_owner(p,false) || !air72_legacy_quiet() ||
        !air72_bindings_clear() || !air72_master(p,paused)) return XHCI_AIR_BIND;
    /* ERSTBA may trigger a fetch before Run. Require DMA first. */
    enum xhci_air72_command_result result=XHCI_AIR_BIND;
    pci_write_config16(p,4,active);
    if (air72_master(p,active)) {
        program_rings();
        if (air72_bound(active,0)) {
            result=XHCI_AIR_RUN;
            if (start_controller() && air72_bound(active,XHCI_USBCMD_RUN)) {
                result=XHCI_AIR_COMPLETION;
                if (sleep_fresh_noop() && air72_bound(active,XHCI_USBCMD_RUN) && dma_ready()) {
                    struct xhci_device *fresh=NULL;
                    result=sleep_recover_disk(&sleep_source,air_arena+AIR_RINGS*PMM_FRAME_SIZE,&fresh);
                    if (result==XHCI_AIR_DONE) {
                        if (dma_ready() && air72_master(p,active) && air72_bound(active,XHCI_USBCMD_RUN) &&
                            sleep_adopt_disk(fresh))return XHCI_AIR_DONE;
                        result=XHCI_AIR_FINAL;
                    }
                }
            }
        }
    }
    /* Attempt revocation even when Run or halt timed out. Never replay
     * a saved command onto a different function. */
    if (!air72_master(p,active)) return air72_master(p,paused)?XHCI_AIR_BIND:XHCI_AIR_STOP;
    bool halted=halt_controller() && !(op_read32(XHCI_OP_USBSTS)&0x1f04u);
    if (!air72_master(p,active)) return XHCI_AIR_STOP;
    pci_write_config16(p,4,paused);
    if (!air72_master(p,paused) || !halted || !dma_ready()) return XHCI_AIR_STOP;
    return result;
}
