#include <assert.h>
#include <srvros/desktop_wallpaper.h>
#include <srvros/pointer_config.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/deskd/preferences.h"
#include <srvros/profile_preferences.h>
static const char *expected_path=DESKTOP_PREFERENCES_PATH;
static unsigned starts;static int result,init_fail,start_fail;static struct desk_file_job *active;
int desk_file_job_init(struct desk_file_job *j) { *j=(struct desk_file_job){.pid=42};active=j;return init_fail?-1:0; }
int desk_file_job_start(struct desk_file_job *j,unsigned op,const char *path,const void *data,size_t length,unsigned flags,uint32_t crc) {
    assert(!j->busy && !strcmp(path,expected_path));if(start_fail) return -1;
    starts++;j->busy=1;j->request=(struct desk_file_request){.operation=op,.length=length,.flags=flags,.expected_crc=crc};
    if(length) memcpy(j->outgoing,data,length);
    return 0;
}
int desk_file_job_poll(struct desk_file_job *j) { if(result) j->busy=0;int r=result;result=0;return r; }
void desk_file_job_close(struct desk_file_job *j) { j->pid=0; }
int desk_file_job_retire(struct desk_file_job *j) { assert(!j->busy);j->pid=0;return 1; }
static void response(unsigned status,const char *data) {
    active->response=(struct desk_file_response){.status=status,.length=data?(unsigned)strlen(data):0};
    if(data) memcpy(active->incoming,data,strlen(data));
    active->response.crc=desk_file_crc(active->incoming,active->response.length);result=1;
}
static void model(void) {
    struct desk_preferences p=desk_preferences_default(),q;char data[512],text[64];
    int n=desk_preferences_encode(&p,data,sizeof(data));assert(n>0 && !desk_preferences_decode(&q,data,n) && !memcmp(&p,&q,sizeof(p)));
    assert(p.display_scale==1 && !p.display_width && !p.display_height);
    assert(p.cursor_icon==DESK_CURSOR_ARROW && p.cursor_scale==100);
    const char old[]="srvros-desktop-v1\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\n";
    assert(!desk_preferences_decode(&q,old,sizeof(old)-1) && q.pointer_speed==3 && q.pointer_acceleration==1);
    assert(!p.disable_while_typing && !q.disable_while_typing && !q.theme_style);
    assert(q.theme_accent==0 && q.glass_level==1 && q.theme_style==0);
    assert(q.display_scale==1 && !q.display_width && !q.display_height);
    assert(q.cursor_icon==DESK_CURSOR_ARROW && q.cursor_scale==100);
    const char v6[]="srvros-desktop-v6\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\npointer_speed=3\npointer_acceleration=1\ndisable_while_typing=0\ntap_to_click=1\ntwo_finger_tap=1\ntheme_accent=0\nglass_level=1\ntheme_style=0\n";
    assert(!desk_preferences_decode(&q,v6,sizeof(v6)-1) && q.display_scale==1 && !q.display_width && !q.display_height);
    struct desk_preferences display=q;display.display_scale=2;display.display_width=1920;display.display_height=1080;
    assert(!desk_preferences_merge(&q,&display,DESK_PREF_DISPLAY));
    int display_len=desk_preferences_encode(&q,data,sizeof(data));assert(display_len>0 && !desk_preferences_decode(&q,data,display_len) && q.display_scale==2 && q.display_width==1920 && q.display_height==1080);
    q.display_scale=150;
    display_len=desk_preferences_encode(&q,data,sizeof(data));
    assert(display_len>0 && !desk_preferences_decode(&q,data,display_len) && q.display_scale==150);
    q.display_scale=2;
    display.display_height=0;struct desk_preferences previous=q;
    assert(desk_preferences_merge(&q,&display,DESK_PREF_DISPLAY)<0 && !memcmp(&q,&previous,sizeof(q)));
    const char v4[]="srvros-desktop-v4\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\npointer_speed=3\npointer_acceleration=1\ndisable_while_typing=0\ntap_to_click=1\ntwo_finger_tap=1\n";
    assert(!desk_preferences_decode(&q,v4,sizeof(v4)-1) && q.theme_accent==0 && q.glass_level==1 && q.theme_style==0);
    const char v5[]="srvros-desktop-v5\ntext_size=20\nutc_offset_minutes=-720\nclock_flags=3\nwallpaper=2\npointer_speed=5\npointer_acceleration=1\ndisable_while_typing=1\ntap_to_click=1\ntwo_finger_tap=1\ntheme_accent=2\nglass_level=2\n";
    assert(!desk_preferences_decode(&q,v5,sizeof(v5)-1) && q.theme_accent==2 && q.glass_level==2 && q.theme_style==0);
    p.theme_accent=2;p.glass_level=2;p.theme_style=2;
    assert(!desk_preferences_merge(&q,&p,DESK_PREF_ACCENT|DESK_PREF_GLASS|DESK_PREF_STYLE));
    char appearance[512];int appearance_len=desk_preferences_encode(&q,appearance,sizeof(appearance));
    assert(appearance_len>0 && !desk_preferences_decode(&q,appearance,appearance_len) && q.theme_accent==2 && q.glass_level==2 && q.theme_style==2);
    struct desk_preferences before_style=q;p.theme_style=3;p.theme_accent=1;
    assert(desk_preferences_merge(&q,&p,DESK_PREF_STYLE|DESK_PREF_ACCENT)<0 && !memcmp(&q,&before_style,sizeof(q)));
    p.theme_style=1;assert(!desk_preferences_merge(&q,&p,DESK_PREF_STYLE) && q.theme_style==1 && q.theme_accent==2);
    char invalid[512];memcpy(invalid,appearance,appearance_len+1);
    char *style=strstr(invalid,"theme_style=2\n");assert(style);style[12]='3';
    before_style=q;assert(desk_preferences_decode(&q,invalid,appearance_len)<0 && !memcmp(&q,&before_style,sizeof(q)));
    assert(desk_preferences_decode(&q,appearance,appearance_len-14)<0);
    p.theme_accent=3;assert(desk_preferences_merge(&q,&p,DESK_PREF_ACCENT)<0 && q.theme_accent==2);
    p=desk_preferences_default();p.text_size=20;p.utc_offset_minutes=-720;p.wallpaper=2;p.pointer_speed=5;
    p.disable_while_typing=1;p.theme_accent=2;p.glass_level=2;p.theme_style=2;
    int max_len=desk_preferences_encode(&p,data,sizeof(data));assert(max_len>0 && max_len<512);
    assert(!desk_preferences_decode(&q,data,max_len) && !memcmp(&p,&q,sizeof(p)));
    p=desk_preferences_default();
    const char v2[]="srvros-desktop-v2\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\npointer_speed=5\npointer_acceleration=0\n";
    assert(!desk_preferences_decode(&q,v2,sizeof(v2)-1) && q.pointer_speed==5 && !q.pointer_acceleration && !q.disable_while_typing && !q.theme_style);
    assert(!desk_preferences_decode(&q,old,sizeof(old)-1));
    assert(q.tap_to_click && q.two_finger_tap);
    const char v3[]="srvros-desktop-v3\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\npointer_speed=3\npointer_acceleration=1\ndisable_while_typing=1\n";
    assert(!desk_preferences_decode(&q,v3,sizeof(v3)-1) && q.disable_while_typing && q.tap_to_click && q.two_finger_tap && !q.theme_style);
    assert(!desk_preferences_decode(&q,old,sizeof(old)-1));
    p.tap_to_click=0;assert(!desk_preferences_merge(&q,&p,DESK_PREF_TAP_CLICK) && !q.tap_to_click && q.two_finger_tap);
    p.two_finger_tap=0;assert(!desk_preferences_merge(&q,&p,DESK_PREF_TWO_FINGER_TAP) && !q.two_finger_tap);
    char tap_file[512];int tap_len=desk_preferences_encode(&q,tap_file,sizeof(tap_file));
    assert(tap_len>0 && !desk_preferences_decode(&q,tap_file,tap_len) && !q.tap_to_click && !q.two_finger_tap);
    p.tap_to_click=2;assert(!desk_preferences_valid(&p));p.tap_to_click=1;p.two_finger_tap=2;assert(!desk_preferences_valid(&p));
    p=desk_preferences_default();assert(!desk_preferences_decode(&q,old,sizeof(old)-1));
    struct desk_preferences saved=q;
    for(int i=0;i<n;i++) { assert(desk_preferences_decode(&q,data,i)<0);assert(!memcmp(&q,&saved,sizeof(q))); }
    assert(desk_preferences_encode(&p,data,8)<0);
    p.disable_while_typing=1;assert(!desk_preferences_merge(&q,&p,DESK_PREF_DISABLE_WHILE_TYPING) && q.disable_while_typing==1);
    char updated[512];int updated_length=desk_preferences_encode(&q,updated,sizeof(updated));
    assert(updated_length>0 && !desk_preferences_decode(&q,updated,updated_length) && q.disable_while_typing==1);
    p.disable_while_typing=2;assert(!desk_preferences_valid(&p) && desk_preferences_merge(&q,&p,DESK_PREF_DISABLE_WHILE_TYPING)<0);
    q=saved;p=desk_preferences_default();
    p.text_size=999;assert(!desk_preferences_valid(&p));assert(desk_preferences_merge(&q,&p,DESK_PREF_TEXT)<0 && !memcmp(&q,&saved,sizeof(q)));
    p=desk_preferences_default();p.utc_offset_minutes=-240;p.clock_flags=DESK_CLOCK_DATE;
    assert(desk_preferences_merge(&q,&p,DESK_PREF_OFFSET|DESK_PREF_FORMAT)==0 && q.utc_offset_minutes==-240 && q.clock_flags==DESK_CLOCK_DATE);
    p.clock_flags=DESK_CLOCK_24H;assert(!desk_preferences_merge(&q,&p,DESK_PREF_DATE) && q.clock_flags==0);
    assert(desk_clock_format(text,sizeof(text),1792326896,&q)>0 && !strcmp(text,"8:34 AM UTC-04:00"));
    q.clock_flags=DESK_CLOCK_DATE|DESK_CLOCK_24H;q.utc_offset_minutes=-720;
    assert(desk_clock_format(text,sizeof(text),1792281600,&q)>0 && !strcmp(text,"Sat Oct 17  12:00 UTC-12:00"));
    assert(desk_clock_format(text,sizeof(text),-1,&q)<0 && !strcmp(text,"Clock unavailable"));
    assert(desk_clock_format(text,4,1792326896,&q)<0);
    q.utc_offset_minutes=841;assert(!desk_preferences_valid(&q));q.utc_offset_minutes=14;assert(!desk_preferences_valid(&q));
    const char *bad[]={"srvros-desktop-v2\n","srvros-desktop-v1\ntext_size=16\ntext_size=20\n",
        "srvros-desktop-v1\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=0\nunknown=1\n",
        "srvros-desktop-v1\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\nwallpaper=3\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) assert(desk_preferences_decode(&q,bad[i],strlen(bad[i]))<0);
}
static void profile_tests(void) {
    const char *machine="/machine",*portable="/portable";
    const char json[]="{\"text_size\":20,\"wallpaper\":2,\"cursor_icon\":1,\"cursor_scale\":175,\"image_wallpaper\":100}";
    struct desktop_preferences_store s;struct desk_preferences disk=desk_preferences_default(),v;
    char encoded[512];
    const char *invalid[]={"{", "{\"text_size\":true}", "{\"text_size\":16,\"text_size\":20}",
        "{\"pointer_speed\":3}", "{\"wallpaper\":3}", "{\"text_size\":16,}", "{\"text_size\":016}",
        "{\"cursor_icon\":3}", "{\"cursor_scale\":151}", "{\"image_wallpaper\":108}",
        "{\"wallpaper_layout\":5}", "{\"wallpaper_layout\":1,\"wallpaper_layout\":2}",
        "{\"wallpaper_mode\":1,\"slideshow_mask\":1}","{\"slideshow_minutes\":2}","{\"slideshow_mask\":2048}",
        "{\"wallpaper_mode\":2}","{\"daylight_wallpaper\":4}"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
        v=desk_preferences_default();struct desk_preferences before=v;
        assert(srv_profile_preferences_decode(&v,invalid[i],strlen(invalid[i]))<0 && !memcmp(&v,&before,sizeof(v)));
    }
    assert(!srv_profile_preferences_decode(&v,json,strlen(json)) && v.text_size==20 && v.wallpaper==2);
    assert(srv_profile_preferences_encode(&v,encoded,sizeof(encoded))>0 && !strstr(encoded,"pointer"));
    v.image_wallpaper=100;
    int length=desk_preferences_encode(&v,encoded,sizeof(encoded));
    assert(length>0 && strstr(encoded,"srvros-desktop-v9") && strstr(encoded,"image_wallpaper=100"));
    assert(!desk_preferences_decode(&disk,encoded,length) && disk.image_wallpaper==100 && disk.wallpaper_layout==DESK_WALLPAPER_FILL);
    length=srv_profile_preferences_encode(&v,encoded,sizeof(encoded));
    assert(length>0 && !srv_profile_preferences_decode(&disk,encoded,length) && disk.image_wallpaper==100);
    for(unsigned layout=DESK_WALLPAPER_FIT;layout<DESK_WALLPAPER_LAYOUT_COUNT;layout++) {
        v.wallpaper_layout=layout;
        v.image_wallpaper=layout==DESK_WALLPAPER_CENTER?0:100;
        length=desk_preferences_encode(&v,encoded,sizeof(encoded));
        assert(length>0 && strstr(encoded,"srvros-desktop-v10\n"));
        assert(!desk_preferences_decode(&disk,encoded,length) && disk.wallpaper_layout==layout && disk.image_wallpaper==v.image_wallpaper);
        assert(desk_preferences_decode(&disk,encoded,length-1)<0);
        char *field=strstr(encoded,"wallpaper_layout=");assert(field);field[16]='5';
        assert(desk_preferences_decode(&disk,encoded,length)<0);
        length=srv_profile_preferences_encode(&v,encoded,sizeof(encoded));
        assert(length>0 && !srv_profile_preferences_decode(&disk,encoded,length) && disk.wallpaper_layout==layout);
    }
    assert(disk.wallpaper_mode==DESK_WALLPAPER_PICTURE && disk.slideshow_minutes==30 && !disk.slideshow_mask);
    v.wallpaper_mode=DESK_WALLPAPER_SLIDESHOW;v.slideshow_minutes=5;
    v.slideshow_mask=desk_wallpaper_image_bit(2)|desk_wallpaper_image_bit(107);
    assert(desk_wallpaper_slideshow_next(v.slideshow_mask,0)==2);
    assert(desk_wallpaper_slideshow_next(v.slideshow_mask,2)==107);
    assert(desk_wallpaper_slideshow_next(v.slideshow_mask,107)==2);
    length=desk_preferences_encode(&v,encoded,sizeof(encoded));
    assert(length>0 && strstr(encoded,"srvros-desktop-v11\n"));
    assert(!desk_preferences_decode(&disk,encoded,length) && !memcmp(&disk,&v,sizeof(v)));
    length=srv_profile_preferences_encode(&v,encoded,sizeof(encoded));
    assert(length>0 && !srv_profile_preferences_decode(&disk,encoded,length) && !memcmp(&disk,&v,sizeof(v)));
    v.wallpaper_mode=DESK_WALLPAPER_DAYLIGHT;v.daylight_wallpaper=3;
    length=desk_preferences_encode(&v,encoded,sizeof(encoded));
    assert(length>0 && strstr(encoded,"srvros-desktop-v12\n"));
    assert(!desk_preferences_decode(&disk,encoded,length) && !memcmp(&disk,&v,sizeof(v)));
    length=srv_profile_preferences_encode(&v,encoded,sizeof(encoded));
    assert(length>0 && !srv_profile_preferences_decode(&disk,encoded,length) && !memcmp(&disk,&v,sizeof(v)));
    disk=desk_preferences_default();
    expected_path=machine;desktop_preferences_init_profile(&s,machine,portable);
    v=desk_preferences_default();v.text_size=16;v.pointer_speed=5;
    assert(desktop_preferences_set(&s,&v,DESK_PREF_POINTER_SPEED,1)==1);
    disk.text_size=20;disk.wallpaper=1;disk.pointer_speed=2;
    assert(desk_preferences_encode(&disk,encoded,sizeof(encoded))>0);
    expected_path=portable;response(DESK_FILE_OK,encoded);assert(desktop_preferences_poll(&s,2)==1 && s.loading && s.job.busy);
    response(DESK_FILE_OK,json);assert(desktop_preferences_poll(&s,3)==1 && !s.loading);
    assert(s.value.pointer_speed==5 && s.value.text_size==20 && s.value.wallpaper==2 && s.value.image_wallpaper==100 &&
        s.value.cursor_icon==DESK_CURSOR_TRIANGLE && s.value.cursor_scale==175);
    expected_path=machine;desktop_preferences_poll(&s,31);assert(s.job.busy);
    assert(!desk_preferences_decode(&v,s.job.outgoing,s.job.request.length));
    assert(v.pointer_speed==5 && v.text_size==20 && v.wallpaper==1 && !v.image_wallpaper);
    response(DESK_FILE_OK,NULL);desktop_preferences_poll(&s,32);assert(!s.dirty);
    v=s.value;v.wallpaper=0;v.image_wallpaper=0;v.pointer_speed=4;v.cursor_icon=DESK_CURSOR_CROSSHAIR;v.cursor_scale=200;
    v.wallpaper_layout=DESK_WALLPAPER_TILE;
    assert(desktop_preferences_set(&s,&v,DESK_PREF_WALLPAPER|DESK_PREF_IMAGE_WALLPAPER|DESK_PREF_POINTER_SPEED|
        DESK_PREF_CURSOR|DESK_PREF_WALLPAPER_LAYOUT,40)==1);
    desktop_preferences_poll(&s,70);assert(s.job.busy);
    v=s.value;v.pointer_speed=3;desktop_preferences_set(&s,&v,DESK_PREF_POINTER_SPEED,71);
    response(DESK_FILE_OK,NULL);desktop_preferences_poll(&s,72);assert(s.dirty);
    desktop_preferences_poll(&s,101);assert(s.job.busy);
    expected_path=portable;response(DESK_FILE_OK,NULL);desktop_preferences_poll(&s,102);assert(s.job.busy);
    assert(!srv_profile_preferences_decode(&v,s.job.outgoing,s.job.request.length) && v.wallpaper==0 && !v.image_wallpaper &&
        v.cursor_icon==DESK_CURSOR_CROSSHAIR && v.cursor_scale==200 && v.wallpaper_layout==DESK_WALLPAPER_TILE);
    response(DESK_FILE_OK,NULL);desktop_preferences_poll(&s,103);assert(!s.dirty && s.status==DESK_PREF_SAVED);
    v=s.value;v.theme_style=2;desktop_preferences_set(&s,&v,DESK_PREF_STYLE,110);
    desktop_preferences_poll(&s,140);assert(s.job.busy);
    response(DESK_FILE_CHANGED,NULL);desktop_preferences_poll(&s,141);assert(!s.writable && s.status==DESK_PREF_CONFLICT);
    desktop_preferences_close(&s);
    expected_path=machine;desktop_preferences_init_profile(&s,machine,portable);
    expected_path=portable;response(DESK_FILE_NOT_FOUND,NULL);desktop_preferences_poll(&s,1);
    response(DESK_FILE_NOT_FOUND,NULL);desktop_preferences_poll(&s,2);assert(!s.writable && s.status==DESK_PREF_SESSION_ONLY);
    desktop_preferences_close(&s);
    /* A complete mask can be dirtied before either asynchronous read finishes. */
    expected_path=machine;desktop_preferences_init_profile(&s,machine,portable);
    v=desk_preferences_default();v.pointer_speed=5;v.text_size=20;
    assert(desktop_preferences_set(&s,&v,DESK_PREF_ALL,1)==1);
    expected_path=portable;response(DESK_FILE_NOT_FOUND,NULL);
    desktop_preferences_poll(&s,2);assert(s.loading && s.job.busy);
    response(DESK_FILE_OK,"{}");desktop_preferences_poll(&s,3);
    assert(!s.loading && s.writable && s.value.pointer_speed==5 && s.value.text_size==20);
    desktop_preferences_close(&s);expected_path=DESKTOP_PREFERENCES_PATH;
}
int main(void) {
    model();profile_tests();starts=0;static struct desktop_preferences_store s;
    desktop_preferences_init(&s);assert(s.loading && s.job.busy && starts==1);
    struct desk_preferences p=desk_preferences_default();p.text_size=20;
    assert(desktop_preferences_set(&s,&p,DESK_PREF_TEXT,10)==1);
    struct desk_preferences disk=desk_preferences_default();disk.wallpaper=2;disk.utc_offset_minutes=330;
    char data[512];assert(desk_preferences_encode(&disk,data,sizeof(data))>0);
    response(DESK_FILE_OK,data);assert(desktop_preferences_poll(&s,20)==1);
    assert(s.value.text_size==20 && s.value.wallpaper==2 && s.value.utc_offset_minutes==330 && !s.loading && s.writable && s.existing);
    assert(!desktop_preferences_poll(&s,39) && !s.job.busy);
    assert(!desktop_preferences_poll(&s,40) && s.job.busy && starts==2 && s.job.request.flags==DESK_FILE_EXPECT_EXISTING);
    assert(s.job.request.expected_crc==desk_file_crc(data,strlen(data)));
    p.wallpaper=1;assert(desktop_preferences_set(&s,&p,DESK_PREF_WALLPAPER,45)==1);
    response(DESK_FILE_OK,NULL);assert(desktop_preferences_poll(&s,50)==1 && s.dirty && s.status==DESK_PREF_SAVING);
    assert(!desktop_preferences_poll(&s,75) && s.job.busy && starts==3);
    response(DESK_FILE_OK,NULL);assert(desktop_preferences_poll(&s,80)==1 && !s.dirty && s.status==DESK_PREF_SAVED);
    assert(desktop_preferences_set(&s,&s.value,DESK_PREF_ALL,85)==0);
    desktop_preferences_close(&s);assert(!s.initialized);
    desktop_preferences_init(&s);
    desktop_preferences_pointer_defaults(&s,SRV_POINTER_AIR62_DEFAULTS);
    response(DESK_FILE_NOT_FOUND,NULL);assert(desktop_preferences_poll(&s,1)==1);
    assert(s.value.pointer_speed==4 && s.value.pointer_acceleration && s.value.disable_while_typing &&
           s.value.tap_to_click && s.value.two_finger_tap && !s.dirty);
    struct desk_preferences saved=desk_preferences_default();
    saved.pointer_speed=2;saved.tap_to_click=0;saved.two_finger_tap=0;
    char config[1024]={0};assert(desk_preferences_encode(&saved,config,sizeof(config))>0);
    desktop_preferences_init(&s);desktop_preferences_pointer_defaults(&s,SRV_POINTER_AIR62_DEFAULTS);
    response(DESK_FILE_OK,config);assert(desktop_preferences_poll(&s,1)==1);
    assert(s.value.pointer_speed==2 && !s.value.tap_to_click && !s.value.two_finger_tap);
    starts=0;desktop_preferences_init(&s);response(DESK_FILE_NOT_FOUND,NULL);assert(desktop_preferences_poll(&s,1)==1 && s.writable && !s.existing);
    assert(desktop_preferences_set(&s,&p,DESK_PREF_TEXT,2)==1);desktop_preferences_poll(&s,32);assert(s.job.busy && !s.job.request.flags);
    response(DESK_FILE_EXISTS,NULL);assert(desktop_preferences_poll(&s,33)==1 && !s.writable && s.status==DESK_PREF_CONFLICT);
    p.text_size=16;desktop_preferences_set(&s,&p,DESK_PREF_TEXT,34);desktop_preferences_poll(&s,1000);assert(starts==2);
    desktop_preferences_init(&s);response(DESK_FILE_OK,"bad config");assert(desktop_preferences_poll(&s,1)==1 && !s.writable && s.status==DESK_PREF_SESSION_ONLY);
    p.text_size=20;desktop_preferences_set(&s,&p,DESK_PREF_TEXT,2);unsigned before=starts;desktop_preferences_poll(&s,1000);assert(starts==before);
    desktop_preferences_init(&s);response(DESK_FILE_IO,NULL);assert(desktop_preferences_poll(&s,1)==1 && !s.writable);
    init_fail=1;desktop_preferences_init(&s);assert(!s.initialized && !s.loading && s.status==DESK_PREF_SESSION_ONLY);init_fail=0;
    expected_path=DESKTOP_WORKSPACE_PREFERENCES_PATH;
    desktop_preferences_init_path(&s,expected_path);response(DESK_FILE_NOT_FOUND,NULL);desktop_preferences_poll(&s,1);
    p=desk_preferences_default();p.pointer_speed=5;p.pointer_acceleration=0;
    assert(desktop_preferences_set(&s,&p,DESK_PREF_POINTER,2)==1);desktop_preferences_poll(&s,32);
    assert(s.job.busy && strstr((char *)s.job.outgoing,"pointer_speed=5\n") && strstr((char *)s.job.outgoing,"pointer_acceleration=0\n"));
    response(DESK_FILE_OK,NULL);desktop_preferences_poll(&s,33);assert(!s.dirty && s.status==DESK_PREF_SAVED);
    p.pointer_speed=0;assert(desktop_preferences_set(&s,&p,DESK_PREF_POINTER_SPEED,34)==-1 && s.value.pointer_speed==5);
    desktop_preferences_close(&s);
    puts("preferences: PASS strict config, offset/date formatting, delayed load merge, debounce, in-flight edits, verified save state and conflict/failure retention");
}
