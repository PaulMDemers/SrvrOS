#ifndef SRVROS_PRO112_USB_PLAN_H
#define SRVROS_PRO112_USB_PLAN_H
#include <stdbool.h>
#include <stdint.h>

/* Private peer-hold trial only. No publication or release operation. */
/* Two fixed images. Never infer a topology from the observed allocation. */
#ifdef SRVROS_PRO112_LOGDISK
#define PRO112_PORT 5
#define PRO112_LOGGER 1
#define PRO112_PAGES 28
#else
#define PRO112_LOGGER 2
#define PRO112_PAGES 63
#endif
#define PRO112_STRING_(x) #x
#define PRO112_STRING(x) PRO112_STRING_(x)

#ifdef SRVROS_PRO112_USBSPAN
uint64_t pro112_usb_issued(uint64_t *pages);
bool pro112_usb_submissions(unsigned phase);
#endif
#ifdef SRVROS_PRO112_USBIDLE
bool pro112_usb_revocation_model(void);
#endif
void pro112_usb_begin(void);
uint64_t pro112_usb_pages(uint64_t count);
void pro112_usb_drop(uint64_t address, uint64_t count);
void pro112_usb_check(unsigned phase);
bool pro112_usb_retained(bool (*visit)(uint64_t, uint64_t));
#endif
