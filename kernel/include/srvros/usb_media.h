#ifndef SRVROS_USB_MEDIA_H
#define SRVROS_USB_MEDIA_H
#include <srvros/block.h>
#include <srvros/usb_volume.h>
bool usb_media_requested(void);
void usb_media_insert(struct block_device *root);
bool usb_media_remove(struct block_device *root);
void usb_media_service(void);
bool usb_media_finish(void);
int64_t usb_media_control(uint64_t index,uint64_t eject_generation);
bool usb_media_managed(const char *path);
bool usb_media_eject(const char *path);
uint32_t usb_media_safe_removals(void);
void usb_media_print(void);
void usb_media_report(void);
#endif
