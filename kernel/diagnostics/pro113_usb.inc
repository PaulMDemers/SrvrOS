/* Private, terminal-only handoff. Retain every ring until firmware reset. */
#include <srvros/workspace.h>
#define P113_WPR (1u<<31)
#define P113_WRC (1u<<19)
#define P113_ACK (P113_WRC|XHCI_PORTSC_PRC)
static struct xhci_device *p113_workspace;

static bool p113_protocol(unsigned index,unsigned count,unsigned revision) {
    unsigned n=xhci.ports[index].protocol_index;
    if(!n || n>xhci.protocol_count || n>XHCI_MAX_PROTOCOLS)return false;
    const struct xhci_protocol *p=&xhci.protocols[n-1];
    return p->present && p->first_port==index+1 && p->port_count==count && p->revision==revision;
}

static bool p113_controller(void) {
    const struct pci_device *p=xhci.pci;
    return p && !p->bus && p->device==20 && !p->function && p->vendor_id==0x8086 &&
        p->device_id==0x8c31 && p->revision==5 && pci_read_config32(p,0x2c)==0x72708086 &&
        xhci.mmio_virt && xhci.port_count==21 &&
        p113_protocol(0,14,0x200) && p113_protocol(15,6,0x300);
}

#include "pro113_trace.inc"

static struct xhci_device *p113_drive(void) {
    if(!pro113_range_selected() || !pro113_admitted() || !xhci.operational ||
       !xhci.controller_owned || xhci.stopping || !p113_controller())return NULL;
    struct xhci_device *found=NULL;
    for(unsigned i=0;i<XHCI_MAX_DEVICES;i++) {
        struct xhci_device *d=&xhci.devices[i];
        if(!d->present || d->slot_disabled)continue;
        if(!d->storage.block && d->port_id!=16 && d->port_id!=1)continue;
        if(found || !d->storage.block || !d->addressed || !d->configured || !d->slot_id ||
           d->parent_slot_id || d->route_string || d->removed || d->retiring ||
           d->vendor_id!=0x13fe || d->product_id!=0x6700 || d->device_bcd!=0x110 ||
           !((d->port_id==16 && d->speed==4) || (d->port_id==1 && d->speed==3)))return NULL;
        found=d;
    }
    return found;
}

void xhci_pro113_snapshot(void) {
    struct xhci_device *d=p113_drive();
    if(!d || !workspace_references_disk(d->storage.block))d=NULL;
    p113_workspace=d;
#ifdef SRVROS_PRO113_NO_WPR
    console_write("pro113-link: shutdown-wpr=disabled\n");
#endif
    if(d) {
        p113_record("desktop");
        p113_dump();
    }
    console_printf("pro113-link: workspace=%u port=%u Mbps=%u SS=%x HS=%x\n",
        (uint64_t)!!d,(uint64_t)(d?d->port_id:0),(uint64_t)(d?(d->speed==4?5000:480):0),
        (uint64_t)(d?op_read32(port_offset(15)):0),(uint64_t)(d?op_read32(port_offset(0)):0));
}

static bool p113_connected(uint32_t s) {
    return (s & (XHCI_PORTSC_CCS|XHCI_PORTSC_PP))==(XHCI_PORTSC_CCS|XHCI_PORTSC_PP) &&
        !(s & (XHCI_PORTSC_CSC|(1u<<3)|(1u<<20)|(1u<<23))) &&
        !(op_read32(port_offset(0)) & (XHCI_PORTSC_CCS|XHCI_PORTSC_CSC|XHCI_PORTSC_PR));
}
static bool p113_ready(uint32_t s) {
    return p113_connected(s) && (s & XHCI_PORTSC_PED) &&
        !(s & (P113_WPR|XHCI_PORTSC_PR|(15u<<5))) && ((s>>10)&15)==4;
}
static const char *p113_finish(void) {
    struct xhci_device *d=p113_drive();
    if(!d || d!=p113_workspace)return "skip-identity";
    p113_terminal=p113_tracing;
    p113_record("flushed");
    p113_workspace=NULL;
    if(d->speed!=4)return "skip-480";
    const uint64_t off=port_offset(15);
    if(xhci.sync_users || xhci.poll_users || xhci.diagnostic_users || xhci.command_failed ||
       xhci.command_pending || d->control_pending || d->control_failed || d->bulk_pending ||
       d->bulk_failed || d->storage.failed || d->storage.busy || d->storage.diagnostic_users ||
       d->storage.retiring || d->storage.retired || d->storage.initializing ||
       !p113_ready(op_read32(off)))return "skip-busy-or-link";
    if(!xhci_retire_slot(d->slot_id) || !d->slot_disabled || !d->storage.retired)return "skip-retire";
    p113_record("retired");
    uint32_t s=op_read32(off);
    if(!p113_ready(s))return "changed";
#ifdef SRVROS_PRO113_NO_WPR
    /* Trial 10 keeps retirement and the final link check. No PORTSC writes,
     * including acknowledgements for a reset we did not request. */
    return "no-reset-5000";
#else
    if(s&P113_ACK) {
        op_write32(off,portsc_neutral(s)|(s&P113_ACK));
        s=op_read32(off);
        if(!p113_ready(s) || (s&P113_ACK))return "stale";
    }
    op_write32(off,portsc_neutral(s)|P113_WPR);
    for(unsigned i=0;i<250;i++) {
        s=op_read32(off);
        if(!p113_connected(s))return "link-change";
        if((s&P113_WRC) && p113_ready(s)) {
            op_write32(off,portsc_neutral(s)|(s&P113_ACK));
            s=op_read32(off);
            if(!(s&P113_ACK) && wait_microframes(80) && p113_ready(op_read32(off)))return "reset-5000";
            return "unstable";
        }
        if(!wait_microframes(8))return "clock";
    }
    return "timeout";
#endif
}
void xhci_pro113_handoff(void) {
    uint64_t flags=event_irq_save();
    const char *status=p113_finish();
    if(p113_terminal)p113_record("handoff");
    event_irq_restore(flags);
    console_printf("pro113-link: handoff=%s\n",status);
}
