#include <srvros/usb_uvc.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t descriptors[]={
 9,2,0,0,2,1,0,0x80,50,
 9,4,0,0,0,14,1,0,0,
 13,0x24,1,0x10,1,13,0,0,0,0,0,1,1,
 9,4,1,0,1,14,2,0,0,
 14,0x24,1,1,55,0,0x81,0,0,0,0,0,1,0,
 11,0x24,6,1,1,0,1,0,0,0,0,
 30,0x24,7,1,0,2,0,2,0,0,0,0,0,0,0,0,0,0x00,0x10,0,0,0x15,0x16,0x05,0,1,0x15,0x16,0x05,0,
 7,5,0x81,2,0x00,2,0
};
struct fake { unsigned calls,reads,stops;bool fail_start,fail_stop,bad_reply,bad_payload,bad_fid; };
static bool control(void *ctx,uint8_t type,uint8_t req,uint8_t sel,uint8_t iface,uint8_t b[34]) {
 struct fake *f=ctx; unsigned call=f->calls++;assert(iface==1);
 assert((call==0||call==2)?(type==0xa1 && req==0x81 && sel==1):(type==0x21 && req==1 && sel==(call==3?2:1)));
 if(call==2) { b[2]=f->bad_reply?2:1;b[3]=1;b[18]=0;b[19]=0x10;b[20]=b[21]=0;b[22]=64;b[23]=b[24]=b[25]=0; }
 return true;
}
static bool start(void *ctx,uint8_t ep,uint16_t packet) { struct fake *f=ctx;assert(ep==0x81 && packet==512);return !f->fail_start; }
static bool read_payload(void *ctx,uint8_t *b,size_t cap,size_t *n) { struct fake *f=ctx;assert(cap==64);b[0]=2;b[1]=f->bad_payload?0x40:(f->reads==0?2:(f->bad_fid?0:(f->reads==1?1:3)));b[2]=f->reads==1?'a':'b';*n=3;f->reads++;return true; }
static bool stop(void *ctx) { struct fake *f=ctx;f->stops++;return !f->fail_stop; }
int main(void) {
 uint8_t d[sizeof(descriptors)];memcpy(d,descriptors,sizeof(d));d[2]=sizeof(d);
 struct usb_uvc_profile p;assert(usb_uvc_parse(d,sizeof(d),&p));
 assert(p.width==2 && p.height==2 && p.max_frame_size==4096 && p.interval==333333);
 for(size_t n=0;n<sizeof(d);n++)assert(!usb_uvc_parse(d,n,&p));
 uint8_t old=d[sizeof(d)-4];d[sizeof(d)-4]=1;assert(!usb_uvc_parse(d,sizeof(d),&p));d[sizeof(d)-4]=old;
 assert(usb_uvc_parse(d,sizeof(d),&p));
 struct fake fake={0};struct usb_uvc_transport t={&fake,control,start,read_payload,stop};struct usb_uvc_session s={0};
 uint8_t payload[64],frame[4096];size_t length=0;
 assert(usb_uvc_start(&s,&p,&t,sizeof(payload),sizeof(frame)));assert(fake.calls==4);
 assert(usb_uvc_capture(&s,payload,sizeof(payload),frame,sizeof(frame),4,&length));assert(length==2 && !memcmp(frame,"ab",2));
 assert(usb_uvc_stop(&s) && s.state==USB_UVC_IDLE && fake.stops==1);
 memset(&fake,0,sizeof(fake));fake.bad_reply=true;assert(!usb_uvc_start(&s,&p,&t,64,4096));assert(s.state==USB_UVC_IDLE);
 memset(&fake,0,sizeof(fake));fake.fail_start=true;fake.fail_stop=true;assert(!usb_uvc_start(&s,&p,&t,64,4096));assert(s.state==USB_UVC_HELD);
 fake.fail_stop=false;assert(usb_uvc_stop(&s));
 memset(&fake,0,sizeof(fake));fake.bad_fid=true;assert(usb_uvc_start(&s,&p,&t,64,4096));length=77;assert(!usb_uvc_capture(&s,payload,64,frame,4096,3,&length));assert(length==77);assert(usb_uvc_stop(&s));
 memset(&fake,0,sizeof(fake));fake.bad_payload=true;assert(usb_uvc_start(&s,&p,&t,64,4096));assert(!usb_uvc_capture(&s,payload,64,frame,4096,1,&length));assert(usb_uvc_stop(&s));
 puts("usb uvc: PASS");return 0;
}
