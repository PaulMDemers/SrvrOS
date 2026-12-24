/* The regular xHCI fixture supplies the original 63 pages, nine readback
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

static void stop_fixture(void) {
    bool ready=pro112_stop_prepare();
    assert(ready!=inject("fence"));
    /* Exit snapshot and unmount produce two further completions. */
    if (!inject("no-exit")) {
        push_bulk(&xhci.devices[1],0);
        push_bulk(&xhci.devices[1],1);
    }
    mounted=inject("mounted");
    logging=inject("busy");
    if (inject("storage")) xhci.devices[1].storage.busy=true;
    if (inject("cap")) usb_owner.offset=XHCI_MMIO_MAP_SIZE;
    if (inject("pending")) xhci.devices[1].bulk_pending=true;
    if (inject("dequeue")) regs[(INTR+XHCI_INTR_ERDP)/4]^=16;
    if (inject("ie")) regs[INTR/4]|=2;
    if (inject("handoff")) regs[LEGACY_CAP/4]|=1u<<16;
    if (inject("root")) xhci.dcbaa[2]^=4096;
    if (inject("address")) xhci.rt_base+=32;
    if (inject("slot")) xhci.devices[1].slot_disabled=true;
    struct pro112_stop_result r={0};
    bool ok=pro112_stop_once(!inject("save"),&r);
    unsigned expected=inject("normal") || inject("ip") || inject("reassert") ||
        inject("fast-clock") || inject("stalled-clock") || inject("lost") ? 3 :
        inject("eint") ? 2 : inject("timeout") || inject("late") || inject("irq") ? 1 : 0;
    assert(ok==inject("normal") && !!r.fault==!ok && r.writes==expected && stores==expected);
    unsigned before=reads;
    assert(!pro112_stop_once(true,&r) && stores==expected && reads==before);
    if (stores) {
        assert(!xhci.operational && xhci.stopping && logger_window.closed && xhci.stopped==ok);
        unsigned bells=bell_writes;
        db_write32(2,2);
        assert(bell_writes==bells && stores==expected);
    }
    if (ok) {
        assert(r.samples==6 && r.us==50000 && r.ticks==5 && r.events==188 && r.bells==152);
        assert(peer_checks==2 && regs[OP/4+1]==17 && !regs[INTR/4]);
    }
    printf("terminal %s result=%u stores=%u fault=%u retained=1\n",stop_case,ok,stores,r.fault);
}
