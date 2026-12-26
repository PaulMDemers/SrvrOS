/* Compile the private handoff against the actual driver's state layout. */
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "../kernel/src/drivers/xhci.c"
#include <srvros/workspace.h>
static unsigned writes,resets,ticks,retirements;
static uint32_t ss,hs;
static bool admitted;
static uint64_t p113_legacy_offset,now;
static unsigned status,reads,drop_at,fail_at;
static char report[8192];
static void trace_output(const char *format,...) {
    va_list args;
    va_start(args,format);
    vsnprintf(report+strlen(report),sizeof(report)-strlen(report),format,args);
    va_end(args);
}
static bool delay(uint64_t us) {
    now+=us;
    if(now==drop_at) { ss=0;hs=1; }
    return now!=fail_at;
}
enum fault { OK, RETIRE, SWAP, STALE, TIMEOUT, DISCONNECT, CLOCK, DROP };
static enum fault fault;
static bool retire(unsigned slot) {
    assert(slot==5 && !writes);
    retirements++;
    if(fault==RETIRE)return false;
    if(fault==SWAP)ss|=XHCI_PORTSC_CSC;
    xhci.devices[0].slot_disabled=xhci.devices[0].storage.retired=true;
    return true;
}
static uint32_t read_port(uint64_t off) {
    reads++;
    if(off==XHCI_OP_USBCMD)return 0;
    if(off==XHCI_OP_USBSTS)return status;
    assert(off==port_offset(15) || off==port_offset(0));
    return off==port_offset(15)?ss:hs;
}
#ifndef SRVROS_PRO113_NO_WPR
static void write_port(uint64_t off,uint32_t val);
static bool advance(unsigned frames);
#endif
#define pro113_board() admitted
#define mmio_read32(off) (0x01000001u)
#define timer_monotonic_us() now
#define timer_delay_us delay
#define console_sync() ((void)0)
#define console_printf trace_output
#define console_write trace_output
#define op_read32 read_port
#define op_write32 write_port
#define xhci_retire_slot retire
#define wait_microframes advance
#define pci_read_config32(p,offset) (0x72708086u)
#define pro113_range_selected() true
#define pro113_admitted() admitted
#include "../kernel/diagnostics/pro113_usb.inc"
#define READY (XHCI_PORTSC_CCS|XHCI_PORTSC_PED|XHCI_PORTSC_PP|(4u<<10))
#ifndef SRVROS_PRO113_NO_WPR
static void write_port(uint64_t off,uint32_t val) {
    assert(retirements==1 && off==port_offset(15));
    assert(!(val&(XHCI_PORTSC_PED|XHCI_PORTSC_PR|XHCI_PORTSC_CSC|(1u<<16))));
    writes++;
    if(val&P113_WPR) {
        assert(!(ss&P113_ACK) && val==(portsc_neutral(ss)|P113_WPR));
        resets++;
        ss=READY|XHCI_PORTSC_PR;
    } else {
        assert(val==(portsc_neutral(ss)|(ss&P113_ACK)));
        if(fault!=STALE)ss&=~P113_ACK;
    }
}
static bool advance(unsigned frames) {
    assert(resets==1);
    ticks++;
    if(fault==CLOCK)return false;
    if(frames==80) {
        if(fault==DROP)ss=0;
    } else if(fault==DISCONNECT)ss|=XHCI_PORTSC_CSC;
    else if(fault!=TIMEOUT && ticks==2)ss=READY|P113_ACK;
    return true;
}
#endif
static struct xhci_device *setup(enum fault f) {
    static struct pci_device pci={.device=20,.vendor_id=0x8086,.device_id=0x8c31,.revision=5};
    memset(&xhci,0,sizeof(xhci));
    xhci.pci=&pci;xhci.controller_owned=xhci.operational=true;xhci.mmio_virt=1;
    xhci.port_count=21;xhci.protocol_count=2;
    xhci.ports[0].protocol_index=1;xhci.ports[15].protocol_index=2;
    xhci.protocols[0]=(struct xhci_protocol){true,1,14,0,0x200,"USB "};
    xhci.protocols[1]=(struct xhci_protocol){true,16,6,0,0x300,"USB "};
    struct xhci_device *d=p113_workspace=&xhci.devices[0];
    d->present=d->addressed=d->configured=admitted=true;
    d->port_id=16;d->slot_id=5;d->speed=4;d->device_bcd=0x110;
    d->vendor_id=0x13fe;d->product_id=0x6700;d->storage.block=(void *)d;
    writes=resets=ticks=retirements=hs=0;ss=READY;fault=f;
    return d;
}
#define DENY(change) do { d=setup(OK);change;assert(!strncmp(p113_finish(),"skip-",5) && !retirements && !writes); } while(0)
int main(void) {
    struct xhci_device *d;
    DENY(admitted=false);DENY(p113_workspace=NULL);DENY(d->storage.busy=true);
    DENY(d->parent_slot_id=1);DENY(d->vendor_id++);DENY(d->port_id=1;d->speed=3);
    DENY(xhci.devices[1]=*d);DENY(d->bulk_pending=true);DENY(hs=1);
    DENY(ss|=XHCI_PORTSC_CSC);DENY(ss|=32);DENY(xhci.protocols[1].revision++);
    setup(RETIRE);assert(!strcmp(p113_finish(),"skip-retire") && !writes);
    setup(SWAP);assert(!strcmp(p113_finish(),"changed") && !writes);
#ifdef SRVROS_PRO113_NO_WPR
    const unsigned expected_writes=0;
    setup(STALE);ss|=P113_ACK;
    assert(!strcmp(p113_finish(),"no-reset-5000") && retirements==1 && !writes && !resets && !ticks);
    assert(ss==(READY|P113_ACK) && !strcmp(p113_finish(),"skip-identity"));
#else
    const unsigned expected_writes=2;
    setup(STALE);ss|=P113_WRC;assert(!strcmp(p113_finish(),"stale") && !resets);
    setup(TIMEOUT);assert(!strcmp(p113_finish(),"timeout") && resets==1 && ticks==250);
    setup(DISCONNECT);assert(!strcmp(p113_finish(),"link-change") && writes==1);
    setup(CLOCK);assert(!strcmp(p113_finish(),"clock") && writes==1);
    setup(DROP);assert(!strcmp(p113_finish(),"unstable") && writes==2);
    setup(OK);ss|=P113_ACK;
    assert(!strcmp(p113_finish(),"reset-5000") && writes==3 && resets==1 && ticks==3);
    assert(!strcmp(p113_finish(),"skip-identity") && writes==3);
#endif
    setup(OK);
    reads=0;admitted=false;
    xhci_pro113_trace_request();p113_trace_begin();p113_record("entry");
    assert(!reads && !p113_used);
    admitted=true;
    xhci_pro113_trace_request();xhci.port_count=20;p113_trace_begin();p113_record("entry");
    assert(!reads && !p113_used);
    xhci.port_count=21;p113_trace_begin();p113_record("entry");
    assert(p113_used==1 && p113_rows[0].ss==READY && reads==4 && !writes);
    status=XHCI_USBSTS_CNR;
    p113_record("cnr");assert(reads==6 && p113_rows[1].ss==UINT32_MAX);
    status=XHCI_USBSTS_HCH;
    p113_legacy_offset=32;
    p113_record("firmware");
    assert(p113_rows[2].legacy==0x01000001u);
    p113_dump();
    assert(strstr(report,"entry us=0 SS-U0") && strstr(report,"cnr us=0 unknown"));
    assert(!strcmp(p113_link_state(READY,1),"both"));
    assert(!strcmp(p113_link_state(READY|32,0),"SS-other"));
    assert(!strcmp(p113_link_state(0,0),"no-link"));
    report[0]=0;
#ifdef SRVROS_PRO113_NO_WPR
    assert(!strcmp(p113_finish(),"no-reset-5000") && retirements==1 && !writes && !resets && !ticks);
#else
    assert(!strcmp(p113_finish(),"reset-5000") && resets==1 && writes==2);
#endif
    p113_record("handoff");p113_record("pre-halt");
    xhci_pro113_trace_stop(true);
    assert(strstr(report,"flushed") && strstr(report,"retired") && strstr(report,"pre-halt"));
    assert(strstr(report,"SS-U0 -> SS-U0  changes=0 port_changes=0 samples=70 elapsed_ms=3500"));
    assert(!p113_terminal && !p113_used && writes==expected_writes);
    report[0]=0;now=0;drop_at=350000;p113_terminal=true;
    xhci_pro113_trace_stop(true);
    assert(strstr(report,"change us=350000 HS-peer") && strstr(report,"port_changes=1 samples=70"));
    report[0]=0;now=0;fail_at=100000;p113_terminal=true;
    xhci_pro113_trace_stop(true);
    assert(strstr(report,"delay incomplete") && strstr(report,"samples=1 ") && writes==expected_writes);
    report[0]=0;now=0;p113_terminal=true;
    xhci_pro113_trace_stop(false);
    assert(strstr(report,"halt-failed") && !now && writes==expected_writes);
    puts("PASS Pro11,3 read-only trace, identity, CNR, halt, peer transition, timer failure");
#ifdef SRVROS_PRO113_NO_WPR
    puts("PASS Pro11,3 retirement, no warm reset, stale flags preserved, no PORTSC writes");
#else
    puts("PASS Pro11,3 guarded SS handoff, retirement, stale flags, timeout, link loss and recovery");
#endif
}
