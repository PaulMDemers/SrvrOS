/* Dedicated early image only. Exact ordering, no additional clients or options. */
static bool p121_match(const char **s,const char *want) {
    while(*want)if(*(*s)++!=*want++)return false;
    return true;
}
static bool p121_recipe(const char *s) {
    if(!s || !p121_match(&s,"srvros.storage=ram srvros.workspace-volume=8adf57e0 "
       "srvros.trackpad=gestures srvros.desktop=trial srvros.desktop-release="))return false;
    for(unsigned i=0;i<16;i++,s++)
        if(!(*s>='0' && *s<='9') && !(*s>='a' && *s<='f'))return false;
    return p121_match(&s," srvros.sensors=cpu srvros.smc=read-only srvros.pro121-power=read-only "
        "srvros.pro121-brightness=trial srvros.audio=pro121 srvros.bcm43602=inventory "
        "srvros.bcm43602-dma=engines srvros.pro121-display=observe srvros.pro121-ggtt=read-only "
        "srvros.pro121-fences=read-only srvros.pro121-private=ram srvros.pro121-wake=cooperative-efi"
#ifdef SRVROS_PRO121_AUTO
        " srvros.pro121-cycle=auto"
#endif
        ) && !*s;
}
