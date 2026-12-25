/* The regular xHCI fixture supplies the expected pages, nine readback
 * pairs and logger traffic. Only the workspace, clock and PCI guards are
 * simulated here. test_pro112_peer_hold exercises the real guards. */
static bool mounted=true,logging=true;
static unsigned stores,peer_checks;
static const char *stop_case;

static bool inject(const char *name) { return !strcmp(stop_case,name); }
bool workspace_log_active(void) { return logging; }
bool workspace_active(void) { return mounted; }
struct block_device *workspace_parked_device(void) {
    return mounted || inject("writable") ? NULL : (void *)&ram;
}
struct block_device *block_parent(struct block_device *d) {
    return inject("wrong-disk") ? (void *)&ram[1] : d;
}
bool pro112_stop_fence(void) { return !inject("fence"); }
bool pro112_stop_peers(void) {
#ifdef SRVROS_PRO112_USBDMA
    if (inject("dma-peer") && pro112_dma_fenced()) return false;
#endif
    return ++peer_checks==1 ? !inject("claims") : !inject("lost");
}
bool pro112_stop_guard(void) { return !inject("irq") || !stores; }

static void stop_store(uint64_t at,uint32_t value) {
    assert(!mounted && !logging && xhci.stopping && !xhci.operational && logger_window.closed);
    switch (++stores) {
    case 1:
        assert(at==OP && value==0 && regs[OP/4]==1);
        regs[OP/4]=0;
        if (!inject("timeout")) regs[OP/4+1]|=1;
        if (inject("late")) xhci.event_ring[xhci.event_dequeue].control=xhci.event_cycle;
        break;
    case 2:
        assert(at==OP+4 && value==8 && regs[at/4]==25);
        if (!inject("eint")) regs[at/4]&=~value;
        break;
    case 3:
        assert(at==INTR && value==1 && regs[OP/4+1]==17 && regs[at/4]==1);
        if (!inject("ip")) regs[at/4]&=~value;
        break;
    default: abort();
    }
}

#ifdef SRVROS_PRO112_USBDMA
static unsigned pci_stores;
bool pro112_dma_fenced(void) { return fenced_dma; }
bool pro112_dma_intact(const struct pci_device *d) { return d==xhci.pci && fenced_dma; }
bool pro112_dma_disable(const struct pci_device *d,unsigned *writes) {
    assert(!pci_stores && !*writes && !mounted && !logging && xhci.stopped);
    assert(pro112_dma_take(d) && !pro112_dma_take(d));
    if (inject("dma-refuse")) return false;
    *writes=++pci_stores;
    if (inject("dma-readback")) return false;
    fenced_dma=true;
    if (inject("dma-first")) ram[0][4051]^=1;
    return true;
}
/* Run before the independent blocked-doorbell test dirties the guard. */
static void dma_fixture(bool halted) {
    assert(!pro112_dma_take(xhci.pci));
    struct pro112_dma_result dma={0};
    bool ok=pro112_dma_once(&dma);
    unsigned count=halted && !inject("dma-refuse");
    assert(ok==inject("normal") && !!dma.fault==!ok);
    assert(dma.writes==count && pci_stores==count);
    if (ok) assert(dma.samples==6 && dma.us==50000 && dma.ticks==5);
    if (inject("dma-last")) assert(dma.fault==5 && dma.samples==5);
    if (inject("dma-first")) assert(dma.fault==5 && !dma.samples);
    if (inject("dma-clock")) assert(dma.fault==6);
    for (unsigned i=0;i<SPAN_PAGES;i++)
        for (unsigned j=0;j<4096;j++) assert(!dma_watch.copy[i][j]);
    assert(!pro112_dma_once(&dma) && pci_stores==count);
    printf("DMA %s result=%u stores=%u checks=%u fault=%u\n",stop_case,ok,count,dma.samples,dma.fault);
}
#endif

static void stop_fixture(void) {
    bool ready=pro112_stop_prepare();
    assert(ready!=inject("fence"));
    /* Exit snapshot and unmount produce two further completions. */
    if (!inject("no-exit")) {
        push_bulk(&xhci.devices[PRO112_LOGGER-1],0);
        push_bulk(&xhci.devices[PRO112_LOGGER-1],1);
    }
    mounted=inject("mounted");
    logging=inject("busy");
    if (inject("storage")) xhci.devices[PRO112_LOGGER-1].storage.busy=true;
    if (inject("cap")) usb_owner.offset=XHCI_MMIO_MAP_SIZE;
    if (inject("pending")) xhci.devices[PRO112_LOGGER-1].bulk_pending=true;
    if (inject("dequeue")) regs[(INTR+XHCI_INTR_ERDP)/4]^=16;
    if (inject("ie")) regs[INTR/4]|=2;
    if (inject("handoff")) regs[LEGACY_CAP/4]|=1u<<16;
    if (inject("root")) xhci.dcbaa[2]^=4096;
    if (inject("address")) xhci.rt_base+=32;
    if (inject("slot")) xhci.devices[PRO112_LOGGER-1].slot_disabled=true;
    struct pro112_stop_result r={0};
    bool ok=pro112_stop_once(!inject("save"),&r);
    bool success=inject("normal");
#ifdef SRVROS_PRO112_USBDMA
    if (!strncmp(stop_case,"dma-",4)) success=true;
#endif
    unsigned expected=success || inject("ip") || inject("reassert") ||
        inject("fast-clock") || inject("stalled-clock") || inject("lost") ? 3 :
        inject("eint") ? 2 : inject("timeout") || inject("late") || inject("irq") ? 1 : 0;
    assert(ok==success && !!r.fault==!ok && r.writes==expected && stores==expected);
    unsigned before=reads;
    assert(!pro112_stop_once(true,&r) && stores==expected && reads==before);
#ifdef SRVROS_PRO112_USBDMA
    dma_fixture(ok);
#endif
    if (stores) {
        assert(!xhci.operational && xhci.stopping && logger_window.closed && xhci.stopped==ok);
        unsigned bells=bell_writes;
        db_write32(PRO112_LOGGER,2);
        assert(bell_writes==bells && stores==expected);
    }
    if (ok) {
        unsigned expected_events=SPAN_SLOTS==1 ? 160 : 188;
#ifdef SRVROS_PRO112_USBDMA
        expected_events-=(unsigned)__builtin_popcount(hub_inputs);
#endif
        assert(r.samples==6 && r.us==50000 && r.ticks==5 && r.events==expected_events && r.bells==152);
#ifndef SRVROS_PRO112_USBDMA
        assert(peer_checks==2 && regs[OP/4+1]==17 && !regs[INTR/4]);
#endif
    }
    printf("terminal %s result=%u stores=%u fault=%u retained=1\n",stop_case,ok,stores,r.fault);
}
