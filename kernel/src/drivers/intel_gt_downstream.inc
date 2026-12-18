/* Fixed Air downstream inventory only. Never touch the root ports, LPC or
 * integrated masters. Keep the translated peer root active for every store.
 * PCIe Transactions Pending does not include old posted writes. */
#define AIR_DOWNSTREAM 0x03ff0000u
static struct {
    uint64_t serial;
    uint32_t held, capability[10], control[10];
    unsigned writes, verified, sweeps;
    bool returned;
} downstream;

static uint32_t downstream_read(unsigned i,unsigned reg)
{
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
    return intel_display_test_downstream_read(i,reg);
#else
    const struct pci_device *p=pci_device_at(i);
    const struct intel_peer_pci_function *base=&gt_retirement.baseline[i];
    if (!p || pci_device_count()!=INTEL_AIR7_2_PCI_FUNCTIONS ||
        ((p->bus<<8)|(p->device<<3)|p->function)!=base->requester) return UINT32_MAX;
    return pci_read_config32(p,reg);
#endif
}

static bool downstream_live(void)
{
    return !downstream.returned && downstream.serial && downstream.serial==gt_device.serial &&
        seed_dma.serial==downstream.serial && seed_dma.control.state==INTEL_PEER_DMA_ACTIVE &&
        seed_dma.control.root==seed_dma.physical && gt_device.pinned && gt_device.mapped &&
        wake_irq_off() && gt_device_identity() && bootstrap_tick() && bootstrap_smi_check(BOOT_SMI_ENGINE);
}

static bool downstream_check(unsigned i,bool held,bool discover)
{
    if (i<16 || i>=26 || !downstream_live()) return false;
    const struct intel_peer_pci_function *p=&gt_retirement.baseline[i];
    uint16_t expected=held ? p->command&~4u : p->command;
    uint32_t status=downstream_read(i,4);
    if (!(p->command&4) || status==UINT32_MAX || !(status&(1u<<20)) ||
        (uint16_t)status!=expected || downstream_read(i,0)!=p->identity ||
        ((downstream_read(i,12)>>16)&255)!=p->header) return false;
    uint64_t seen=0;
    unsigned pos=downstream_read(i,0x34)&255;
    while (pos>=0x40 && pos<=0xf4 && !(pos&3)) {
        uint64_t bit=1ull<<(pos/4);
        if ((seen&bit) || !bootstrap_tick()) return false;
        seen|=bit;
        uint32_t cap=downstream_read(i,pos);
        if (cap==UINT32_MAX) return false;
        if ((cap&255)!=0x10) { pos=(cap>>8)&255; continue; }
        unsigned version=(cap>>16)&15;
        if (version!=1 && (version!=2 || pos>0xd4)) return false;
        uint32_t cs=downstream_read(i,pos+8);
        uint32_t ext=version==2 ? downstream_read(i,pos+0x28) : 0;
        if ((cs&(1u<<21)) || (uint16_t)cs==UINT16_MAX || (uint16_t)ext==UINT16_MAX ||
            (ext&0x100)) return false;
        uint32_t id=(cap&0xffff00ffu)|(pos<<8);
        uint32_t control=(cs&65535)|(ext<<16);
#ifdef SRVROS_AIR71_SCANOUT
        /* Require the Apple endpoint and the exact PCIe capability and
         * controls observed on both sides of the Air7,1 panel trial. */
        if (i==18 && (p->identity!=0x2001106b || id!=0x27010 || control!=0x04002810)) return false;
#endif
        if (discover) {
            downstream.capability[i-16]=id;
            downstream.control[i-16]=control;
        }
        return downstream.capability[i-16]==id && downstream.control[i-16]==control &&
            downstream_read(i,0)==p->identity && (uint16_t)downstream_read(i,4)==expected &&
            downstream_live();
    }
    return false;
}

static bool downstream_sweep(bool held,bool discover)
{
    if (downstream.held!=(held?AIR_DOWNSTREAM:0)) return false;
    for (unsigned i=16;i<26;i++) if (!downstream_check(i,held,discover)) return false;
    ++downstream.sweeps;
    return true;
}

static bool downstream_transition(bool restore)
{
    if (!restore) {
        if (downstream.serial || gt_device.stage!=DEVICE_CLAIMED || gt_retirement.inventories!=1 ||
            (gt_retirement.masters&AIR_DOWNSTREAM)!=AIR_DOWNSTREAM || seed_dma.control.writes!=7) return false;
        downstream.serial=gt_device.serial;
    } else if (gt_device.stage!=DEVICE_REOPENING || !independent_reopened ||
               gt_retirement.inventories!=4 || downstream.verified!=10 || downstream.sweeps!=5 ||
               seed_dma.control.writes!=9) return false;
    if (!downstream_sweep(restore,!restore) ||
        (!restore && !present_progress(59,"Stopping PCIe masters"))) return false;
    /* Stop leaves before bridges. Restore the upstream path first. */
    for (unsigned n=0;n<10;n++) {
        unsigned i=restore ? 16+n : 25-n;
        uint16_t saved=gt_retirement.baseline[i].command;
        uint16_t target=restore ? saved : saved&~4u;
        if (!downstream_check(i,restore,false) || !seed_dma_snapshot(seed_dma.physical,true) ||
            !downstream_live()) return false;
        const struct intel_peer_pci_function *p=&gt_retirement.baseline[i];
        if (downstream_read(i,0)!=p->identity || (uint16_t)downstream_read(i,4)!=(target^4u) ||
            !downstream_live()) return false;
        ++downstream.writes;
#ifdef SRVROS_INTEL_DISPLAY_HOST_TEST
        if (!intel_display_test_downstream_write(i,target)) return false;
#else
        pci_write_config16(pci_device_at(i),4,target);
#endif
        if (!downstream_check(i,!restore,false)) return false;
        downstream.held^=1u<<i;
        ++downstream.verified;
    }
    if (!downstream_sweep(!restore,false) || !seed_dma_snapshot(seed_dma.physical,true)) return false;
    downstream.returned=restore;
    return true;
}
