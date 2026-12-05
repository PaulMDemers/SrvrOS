#include "accounts.h"
#include "crypto.h"
#include "desktop_login.h"

#include <srvros/desk_log.h>
#include <srvros/desk_ui.h>
#include <srvros/desk_widgets.h>
#include <srvros/desktop.h>
#include <srvros/gfx.h>
#include <srvros/gui.h>
#include <srvros/mouse.h>
#include <srvros/mouse_position.h>
#include <srvros/sys.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum form_action { FORM_WAIT, FORM_SUBMIT, FORM_CANCEL, FORM_SWITCH };
enum form_kind { FORM_LOGIN, FORM_ADMIN, FORM_ADD, FORM_RESET, FORM_DISABLE, FORM_ENABLE, FORM_LOCK, FORM_CURRENT, FORM_PROMOTE, FORM_DEMOTE, FORM_ARCHIVE };

struct login_display {
    struct desk_canvas canvas;
    uint32_t *pixels;
    uint64_t administrator_deadline;
    bool fenced;
};

struct auth_field {
    const char *label;
    struct desk_rect rect;
    size_t length, limit;
    bool secret;
    /* Extra input is retained so overlong credentials cannot match a prefix. */
    char value[LOCAL_AUTH_PASSWORD_MAX + 2];
};

struct auth_form {
    struct desk_canvas canvas;
    struct desk_rect panel, submit, switch_frame;
    struct auth_field fields[5];
    struct desk_button button, switch_user;
    unsigned count, focus, secret_start;
    int x, y, buttons;
    unsigned failures;
    long retry_at;
    const char *status;
    enum form_kind kind;
    const char *target;
    bool can_return;
};

static const char *const titles[]={"Sign in to SrvrOS","Administrator sign-in","Add a local account",
    "Reset account password","Disable account","Re-enable account","Desktop locked","Verify current password","Grant administrator role","Remove administrator role","Archive disabled account"};
static const char *const submit_labels[]={"Sign In","Authenticate","Add Account","Reset Password","Disable","Re-enable","Unlock","Continue","Grant role","Remove role","Archive"};

static bool login_form(const struct auth_form *form) {
    return form->kind==FORM_LOGIN || form->kind==FORM_ADMIN || form->kind==FORM_CURRENT || form->kind==FORM_LOCK;
}

static void draw_field(struct auth_form *form, unsigned index) {
    const struct auth_field *field = &form->fields[index];
    struct desk_rect rect = field->rect;
    const struct desk_theme *theme = &desk_theme_quiet;
    desk_text(&form->canvas, &desk_font_16, rect.x, rect.y - 21, field->label, theme->text);
    desk_theme_field_draw(&form->canvas, rect, theme, form->focus == index);
    const char *value = field->value;
    char masked[sizeof(field->value)];
    if (field->secret) {
        memset(masked, '*', field->length);
        masked[field->length] = 0;
        value = masked;
    }
    while (*value && desk_text_width(&desk_font_16, value) > rect.w - 20) value++;
    desk_text(&form->canvas, &desk_font_16, rect.x + 9, rect.y + 7, value, theme->text);
}

static void draw_backdrop(struct desk_canvas *canvas, struct desk_rect panel) {
    struct desk_rect screen = {0, 0, canvas->width, canvas->height};
    desk_clip(canvas, screen);
    desk_theme_gradient(canvas, screen, 0x325478, 0x89a7be);
    desk_theme_panel(canvas, panel, &desk_theme_quiet, 0, 0);
}

static void draw_pointer(struct desk_canvas *canvas,int x,int y) {
    desk_fill(canvas, (struct desk_rect){x - 1, y - 5, 3, 11}, 0x18212d);
    desk_fill(canvas, (struct desk_rect){x - 5, y - 1, 11, 3}, 0x18212d);
    desk_fill(canvas, (struct desk_rect){x, y - 4, 1, 9}, 0xffffff);
    desk_fill(canvas, (struct desk_rect){x - 4, y, 9, 1}, 0xffffff);
}

