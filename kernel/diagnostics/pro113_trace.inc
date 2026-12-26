/* Trial 08: observe the paired root ports without acknowledging change bits.
 * The post-unmount rows are console-only. Buffer close-spaced samples so
 * framebuffer output does not delay the transition being measured. */
struct p113_sample {
    const char *phase;
    uint64_t us;
    uint32_t ss,hs,cmd,sts,legacy,route,enable;
};
static struct p113_sample p113_rows[16];
static unsigned p113_used;
static bool p113_requested,p113_tracing,p113_terminal;

void xhci_pro113_trace_request(void) {
    p113_requested=pro113_board();
}

static void p113_trace_begin(void) {
    p113_tracing=p113_requested && p113_controller();
}

static struct p113_sample p113_read(const char *phase) {
    struct p113_sample s={.phase=phase,.us=timer_monotonic_us()};
    s.cmd=op_read32(XHCI_OP_USBCMD);
    s.sts=op_read32(XHCI_OP_USBSTS);
    /* No port reads while controller not ready. */
    if(s.cmd==UINT32_MAX || s.sts==UINT32_MAX || (s.sts&XHCI_USBSTS_CNR))
        s.ss=s.hs=UINT32_MAX;
    else {
        s.ss=op_read32(port_offset(15));
        s.hs=op_read32(port_offset(0));
    }
    s.legacy=p113_legacy_offset?mmio_read32(p113_legacy_offset):UINT32_MAX;
    /* Intel XUSB2PR and USB3_PSSEN, read-only here. */
    s.route=pci_read_config32(xhci.pci,0xd0);
    s.enable=pci_read_config32(xhci.pci,0xd8);
    return s;
}

static void p113_record(const char *phase) {
    if(!p113_tracing || p113_used>=sizeof(p113_rows)/sizeof(*p113_rows))return;
    p113_rows[p113_used++]=p113_read(phase);
}

static const char *p113_link_state(uint32_t ss,uint32_t hs) {
    if(ss==UINT32_MAX || hs==UINT32_MAX)return "unknown";
    if((hs&1) && (ss&1))return "both";
    if(hs&1)return "HS-peer";
    if(!(ss&1))return "no-link";
    if((ss&XHCI_PORTSC_PED) && (ss&XHCI_PORTSC_PP) && ((ss>>10)&15)==4 &&
       !(ss&(XHCI_PORTSC_PR|P113_WPR|(15u<<5))))return "SS-U0";
    return "SS-other";
}

static char *p113_hex(char text[9],uint32_t value) {
    for(unsigned i=0;i<8;i++)text[i]="0123456789abcdef"[(value>>(28-4*i))&15];
    text[8]=0;
    return text;
}

static void p113_print(const struct p113_sample *s) {
    char v[7][9];
    console_printf("usb08 %s us=%u %s SS=%s HS=%s cmd=%s sts=%s own=%s pr=%s en=%s\n",
        s->phase,s->us,p113_link_state(s->ss,s->hs),p113_hex(v[0],s->ss),p113_hex(v[1],s->hs),
        p113_hex(v[2],s->cmd),p113_hex(v[3],s->sts),p113_hex(v[4],s->legacy),
        p113_hex(v[5],s->route),p113_hex(v[6],s->enable));
}

void xhci_pro113_trace_boot(void) {
    for(unsigned i=0;i<p113_used;i++)p113_print(&p113_rows[i]);
}

static void p113_dump(void) {
    xhci_pro113_trace_boot();
    p113_used=0;
}

static bool p113_changed(const struct p113_sample *a,const struct p113_sample *b) {
    return a->ss!=b->ss || a->hs!=b->hs || a->cmd!=b->cmd || a->sts!=b->sts ||
        a->legacy!=b->legacy || a->route!=b->route || a->enable!=b->enable;
}

/* The xHC microframe counter stops at halt. Use the independent PM timer.
 * Keep the existing nominal 3.5 s window. Sample every 50 ms and print
 * the first change, a 1 s checkpoint and the state just before reboot. */
void xhci_pro113_trace_stop(bool stopped) {
    if(!p113_terminal) {
        console_write("usb08 trace unavailable: no admitted workspace\n");
        console_sync();
        if(stopped)timer_delay_us(3500000);
        return;
    }
    p113_terminal=false;
    struct p113_sample first=p113_read(stopped?"halt":"halt-failed");
    p113_dump();
    p113_print(&first);
    console_sync();
    if(!stopped)return;
    unsigned changes=0,port_changes=0;
    struct p113_sample previous=first;
    unsigned samples=0;
    struct p113_sample last=first;
    for(unsigned i=1;i<=70;i++) {
        if(!timer_delay_us(50000)) {
            console_write("usb08 delay incomplete\n");
            break;
        }
        last=p113_read("change");
        samples++;
        if(p113_changed(&previous,&last)) {
            bool ports=previous.ss!=last.ss || previous.hs!=last.hs;
            if(!changes || (ports && !port_changes))p113_print(&last);
            if(ports)port_changes++;
            changes++;
        }
        previous=last;
        if(i==20 || i==60) {
            last.phase="hold";
            p113_print(&last);
            console_printf("usb08 HALT %s -> %s  port_changes=%u elapsed_ms=%u\n",
                p113_link_state(first.ss,first.hs),p113_link_state(last.ss,last.hs),
                (uint64_t)port_changes,(last.us-first.us)/1000);
            console_sync();
        }
    }
    last.phase="final";
    p113_print(&last);
    console_printf("usb08 HALT %s -> %s  changes=%u port_changes=%u samples=%u elapsed_ms=%u\n",
        p113_link_state(first.ss,first.hs),p113_link_state(last.ss,last.hs),
        (uint64_t)changes,(uint64_t)port_changes,(uint64_t)samples,(last.us-first.us)/1000);
    console_sync();
}
