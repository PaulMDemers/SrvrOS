#define _POSIX_C_SOURCE 200809L
#include <srvros/desk_preferences.h>
#include <srvros/desktop_scale.h>
#include <srvros/desktop_wallpaper.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
struct desk_preferences desk_preferences_default(void) {
    return (struct desk_preferences){.text_size=16,.clock_flags=DESK_CLOCK_24H|DESK_CLOCK_DATE,.pointer_speed=3,.pointer_acceleration=1,.tap_to_click=1,.two_finger_tap=1,.glass_level=1,.display_scale=1,.cursor_scale=DESK_CURSOR_SCALE_MIN,.slideshow_minutes=DESK_WALLPAPER_SLIDESHOW_DEFAULT};
}
int desk_preferences_valid(const struct desk_preferences *p) {
    return p && (p->text_size==16 || p->text_size==20) && p->utc_offset_minutes>=-720 &&
        p->utc_offset_minutes<=840 && p->utc_offset_minutes%15==0 &&
        !(p->clock_flags&~(DESK_CLOCK_24H|DESK_CLOCK_DATE)) && p->wallpaper<DESK_WALLPAPER_COUNT && p->pointer_speed>=1 && p->pointer_speed<=5 && p->pointer_acceleration<=1 && p->disable_while_typing<=1 && p->tap_to_click<=1 && p->two_finger_tap<=1 && p->theme_accent<=2 && p->glass_level<=2 && p->theme_style<=2 && desk_scale_valid(p->display_scale) &&
        ((!p->display_width && !p->display_height) || (p->display_width>=640 && p->display_width<=3840 && p->display_height>=480 && p->display_height<=2160)) &&
        p->cursor_icon<DESK_CURSOR_ICON_COUNT && p->cursor_scale>=DESK_CURSOR_SCALE_MIN && p->cursor_scale<=DESK_CURSOR_SCALE_MAX &&
        p->cursor_scale%DESK_CURSOR_SCALE_STEP==0 && p->wallpaper_layout<DESK_WALLPAPER_LAYOUT_COUNT &&
        (p->image_wallpaper<=DESK_WALLPAPER_GENERATED_COUNT || desk_wallpaper_is_custom(p->image_wallpaper)) &&
        p->wallpaper_mode<DESK_WALLPAPER_MODE_COUNT && p->daylight_wallpaper<=DESK_WALLPAPER_GENERATED_COUNT &&
        (p->wallpaper_mode!=DESK_WALLPAPER_DAYLIGHT || p->daylight_wallpaper) &&
        !(p->slideshow_mask & ~DESK_WALLPAPER_IMAGE_MASK) && desk_wallpaper_interval_valid(p->slideshow_minutes) &&
        (p->wallpaper_mode!=DESK_WALLPAPER_SLIDESHOW || desk_wallpaper_slideshow_ready(p->slideshow_mask));
}
int desk_preferences_merge(struct desk_preferences *d,const struct desk_preferences *s,unsigned mask) {
    if(!d || !s || !mask || (mask&~DESK_PREF_ALL)) return -1;
    struct desk_preferences p=*d;
    if(mask&DESK_PREF_TEXT) p.text_size=s->text_size;
    if(mask&DESK_PREF_OFFSET) p.utc_offset_minutes=s->utc_offset_minutes;
    if(mask&DESK_PREF_FORMAT) p.clock_flags=(p.clock_flags&~DESK_CLOCK_24H)|(s->clock_flags&DESK_CLOCK_24H);
    if(mask&DESK_PREF_DATE) p.clock_flags=(p.clock_flags&~DESK_CLOCK_DATE)|(s->clock_flags&DESK_CLOCK_DATE);
    if(mask&DESK_PREF_WALLPAPER) p.wallpaper=s->wallpaper;
    if(mask&DESK_PREF_IMAGE_WALLPAPER) p.image_wallpaper=s->image_wallpaper;
    if(mask&DESK_PREF_WALLPAPER_LAYOUT) p.wallpaper_layout=s->wallpaper_layout;
    if(mask&DESK_PREF_WALLPAPER_CYCLE) {
        p.wallpaper_mode=s->wallpaper_mode;p.slideshow_mask=s->slideshow_mask;
        p.slideshow_minutes=s->slideshow_minutes;p.daylight_wallpaper=s->daylight_wallpaper;
    }
    if(mask&DESK_PREF_POINTER_SPEED) p.pointer_speed=s->pointer_speed;
    if(mask&DESK_PREF_POINTER_ACCELERATION) p.pointer_acceleration=s->pointer_acceleration;
    if(mask&DESK_PREF_DISABLE_WHILE_TYPING) p.disable_while_typing=s->disable_while_typing;
    if(mask&DESK_PREF_TAP_CLICK) p.tap_to_click=s->tap_to_click;
    if(mask&DESK_PREF_TWO_FINGER_TAP) p.two_finger_tap=s->two_finger_tap;
    if(mask&DESK_PREF_ACCENT) p.theme_accent=s->theme_accent;
    if(mask&DESK_PREF_GLASS) p.glass_level=s->glass_level;
    if(mask&DESK_PREF_STYLE) p.theme_style=s->theme_style;
    if(mask&DESK_PREF_DISPLAY_SCALE) p.display_scale=s->display_scale;
    if(mask&DESK_PREF_DISPLAY_MODE) { p.display_width=s->display_width;p.display_height=s->display_height; }
    if(mask&DESK_PREF_CURSOR_ICON) p.cursor_icon=s->cursor_icon;
    if(mask&DESK_PREF_CURSOR_SCALE) p.cursor_scale=s->cursor_scale;
    if(!desk_preferences_valid(&p)) return -1;
    *d=p;return 0;
}
int desk_preferences_encode(const struct desk_preferences *p,char *out,size_t capacity) {
    if(!desk_preferences_valid(p) || !out || !capacity) return -1;
    unsigned version=p->wallpaper_layout!=DESK_WALLPAPER_FILL?10u:p->image_wallpaper?9u:8u;
    if(p->wallpaper_mode || p->slideshow_mask || p->slideshow_minutes!=DESK_WALLPAPER_SLIDESHOW_DEFAULT) version=11;
    if(p->daylight_wallpaper) version=12;
    int n=snprintf(out,capacity,"srvros-desktop-v%u\ntext_size=%u\nutc_offset_minutes=%d\nclock_flags=%u\nwallpaper=%u\npointer_speed=%u\npointer_acceleration=%u\ndisable_while_typing=%u\ntap_to_click=%u\ntwo_finger_tap=%u\ntheme_accent=%u\nglass_level=%u\ntheme_style=%u\ndisplay_scale=%u\ndisplay_width=%u\ndisplay_height=%u\ncursor_icon=%u\ncursor_scale=%u\n",
        version,p->text_size,p->utc_offset_minutes,p->clock_flags,p->wallpaper,p->pointer_speed,p->pointer_acceleration,p->disable_while_typing,p->tap_to_click,p->two_finger_tap,p->theme_accent,p->glass_level,p->theme_style,p->display_scale,p->display_width,p->display_height,p->cursor_icon,p->cursor_scale);
    if(n<0 || (size_t)n>=capacity) return -1;
    if(version>=9) {
        int extra=version>=10?snprintf(out+n,capacity-(size_t)n,"image_wallpaper=%u\nwallpaper_layout=%u\n",
            p->image_wallpaper,p->wallpaper_layout):snprintf(out+n,capacity-(size_t)n,"image_wallpaper=%u\n",p->image_wallpaper);
        if(extra<0 || (size_t)extra>=capacity-(size_t)n) return -1;
        n+=extra;
    }
    if(version>=11) {
        int extra=snprintf(out+n,capacity-(size_t)n,"wallpaper_mode=%u\nslideshow_mask=%u\nslideshow_minutes=%u\n",
            p->wallpaper_mode,p->slideshow_mask,p->slideshow_minutes);
        if(extra<0 || (size_t)extra>=capacity-(size_t)n) return -1;
        n+=extra;
    }
    if(version>=12) {
        int extra=snprintf(out+n,capacity-(size_t)n,"daylight_wallpaper=%u\n",p->daylight_wallpaper);
        if(extra<0 || (size_t)extra>=capacity-(size_t)n) return -1;
        n+=extra;
    }
    return n;
}
int desk_preferences_decode(struct desk_preferences *out,const void *data,size_t length) {
    static const char header[]="srvros-desktop-v";
    if(!out || !data || length<sizeof(header)+1 || length>512 || memcmp(data,header,sizeof(header)-1)) return -1;
    const char *text=data;size_t at=sizeof(header)-1;unsigned seen=0;
    int version=text[at++]-'0';
    if(version==1 && text[at]>='0' && text[at]<='2') version=10+text[at++]-'0';
    if(version<1 || version>12 || at==length || text[at++]!='\n') return -1;
    struct desk_preferences p=desk_preferences_default();
    while(at<length) {
        size_t begin=at;while(at<length && text[at]!='=') { if(text[at]=='\n' || !text[at]) return -1;at++; }
        size_t name=at-begin;if(at==length) return -1;at++;
        int negative=at<length && text[at]=='-';if(negative) at++;
        int number=0,digits=0;
        while(at<length && text[at]>='0' && text[at]<='9') {
            if(++digits>4) return -1;
            number=number*10+text[at++]-'0';
        }
        if(!digits || at==length || text[at++]!='\n') return -1;
        if(negative) number=-number;
        unsigned bit=0;
        if(name==9 && !memcmp(text+begin,"text_size",9)) { bit=1;p.text_size=number; }
        else if(name==18 && !memcmp(text+begin,"utc_offset_minutes",18)) { bit=2;p.utc_offset_minutes=number; }
        else if(name==11 && !memcmp(text+begin,"clock_flags",11)) { bit=4;p.clock_flags=number; }
        else if(name==9 && !memcmp(text+begin,"wallpaper",9)) { bit=8;p.wallpaper=number; }
        else if(version>=2 && name==13 && !memcmp(text+begin,"pointer_speed",13)) { bit=16;p.pointer_speed=number; }
        else if(version>=2 && name==20 && !memcmp(text+begin,"pointer_acceleration",20)) { bit=32;p.pointer_acceleration=number; }
        else if(version>=3 && name==20 && !memcmp(text+begin,"disable_while_typing",20)) { bit=64;p.disable_while_typing=number; }
        else if(version>=4 && name==12 && !memcmp(text+begin,"tap_to_click",12)) { bit=128;p.tap_to_click=number; }
        else if(version>=4 && name==14 && !memcmp(text+begin,"two_finger_tap",14)) { bit=256;p.two_finger_tap=number; }
        else if(version>=5 && name==12 && !memcmp(text+begin,"theme_accent",12)) { bit=512;p.theme_accent=number; }
        else if(version>=5 && name==11 && !memcmp(text+begin,"glass_level",11)) { bit=1024;p.glass_level=number; }
        else if(version>=6 && name==11 && !memcmp(text+begin,"theme_style",11)) { bit=2048;p.theme_style=number; }
        else if(version>=7 && name==13 && !memcmp(text+begin,"display_scale",13)) { bit=4096;p.display_scale=number; }
        else if(version>=7 && name==13 && !memcmp(text+begin,"display_width",13)) { bit=8192;p.display_width=number; }
        else if(version>=7 && name==14 && !memcmp(text+begin,"display_height",14)) { bit=16384;p.display_height=number; }
        else if(version>=8 && name==11 && !memcmp(text+begin,"cursor_icon",11)) { bit=32768;p.cursor_icon=number; }
        else if(version>=8 && name==12 && !memcmp(text+begin,"cursor_scale",12)) { bit=65536;p.cursor_scale=number; }
        else if(version>=9 && name==15 && !memcmp(text+begin,"image_wallpaper",15)) { bit=131072;p.image_wallpaper=number; }
        else if(version>=10 && name==16 && !memcmp(text+begin,"wallpaper_layout",16)) { bit=262144;p.wallpaper_layout=number; }
        else if(version>=11 && name==14 && !memcmp(text+begin,"wallpaper_mode",14)) { bit=524288;p.wallpaper_mode=number; }
        else if(version>=11 && name==14 && !memcmp(text+begin,"slideshow_mask",14)) { bit=1048576;p.slideshow_mask=number; }
        else if(version>=11 && name==17 && !memcmp(text+begin,"slideshow_minutes",17)) { bit=2097152;p.slideshow_minutes=number; }
        else if(version>=12 && name==18 && !memcmp(text+begin,"daylight_wallpaper",18)) { bit=4194304;p.daylight_wallpaper=number; }
        else return -1;
        if(seen&bit) return -1;
        seen|=bit;
    }
    static const unsigned required[]={15,63,127,511,2047,4095,32767,131071,262143,524287,4194303,8388607};
    if(seen!=required[version-1] || !desk_preferences_valid(&p)) return -1;
    *out=p;return 0;
}
int desk_clock_format(char *out,size_t capacity,long utc,const struct desk_preferences *p) {
    if(!out || !capacity || !desk_preferences_valid(p)) return -1;
    if(utc<0 || utc>253402300799L) { snprintf(out,capacity,"Clock unavailable");return -1; }
    time_t local=utc+(long)p->utc_offset_minutes*60;
    if(local<0 || local>253402300799L) { snprintf(out,capacity,"Clock unavailable");return -1; }
    struct tm t;if(!gmtime_r(&local,&t)) return -1;
    char zone[16],clock[24],date[32]="";
    int offset=p->utc_offset_minutes,magnitude=offset<0?-offset:offset;
    if(offset) snprintf(zone,sizeof(zone),"UTC%c%02d:%02d",offset<0?'-':'+',magnitude/60,magnitude%60);
    else strcpy(zone,"UTC");
    if(p->clock_flags&DESK_CLOCK_24H) snprintf(clock,sizeof(clock),"%02d:%02d",t.tm_hour,t.tm_min);
    else snprintf(clock,sizeof(clock),"%d:%02d %s",t.tm_hour%12?t.tm_hour%12:12,t.tm_min,t.tm_hour>=12?"PM":"AM");
    if(p->clock_flags&DESK_CLOCK_DATE) {
        static const char *days[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
        static const char *months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        snprintf(date,sizeof(date),"%s %s %d  ",days[t.tm_wday],months[t.tm_mon],t.tm_mday);
    }
    int n=snprintf(out,capacity,"%s%s %s",date,clock,zone);
    return n<0 || (size_t)n>=capacity?-1:n;
}