static void draw_form(struct auth_form *form) {
    struct desk_canvas *canvas = &form->canvas;
    struct desk_rect panel = form->panel;
    const struct desk_theme *theme = &desk_theme_quiet;
    draw_backdrop(canvas,panel);
    desk_text(canvas, &desk_font_20, panel.x + 24, panel.y + 20,
              titles[form->kind], theme->text);
    if(form->target)
        desk_label_ellipsis(canvas,(struct desk_rect){panel.x+24,panel.y+46,panel.w-48,22},
            &desk_font_16,form->target,theme->text);
    for (unsigned i = 0; i < form->count; i++) draw_field(form, i);
    desk_button_draw(canvas, &form->button, submit_labels[form->kind], theme);
    if(form->kind==FORM_LOCK)desk_button_draw(canvas,&form->switch_user,"Switch User…",theme);
    if (form->status)
        desk_label_ellipsis(canvas, (struct desk_rect){panel.x + 24, panel.y + panel.h - 35, panel.w - 48, 24},
                            &desk_font_16, form->status, theme->text);
    draw_pointer(canvas,form->x,form->y);
}

static void set_focus(struct auth_form *form, unsigned focus) {
    form->focus = focus;
    desk_button_event(&form->button, (struct desk_widget_event){
        .type = focus == form->count ? DESK_WIDGET_FOCUS_IN : DESK_WIDGET_FOCUS_OUT
    });
    if(form->kind==FORM_LOCK)desk_button_event(&form->switch_user,(struct desk_widget_event){
        .type=focus==form->count+1?DESK_WIDGET_FOCUS_IN:DESK_WIDGET_FOCUS_OUT
    });
}

static void clear_secrets(struct auth_form *form) {
    for (unsigned i = form->secret_start; i < form->count; i++) {
        struct auth_field *field = &form->fields[i];
        local_auth_wipe(field->value, sizeof(field->value));
        field->length = 0;
    }
}

static enum form_action form_key(struct auth_form *form, const struct srv_key_event *key) {
    if (key->flags & SRV_KEY_CANCEL) {
        clear_secrets(form);
        set_focus(form, form->secret_start);
        return FORM_WAIT;
    }
    if (!(key->flags & SRV_KEY_DOWN_EVENT)) return FORM_WAIT;
    if (key->usage == SRV_KEY_TAB) {
        unsigned slots=form->count+1+(form->kind==FORM_LOCK);
        unsigned step = key->modifiers & SRV_KEY_SHIFT ? slots-1 : 1;
        set_focus(form, (form->focus + step) % slots);
    } else if (key->usage == SRV_KEY_ESCAPE) {
        if (form->can_return || (form->kind!=FORM_LOGIN && form->kind!=FORM_LOCK)) return FORM_CANCEL;
        clear_secrets(form);
        set_focus(form, 0);
    } else if (key->usage == SRV_KEY_ENTER && !(key->flags & SRV_KEY_REPEAT)) {
        if(form->kind==FORM_LOCK && form->focus==form->count+1)return FORM_SWITCH;
        if (form->focus + 1 >= form->count) return FORM_SUBMIT;
        set_focus(form, form->focus + 1);
    } else if (form->focus >= form->count) {
        if (key->usage == SRV_KEY_SPACE && !(key->flags & SRV_KEY_REPEAT))
            return form->focus==form->count?FORM_SUBMIT:FORM_SWITCH;
    } else {
        struct auth_field *field = &form->fields[form->focus];
        if (key->usage == SRV_KEY_BACKSPACE && field->length) field->value[--field->length] = 0;
        else if (!(key->modifiers & (SRV_KEY_CTRL | SRV_KEY_ALT | SRV_KEY_META)) &&
                 key->codepoint >= ' ' && key->codepoint <= '~' && field->length <= field->limit)
            field->value[field->length++] = (char)key->codepoint;
    }
    return FORM_WAIT;
}

