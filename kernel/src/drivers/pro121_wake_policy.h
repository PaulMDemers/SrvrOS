/* Dedicated early image only. Exact ordering, no additional clients or options. */
static bool p121_match(const char **s,const char *want) {
    while(*want)if(*(*s)++!=*want++)return false;
    return true;
}
#ifdef PRO121_FIRST
#include "../../diagnostics/pro121_first.h"
#endif
static bool p121_recipe(const char *s) {
#ifdef PRO121_FIRST
    if(!s || !p121_match(&s,PRO121_FIRST_PREFIX))return false;
#else
    if(!s || !p121_match(&s,"srvros.storage=ram srvros.workspace-volume=8adf57e0 "
       "srvros.trackpad=gestures srvros.desktop=trial srvros.desktop-release="))return false;
#endif
    for(unsigned i=0;i<16;i++,s++)
        if(!(*s>='0' && *s<='9') && !(*s>='a' && *s<='f'))return false;
#ifdef PRO121_FIRST
    return !*s;
#else
    return p121_match(&s," srvros.sensors=cpu srvros.smc=read-only srvros.pro121-power=read-only "
        "srvros.pro121-brightness=trial srvros.audio=pro121 srvros.bcm43602=inventory "
        "srvros.bcm43602-dma=engines srvros.pro121-display=observe srvros.pro121-ggtt=read-only "
        "srvros.pro121-fences=read-only srvros.pro121-private=ram "
#ifdef SRVROS_PRO121_CACHE_INVENTORY
        "srvros.pro121-cache=inventory"
#ifdef SRVROS_PRO121_PUBLISH
        " srvros.pro121-publish=cpu"
#ifdef SRVROS_PRO121_SELECT
#ifdef SRVROS_PRO121_SHAPES
        " srvros.pro121-select=shapes"
#elif defined(SRVROS_PRO121_DAMAGE)
        " srvros.pro121-select=damage"
#elif defined(SRVROS_PRO121_HYBRID)
        " srvros.pro121-select=hybrid"
#elif defined(SRVROS_PRO121_PATHS)
        " srvros.pro121-select=paths"
#elif defined(SRVROS_PRO121_BALANCED)
        " srvros.pro121-select=balanced"
#else
        " srvros.pro121-select=lines"
#endif
#endif
#endif
#else
        "srvros.pro121-wake=cooperative-efi"
#ifdef SRVROS_PRO121_HELD
        " srvros.pro121-held=readers"
#ifdef SRVROS_PRO121_PAT
        " srvros.pro121-pat=observe"
#endif
#endif
#endif
#ifdef SRVROS_PRO121_AUTO
        " srvros.pro121-cycle=auto"
#endif
        ) && !*s;
#endif
}
