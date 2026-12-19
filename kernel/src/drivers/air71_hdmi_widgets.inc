/* v21/v22, codec 0 only. Capture live values under the powered v20 lease.
 * Do not enable the hidden pin pairs or trigger presence detection.
 * Hold the transcript until all mappings and the token are retired. */
struct hdmi_word { uint32_t command,reply; };
static struct {
    struct hdmi_word words[144];
    unsigned count;
    uint32_t caps[2];
    uint64_t longest;
    bool complete;
} hdmi_capture;

static bool widget_get(struct vendor_lease *v,unsigned node,unsigned op,uint32_t *out) {
    /* Reserve the closing vendor GET and handback inside the original
     * 100 ms lease. Do not start a new widget query near the deadline. */
    if(hdmi_capture.count>=144 || node>8)return false;
    if(node!=8 && (hdmi_capture.count>=143 || timer_monotonic_us()-v->start>=75000))
        return false;
    /* Only the two advertised slots have widget commands. Never use
     * the expanded layout's node numbers to infer a converter or pin. */
    bool slot=node==2 || node==3;
    uint32_t cap=slot?hdmi_capture.caps[node-2]:0;
    unsigned kind=(cap>>20)&15;
    bool allowed=(node==0 && (op==0xf0000 || op==0xf0002 || op==0xf0004)) ||
        (node==1 && (op==0xf0005 || op==0xf0004 || op==0xf2000)) ||
        (node>=1 && node<=3 && (op==0xf000f || op==0xf0500 || op==0xf0800)) ||
        (slot && op==0xf0009) ||
        (slot && (cap&0x200) && kind==0 && (op==0xf0600 || op==0xf0d00 || op==0xa0000)) ||
        (slot && (cap&0x200) && kind==4 && (op==0xf000c || op==0xf1c00 || op==0xf0700 ||
         op==0xf0900 || op==0xf0100 || op==0xf000e || op==0xf0200 ||
         op==0xba000 || op==0xb8000)) || (node==8 && op==0xf8100);
    if(!allowed || !vendor_transfer(v,(node<<20)|op))return false;
    hdmi_capture.words[hdmi_capture.count++]=(struct hdmi_word){v->last,v->reply};
    if(v->elapsed>hdmi_capture.longest)hdmi_capture.longest=v->elapsed;
    *out=v->reply;
    return true;
}

static bool widget_queries(struct vendor_lease *v) {
    uint32_t x,range,func;
    if(!widget_get(v,0,0xf0000,&x) || x!=0x80862808 ||
       !widget_get(v,0,0xf0002,&x) || x!=0x100000 ||
       !widget_get(v,0,0xf0004,&x) || x!=0x10001 ||
       !widget_get(v,1,0xf0005,&func) || (func&127)!=1 ||
       !widget_get(v,1,0xf0004,&range) || range!=0x20002)return false;
    uint32_t pair[2];
    if(!widget_get(v,2,0xf0009,&pair[0]) || !widget_get(v,3,0xf0009,&pair[1]))return false;
    unsigned first=(pair[0]>>20)&15,second=(pair[1]>>20)&15;
    if(!(pair[0]&pair[1]&0x200) || !((first==0 && second==4) || (first==4 && second==0)))
        return false;
    for(unsigned i=0;i<2;i++){
        if(hdmi_capture.caps[i] && hdmi_capture.caps[i]!=pair[i])return false;
        hdmi_capture.caps[i]=pair[i];
    }
    if(!widget_get(v,1,0xf2000,&x) ||
       !widget_get(v,1,0xf000f,&x) || !widget_get(v,1,0xf0500,&x))return false;
    if((func&128) && !widget_get(v,1,0xf0800,&x))return false;
    for(unsigned n=2;n<=3;n++){
        uint32_t cap=pair[n-2],pin,connections;
        if((cap&0x400) && (!widget_get(v,n,0xf000f,&x) ||
                          !widget_get(v,n,0xf0500,&x)))return false;
        if((cap&128) && !widget_get(v,n,0xf0800,&x))return false;
        if(((cap>>20)&15)==0){
            if(!widget_get(v,n,0xf0600,&x) || !widget_get(v,n,0xa0000,&x) ||
               !widget_get(v,n,0xf0d00,&x))return false;
            continue;
        }
        if(!widget_get(v,n,0xf000c,&pin) || !widget_get(v,n,0xf1c00,&x) ||
           !widget_get(v,n,0xf0700,&x))return false;
        if((pin&4) && !widget_get(v,n,0xf0900,&x))return false;
        if((cap&4) && (!widget_get(v,n,0xba000,&x) ||
                        ((cap&1) && !widget_get(v,n,0xb8000,&x))))return false;
        if(cap&0x100){
            if(!widget_get(v,n,0xf000e,&connections))return false;
            if((connections&127) && (!widget_get(v,n,0xf0200,&x) ||
                !widget_get(v,n,0xf0100,&x)))return false;
        }
    }
    return true;
}

static bool widget_pass(struct vendor_lease *v) {
#ifdef SRVROS_AIR71_HRESET
    if(v->snapshot || v->open_reply || v->first_after_reset)return false;
    v->snapshot=true;
    bool ok=widget_queries(v);
    v->snapshot=false;
    /* Close even on an early topology refusal. Never turn a failed
     * transfer into a clean refusal or export a provisional result. */
    if(v->open_reply){
        v->open_reply=false;
        if(v->stage!=6 || !vendor_owned(v,2) || !vendor_slot(2,v->last) ||
           *(volatile const uint32_t *)(HDA_VA+0x64)!=v->reply ||
           *(volatile const uint16_t *)(HDA_VA+0x68)!=2){
            v->stage=2;
            return false;
        }
    }
    return ok;
#else
    return widget_queries(v);
#endif
}

#ifdef SRVROS_AIR71_HWAKE
#include "air71_hdmi_wake.inc"
#ifdef SRVROS_AIR71_HRESET
#include "air71_hdmi_reset.inc"
#endif
#endif

bool air71_hdmi_widgets(struct vendor_lease *v) {
    uint32_t param;
    if(!widget_get(v,8,0xf8100,&param))return false;
    /* An unexpected but completed response can be handed back normally.
     * A disputed transfer cannot. Stop at the first topology mismatch. */
    if(param)return true;
#ifdef SRVROS_AIR71_HWAKE
    return air71_hdmi_wake(v);
#else
    bool ok=widget_pass(v) && widget_pass(v);
    if(v->stage!=6)return false;
    if(!widget_get(v,8,0xf8100,&param))return false;
    hdmi_capture.complete=ok && !param;
    return true;
#endif
}
static void widget_report(void) {
    for(unsigned i=0;i<hdmi_capture.count;i++)
        console_printf("air71-hget: i=%u cmd=%u value=%u\n",(uint64_t)i,
                       (uint64_t)hdmi_capture.words[i].command,(uint64_t)hdmi_capture.words[i].reply);
#ifdef SRVROS_AIR71_HWAKE
    hwake_report();
#else
    console_printf("air71-hdmi: v=2 pci=6,2,6 gets=%u ack=%u max_us=%u complete=%u valid=1 state=1 wake=0 maps=5 retired=5 reset=0 set=0 restored=1\n",
                   (uint64_t)hdmi_capture.count,(uint64_t)hdmi_capture.count,
                   hdmi_capture.longest,(uint64_t)hdmi_capture.complete);
#endif
}