static enum form_action form_mouse(struct auth_form *form, const struct mouse_event *event) {
    form->x = (int)mouse_position_axis(form->x, event->dx, event->flags, form->canvas.width);
    form->y = (int)mouse_position_axis(form->y, event->dy, event->flags, form->canvas.height);
    bool canceled = event->flags & MOUSE_CANCEL;
    bool down = event->buttons & MOUSE_LEFT;
    bool pressed = down && !(form->buttons & MOUSE_LEFT);
    struct desk_widget_event pointer = {.type = canceled ? DESK_WIDGET_CANCEL : DESK_WIDGET_POINTER,
        .x = form->x, .y = form->y, .down = down, .pressed = pressed};
    form->buttons = canceled ? 0 : event->buttons;
    if (!canceled && pressed) {
        for (unsigned i = 0; i < form->count; i++)
            if (desk_widget_contains(form->fields[i].rect, form->x, form->y)) set_focus(form, i);
        if (desk_widget_contains(form->submit, form->x, form->y)) set_focus(form, form->count);
        if(form->kind==FORM_LOCK && desk_widget_contains(form->switch_frame,form->x,form->y))
            set_focus(form,form->count+1);
    }
    if(form->kind==FORM_LOCK && (desk_button_event(&form->switch_user,pointer)&DESK_WIDGET_ACTIVATED))
        return FORM_SWITCH;
    return (desk_button_event(&form->button,pointer)&DESK_WIDGET_ACTIVATED)?FORM_SUBMIT:FORM_WAIT;
}

static void layout_form(struct auth_form *form) {
    bool enroll = form->kind==FORM_ADD;
    bool confirm=form->kind==FORM_DISABLE || form->kind==FORM_ENABLE || form->kind>=FORM_PROMOTE;
    bool locked=form->kind==FORM_LOCK || form->kind==FORM_CURRENT;
    int width = enroll ? 496 : form->kind==FORM_LOGIN ? 400 : 440;
    int height = enroll ? 422 : confirm ? 176 : locked ? 244 : 296;
    struct desk_rect panel = {(form->canvas.width - width) / 2, (form->canvas.height - height) / 2, width, height};
    form->panel = panel;
    form->count = enroll ? 5 : confirm ? 0 : locked ? 1 : 2;
    form->secret_start = enroll ? 3 : login_form(form) && !locked ? 1 : 0;
    const char *const enrollment[] = {"Username", "User ID (blank for automatic)", "Group ID (blank for automatic)", "Password", "Confirm password"};
    for (unsigned i = 0; i < form->count; i++) {
        bool secret = i >= form->secret_start;
        form->fields[i] = (struct auth_field){
            .rect = {panel.x + 24, panel.y + (enroll ? 74 + 56 * (int)i : locked ? 104 : 84 + 72 * (int)i), width - 48, 32},
            .label = enroll ? enrollment[i] : form->kind==FORM_RESET ? enrollment[3+i] : enrollment[secret ? 3 : 0],
            .limit = secret ? LOCAL_AUTH_PASSWORD_MAX : i ? 10 : LOCAL_AUTH_NAME_MAX,
            .secret = secret
        };
    }
    int button_width=form->kind==FORM_LOGIN || enroll ? 128 : 158;
    form->submit = (struct desk_rect){panel.x + 24, panel.y + (enroll ? 349 : confirm ? 88 : locked ? 158 : 208), button_width, 34};
    desk_button_configure(&form->button, form->submit, 1);
    if(locked) {
        form->switch_frame=(struct desk_rect){panel.x+194,form->submit.y,158,34};
        desk_button_configure(&form->switch_user,form->switch_frame,1);
    }
    set_focus(form,0);
}

