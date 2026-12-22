#ifndef SRVROS_PRO121_UPLOAD_H
#define SRVROS_PRO121_UPLOAD_H
#include <stdbool.h>
#include <stdint.h>

#ifdef SRVROS_PRO121_SCAN_PRESENT
int pro121_current_line(void);
#endif
#ifdef SRVROS_PRO121_PASS
void pro121_pass_control(void);
void pro121_pass_unmute(void);
int pro121_pass_write(uint64_t pid,unsigned kind,uint64_t x,uint64_t y,uint64_t w,uint64_t h);
bool pro121_pass_done(int token,bool ok);
int pro121_pass_command(uint64_t pid,unsigned cmd);
void pro121_pass_report(void);
#endif
void pro121_upload_open(void);
bool pro121_upload_close(void);
unsigned pro121_upload_begin(uint64_t x,uint64_t y,uint64_t w,uint64_t h,uint64_t scale);
void pro121_upload_end(unsigned token);
#endif
