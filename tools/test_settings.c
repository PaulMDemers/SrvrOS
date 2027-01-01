#define _XOPEN_SOURCE 700
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/apps/desktools/settings.c"
static int brightness_send_fail;static uint64_t ticks=10;static struct desk_packet brightness_sent;
long srv_ticks(void) { return ticks; }
struct desk_packet desk_packet_new(uint32_t type) { return (struct desk_packet){.window=DESK_DEFAULT_WINDOW,.type=type}; }
int desk_send(uint64_t target,const struct desk_packet *p) { (void)target;brightness_sent=*p;return brightness_send_fail?-1:0; }
void srv_puts(const char *text) { (void)text; }
static unsigned mask,sends;static struct desk_preferences requested;static int fail;
int desk_app_preferences(struct desk_app *app,const struct desk_preferences *p,unsigned fields) {
    (void)app;if(fail) return -1;requested=*p;mask=fields;sends++;return 0;
}
void tool_status(struct tool *t,const char *text) { snprintf(t->status,sizeof(t->status),"%s",text);t->window.dirty=1; }
void tool_layout(struct tool *t) { tool_settings_layout(t);desk_ui_layout_changed(&t->ui);t->window.dirty=1; }
void tool_picker_open(struct tool *t,int mode) { (void)t;assert(mode==DESK_PICKER_OPEN); }
void desk_image_job_init(struct desk_image_job *job) { *job=(struct desk_image_job){0}; }
void desk_image_job_cancel(struct desk_image_job *job) { job->busy=0; }
void desk_image_job_close(struct desk_image_job *job) { (void)job; }
int desk_image_job_poll(struct desk_image_job *job,uint64_t now) { (void)job;(void)now;return 0; }
int desk_image_job_start_operation(struct desk_image_job *job,const char *path,uint64_t now,
                                   enum desk_image_operation operation) {
    (void)job;(void)path;(void)now;(void)operation;return -1;
}
uint32_t *desk_image_job_take(struct desk_image_job *job) { (void)job;return NULL; }
void desk_image_pixels_release(uint32_t *pixels,uint32_t width,uint32_t height) { (void)pixels;(void)width;(void)height; }
static unsigned launches;
void tool_launch(struct tool *t,int application,const char *path) {
    (void)t;assert(application==DESK_APP_SETTINGS && !strcmp(path,"--wifi"));launches++;
}
static struct tool t;
int main(void) {
    /* Large document text must not make a 28px toolbar label disappear. */
    struct desk_app themed={0};themed.preferences_valid=1;
    themed.preferences=desk_preferences_default();themed.preferences.text_size=20;themed.preferences.theme_accent=2;
    struct desk_theme appearance_theme=desk_app_theme(&themed);
    assert(appearance_theme.body==&desk_font_16 && appearance_theme.accent==0x16776e);
    uint32_t with_label[140*28]={0},without_label[140*28]={0};struct desk_canvas labeled,empty;
    assert(!desk_canvas_init(&labeled,with_label,140,28,140));assert(!desk_canvas_init(&empty,without_label,140,28,140));
    struct desk_button toolbar={0};desk_button_configure(&toolbar,(struct desk_rect){0,0,140,28},1);
    desk_button_draw(&labeled,&toolbar,"Text size",&appearance_theme);
    desk_button_draw(&empty,&toolbar,"",&appearance_theme);
    int ink=0;for(int i=0;i<140*28;i++) if(with_label[i]!=without_label[i]) ink++;
    assert(ink>20);
    t.window.width=560;t.window.height=480;t.body_size=16;
    desk_ui_init(&t.ui);assert(!desk_text_buffer_init(&t.name_text,t.name_store[0],t.name_store[1],128));
    desk_edit_init(&t.name,&t.name_text,0);tool_settings_init(&t);tool_layout(&t);
    assert(t.settings_page==SETTINGS_APPEARANCE && t.ui.count==8);
    for(unsigned i=0;i<3;i++) {
        assert(t.appearance_tabs[i].frame.x==110 && t.appearance_tabs[i].enabled);
        assert(t.appearance_tabs[i].frame.y==106+(int)i*48);
    }
    select_page(&t,SETTINGS_DEVICES);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WIFI,DESK_WIDGET_ACTIVATED});
    assert(launches==1);
    for(unsigned id=SETTINGS_DISPLAY_MODE;id<=SETTINGS_DISPLAY_REVERT;id++) {
        int found=0;for(unsigned i=0;i<t.ui.count;i++) if(t.ui.controls[i].id==id) found++;
        assert(found==1);
    }
    select_page(&t,SETTINGS_GENERAL);
    assert(t.checks[0].checked && !t.checks[1].checked && t.checks[2].checked && t.checks[3].checked);
    assert(!strcmp(t.name_text.data,"+00:00"));
    tool_settings_action(&t,(struct desk_action){2,DESK_WIDGET_ACTIVATED});
    assert(sends==1 && mask==DESK_PREF_TEXT && requested.text_size==20 && t.body_size==20 && t.checks[1].checked && !t.checks[0].checked);
    t.checks[2].checked=0;tool_settings_action(&t,(struct desk_action){3,DESK_WIDGET_ACTIVATED});
    assert(mask==DESK_PREF_FORMAT && !(requested.clock_flags&DESK_CLOCK_24H));
    desk_text_buffer_set(&t.name_text,"-04:00",6);tool_settings_action(&t,(struct desk_action){TOOL_NAME,DESK_EDIT_SUBMIT});
    assert(mask==DESK_PREF_OFFSET && requested.utc_offset_minutes==-240);
    unsigned before=sends;desk_text_buffer_set(&t.name_text,"+14:15",6);tool_settings_action(&t,(struct desk_action){8,DESK_WIDGET_ACTIVATED});
    assert(sends==before && strstr(t.status,"15-minute"));
    desk_text_buffer_set(&t.name_text,"04:00",5);tool_settings_action(&t,(struct desk_action){8,DESK_WIDGET_ACTIVATED});assert(sends==before);
    struct desk_packet p={.value=DESK_PREF_SAVED};memcpy(p.text,&t.preferences,sizeof(t.preferences));
    tool_settings_receive(&t,&p);assert(!strcmp(t.name_text.data,"04:00")); /* Save acknowledgement preserves a draft. */
    struct desk_rect date=t.checks[3].button.frame;
    struct desk_widget_event press={.type=DESK_WIDGET_POINTER,.x=date.x+30,.y=date.y+10,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,press,0);assert(t.checks[3].button.armed);
    tool_settings_receive(&t,&p);assert(t.checks[3].button.armed && t.ui.capture>=0);
    press.down=press.pressed=0;assert(desk_ui_pointer(&t.ui,press,0).flags&DESK_WIDGET_ACTIVATED);

    struct desk_preferences changed=t.preferences;changed.utc_offset_minutes=330;memcpy(p.text,&changed,sizeof(changed));
    tool_settings_receive(&t,&p);assert(!strcmp(t.name_text.data,"+05:30"));
    fail=1;tool_settings_action(&t,(struct desk_action){1,DESK_WIDGET_ACTIVATED});assert(sends==before && t.preferences.text_size==20);fail=0;
    select_page(&t,SETTINGS_APPEARANCE);
    tool_settings_action(&t,(struct desk_action){SETTINGS_ACCENT_TEAL,DESK_WIDGET_ACTIVATED});
    assert(mask==DESK_PREF_ACCENT && requested.theme_accent==2 && t.appearance_pending && t.preferences.theme_accent==0);
    struct desk_preferences appearance=t.preferences;appearance.theme_accent=2;memcpy(p.text,&appearance,sizeof(appearance));
    tool_settings_receive(&t,&p);assert(!t.appearance_pending && t.preferences.theme_accent==2 && desk_tabs_selected(&t.appearance_tabs[1])==SETTINGS_ACCENT_TEAL);
    tool_settings_action(&t,(struct desk_action){SETTINGS_GLASS_CLEAR,DESK_WIDGET_ACTIVATED});
    assert(t.appearance_pending && t.preferences.glass_level==1);
    ticks+=501;tool_settings_tick(&t);assert(!t.appearance_pending && strstr(t.status,"not confirmed"));
    tool_settings_action(&t,(struct desk_action){SETTINGS_STYLE_AERO,DESK_WIDGET_ACTIVATED});
    assert(mask==DESK_PREF_STYLE && requested.theme_style==DESK_THEME_AERO && t.appearance_pending && t.preferences.theme_style==DESK_THEME_SILVER);
    appearance=t.preferences;appearance.theme_style=DESK_THEME_AQUA;memcpy(p.text,&appearance,sizeof(appearance));
    tool_settings_receive(&t,&p);assert(t.appearance_pending && desk_tabs_selected(&t.appearance_tabs[0])==SETTINGS_STYLE_AQUA);
    appearance.theme_style=DESK_THEME_AERO;memcpy(p.text,&appearance,sizeof(appearance));
    tool_settings_receive(&t,&p);assert(!t.appearance_pending && desk_tabs_selected(&t.appearance_tabs[0])==SETTINGS_STYLE_AERO);
    t.window.width=280;t.window.height=240;tool_layout(&t);
    for(unsigned i=0;i<t.settings_tabs.count;i++)
        assert(desk_text_width(&desk_font_16,t.settings_tabs.items[i].label)<=desk_tabs_item_rect(&t.settings_tabs,i).w-16);
    assert(!t.settings_scroll.offset && t.appearance_tabs[0].enabled);
    assert(t.appearance_tabs[0].frame.x==16 && t.appearance_tabs[0].frame.w==232);
    struct desk_rect aqua=desk_tabs_item_rect(&t.appearance_tabs[0],2);
    struct desk_widget_event style_press={.type=DESK_WIDGET_POINTER,.x=aqua.x+10,.y=aqua.y+10,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,style_press,0);style_press.down=style_press.pressed=0;
    struct desk_action chosen=desk_ui_pointer(&t.ui,style_press,0);
    assert(chosen.id==SETTINGS_STYLE_ROW && (chosen.flags&DESK_WIDGET_CHANGED));
    tool_settings_action(&t,chosen);assert(mask==DESK_PREF_STYLE && requested.theme_style==DESK_THEME_AQUA);
    desk_ui_focus(&t.ui,SETTINGS_STYLE_ROW);
    struct srv_key_event space={.usage=SRV_KEY_SPACE,.flags=SRV_KEY_DOWN_EVENT};
    struct srv_key_event home={.usage=SRV_KEY_HOME,.flags=SRV_KEY_DOWN_EVENT};
    chosen=desk_ui_key(&t.ui,&home);assert(chosen.id==SETTINGS_STYLE_ROW && (chosen.flags&DESK_WIDGET_CHANGED));
    tool_settings_action(&t,chosen);assert(requested.theme_style==DESK_THEME_SILVER);
    tool_settings_scroll(&t,appearance_metrics(&t).preview);
    static uint32_t top_pixels[280*240];struct desk_canvas top_canvas;
    assert(!desk_canvas_init(&top_canvas,top_pixels,280,240,280));tool_settings_draw(&t,&top_canvas);
    struct desk_theme preview;
    assert(!desk_theme_configure_style(&preview,appearance.theme_style,appearance.theme_accent,appearance.glass_level,16));
    assert(top_pixels[(64+49+10)*280+24+10+10]==preview.accent);
    tool_settings_scroll(&t,-1000);
    /* Arrow keys on the tab strip select Wallpaper and preserve the active page on resize. */
    desk_ui_focus(&t.ui,SETTINGS_TABS);
    struct srv_key_event right={.usage=SRV_KEY_RIGHT,.flags=SRV_KEY_DOWN_EVENT};
    chosen=desk_ui_key(&t.ui,&right);
    assert(chosen.id==SETTINGS_TABS && (chosen.flags&DESK_WIDGET_CHANGED));
    tool_settings_action(&t,chosen);
    assert(t.settings_page==SETTINGS_WALLPAPER && t.ui.count==6+SETTINGS_WALLPAPER_COUNT+DESK_WALLPAPER_CUSTOM_COUNT);
    desk_tabs_init(&t.settings_tabs);tool_layout(&t);
    assert(desk_tabs_selected(&t.settings_tabs)==SETTINGS_WALLPAPER+1);
    assert(!strcmp(t.wallpaper_layout_label,"Fill…"));
    desk_ui_focus(&t.ui,SETTINGS_WALLPAPER_LAYOUT);
    chosen=desk_ui_key(&t.ui,&space);tool_settings_action(&t,chosen);
    assert(t.context.opened && t.context.count==DESK_WALLPAPER_LAYOUT_COUNT && t.context.selected==DESK_WALLPAPER_FILL);
    assert(t.context.items[DESK_WALLPAPER_FILL].flags & DESK_MENU_CHECKED);
    struct srv_key_event end={.usage=SRV_KEY_END,.flags=SRV_KEY_DOWN_EVENT};
    (void)desk_popup_key(&t.context,&end);
    struct desk_menu_result layout=desk_popup_key(&t.context,&space);
    assert(layout.action==SETTINGS_WALLPAPER_LAYOUT_FIRST+DESK_WALLPAPER_TILE && !t.context.opened);
    tool_settings_action(&t,(struct desk_action){layout.action,DESK_WIDGET_ACTIVATED});
    assert(mask==DESK_PREF_WALLPAPER_LAYOUT && requested.wallpaper_layout==DESK_WALLPAPER_TILE);
    assert(!strcmp(t.wallpaper_layout_label,"Tile…"));
    struct desk_preferences restored_layout=t.preferences;restored_layout.wallpaper_layout=DESK_WALLPAPER_STRETCH;
    memcpy(p.text,&restored_layout,sizeof(restored_layout));tool_settings_receive(&t,&p);
    assert(!strcmp(t.wallpaper_layout_label,"Stretch…"));
    assert(desk_text_width(&desk_font_16,t.wallpaper_layout_label)<t.wallpaper_layout_picker.frame.w-12);
    tool_settings_scroll(&t,40);
    const struct desk_rect sand=t.wallpapers[DESK_WALLPAPER_SAND].frame;
    struct desk_widget_event tile={.type=DESK_WIDGET_POINTER,.x=sand.x+16,.y=sand.y+18,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,tile,0);tile.down=tile.pressed=0;
    chosen=desk_ui_pointer(&t.ui,tile,0);
    assert(chosen.id==SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_SAND && (chosen.flags&DESK_WIDGET_ACTIVATED));
    tool_settings_action(&t,chosen);
    assert(mask==(DESK_PREF_WALLPAPER|DESK_PREF_IMAGE_WALLPAPER) && requested.wallpaper==DESK_WALLPAPER_SAND);
    memset(top_pixels,0,sizeof(top_pixels));
    tool_settings_draw(&t,&top_canvas);
    assert(top_pixels[(sand.y+6)*280+sand.x+7]==desk_wallpaper_preset(DESK_WALLPAPER_SAND)->top);

    struct desk_rect thumb=desk_scrollbar_geometry(&t.settings_scroll).thumb;
    struct desk_widget_event e={.type=DESK_WIDGET_POINTER,.x=thumb.x+2,.y=thumb.y+2,.down=1,.pressed=1};
    assert(tool_settings_pointer(&t,e) && t.settings_capture && t.settings_scroll.dragging);
    tool_settings_pointer(&t,(struct desk_widget_event){.type=DESK_WIDGET_CANCEL});assert(!t.settings_capture && !t.settings_scroll.dragging);
    tool_settings_scroll(&t,wallpaper_card_height(&t)+WALLPAPER_GAP);
    assert(t.wallpapers[DESK_WALLPAPER_SLATE].enabled);
    desk_ui_focus(&t.ui,SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_SLATE);
    chosen=desk_ui_key(&t.ui,&space);tool_settings_action(&t,chosen);
    assert(requested.wallpaper==DESK_WALLPAPER_SLATE);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_COUNT,DESK_WIDGET_ACTIVATED});
    assert(mask==DESK_PREF_IMAGE_WALLPAPER && requested.image_wallpaper==1);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_SLATE,DESK_WIDGET_ACTIVATED});
    assert(requested.wallpaper==DESK_WALLPAPER_SLATE && !requested.image_wallpaper);
    int gallery_offset=t.settings_scroll.offset;
    select_page(&t,SETTINGS_APPEARANCE);
    assert(t.settings_scroll.offset==0);
    select_page(&t,SETTINGS_WALLPAPER);
    assert(t.settings_scroll.offset==gallery_offset);

    static uint32_t pixels[280*240];struct desk_canvas c;assert(!desk_canvas_init(&c,pixels,280,240,280));
    struct desk_rect clip={20,70,180,90};desk_clip(&c,clip);tool_settings_draw(&t,&c);assert(!memcmp(&clip,&c.clip,sizeof(clip)));
    for(int y=0;y<240;y++) for(int x=0;x<280;x++) if(x<20 || x>=200 || y<70 || y>=160) assert(!pixels[y*280+x]);
    assert(!t.wallpaper_remove[0].enabled && !t.wallpaper_remove[0].frame.w);
    select_page(&t,SETTINGS_DEVICES);
    int original=desk_scrollbar_limit(&t.settings_scroll);
    t.device_sensors=1;tool_layout(&t);
    assert(desk_scrollbar_limit(&t.settings_scroll)==original+176);
    strcpy(t.sensor_values[7],"L 2162.0 / R 1991.0 RPM");
    tool_settings_scroll(&t,10000);
    assert(t.settings_scroll.offset==original+176);
    tool_settings_draw(&t,&c);assert(!memcmp(&clip,&c.clip,sizeof(clip)));
    for(int y=0;y<240;y++) for(int x=0;x<280;x++) if(x<20 || x>=200 || y<70 || y>=160) assert(!pixels[y*280+x]);
    tool_settings_scroll(&t,-10000);t.device_sensors=0;select_page(&t,SETTINGS_WALLPAPER);
    static uint32_t sample=0xff334455;
    t.wallpaper_images[SETTINGS_WALLPAPER_BUILTINS]=(struct wallpaper_thumbnail){&sample,1,1,{21,300,80,12}};
    tool_layout(&t);tool_settings_scroll(&t,10000);
    struct desk_rect remove=t.wallpaper_remove[0].frame;
    assert(t.wallpaper_remove[0].enabled && visible(&t,remove.y,remove.h));
    desk_ui_focus(&t.ui,SETTINGS_WALLPAPER_REMOVE_FIRST);
    chosen=desk_ui_key(&t.ui,&space);tool_settings_action(&t,chosen);
    assert(brightness_sent.type==DESK_WALLPAPER_REMOVE && brightness_sent.value==DESK_WALLPAPER_CUSTOM_FIRST);
    struct desk_wallpaper_file displayed;memcpy(&displayed,brightness_sent.text,sizeof(displayed));
    assert(displayed.inode==21 && displayed.size==300 && !t.wallpaper_remove[0].enabled);
    struct desk_packet removal={.serial=brightness_sent.serial,.value=DESK_WALLPAPER_SAVE_FAILED};
    tool_settings_wallpaper_result(&t,&removal);
    assert(gallery_has(&t,SETTINGS_WALLPAPER_BUILTINS) && t.wallpaper_remove[0].enabled);
    removal.serial=0;removal.width=1;removal.value=DESK_WALLPAPER_REMOVED;
    tool_settings_wallpaper_result(&t,&removal);
    assert(!gallery_has(&t,SETTINGS_WALLPAPER_BUILTINS) && !t.wallpaper_remove[0].frame.w);
    t.window.width=560;t.window.height=440;tool_layout(&t);tool_settings_scroll(&t,-10000);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_MODE,DESK_WIDGET_ACTIVATED});
    assert(t.context.opened && t.context.count==DESK_WALLPAPER_MODE_COUNT);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_MODE_FIRST+DESK_WALLPAPER_SLIDESHOW,DESK_WIDGET_ACTIVATED});
    assert(t.wallpaper_editor==DESK_WALLPAPER_SLIDESHOW && !t.slideshow_toggle.enabled);
    for(unsigned i=0;i<2;i++)
        tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_COUNT+i,DESK_WIDGET_ACTIVATED});
    assert(t.preferences.slideshow_mask==3 && t.slideshow_toggle.enabled);
    tool_settings_action(&t,(struct desk_action){SETTINGS_SLIDESHOW_INTERVAL_FIRST,DESK_WIDGET_ACTIVATED});
    tool_settings_action(&t,(struct desk_action){SETTINGS_SLIDESHOW_TOGGLE,DESK_WIDGET_ACTIVATED});
    assert(mask==DESK_PREF_WALLPAPER_CYCLE && requested.slideshow_minutes==1 && requested.wallpaper_mode==DESK_WALLPAPER_SLIDESHOW);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_COUNT,DESK_WIDGET_ACTIVATED});
    assert(requested.wallpaper_mode==DESK_WALLPAPER_PICTURE && requested.image_wallpaper==2 && requested.slideshow_mask==2);
    t.window.width=342;t.window.height=363;t.body_size=20;tool_layout(&t);
    assert(desk_text_width(&desk_font_20,t.wallpaper_mode_label)+8<=t.wallpaper_mode_picker.frame.w);
    assert(desk_text_width(&desk_font_20,t.wallpaper_layout_label)+8<=t.wallpaper_layout_picker.frame.w);
    assert(desk_text_width(&desk_font_20,t.slideshow_interval_label)+8<=t.slideshow_interval.frame.w);
    assert(desk_text_width(&desk_font_20,t.slideshow_toggle_label)+8<=t.slideshow_toggle.frame.w);
    t.window.width=560;t.window.height=440;t.body_size=t.preferences.text_size;tool_layout(&t);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_MODE_FIRST+DESK_WALLPAPER_DAYLIGHT,DESK_WIDGET_ACTIVATED});
    assert(t.wallpaper_editor==DESK_WALLPAPER_DAYLIGHT && requested.daylight_wallpaper==1);
    assert(!t.wallpaper_add.enabled && !t.wallpapers[DESK_WALLPAPER_BLUE].enabled);
    tool_settings_action(&t,(struct desk_action){SETTINGS_WALLPAPER_FIRST+DESK_WALLPAPER_COUNT+2,DESK_WIDGET_ACTIVATED});
    assert(requested.wallpaper_mode==DESK_WALLPAPER_DAYLIGHT && requested.daylight_wallpaper==3 && requested.slideshow_mask==2);
    t.window.width=280;t.window.height=240;tool_layout(&t);
    select_page(&t,SETTINGS_DEVICES);
    tool_settings_scroll(&t,24);assert(t.pointer_speed.enabled && t.checks[7].button.enabled);
    t.pointer_speed.value=5;t.pointer_speed.dragging=1;
    tool_settings_action(&t,(struct desk_action){SETTINGS_POINTER_SPEED,DESK_WIDGET_CHANGED});
    assert(requested.pointer_speed==5 && mask==DESK_PREF_POINTER_SPEED && t.pointer_speed.dragging);
    t.checks[7].checked=0;tool_settings_action(&t,(struct desk_action){SETTINGS_POINTER_ACCELERATION,DESK_WIDGET_ACTIVATED});
    assert(!requested.pointer_acceleration && mask==DESK_PREF_POINTER_ACCELERATION);
    assert(!t.preferences.disable_while_typing && !t.checks[8].checked);
    t.checks[8].checked=1;tool_settings_action(&t,(struct desk_action){SETTINGS_DISABLE_WHILE_TYPING,DESK_WIDGET_ACTIVATED});
    assert(requested.disable_while_typing==1 && mask==DESK_PREF_DISABLE_WHILE_TYPING);
    t.checks[8].checked=0;tool_settings_action(&t,(struct desk_action){SETTINGS_DISABLE_WHILE_TYPING,DESK_WIDGET_ACTIVATED});
    assert(!requested.disable_while_typing && !t.preferences.disable_while_typing);
    assert(t.preferences.tap_to_click && t.preferences.two_finger_tap);
    t.checks[9].checked=0;tool_settings_action(&t,(struct desk_action){SETTINGS_TAP_CLICK,DESK_WIDGET_ACTIVATED});
    assert(!requested.tap_to_click && requested.two_finger_tap && mask==DESK_PREF_TAP_CLICK);
    t.checks[10].checked=0;tool_settings_action(&t,(struct desk_action){SETTINGS_TWO_FINGER_TAP,DESK_WIDGET_ACTIVATED});
    assert(!requested.two_finger_tap && mask==DESK_PREF_TWO_FINGER_TAP);
    t.window.width=560;t.window.height=480;tool_layout(&t);
    tool_settings_scroll(&t,10000);
    assert(t.settings_scroll.offset==desk_scrollbar_limit(&t.settings_scroll));
    int previous_limit=t.settings_scroll.offset;
    t.window.height=360;tool_layout(&t);
    assert(t.settings_scroll.offset==desk_scrollbar_limit(&t.settings_scroll) && t.settings_scroll.offset>previous_limit);
    tool_settings_scroll(&t,-550);
    int partial_offset=t.settings_scroll.offset;
    t.window.height=480;tool_layout(&t);
    assert(t.settings_scroll.offset==partial_offset);
    t.window.server=42;t.display_serial=1;t.display_pending=1;t.display_operation=DESK_DISPLAY_QUERY;
    struct desk_display_state ds={.width=1920,.height=1080,.scale=1,.capabilities=DESK_DISPLAY_CAP_SCALE};
    struct desk_packet dp={.serial=1,.value=DESK_DISPLAY_OK};memcpy(dp.text,&ds,sizeof(ds));
    tool_settings_display(&t,&dp);assert(t.display_ready && t.display_width==1920 && t.display_scale==1);
    tool_settings_scroll(&t,DEVICES_DISPLAY-t.settings_scroll.offset);assert(!t.buttons[18].enabled && t.buttons[19].enabled);
    assert(t.buttons[19].frame.w==140 && !t.buttons[21].frame.w && !t.buttons[22].frame.w);
    struct desk_rect display_scale=t.buttons[19].frame;
    struct desk_widget_event display_press={.type=DESK_WIDGET_POINTER,.x=display_scale.x+10,.y=display_scale.y+10,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,display_press,0);display_press.down=display_press.pressed=0;
    struct desk_action display_action=desk_ui_pointer(&t.ui,display_press,0);
    assert(display_action.id==SETTINGS_DISPLAY_SCALE && (display_action.flags&DESK_WIDGET_ACTIVATED));
    tool_settings_action(&t,display_action);
    assert(t.display_scale==2 && t.display_selection_dirty && t.buttons[20].enabled);
    struct desk_rect display_apply=t.buttons[20].frame;
    display_press=(struct desk_widget_event){.type=DESK_WIDGET_POINTER,.x=display_apply.x+10,.y=display_apply.y+10,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,display_press,0);display_press.down=display_press.pressed=0;
    display_action=desk_ui_pointer(&t.ui,display_press,0);
    assert(display_action.id==SETTINGS_DISPLAY_APPLY && (display_action.flags&DESK_WIDGET_ACTIVATED));
    tool_settings_action(&t,display_action);
    assert(brightness_sent.type==DESK_DISPLAY && brightness_sent.value==DESK_DISPLAY_APPLY && brightness_sent.x==2);
    /* A trial reply reveals the heading and confirmation in a 363px client. */
    t.window.height=363;tool_layout(&t);
    tool_settings_scroll(&t,-500);
    assert(t.settings_scroll.offset<desk_scrollbar_limit(&t.settings_scroll));
    select_page(&t,SETTINGS_GENERAL);
    dp.serial=brightness_sent.serial;dp.generation=7;ds.scale=2;ds.phase=DESK_DISPLAY_TRIAL;ds.remaining_seconds=15;memcpy(dp.text,&ds,sizeof(ds));
    tool_settings_display(&t,&dp);assert(t.display_token==7 && t.buttons[21].enabled);
    assert(t.settings_page==SETTINGS_DEVICES && t.settings_scroll.offset==desk_scrollbar_limit(&t.settings_scroll));
    struct desk_rect display_view=viewport(&t);
    int display_heading=64-t.settings_scroll.offset+DEVICES_DISPLAY;
    assert(display_heading>=display_view.y && display_heading+64<=display_view.y+display_view.h);
    assert(t.buttons[21].frame.y>=display_view.y &&
        t.buttons[21].frame.y+t.buttons[21].frame.h<=display_view.y+display_view.h &&
        t.buttons[22].frame.y+t.buttons[22].frame.h<=display_view.y+display_view.h);
    tool_settings_scroll(&t,-100);int trial_offset=t.settings_scroll.offset;
    dp.serial=0;ds.remaining_seconds=14;memcpy(dp.text,&ds,sizeof(ds));tool_settings_display(&t,&dp);
    assert(t.settings_scroll.offset==trial_offset);
    tool_settings_scroll(&t,10000);
    display_request(&t,DESK_DISPLAY_QUERY);
    uint64_t countdown_serial=brightness_sent.serial;
    tool_layout(&t);
    assert(t.display_pending && t.buttons[21].enabled && t.buttons[22].enabled);
    assert(!t.buttons[20].frame.w && t.buttons[21].frame.w && t.buttons[22].frame.w);
    struct desk_rect display_keep=t.buttons[21].frame;
    display_press=(struct desk_widget_event){.type=DESK_WIDGET_POINTER,.x=display_keep.x+10,.y=display_keep.y+10,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,display_press,0);display_press.down=display_press.pressed=0;
    display_action=desk_ui_pointer(&t.ui,display_press,0);
    assert(display_action.id==SETTINGS_DISPLAY_KEEP && (display_action.flags&DESK_WIDGET_ACTIVATED));
    tool_settings_action(&t,display_action);
    assert(brightness_sent.value==DESK_DISPLAY_KEEP && brightness_sent.generation==7 &&
        brightness_sent.serial>countdown_serial);
    dp.serial=countdown_serial;tool_settings_display(&t,&dp);
    assert(t.display_pending && t.display_operation==DESK_DISPLAY_KEEP);
    dp.serial=brightness_sent.serial;dp.value=DESK_DISPLAY_BUSY;tool_settings_display(&t,&dp);
    assert(t.buttons[22].enabled);
    struct desk_rect display_revert=t.buttons[22].frame;
    display_press=(struct desk_widget_event){.type=DESK_WIDGET_POINTER,.x=display_revert.x+10,.y=display_revert.y+10,.down=1,.pressed=1};
    desk_ui_pointer(&t.ui,display_press,0);display_press.down=display_press.pressed=0;
    display_action=desk_ui_pointer(&t.ui,display_press,0);
    assert(display_action.id==SETTINGS_DISPLAY_REVERT && (display_action.flags&DESK_WIDGET_ACTIVATED));
    tool_settings_action(&t,display_action);
    assert(brightness_sent.value==DESK_DISPLAY_REVERT && brightness_sent.generation==7);
    dp.serial=brightness_sent.serial;dp.value=DESK_DISPLAY_OK;dp.generation=0;ds.scale=1;ds.phase=0;memcpy(dp.text,&ds,sizeof(ds));tool_settings_display(&t,&dp);
    assert(t.display.scale==1 && !t.display_selection_dirty);
    t.display_width=1024;t.display_height=768;t.display_scale=2;t.display_selection_dirty=1;tool_layout(&t);
    assert(!display_selection_fits(&t) && !t.buttons[20].enabled);
    t.display_width=1280;t.display_height=960;tool_layout(&t);
    assert(display_selection_fits(&t) && t.buttons[20].enabled);
    t.display.capabilities|=DESK_DISPLAY_CAP_FRACTIONAL_SCALE;
    t.display_scale=1;tool_layout(&t);
    const unsigned choices[]={DESK_SCALE_125,DESK_SCALE_150,DESK_SCALE_175,2,1};
    for(unsigned i=0;i<sizeof(choices)/sizeof(*choices);i++) {
        tool_settings_action(&t,(struct desk_action){SETTINGS_DISPLAY_SCALE,DESK_WIDGET_ACTIVATED});
        assert(t.display_scale==choices[i]);
    }
    tool_settings_scroll(&t,DEVICES_BRIGHTNESS-16-t.settings_scroll.offset);
    t.window.server=42;tool_settings_tick(&t);
    assert(t.brightness_pending && brightness_sent.value==0);
    struct desk_packet bp=brightness_sent;bp.value=14;tool_settings_brightness(&t,&bp);
    assert(t.brightness_percent==14 && !t.brightness_pending);
    t.brightness.value=70;t.brightness.dragging=1;
    tool_settings_action(&t,(struct desk_action){SETTINGS_BRIGHTNESS,DESK_WIDGET_CHANGED});
    assert(brightness_sent.value==70 && t.brightness_pending);
    bp.value=10;tool_settings_brightness(&t,&bp);assert(t.brightness_percent==14); /* Stale response. */
    bp=brightness_sent;bp.value=70;tool_settings_brightness(&t,&bp);assert(t.brightness_percent==70 && t.brightness.dragging);
    t.brightness.value=20;tool_settings_action(&t,(struct desk_action){SETTINGS_BRIGHTNESS,DESK_WIDGET_CHANGED});
    ticks+=501;tool_settings_tick(&t);assert(t.brightness_percent==-1 && !t.brightness_pending);
    t.brightness_refresh=1;tool_settings_tick(&t);bp=brightness_sent;bp.value=40;tool_settings_brightness(&t,&bp);
    assert(t.brightness_percent==40);brightness_send_fail=1;t.brightness.value=50;
    tool_settings_action(&t,(struct desk_action){SETTINGS_BRIGHTNESS,DESK_WIDGET_CHANGED});
    assert(!t.brightness_pending && t.brightness_percent==-1);brightness_send_fail=0;
    /* Full-range keyboard brightness, including explicit off on a small page. */
    t.brightness.dragging=0;
    for(int small=0;small<=1;small++) {
        t.window.width=small?280:560;t.window.height=small?240:480;
        brightness_request(&t,0,0);bp=brightness_sent;bp.height=1;bp.width=256;bp.value=42;
        tool_settings_brightness(&t,&bp);tool_layout(&t);
        tool_settings_scroll(&t,DEVICES_BRIGHTNESS+90-t.settings_scroll.offset);
        assert(t.key_light.value==255 && t.key_light.enabled);
        t.key_light.value=0;tool_settings_action(&t,(struct desk_action){SETTINGS_KEY_LIGHT,DESK_WIDGET_CHANGED});
        assert(brightness_sent.width==1 && !brightness_sent.value);
        bp=brightness_sent;bp.height=1;bp.value=42;tool_settings_brightness(&t,&bp);
        assert(!t.key_light.value && t.brightness_percent==42);
        brightness_request(&t,0,0);bp=brightness_sent;bp.height=2;tool_settings_brightness(&t,&bp);
        assert(!t.key_light.enabled);
    }
    t.key_light_state=0;
    /* Audio replies are serial-checked and do not cancel an active slider drag. */
    t.audio_pending=0;t.audio_queued_op=0;t.brightness_pending=0;t.brightness_serial=99;
    t.brightness_refresh=0;t.audio_serial=0;t.window.width=560;t.window.height=600;
    tool_settings_tick(&t);assert(t.audio_pending && brightness_sent.type==DESK_AUDIO);
    struct desk_packet ap=brightness_sent;struct srv_audio_status audio={.version=SRV_AUDIO_VERSION,.state=SRV_AUDIO_READY,.volume=25};
    memcpy(ap.text,&audio,sizeof(audio));tool_settings_audio(&t,&ap);assert(!t.audio_pending && t.audio.volume==25);
    tool_settings_scroll(&t,DEVICES_SOUND-16-t.settings_scroll.offset);assert(t.audio_volume.enabled && !t.checks[12].button.enabled);
    t.audio_volume.value=60;t.audio_volume.dragging=1;
    tool_settings_action(&t,(struct desk_action){SETTINGS_AUDIO_VOLUME,DESK_WIDGET_CHANGED});tool_settings_tick(&t);
    assert(t.audio_pending && brightness_sent.value==SRV_AUDIO_VOLUME && brightness_sent.width==60);
    ap.serial--;tool_settings_audio(&t,&ap);assert(t.audio_pending);
    ap=brightness_sent;memcpy(ap.text,&audio,sizeof(audio));ap.value=0;tool_settings_audio(&t,&ap);
    assert(!t.audio_pending && t.audio_volume.dragging && t.audio_volume.value==60);
    t.audio_pending=1;tool_settings_action(&t,(struct desk_action){SETTINGS_AUDIO_STOP,DESK_WIDGET_ACTIVATED});
    assert(t.audio_queued_op==SRV_AUDIO_STOP);t.audio_pending=0;tool_settings_tick(&t);
    assert(brightness_sent.value==SRV_AUDIO_STOP);
    ap=brightness_sent;audio.capabilities=SRV_AUDIO_CAP_PCM_BUSY;memcpy(ap.text,&audio,sizeof(audio));
    tool_settings_audio(&t,&ap);tool_settings_layout(&t);
    assert(!t.audio_volume.enabled && !t.checks[11].button.enabled && !t.buttons[16].enabled && t.buttons[17].enabled);
    t.audio_pending=1;ap.serial=t.audio_serial;audio.capabilities=0;memcpy(ap.text,&audio,sizeof(audio));tool_settings_audio(&t,&ap);tool_settings_layout(&t);
    assert(t.audio_volume.enabled && t.buttons[16].enabled && t.buttons[17].enabled);
    puts("settings: PASS tab navigation, wallpaper previews and selection, grouped choices, partial field requests, offset validation, draft retention, send failure, narrow scrolling and capture cancellation");
}
