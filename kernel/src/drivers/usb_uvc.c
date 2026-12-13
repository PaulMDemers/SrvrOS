#include <srvros/usb_uvc.h>

/* UVC 1.1 class/transport: https://www.usb.org/document-library/video-class-v11-document-set
 * Full-payload bulk boundary contract follows UVC transport; see Linux v6.12
 * drivers/media/usb/uvc/uvc_video.c uvc_video_decode_bulk for comparison. */
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1]<<8)); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)le16(p) | ((uint32_t)le16(p+2)<<16); }
static void put32(uint8_t *p,uint32_t v) { p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24; }

bool usb_uvc_parse(const uint8_t *d,size_t n,struct usb_uvc_profile *out) {
    if (!d || !out || n<9 || d[0]!=9 || d[1]!=2 || le16(d+2)!=n || !d[5]) return false;
    struct usb_uvc_profile p={0}; p.configuration=d[5];
    bool vc=false, header=false, format=false, frame=false, ep=false, linked=false;
    unsigned cls=0,sub=0,alt=0,iface=0,expected_ep=0; uint8_t fmt=0;
    size_t vs_bytes=0,vs_total=0;
    size_t pos=9;
    while(pos<n) {
        if(n-pos<2 || d[pos]<2 || d[pos]>n-pos) return false;
        const uint8_t *q=d+pos; unsigned len=q[0],type=q[1];
        if(type==0x24 && cls==0x0e && sub==2 && alt==0 && vc && iface==p.stream_interface) vs_bytes+=len;
        if(type==4) {
            if(len<9) return false;
            iface=q[2];alt=q[3];cls=q[5];sub=q[6];fmt=0;
        } else if(type==0x24 && cls==0x0e && sub==1 && alt==0 && len>=3 && q[2]==1) {
            if(vc || len<13 || le16(q+3)!=0x0110 || q[11]!=1 || len<13) return false;
            vc=true; p.control_interface=iface; p.stream_interface=q[12];
        } else if(type==0x24 && cls==0x0e && sub==2 && alt==0 && len>=3 && q[2]==1) {
            if(header || len<14 || q[3]!=1 || q[12]!=1 || !(q[6]&0x80) || (q[6]&0x70) || (q[6]&0x0f)==0) return false;
            header=true; expected_ep=q[6];vs_total=le16(q+4);linked=vc && iface==p.stream_interface;
        } else if(type==0x24 && cls==0x0e && sub==2 && alt==0 && len>=3 && q[2]==6) {
            if(!header || !linked || iface!=p.stream_interface || format || len<11 || !q[3] || q[4]!=1) return false;
            fmt=q[3];
        } else if(type==0x24 && cls==0x0e && sub==2 && alt==0 && len>=3 && q[2]==7 && fmt && !frame && iface==p.stream_interface) {
            if(len<30 || !q[3] || !le16(q+5) || !le16(q+7) || !le32(q+17) || !le32(q+21)) return false;
            uint8_t count=q[25]; uint32_t interval=le32(q+21); bool supported=false;
            if(!count || len < 26u+4u*count) return false;
            for(unsigned i=0;i<count;i++) if(le32(q+26+i*4)==interval) supported=true;
            if(!supported) return false;
            p.format_index=fmt;p.frame_index=q[3];p.width=le16(q+5);p.height=le16(q+7);
            p.max_frame_size=le32(q+17);p.interval=interval;format=true;frame=true;
        } else if(type==5 && cls==0x0e && sub==2 && alt==0 && iface==p.stream_interface) {
            if(len<7 || ep || q[2]!=expected_ep || (q[3]&3)!=2 || !le16(q+4) || (le16(q+4)&0xf800)) return false;
            p.endpoint=q[2];p.packet_size=le16(q+4);ep=true;
        }
        pos+=len;
    }
    if(!vc || !header || !linked || !format || !frame || !ep || vs_total!=vs_bytes) return false;
    *out=p;return true;
}

bool usb_uvc_stop(struct usb_uvc_session *s) {
    if(!s) return false;
    if(s->state==USB_UVC_IDLE) return true;
    if(!s->transport.stop || !s->transport.stop(s->transport.context)) { s->state=USB_UVC_HELD;return false; }
    *s=(struct usb_uvc_session){0};return true;
}
bool usb_uvc_start(struct usb_uvc_session *s,const struct usb_uvc_profile *p,
                   const struct usb_uvc_transport *t,size_t pc,size_t fc) {
    if(!s || !p || !t || s->state!=USB_UVC_IDLE || !t->control || !t->start || !t->stop || !t->read_payload ||
       !p->format_index || !p->frame_index || !p->interval || !p->max_frame_size ||
       !(p->endpoint&0x80) || !(p->endpoint&15) || !p->packet_size) return false;
    s->transport=*t;s->state=USB_UVC_HELD;
    uint8_t b[34]={0};
    if(!t->control(t->context,0xa1,0x81,1,p->stream_interface,b)) { usb_uvc_stop(s);return false; }
    b[0]=1;b[1]=0;b[2]=p->format_index;b[3]=p->frame_index;put32(b+4,p->interval);
    if(!t->control(t->context,0x21,1,1,p->stream_interface,b) ||
       !t->control(t->context,0xa1,0x81,1,p->stream_interface,b)) { usb_uvc_stop(s);return false; }
    uint32_t frame=le32(b+18), payload=le32(b+22);
    if(b[2]!=p->format_index || b[3]!=p->frame_index || le32(b+4)!=p->interval ||
       !frame || frame>p->max_frame_size || frame>fc || payload<2 || payload>pc || payload>1048576) { usb_uvc_stop(s);return false; }
    if(!t->control(t->context,0x21,1,2,p->stream_interface,b)) { usb_uvc_stop(s);return false; }
    s->max_frame=frame;s->max_payload=payload;
    if(!t->start(t->context,p->endpoint,p->packet_size)) { usb_uvc_stop(s);return false; }
    s->state=USB_UVC_ACTIVE;return true;
}
bool usb_uvc_capture(struct usb_uvc_session *s,uint8_t *p,size_t pc,uint8_t *f,size_t fc,
                     unsigned limit,size_t *length) {
    if(!s || s->state!=USB_UVC_ACTIVE || !p || !f || !length || !limit || pc<s->max_payload || fc<s->max_frame) return false;
    size_t used=0;bool synced=false,have=false;uint8_t fid=0,previous=0;
    for(unsigned i=0;i<limit;i++) {
        size_t n=0;
        if(!s->transport.read_payload(s->transport.context,p,s->max_payload,&n) || n>s->max_payload || n<2) return false;
        unsigned h=p[0],flags=p[1];
        if(h<2 || h>n || ((flags&4) && h<6) || ((flags&8) && h<((flags&4)?12u:8u)) || (flags&0x40)) return false;
        /* The endpoint can start in the middle of a frame. Discard through
         * the first EOF, then require a new FID before admitting data. */
        if(!synced) { if(flags&2) { synced=true;previous=flags&1; } continue; }
        if(!have) { fid=flags&1;if(fid==previous)return false;have=true; }
        else if((flags&1)!=fid) return false;
        size_t data=n-h;
        if(data>s->max_frame-used || data>fc-used) return false;
        for(size_t j=0;j<data;j++) f[used+j]=p[h+j];
        used+=data;
        if(flags&2) { if(!used)return false;*length=used;return true; }
    }
    return false;
}
