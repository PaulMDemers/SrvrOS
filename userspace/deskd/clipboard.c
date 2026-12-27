#include "clipboard.h"
#include <string.h>
static void reply(struct desk_clipboard_peer *p,uint64_t request,unsigned status) {
    p->reply=desk_packet_new(DESK_CLIPBOARD_ACK);p->reply.window=p->window;p->reply.serial=request;p->reply.value=status;
}
void desk_clipboard_request(struct desk_clipboard_store *s,struct desk_clipboard_peer *p,int focused,const struct desk_packet *q,uint64_t tick) {
    if(!p || !p->pid || !p->window || p->window!=q->window || !q->serial) return;
    unsigned formats=q->value & DESK_CLIPBOARD_FORMATS;
    unsigned final=q->value & ~DESK_CLIPBOARD_FORMATS;
    if(q->type==DESK_CLIPBOARD_GET) {
        p->request=q->serial;p->offset=0;p->version=s->version;p->reading=1;
        p->formats=formats && s->wire_length;
        if(!focused || final) p->version=~s->version;
        return;
    }
    if(q->type!=DESK_CLIPBOARD_SET) return;
    if(!q->generation) {
        if(!focused || (s->writer && s->writer!=p)) { reply(p,q->serial,1);return; }
        s->writer=p;s->write_request=q->serial;s->stage_length=q->width;s->stage_offset=0;s->stage_formats=formats;
    }
    if(s->writer!=p || s->write_request!=q->serial || q->generation!=s->stage_offset ||
       q->width!=s->stage_length || formats!=s->stage_formats ||
       q->width>(formats?DESK_CLIP_WIRE:DESK_CLIPBOARD_BYTES) || q->height>sizeof(q->text) ||
       q->height>s->stage_length-s->stage_offset || final>1 || (!q->height && !final)) {
        if(s->writer==p) s->writer=0;
        reply(p,q->serial,1);return;
    }
    memcpy(s->staging+s->stage_offset,q->text,q->height);s->stage_offset+=q->height;s->write_tick=tick;
    if(final) {
        struct desk_clip_formats sizes;
        if(s->stage_offset!=s->stage_length ||
           (formats && desk_clip_unpack(&sizes,s->staging,s->stage_length))) reply(p,q->serial,1);
        else {
            memcpy(s->data,s->staging,s->stage_length);s->length=formats?sizes.size[DESK_CLIP_TEXT]:s->stage_length;
            s->wire_length=formats?s->stage_length:0;
            s->version++;
            reply(p,q->serial,0);
        }
        s->writer=0;
    }
}
void desk_clipboard_service(struct desk_clipboard_store *s,struct desk_clipboard_peer *p,uint64_t tick) {
    if(!p || !p->pid) return;
    if(s->writer==p && tick-s->write_tick>1000) { reply(p,s->write_request,1);s->writer=0; }
    if(p->reply.type) { if(desk_send(p->pid,&p->reply)) return;p->reply.type=0; }
    for(unsigned batch=0;batch<4 && p->reading;batch++) {
        struct desk_packet q=desk_packet_new(DESK_CLIPBOARD_DATA);q.window=p->window;q.serial=p->request;
        q.generation=p->offset;q.width=p->formats?s->wire_length:s->length;
        if(p->version!=s->version) q.value=2;
        else {
            q.height=q.width-p->offset;if(q.height>sizeof(q.text)) q.height=sizeof(q.text);
            memcpy(q.text,s->data+p->offset,q.height);
            q.value=p->offset+q.height==q.width;
            if(p->formats) q.value|=DESK_CLIPBOARD_FORMATS;
        }
        if(desk_send(p->pid,&q)) break;
        p->offset+=q.height;if(q.value & ~DESK_CLIPBOARD_FORMATS) p->reading=0;
    }
}
int desk_clipboard_write_local(struct desk_clipboard_store *s,const void *data,uint32_t length) {
    if(length>DESK_CLIPBOARD_BYTES || (!data && length)) return -1;
    if(s->writer) {
        reply(s->writer,s->write_request,1);
        s->writer=0;
    }
    if(length) memmove(s->data,data,length);
    s->length=length;s->wire_length=0;s->version++;return 0;
}
void desk_clipboard_forget(struct desk_clipboard_store *s,struct desk_clipboard_peer *p) {
    if(s->writer==p) s->writer=0;
    if(p) *p=(struct desk_clipboard_peer){0};
}