static bool submit_enrollment(struct auth_form *form) {
    uint32_t uid=0, gid=0;
    const char *password = form->fields[3].value;
    if ((form->fields[1].length || form->fields[2].length) &&
        (local_account_parse_id(form->fields[1].value, &uid) || local_account_parse_id(form->fields[2].value, &gid))) {
        form->status = "Enter a nonzero numeric UID and GID.";
        set_focus(form, 1);
        return false;
    }
    if (form->fields[3].length < LOCAL_AUTH_PASSWORD_MIN ||
        form->fields[3].length > LOCAL_AUTH_PASSWORD_MAX || strcmp(password, form->fields[4].value)) {
        form->status = "Use 15–128 characters and enter the same password twice.";
        set_focus(form, 3);
        return false;
    }
    mode_t previous = umask(0);
    int result = local_account_add(form->fields[0].value, uid, gid, password);
    umask(previous);
    if (result == 0) return true;
    form->status = "Could not add account. Check the name, IDs, and volume.";
    set_focus(form, 0);
    return false;
}

static bool submit_change(struct auth_form *form) {
    if(form->kind==FORM_ADD)return submit_enrollment(form);
    if(form->kind==FORM_RESET && (form->fields[0].length<LOCAL_AUTH_PASSWORD_MIN ||
        form->fields[0].length>LOCAL_AUTH_PASSWORD_MAX || strcmp(form->fields[0].value,form->fields[1].value))) {
        form->status="Use 15–128 characters and enter the same password twice.";
        set_focus(form,0);
        return false;
    }
    mode_t previous=umask(0);
    int result=form->kind==FORM_RESET ? local_account_reset_password(form->target,form->fields[0].value) :
        form->kind==FORM_ARCHIVE ? local_account_archive(form->target) :
        form->kind==FORM_PROMOTE || form->kind==FORM_DEMOTE ? local_account_set_administrator(form->target,form->kind==FORM_PROMOTE) :
        form->kind==FORM_DISABLE ? local_account_disable(form->target) : local_account_enable(form->target);
    umask(previous);
    if(result==0)return true;
    form->status="Could not save the account change.";
    return false;
}

static bool display_open(struct login_display *display) {
    struct gfx_info info = {0};
    if (gfx_info(&info) || info.width < 640 || info.height < 480 ||
        info.width > 3840 || info.height > 2160) return false;
    display->pixels=desk_pixels_alloc(info.width,info.height);
    display->fenced=(info.flags&GFX_FLAG_FENCED_PRESENT)!=0;
    if(!display->pixels)return false;
    if (desk_canvas_init_scaled(&display->canvas,display->pixels,info.width,info.height,info.width,1) ||
        gui_register_server() || gfx_console_mute(1) || gui_keyboard_mode(1) ||
        (display->fenced && gfx_present_begin())) {
        desk_pixels_free(display->pixels,info.width,info.height);
        return false;
    }
    return true;
}

/* Process teardown releases display ownership and input. */
static void display_close(struct login_display *display) {
    if(display->fenced) (void)gfx_present_end();
    desk_pixels_free(display->pixels,display->canvas.width,display->canvas.height);
}

static bool display_present(const struct login_display *display) {
    int width=display->canvas.width,height=display->canvas.height;
    return !blitrect(0,0,width,height,display->pixels,width) && (!display->fenced || !gfx_present());
}

static bool administrator_expired(const struct login_display *display) {
    return display->administrator_deadline && (uint64_t)srv_monotonic_us()>=display->administrator_deadline;
}

