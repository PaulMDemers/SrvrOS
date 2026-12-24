#ifndef SRVROS_PRO112_USB_PLAN_H
#define SRVROS_PRO112_USB_PLAN_H
#include <stdbool.h>
#include <stdint.h>

/* Private peer-hold trial only. No publication or release operation. */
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
