/* v22 only. The SDIN0 indication is sticky, not a writable setting.
 * Account for the inherited event once, never synthesize a replacement.
 * The sole codec mutation is the disabled tag of the measured HDMI pin. */
static const struct hdmi_word hwake_image[]={
    {0x0f0000,0x80862808},
    {0x0f0002,0x00100000},
    {0x0f0004,0x00010001},
    {0x1f0005,0x00000001},
    {0x1f0004,0x00020002},
    {0x2f0009,0x00006611},
    {0x3f0009,0x0040778d},
    {0x1f2000,0x80860101},
    {0x1f000f,0xc0000009},
    {0x1f0500,0x00000233},
    {0x2f000f,0x80000009},
    {0x2f0500,0x00000033},
    {0x2f0600,0x00000000},
    {0x2a0000,0x00000031},
    {0x2f0d00,0x00800001},
    {0x3f000f,0x80000009},
    {0x3f0500,0x00000033},
    {0x3f0800,0x00000000},
    {0x3f000c,0x09000094},
    {0x3f1c00,0x18560010},
    {0x3f0700,0x00000040},
    {0x3f0900,0x00000000},
    {0x3ba000,0x00000000},
    {0x3b8000,0x00000080},
    {0x3f000e,0x00000001},
    {0x3f0200,0x00000002},
    {0x3f0100,0x00000000},
};
static struct {
    uint32_t tag,restored,before,immediate,reasserted,final;
    unsigned commands,acks;
    uint64_t wait_us;
} hwake={.final=1};

static bool hwake_match(unsigned start) {
    unsigned count=sizeof hwake_image/sizeof hwake_image[0];
    if(hdmi_capture.count!=start+count)return false;
    for(unsigned i=0;i<count;i++){
        const struct hdmi_word *r=&hdmi_capture.words[start+i];
        if(r->command!=hwake_image[i].command || r->reply!=hwake_image[i].reply)return false;
    }
    return true;
}

/* Match the predecessor of every write, including the actual GET before
 * restoring the tag. No event enable, output, amp, power or vendor SET. */
static bool hwake_step(struct vendor_lease *v) {
    static const struct {uint32_t prior,reply,next;} steps[]={
        {0x3f0800,0,0x37083e}, {0x37083e,0,0x3f0800},
        {0x3f0800,62,0x370800}, {0x370800,0,0x3f0800}
    };
    if(hwake.commands>=4 || v->last!=steps[hwake.commands].prior ||
       v->reply!=steps[hwake.commands].reply ||
       !vendor_transfer(v,steps[hwake.commands].next))return false;
    if(v->elapsed>hdmi_capture.longest)hdmi_capture.longest=v->elapsed;
    hwake.commands++;
    return true;
}

static bool hwake_ack(struct vendor_lease *v) {
    volatile const uint16_t *state=(volatile const uint16_t *)(HDA_VA+14);
    if(hwake.acks || v->state!=1 || v->last!=HDMI_GET || v->reply ||
       !vendor_quiet(v,2,HDMI_GET) || *(volatile const uint32_t *)(HDA_VA+0x64) ||
       !vendor_quiet(v,2,HDMI_GET))return false;
    uint64_t start=timer_monotonic_us();
    hwake.before=*state;
    if(!start || start-v->start>=80000 || hwake.before!=1)return false;
    hwake.acks++;
#ifdef TEST_AIR71_VENDOR
    mock_sdin_ack();
#else
    *(volatile uint16_t *)(HDA_VA+14)=1;
#endif
    hwake.immediate=*state;
    if(hwake.immediate>1)return false;
    unsigned last=hwake.immediate;
    /* Observe delayed clearance and preserve any reassertion. */
    for(unsigned i=0;i<200;i++){
        if(!timer_delay_us(25) || !vendor_owned(v,2))return false;
        unsigned sample=*state;
        hwake.wait_us=timer_monotonic_us()-start;
        if(sample>1 || hwake.wait_us>=10000)return false;
        if(!last && sample)hwake.reasserted=1;
        last=sample;
        if(hwake.wait_us>=4000){
            hwake.final=v->state=sample;
            return vendor_quiet(v,2,HDMI_GET);
        }
    }
    return false;
}

bool air71_hdmi_wake(struct vendor_lease *v) {
    uint32_t x;
    if(!widget_pass(v) || !hwake_match(1) ||
       timer_monotonic_us()-v->start>=45000){
        if(v->stage!=6)return false;
        return widget_get(v,8,0xf8100,&x);
    }
#ifdef SRVROS_AIR71_HRESET
    if(!hp_cut(v,1))return false;
#endif
    if(!widget_get(v,3,0xf0800,&x))return false;
    if(x)return widget_get(v,8,0xf8100,&x);
    if(!hwake_step(v) || !hwake_step(v))return false;
    hwake.tag=v->reply;
    /* An ignored SET leaves the original disabled zero tag intact. */
    if(!hwake.tag)return widget_get(v,8,0xf8100,&x);
    if(hwake.tag!=62 || !hwake_step(v) || !hwake_step(v))return false;
    hwake.restored=v->reply;
#ifdef SRVROS_AIR71_HRESET
    if(!hp_cut(v,2))return false;
#endif
    if(hwake.restored || !widget_pass(v) || !hwake_match(29) ||
       !widget_get(v,8,0xf8100,&x) || x)return false;
#ifdef SRVROS_AIR71_HRESET
    if(!hp_cut(v,3) || !air71_hdmi_marker(v,3,hwake.tag,hwake.restored))return false;
#endif
    if(!hwake_ack(v))return false;
#ifdef SRVROS_AIR71_HRESET
    if(!hp_cut(v,4))return false;
#endif
    hdmi_capture.complete=!hwake.final && !hwake.reasserted;
    return true;
}

#ifdef SRVROS_AIR71_HRESET
static void hreset_report(void);
#endif
static void hwake_report(void) {
    console_printf("air71-htag: commands=%u tag=%u restored=%u enable=0\n",
        (uint64_t)hwake.commands,(uint64_t)hwake.tag,(uint64_t)hwake.restored);
    console_printf("air71-sdin: before=%u ack=%u immediate=%u final=%u reasserted=%u us=%u\n",
        (uint64_t)hwake.before,(uint64_t)hwake.acks,(uint64_t)hwake.immediate,
        (uint64_t)hwake.final,(uint64_t)hwake.reasserted,hwake.wait_us);
#ifdef SRVROS_AIR71_HRESET
    hreset_report();
#else
    console_printf("air71-hdmi: v=3 pci=6,2,6 reads=%u icis_ack=%u max_us=%u complete=%u valid=1 wake=0 maps=5 retired=5 reset=0 sets=%u restored=1\n",
        (uint64_t)hdmi_capture.count+hwake.commands/2,(uint64_t)hdmi_capture.count+hwake.commands,
        hdmi_capture.longest,(uint64_t)hdmi_capture.complete,(uint64_t)(hwake.commands+1)/2);
#endif
}
