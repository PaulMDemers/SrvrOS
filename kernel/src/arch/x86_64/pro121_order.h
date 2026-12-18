#ifndef PRO121_ORDER_H
#define PRO121_ORDER_H
#include <stdint.h>
void pro121_order_open(const char *storage);
void pro121_order_claim(void);
unsigned pro121_order_bulk(unsigned in,uint64_t bytes);
void pro121_order_done(unsigned token);
void pro121_order_start(void);
void pro121_order_finish(void);
#endif
