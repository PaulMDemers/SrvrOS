#include <srvros/camera_export.h>

enum camera_export_result camera_export_capture(const struct camera_export_ops *ops,
    void *context, const char *path, uint8_t *frame, size_t capacity, size_t *length) {
    if (length) *length=0;
    if (!ops || !ops->capture || !ops->retired || !ops->save || !path || path[0]!='/' ||
        !frame || capacity<4 || !length) return CAMERA_EXPORT_INVALID;
    size_t actual=0;
    if (!ops->capture(context,frame,capacity,&actual)) return CAMERA_EXPORT_CAPTURE_FAILED;
    if (!ops->retired(context)) return CAMERA_EXPORT_NOT_RETIRED;
    if (actual<4 || actual>capacity || frame[0]!=0xff || frame[1]!=0xd8 ||
        frame[actual-2]!=0xff || frame[actual-1]!=0xd9) return CAMERA_EXPORT_BAD_JPEG;
    *length=actual;
    return ops->save(context,path,frame,actual) ? CAMERA_EXPORT_OK : CAMERA_EXPORT_SAVE_FAILED;
}
