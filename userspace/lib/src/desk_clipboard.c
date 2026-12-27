#include <srvros/desk_clipboard.h>
#include <string.h>
void desk_clipboard_init(struct desk_clipboard_client *c,void *buffer) {
    *c=(struct desk_clipboard_client){.buffer=buffer,.window=DESK_DEFAULT_WINDOW};
}
static int begin(struct desk_clipboard_client *c,uint64_t server,int mode,uint64_t tick) {
    if(c->mode || !server || !c->window || !c->buffer) return -1;
    c->mode=mode;c->server=server;c->tick=tick;c->offset=c->length=0;c->sent=c->formats=0;
    if(!++c->request) c->request++;
    return 0;
}
int desk_clipboard_copy(struct desk_clipboard_client *c,uint64_t server,const void *data,size_t length,uint64_t tick) {
    if(length>DESK_CLIPBOARD_BYTES || (length && !data) || begin(c,server,1,tick)) return -1;
    if(length) memmove(c->buffer,data,length);
    c->length=length;c->buffer[length]=0;return 0;
}
int desk_clipboard_paste(struct desk_clipboard_client *c,uint64_t server,uint64_t tick) { return begin(c,server,2,tick); }
int desk_clipboard_copy_formats(struct desk_clipboard_client *c,uint64_t server,const struct desk_clip_formats *sizes,uint64_t tick) {
    size_t length=0;
    if(!sizes || sizes->size[DESK_CLIP_TEXT]>DESK_CLIPBOARD_BYTES) return -1;
    for(unsigned i=0;i<DESK_CLIP_COUNT;i++) {
        if(sizes->size[i]>DESK_CLIP_PAYLOAD-length) return -1;
        length+=sizes->size[i];
    }
    if(!length || begin(c,server,1,tick)) return -1;
    memcpy(c->buffer+length,sizes,sizeof(*sizes));
    c->length=length+sizeof(*sizes);c->formats=DESK_CLIPBOARD_FORMATS;
    return 0;
}
int desk_clipboard_paste_formats(struct desk_clipboard_client *c,uint64_t server,uint64_t tick) {
    if(begin(c,server,2,tick)) return -1;
    c->formats=DESK_CLIPBOARD_FORMATS;
    return 0;
}
int desk_clipboard_tick(struct desk_clipboard_client *c,uint64_t tick) {
    if(!c->mode) return 0;
    if(tick-c->tick>1000) { c->mode=0;return -1; }
    for(unsigned n=0;n<4 && !c->sent;n++) {
        struct desk_packet p=desk_packet_new(c->mode==1?DESK_CLIPBOARD_SET:DESK_CLIPBOARD_GET);
        p.window=c->window;p.serial=c->request;
        if(c->mode==1) {
            p.generation=c->offset;p.width=c->length;p.height=c->length-c->offset;
            if(p.height>sizeof(p.text)) p.height=sizeof(p.text);
            memcpy(p.text,c->buffer+c->offset,p.height);p.value=c->offset+p.height==c->length;
        }
        int last=p.value;
        p.value|=c->formats;
        if(desk_send(c->server,&p)) break;
        c->offset+=p.height;if(c->mode==2 || last) c->sent=1;
    }
    return 0;
}
int desk_clipboard_receive(struct desk_clipboard_client *c,const struct desk_packet *p) {
    if(!c->mode || p->window!=c->window || p->serial!=c->request) return 0;
    if(c->mode==1 && p->type==DESK_CLIPBOARD_ACK) {
        int ok=c->sent && !p->value;c->mode=0;return ok?1:-1;
    }
    if(c->mode!=2 || p->type!=DESK_CLIPBOARD_DATA) return 0;
    int formats=p->value & DESK_CLIPBOARD_FORMATS;
    unsigned final=p->value & ~DESK_CLIPBOARD_FORMATS;
    if(!c->sent || final>1 || (formats!=c->formats && (formats || c->offset)) ||
       p->generation!=c->offset || p->width>(formats?DESK_CLIP_WIRE:DESK_CLIPBOARD_BYTES) ||
       p->height>sizeof(p->text) || c->offset>p->width || p->height>p->width-c->offset ||
       (c->offset && c->length!=p->width) || (!p->height && !final)) { c->mode=0;return -1; }
    c->formats=formats;c->length=p->width;memcpy(c->buffer+c->offset,p->text,p->height);c->offset+=p->height;
    if(final) {
        struct desk_clip_formats sizes;
        c->mode=0;
        if(c->offset!=c->length || (formats && desk_clip_unpack(&sizes,c->buffer,c->length))) return -1;
        c->buffer[c->length]=0;return 1;
    }
    return 0;
}
