#ifndef SRVROS_CAMERA_EXPORT_H
#define SRVROS_CAMERA_EXPORT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Capture must return true only for a completed transport frame. Retired must
 * prove the capture device has stopped before save is called. The save callback
 * owns filesystem admission; no filesystem scope is held during capture. */
struct camera_export_ops {
    bool (*capture)(void *context, uint8_t *frame, size_t capacity, size_t *length);
    bool (*retired)(void *context);
    bool (*save)(void *context, const char *path, const uint8_t *frame, size_t length);
};
enum camera_export_result {
    CAMERA_EXPORT_OK, CAMERA_EXPORT_INVALID, CAMERA_EXPORT_CAPTURE_FAILED,
    CAMERA_EXPORT_NOT_RETIRED, CAMERA_EXPORT_BAD_JPEG, CAMERA_EXPORT_SAVE_FAILED
};
enum camera_export_result camera_export_capture(const struct camera_export_ops *ops,
    void *context, const char *path, uint8_t *frame, size_t capacity, size_t *length);
#endif