static enum form_action run_form(struct login_display *display,struct auth_form *form,
    struct local_session_identity *identity) {
    form->canvas=display->canvas;
    form->x = form->canvas.width / 2;
    form->y = form->canvas.height / 2;
    layout_form(form);
    bool dirty = true, announced = false;
    enum form_action result = FORM_WAIT;
    for (;;) {
        if(administrator_expired(display))break;
        if (form->retry_at && srv_monotonic_us() >= form->retry_at) {
            form->retry_at = 0;
            desk_button_configure(&form->button, form->submit, 1);
            dirty = true;
        }
        enum form_action action = FORM_WAIT;
        struct srv_key_event key;
        for (unsigned n = 0; n < 16 && action == FORM_WAIT && gui_keyboard_read(&key) > 0; n++) {
            dirty = true;
            action = form_key(form, &key);
        }
        struct mouse_event mouse;
        for (unsigned n = 0; action == FORM_WAIT && n < 32 && mouse_scan(&mouse) > 0; n++) {
            dirty = true;
            action=form_mouse(form,&mouse);
        }
        if (action == FORM_CANCEL || action == FORM_SWITCH) {
            result=action;
            break;
        }
        if (action == FORM_SUBMIT && !form->retry_at) {
            const struct auth_field *password = &form->fields[form->secret_start];
            const char *name=(form->kind==FORM_LOCK || form->kind==FORM_CURRENT)?form->target:form->fields[0].value;
            bool accepted = login_form(form) ?
                local_account_authenticate(name,password->value,password->length,identity) : submit_change(form);
            if(accepted && form->kind==FORM_ADMIN && !identity->administrator) {
                local_auth_wipe(identity,sizeof(*identity));
                accepted=false;
            }
            clear_secrets(form);
            if (accepted) {
                result = FORM_SUBMIT;
                break;
            }
            if (login_form(form)) {
                if (form->failures < 3) form->failures++;
                form->retry_at = srv_monotonic_us() + (1000000L << (form->failures - 1));
                form->status=form->kind==FORM_LOCK?"Unlock failed.":
                    form->kind==FORM_ADMIN?"Administrator authentication failed.":"Sign-in failed.";
                desk_button_configure(&form->button, form->submit, 0);
                set_focus(form, form->secret_start);
                desk_log(form->kind==FORM_LOCK?"desktop-lock: rejected\n":
                    form->kind==FORM_ADMIN?"desktop-users: administrator rejected\n":"desktop-auth: rejected\n");
            }
        }
        if (dirty) {
            draw_form(form);
            if (!display_present(display)) break;
            dirty = false;
            if (!announced) {
                if(form->kind==FORM_LOGIN) desk_log("desktop-auth: prompt\n");
                else if(form->kind==FORM_LOCK) desk_log("desktop-lock: prompt\n");
                else if(form->kind==FORM_ADD) desk_log("desktop-enroll: prompt\n");
                else desk_log("desktop-users: form=%u\n",(unsigned)form->kind);
                announced = true;
            }
        }
        if (gui_server_wait(form->retry_at ? 5 : 10) < 0) break;
    }
    clear_secrets(form);
    return result;
}

enum local_desktop_prompt_result local_desktop_prompt(const char *status,const char *locked_name,bool can_return,
    struct local_session_identity *identity) {
    struct login_display display={0};
    if(!display_open(&display))return LOCAL_PROMPT_FAILED;
    struct auth_form form={.status=status,.target=locked_name,.can_return=can_return,.kind=locked_name?FORM_LOCK:FORM_LOGIN};
    enum form_action action=run_form(&display,&form,identity);
    display_close(&display);
    if(action==FORM_SUBMIT)return LOCAL_PROMPT_AUTHENTICATED;
    if(action==FORM_CANCEL && can_return)return LOCAL_PROMPT_RETURN;
    return action==FORM_SWITCH?LOCAL_PROMPT_SWITCH:LOCAL_PROMPT_FAILED;
}

int local_desktop_enroll(void) {
    if (geteuid() != 0) return 1;
    struct login_display display={0};
    if(!display_open(&display))return 1;
    struct auth_form form = {.kind = FORM_ADD, .status = "Use a unique name, UID and GID. Esc returns to recovery."};
    enum form_action result = run_form(&display,&form,NULL);
    display_close(&display);
    if (result == FORM_SUBMIT) desk_log("desktop-enroll: account added\n");
    if (result == FORM_CANCEL) desk_log("desktop-enroll: canceled\n");
    return result == FORM_WAIT;
}

enum users_action { USERS_LIST=1, USERS_ADD, USERS_RESET, USERS_DISABLE, USERS_ENABLE, USERS_DONE, USERS_PROMOTE, USERS_DEMOTE, USERS_ARCHIVE };

struct users_page {
    struct local_account_summary accounts[LOCAL_AUTH_ACCOUNT_LIMIT];
    struct desk_list_item items[LOCAL_AUTH_ACCOUNT_LIMIT];
    struct desk_ui ui;
    struct desk_list list;
    struct desk_button buttons[8];
    struct desk_rect panel;
    uint32_t administrator;
};

