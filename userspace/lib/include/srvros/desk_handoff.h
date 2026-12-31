#ifndef SRVROS_DESK_HANDOFF_H
#define SRVROS_DESK_HANDOFF_H
#include <srvros/desktop_protocol.h>
#include <srvros/document_identity.h>
#include <string.h>

/* LAUNCH and OPEN_DOCUMENT use no canvas generation or coordinates.
 * Repeat the complete pair in every fragment. Neither the path capacity
 * nor the request serial changes. */
static inline void desk_handoff_set(struct desk_packet *p,struct desk_file_identity id) {
    p->generation=id.device;
    uint32_t low=(uint32_t)id.inode,high=(uint32_t)(id.inode>>32);
    memcpy(&p->x,&low,sizeof(low));memcpy(&p->y,&high,sizeof(high));
}
static inline struct desk_file_identity desk_handoff_get(const struct desk_packet *p) {
    return (struct desk_file_identity){p->generation,(uint32_t)p->x|((uint64_t)(uint32_t)p->y<<32)};
}
#endif
