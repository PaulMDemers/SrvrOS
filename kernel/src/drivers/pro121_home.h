#pragma once
#include <stdbool.h>

/* Admit a single offline RAM profile before any optional drivers run. */
static inline bool pro121_home_recipe(const char *s) {
    const char *prefix="srvros.storage=ram srvros.workspace-volume=8adf57e0 "
        "srvros.trackpad=gestures srvros.desktop=pro121-home srvros.desktop-release=";
    const char *suffix=" srvros.sensors=cpu srvros.smc=pro121-keys srvros.pro121-power=read-only "
        "srvros.pro121-brightness=trial srvros.audio=pro121 srvros.bcm43602=inventory "
        "srvros.bcm43602-dma=engines srvros.pro121-illumination=read-only srvros.power=read-only";
    if(!s)return false;
    while(*prefix)if(*s++!=*prefix++)return false;
    for(unsigned i=0;i<16;i++,s++)
        if(!(*s>='0' && *s<='9') && !(*s>='a' && *s<='f'))return false;
    while(*suffix)if(*s++!=*suffix++)return false;
    return !*s;
}