static void users_buttons(struct users_page *page) {
    int selected=page->list.selected;
    const struct local_account_summary *account=selected>=0 ? &page->accounts[selected] : NULL;
    bool enabled[]={true,account && !account->archived,account && account->enabled && account->uid!=page->administrator,
        account && !account->enabled && !account->archived,true,
        account && account->enabled && !account->administrator,
        account && account->administrator && account->uid!=page->administrator,
        account && !account->enabled && !account->archived};
    const int widths[]={113,137,79,104,66,135,135,135};
    int x=page->panel.x+24;
    for(unsigned i=0;i<8;i++) {
        if(i==5)x=page->panel.x+24;
        desk_button_configure(&page->buttons[i],(struct desk_rect){x,page->panel.y+(i<5?322:277),widths[i],34},enabled[i]);
        x+=widths[i]+8;
    }
    desk_ui_layout_changed(&page->ui);
}

static bool users_page_init(struct users_page *page,const struct login_display *display) {
    int count=local_account_list(page->accounts,LOCAL_AUTH_ACCOUNT_LIMIT);
    if(count<0)return false;
    page->panel=(struct desk_rect){(display->canvas.width-600)/2,(display->canvas.height-406)/2,600,406};
    for(int i=0;i<count;i++) {
        const struct local_account_summary *account=&page->accounts[i];
        const char *detail=account->archived?"Archived":account->administrator ?
            (account->enabled?"Administrator":"Administrator · Disabled") : (account->enabled?"Standard":"Disabled");
        page->items[i]=(struct desk_list_item){.label=account->name,.detail=detail,.id=account->uid};
    }
    desk_ui_init(&page->ui);
    desk_list_init(&page->list);
    desk_list_set_items(&page->list,page->items,count);
    desk_list_configure(&page->list,(struct desk_rect){page->panel.x+24,page->panel.y+62,552,200},count>0);
    if(count)desk_list_select(&page->list,0);
    desk_ui_add(&page->ui,USERS_LIST,DESK_CONTROL_LIST,&page->list,NULL);
    const char *labels[]={"Add Account","Reset Password","Disable","Re-enable","Done","Grant admin","Remove admin","Archive…"};
    for(unsigned i=0;i<8;i++)
        desk_ui_add(&page->ui,USERS_ADD+i,DESK_CONTROL_BUTTON,&page->buttons[i],labels[i]);
    users_buttons(page);
    desk_ui_focus(&page->ui,count ? USERS_LIST : USERS_DONE);
    return true;
}

