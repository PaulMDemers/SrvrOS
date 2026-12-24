#ifndef SRVROS_USB_VOLUME_H
#define SRVROS_USB_VOLUME_H
/* A generation names one volume on one insertion, never the reusable table index. */
#define SRV_USB_VOLUMES 8u
#define SRV_USB_RW 1u
#define SRV_USB_RO 2u
#define SRV_USB_BUSY 3u
#define SRV_USB_EJECTING 4u
#define SRV_USB_SAFE 5u
#define SRV_USB_ERROR 6u
#define SRV_USB_UNSUPPORTED 7u
#define SRV_USB_GENERATION(v) ((unsigned)((v)>>8))
#define SRV_USB_STATE(v) ((unsigned)((v)&255u))
#endif
