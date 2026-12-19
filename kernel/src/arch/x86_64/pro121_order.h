#ifndef PRO121_ORDER_H
#define PRO121_ORDER_H
#include <stdint.h>
void pro121_order_open(const char *storage);
void pro121_order_claim(void);
unsigned pro121_order_bulk(unsigned in,uint64_t bytes);
void pro121_order_done(unsigned token);
void pro121_order_start(void);
void pro121_order_finish(void);
struct pro121_usb_span { uint64_t id,first,poll,epoch,poll_if; };
uint64_t pro121_usb_scope(uint64_t *call);
void pro121_usb_start(struct pro121_usb_span *s,unsigned in,unsigned bytes);
void pro121_usb_leave(struct pro121_usb_span *s,unsigned in,unsigned bytes,
                      uint64_t start,uint64_t now,uint64_t spins);
void pro121_usb_resume(struct pro121_usb_span *s,unsigned waited);
void pro121_usb_finish(struct pro121_usb_span *s,uint64_t observed_us);
#endif
