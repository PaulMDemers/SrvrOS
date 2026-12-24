#pragma once
#include <stdbool.h>
#include <stdint.h>

bool pro121_home_clock(void);
bool pro121_home_open(void);
bool pro121_home_close(void);
bool pro121_home_hints(void);
int pro121_home_begin(uint64_t pid,unsigned count);
int pro121_home_try(uint64_t pid,uint64_t x,uint64_t y,uint64_t w,uint64_t h);
void pro121_home_wait_event(uint64_t pid,bool yield,uint64_t at);
void pro121_home_done(uint64_t pid);
