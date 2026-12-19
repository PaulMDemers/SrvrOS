#ifndef SRVROS_PRO121_UPLOAD_H
#define SRVROS_PRO121_UPLOAD_H
#include <stdbool.h>
#include <stdint.h>

#ifdef SRVROS_PRO121_SCAN_PRESENT
int pro121_current_line(void);
#endif
void pro121_upload_open(void);
bool pro121_upload_close(void);
unsigned pro121_upload_begin(uint64_t x,uint64_t y,uint64_t w,uint64_t h,uint64_t scale);
void pro121_upload_end(unsigned token);
#endif
