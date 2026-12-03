#ifndef SRVROS_PROFILE_PREFERENCES_H
#define SRVROS_PROFILE_PREFERENCES_H
#include <srvros/desk_preferences.h>
#include <srvros/desktop_wallpaper.h>
#include <stdio.h>
#include <string.h>

#define SRV_PROFILE_PREF_MASK (DESK_PREF_TEXT|DESK_PREF_FORMAT|DESK_PREF_DATE|DESK_PREF_WALLPAPER|DESK_PREF_ACCENT|DESK_PREF_GLASS|DESK_PREF_STYLE|DESK_PREF_CURSOR|DESK_PREF_IMAGE_WALLPAPER|DESK_PREF_WALLPAPER_LAYOUT|DESK_PREF_WALLPAPER_CYCLE)
#define SRV_PROFILE_LOCAL_MASK (DESK_PREF_ALL & ~SRV_PROFILE_PREF_MASK)

/* Call after decoding the flat object. An omitted field leaves the account's
 * existing value in place when applying an imported settings projection. */
static inline unsigned srv_profile_preferences_supplied(const void *data,size_t length) {
    static const struct { const char *key;unsigned mask; } keys[]={
        {"\"text_size\"",DESK_PREF_TEXT},{"\"clock_flags\"",DESK_PREF_FORMAT|DESK_PREF_DATE},
        {"\"wallpaper\"",DESK_PREF_WALLPAPER},{"\"theme_accent\"",DESK_PREF_ACCENT},
        {"\"glass_level\"",DESK_PREF_GLASS},{"\"theme_style\"",DESK_PREF_STYLE},
        {"\"cursor_icon\"",DESK_PREF_CURSOR},{"\"cursor_scale\"",DESK_PREF_CURSOR},
        {"\"image_wallpaper\"",DESK_PREF_IMAGE_WALLPAPER},{"\"wallpaper_layout\"",DESK_PREF_WALLPAPER_LAYOUT},
        {"\"wallpaper_mode\"",DESK_PREF_WALLPAPER_CYCLE},{"\"slideshow_mask\"",DESK_PREF_WALLPAPER_CYCLE},
        {"\"slideshow_minutes\"",DESK_PREF_WALLPAPER_CYCLE},{"\"daylight_wallpaper\"",DESK_PREF_WALLPAPER_CYCLE},
    };
    char object[4097];unsigned mask=0;
    if(length>=sizeof(object))return 0;
    memcpy(object,data,length);object[length]=0;
    for(unsigned i=0;i<sizeof(keys)/sizeof(*keys);i++)if(strstr(object,keys[i].key))mask|=keys[i].mask;
    return mask;
}

/* Strict flat JSON object of portable integer fields. Missing keys use
 * defaults. Decode is transactional and never modifies the destination on error. */
