#ifndef SRVROS_USER_DESKTOP_H
#define SRVROS_USER_DESKTOP_H
#include <srvros/desktop_protocol.h>
/* DESK_LAUNCH.surface tags for profile-aware document requests. */
#define DESK_LAUNCH_DOCUMENT_OPEN 2u
#define DESK_LAUNCH_DOCUMENT_CHOOSE 3u
/* An eligible Files pointer release carries a single-use serial. Return
 * it in LAUNCH.value on every segment of a document drop. */
#define DESK_LAUNCH_DOCUMENT_DROP 4u
struct desk_packet desk_packet_new(uint32_t type);
int desk_send(uint64_t target, const struct desk_packet *packet);
/* 1 packet, 0 empty, -1 transport error, 2 discarded unrelated/invalid packet. */
int desk_receive(uint64_t *source, struct desk_packet *packet);
int desk_process_alive(uint64_t pid);
uint32_t *desk_pixels_alloc(uint32_t width, uint32_t height);
void desk_pixels_free(uint32_t *pixels, uint32_t width, uint32_t height);
#endif
