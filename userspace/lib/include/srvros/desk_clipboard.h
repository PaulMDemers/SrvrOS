#ifndef SRVROS_DESK_CLIPBOARD_H
#define SRVROS_DESK_CLIPBOARD_H
#include <srvros/desktop.h>
#include <stddef.h>
#include <srvros/desk_clipboard_formats.h>
/* One nonblocking operation, with caller-owned storage. Buffer must hold
 * DESK_CLIPBOARD_BYTES+1 bytes. Copy snapshots immediately. Paste is exposed
 * only after an entire consistent transfer. The app decides when to cut or
 * insert, and must recheck the document revision/selection before doing so. */
struct desk_clipboard_client {
    unsigned char *buffer;
    uint64_t server,window,request,tick;
    uint32_t length,offset;
    int mode,sent,formats;
};
void desk_clipboard_init(struct desk_clipboard_client *client,void *buffer);
int desk_clipboard_copy(struct desk_clipboard_client *client,uint64_t server,const void *data,size_t length,uint64_t tick);
int desk_clipboard_paste(struct desk_clipboard_client *client,uint64_t server,uint64_t tick);
/* Opt-in calls require a DESK_CLIP_WIRE+1 buffer. Copy uses the first
 * sum(sizes) bytes already in that buffer. After paste, formats is nonzero
 * for a validated snapshot with trailer and zero for ordinary text. */
int desk_clipboard_copy_formats(struct desk_clipboard_client *,uint64_t server,const struct desk_clip_formats *,uint64_t tick);
int desk_clipboard_paste_formats(struct desk_clipboard_client *,uint64_t server,uint64_t tick);
/* tick: 0 pending/idle, -1 timeout. receive: 0 unrelated/pending, 1 done, -1 failed. */
int desk_clipboard_tick(struct desk_clipboard_client *client,uint64_t tick);
int desk_clipboard_receive(struct desk_clipboard_client *client,const struct desk_packet *packet);
#endif
