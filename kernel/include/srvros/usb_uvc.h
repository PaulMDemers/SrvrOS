#ifndef SRVROS_USB_UVC_H
#define SRVROS_USB_UVC_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Narrow UVC 1.1 MJPEG bulk-IN profile. Isochronous and PCIe cameras are
 * intentionally outside this contract. No device ownership is acquired by
 * parse. The descriptor bytes must describe the selected USB configuration. */
struct usb_uvc_profile {
    uint8_t configuration, control_interface, stream_interface, endpoint;
    uint8_t format_index, frame_index;
    uint16_t packet_size, width, height;
    uint32_t interval, max_frame_size;
};
bool usb_uvc_parse(const uint8_t *descriptors, size_t length,
                   struct usb_uvc_profile *out);

/* The caller owns the slot, configuration and interface throughout the run.
 * control returns true only for an exact 34-byte completed control transfer.
 * A failed control may retain transport-owned DMA. stop must retire both EP0
 * and streaming transfers before releasing ownership.
 * Request type is 0x21 for SET_CUR, 0xa1 for GET_CUR; selector is 1 (probe)
 * or 2 (commit), and interface is the VS interface, with unit ID zero.
 * start/stop own endpoint configuration and DMA. stop must return true only
 * after all endpoint transfers, events and DMA access have retired. A false
 * stop leaves the adapter and all DMA buffers owned by the transport.
 * read_payload must return exactly one complete UVC bulk payload per call:
 * short packet terminates it, or it reaches the negotiated maximum. A false
 * result can leave I/O pending and requires stop. Calls must be bounded by the
 * adapter's deadlines; this core does not poll a clock or allocate memory. */
struct usb_uvc_transport {
    void *context;
    bool (*control)(void *, uint8_t request_type, uint8_t request,
                    uint8_t selector, uint8_t interface, uint8_t data[34]);
    bool (*start)(void *, uint8_t endpoint, uint16_t packet_size);
    bool (*read_payload)(void *, uint8_t *buffer, size_t capacity, size_t *actual);
    bool (*stop)(void *);
};
enum usb_uvc_state { USB_UVC_IDLE, USB_UVC_ACTIVE, USB_UVC_HELD };
struct usb_uvc_session {
    enum usb_uvc_state state;
    struct usb_uvc_transport transport;
    uint32_t max_payload, max_frame;
};
/* Initialize to zero before first use. On false inspect state: HELD means stop
 * has not proved retirement and the transport and buffers must remain alive. */
bool usb_uvc_start(struct usb_uvc_session *session, const struct usb_uvc_profile *profile,
                   const struct usb_uvc_transport *transport, size_t payload_capacity,
                   size_t frame_capacity);
/* Captures one whole frame, bounded by max_payloads. Frame bytes are untrusted
 * MJPEG data, not a decoded or validated JPEG image. The initial partial frame
 * is discarded through EOF. Payload and frame buffers must not overlap.
 * Failure still requires stop. */
bool usb_uvc_capture(struct usb_uvc_session *session, uint8_t *payload,
                     size_t payload_capacity, uint8_t *frame, size_t frame_capacity,
                     unsigned max_payloads, size_t *frame_length);
bool usb_uvc_stop(struct usb_uvc_session *session);
#endif