static enum users_action run_users_page(struct login_display *display,struct users_page *page,const char *status) {
    if(!users_page_init(page,display))return USERS_DONE;
    int x=display->canvas.width/2,y=display->canvas.height/2,buttons=0;
    bool dirty=true,announced=false;
    for(;;) {
        if(administrator_expired(display))return USERS_DONE;
        struct desk_action action={0};
        struct srv_key_event key;
        struct mouse_event mouse;
        int selected=page->list.selected;
        for(unsigned n=0;n<16 && !(action.flags&DESK_WIDGET_ACTIVATED) && gui_keyboard_read(&key)>0;n++) {
            if((key.flags&SRV_KEY_DOWN_EVENT) && key.usage==SRV_KEY_ESCAPE)return USERS_DONE;
            action=desk_ui_key(&page->ui,&key);
            dirty=true;
        }
        for(unsigned n=0;n<32 && !(action.flags&DESK_WIDGET_ACTIVATED) && mouse_scan(&mouse)>0;n++) {
            x=(int)mouse_position_axis(x,mouse.dx,mouse.flags,display->canvas.width);
            y=(int)mouse_position_axis(y,mouse.dy,mouse.flags,display->canvas.height);
            bool cancel=(mouse.flags&MOUSE_CANCEL)!=0,down=(mouse.buttons&MOUSE_LEFT)!=0;
            action=desk_ui_pointer(&page->ui,(struct desk_widget_event){.type=cancel?DESK_WIDGET_CANCEL:DESK_WIDGET_POINTER,
                .x=x,.y=y,.down=down,.pressed=down && !buttons},(uint64_t)srv_monotonic_us());
            buttons=!cancel && down;
            if(!buttons && mouse.wheel_y)desk_ui_scroll(&page->ui,x,y,0,mouse.wheel_y);
            dirty=true;
        }
        if(selected!=page->list.selected)users_buttons(page);
        if((action.flags&DESK_WIDGET_ACTIVATED) && action.id>=USERS_ADD && action.id<=USERS_ARCHIVE &&
            page->buttons[action.id-USERS_ADD].enabled)return (enum users_action)action.id;
        if(dirty) {
            struct desk_canvas *canvas=&display->canvas;
            const struct desk_theme *theme=&desk_theme_quiet;
            draw_backdrop(canvas,page->panel);
            desk_text(canvas,&desk_font_20,page->panel.x+24,page->panel.y+22,"Local accounts",theme->text);
            desk_ui_draw(canvas,&page->ui,theme);
            if(status)desk_label_ellipsis(canvas,(struct desk_rect){page->panel.x+24,page->panel.y+367,552,24},
                &desk_font_16,status,theme->text);
            draw_pointer(canvas,x,y);
            if(!display_present(display))return USERS_DONE;
            if(!announced)desk_log("desktop-users: account list\n");
            dirty=false;announced=true;
        }
        if(gui_server_wait(10)<0)return USERS_DONE;
    }
}

int local_desktop_change_password(const char *name) {
    struct login_display display={0};
    if(geteuid()!=0 || !display_open(&display))return 1;
    struct auth_form current={.kind=FORM_CURRENT,.target=name,.status="Enter your current password. Esc cancels."};
    struct local_session_identity identity={0};
    if(run_form(&display,&current,&identity)==FORM_SUBMIT) {
        display.administrator_deadline=(uint64_t)srv_monotonic_us()+300000000;
        struct auth_form replacement={.kind=FORM_RESET,.target=name,.status="Enter your new password twice. Esc cancels."};
        if(run_form(&display,&replacement,NULL)==FORM_SUBMIT)desk_log("desktop-users: password changed\n");
    }
    local_auth_wipe(&identity,sizeof(identity));
    display_close(&display);
    return 0;
}

int local_desktop_manage_users(void) {
    if(geteuid()!=0)return 1;
    struct login_display display={0};
    if(!display_open(&display))return 1;
    struct auth_form authentication={.kind=FORM_ADMIN,.status="Authenticate to manage accounts. Esc returns to sign-in."};
    struct local_session_identity identity;
    if(run_form(&display,&authentication,&identity)==FORM_SUBMIT) {
        display.administrator_deadline=(uint64_t)srv_monotonic_us()+300000000;
        const char *status=NULL;
        for(;;) {
            struct users_page page={.administrator=identity.uid};
            enum users_action action=run_users_page(&display,&page,status);
            if(action==USERS_DONE)break;
            static const enum form_kind actions[]={FORM_ADD,FORM_RESET,FORM_DISABLE,FORM_ENABLE,FORM_LOGIN,FORM_PROMOTE,FORM_DEMOTE,FORM_ARCHIVE};
            struct auth_form form={.kind=actions[action-USERS_ADD],.status="Esc returns to the account list."};
            if(action!=USERS_ADD) {
                if(page.list.selected<0)continue;
                form.target=page.accounts[page.list.selected].name;
            }
            if(form.kind==FORM_ARCHIVE)form.status="Retains the home and retires the login permanently.";
            enum form_action result=run_form(&display,&form,NULL);
            status=result==FORM_SUBMIT?"Account change saved.":NULL;
            if(result==FORM_SUBMIT)desk_log("desktop-users: account change saved form=%u\n",(unsigned)form.kind);
            if(result==FORM_WAIT)break;
        }
    }
    local_auth_wipe(&identity,sizeof(identity));
    display_close(&display);
    return 0;
}