static inline int srv_profile_preferences_decode(struct desk_preferences *out,const void *bytes,size_t length) {
    const unsigned char *s=bytes;size_t i=0;unsigned seen=0;
    struct desk_preferences v=desk_preferences_default();
    if(!out || !s || length>4096) return -1;
#define PROFILE_WS() do { while(i<length && (s[i]==' ' || s[i]=='\n' || s[i]=='\r' || s[i]=='\t')) i++; } while(0)
    PROFILE_WS();if(i==length || s[i++]!='{') return -1;PROFILE_WS();
    if(i<length && s[i]=='}') i++;
    else for(;;) {
        size_t start;unsigned bit=0,n=0;
        if(i==length || s[i++]!='"') return -1;
        start=i;while(i<length && s[i]>='a' && s[i]<='z') i++;
        /* Keys contain underscores too; no escaping is accepted. */
        while(i<length && (s[i]=='_' || (s[i]>='a' && s[i]<='z'))) i++;
        size_t keylen=i-start;
        if(i==length || s[i++]!='"') return -1;
#define PROFILE_KEY(name,b) if(keylen==sizeof(name)-1 && !memcmp(s+start,name,sizeof(name)-1)) bit=b
        PROFILE_KEY("text_size",1);else PROFILE_KEY("clock_flags",2);else PROFILE_KEY("wallpaper",4);
        else PROFILE_KEY("theme_accent",8);else PROFILE_KEY("glass_level",16);else PROFILE_KEY("theme_style",32);
        else PROFILE_KEY("cursor_icon",64);else PROFILE_KEY("cursor_scale",128);
        else PROFILE_KEY("image_wallpaper",256);else PROFILE_KEY("wallpaper_layout",512);
        else PROFILE_KEY("wallpaper_mode",1024);else PROFILE_KEY("slideshow_mask",2048);
        else PROFILE_KEY("slideshow_minutes",4096);
        else PROFILE_KEY("daylight_wallpaper",8192);
#undef PROFILE_KEY
        if(!bit || (seen&bit)) return -1;seen|=bit;
        PROFILE_WS();if(i==length || s[i++]!=':') return -1;PROFILE_WS();
        if(i==length || s[i]<'0' || s[i]>'9') return -1;
        if(s[i]=='0' && i+1<length && s[i+1]>='0' && s[i+1]<='9') return -1;
        do { if(n>1000) return -1;n=n*10+(unsigned)(s[i++]-'0'); } while(i<length && s[i]>='0' && s[i]<='9');
        switch(bit) {case 1:v.text_size=n;break;case 2:v.clock_flags=n;break;case 4:v.wallpaper=n;break;
            case 8:v.theme_accent=n;break;case 16:v.glass_level=n;break;case 32:v.theme_style=n;break;
            case 64:v.cursor_icon=n;break;case 128:v.cursor_scale=n;break;case 256:v.image_wallpaper=n;break;
            case 512:v.wallpaper_layout=n;break;case 1024:v.wallpaper_mode=n;break;
            case 2048:v.slideshow_mask=n;break;case 4096:v.slideshow_minutes=n;break;
            case 8192:v.daylight_wallpaper=n;break;}
        PROFILE_WS();if(i==length) return -1;
        if(s[i]=='}') { i++;break; }
        if(s[i++]!=',') return -1;PROFILE_WS();
    }
    PROFILE_WS();if(i!=length || !desk_preferences_valid(&v)) return -1;
    *out=v;return 0;
#undef PROFILE_WS
}
static inline int srv_profile_preferences_encode(const struct desk_preferences *p,char *out,size_t capacity) {
    if(!p || !out || !desk_preferences_valid(p)) return -1;
    int n=snprintf(out,capacity,"{\"clock_flags\":%u,\"cursor_icon\":%u,\"cursor_scale\":%u,\"glass_level\":%u,\"text_size\":%u,\"theme_accent\":%u,\"theme_style\":%u,\"wallpaper\":%u",
        p->clock_flags,p->cursor_icon,p->cursor_scale,p->glass_level,p->text_size,p->theme_accent,p->theme_style,p->wallpaper);
    if(n<0 || (size_t)n>=capacity) return -1;
    if(p->image_wallpaper) {
        int image=snprintf(out+n,capacity-(size_t)n,",\"image_wallpaper\":%u",p->image_wallpaper);
        if(image<0 || (size_t)image>=capacity-(size_t)n) return -1;
        n+=image;
    }
    if(p->wallpaper_layout) {
        int layout=snprintf(out+n,capacity-(size_t)n,",\"wallpaper_layout\":%u",p->wallpaper_layout);
        if(layout<0 || (size_t)layout>=capacity-(size_t)n) return -1;
        n+=layout;
    }
    if(p->wallpaper_mode || p->slideshow_mask || p->slideshow_minutes!=DESK_WALLPAPER_SLIDESHOW_DEFAULT) {
        int cycle=snprintf(out+n,capacity-(size_t)n,",\"wallpaper_mode\":%u,\"slideshow_mask\":%u,\"slideshow_minutes\":%u",
            p->wallpaper_mode,p->slideshow_mask,p->slideshow_minutes);
        if(cycle<0 || (size_t)cycle>=capacity-(size_t)n) return -1;
        n+=cycle;
    }
    if(p->daylight_wallpaper) {
        int daylight=snprintf(out+n,capacity-(size_t)n,",\"daylight_wallpaper\":%u",p->daylight_wallpaper);
        if(daylight<0 || (size_t)daylight>=capacity-(size_t)n) return -1;
        n+=daylight;
    }
    int tail=snprintf(out+n,capacity-(size_t)n,"}\n");
    return tail<0 || (size_t)tail>=capacity-(size_t)n?-1:n+tail;
}
#endif
