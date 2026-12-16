/* The ring and audio owners have returned. No display access, peer
 * command changes or extension of a live hardware deadline here. */
#include <srvros/intel_peer_pci_hold.h>

static struct {
    struct intel_peer_pci_function first[INTEL_AIR7_2_PCI_FUNCTIONS];
    unsigned passes, reads, index;
    uint32_t masters, observed;
    uint32_t capability[10], control[10];
    unsigned links, link_index;
    uint64_t elapsed;
} air71_peers;

static bool air71_peer_pass(void)
{
    if (air71_peers.passes >= 2 || pci_device_count() != INTEL_AIR7_2_PCI_FUNCTIONS) return false;
    for (unsigned i=0; i<INTEL_AIR7_2_PCI_FUNCTIONS; ++i) {
        air71_peers.index=i;
        const struct pci_device *d=pci_device_at(i);
        if (!d) return false;
        struct intel_peer_pci_function f={
            .identity=pci_read_config32(d,0),
            .requester=(d->bus<<8)|(d->device<<3)|d->function,
            .command=pci_read_config16(d,4),
            .header=pci_read_config8(d,14)
        };
        ++air71_peers.reads;
        air71_peers.observed=f.identity;
        if (!intel_peer_pci_air71_matches(i,&f) ||
            f.identity!=((uint32_t)d->device_id<<16|d->vendor_id) ||
            (i==1 && f.command!=7) || (i==2 && f.command!=6)) return false;
        const struct intel_peer_pci_function *old=&air71_peers.first[i];
        if (air71_peers.passes) {
            if (f.identity!=old->identity || f.requester!=old->requester ||
                f.command!=old->command || f.header!=old->header) return false;
        } else {
            air71_peers.first[i]=f;
            if (i>=2 && (f.command&4)) air71_peers.masters|=1u<<i;
        }
    }
    ++air71_peers.passes;
    return true;
}

/* Replay the downstream admission checks with no command callback.
 * Transactions Pending being clear does not prove posted writes drained. */
static bool air71_links(void)
{
    if (air71_peers.links>=2 || air71_peers.passes!=air71_peers.links+1 ||
        (air71_peers.masters&0x03ff0000u)!=0x03ff0000u) return false;
    for (unsigned i=16;i<26;i++) {
        air71_peers.link_index=i;
        const struct pci_device *d=pci_device_at(i);
        const struct intel_peer_pci_function *f=&air71_peers.first[i];
        if (!d || ((d->bus<<8)|(d->device<<3)|d->function)!=f->requester ||
            pci_read_config32(d,0)!=f->identity || pci_read_config8(d,14)!=f->header) return false;
        uint32_t status=pci_read_config32(d,4);
        if (status==UINT32_MAX || !(status&(1u<<20)) || (uint16_t)status!=f->command) return false;
        unsigned pos=pci_read_config32(d,0x34)&255;
        uint64_t seen=0;
        for (;;) {
            if (pos<0x40 || pos>0xf4 || (pos&3)) return false;
            uint64_t bit=1ull<<(pos/4);
            if (seen&bit) return false;
            seen|=bit;
            uint32_t cap=pci_read_config32(d,pos);
            if (cap==UINT32_MAX) return false;
            if ((cap&255)!=0x10) { pos=(cap>>8)&255; continue; }
            unsigned version=(cap>>16)&15;
            if (version!=1 && (version!=2 || pos>0xd4)) return false;
            uint32_t cs=pci_read_config32(d,pos+8);
            uint32_t ext=version==2 ? pci_read_config32(d,pos+0x28) : 0;
            if ((cs&(1u<<21)) || (uint16_t)cs==UINT16_MAX ||
                (uint16_t)ext==UINT16_MAX || (ext&0x100)) return false;
            unsigned n=i-16;
            uint32_t id=(cap&0xffff00ffu)|(pos<<8), ctl=(cs&65535)|(ext<<16);
            if (!air71_peers.links) {
                air71_peers.capability[n]=id;
                air71_peers.control[n]=ctl;
            }
            if (id!=air71_peers.capability[n] || ctl!=air71_peers.control[n] ||
                pci_read_config32(d,0)!=f->identity || pci_read_config16(d,4)!=f->command) return false;
            break;
        }
    }
    ++air71_peers.links;
    return true;
}

static void air71_peer_check(void)
{
    if (air71_peers.reads || air71_peers.elapsed) return;
    bool first=air71_peer_pass();
    if (first) (void)air71_links();
    /* Leave marker 10 visible before console_init replaces it. Short
     * bounded waits also terminate if the reference clock stops. */
    uint64_t start=timer_monotonic_us();
    for (unsigned i=0;i<300;++i)
        if (!timer_delay_us(10000)) return;
    uint64_t end=timer_monotonic_us();
    if (end<start) return;
    air71_peers.elapsed=end-start;
    if (first && air71_peers.elapsed>=3000000 && air71_peer_pass()) (void)air71_links();
}
