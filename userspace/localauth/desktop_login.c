#include "accounts.h"
#include "crypto.h"

#include <srvros/desk_log.h>
#include <srvros/desk_widgets.h>
#include <srvros/desktop.h>
#include <srvros/gfx.h>
#include <srvros/gui.h>
#include <srvros/mouse.h>
#include <srvros/mouse_position.h>
#include <srvros/sys.h>
#include <string.h>

enum login_focus { LOGIN_NAME, LOGIN_PASSWORD, LOGIN_SUBMIT, LOGIN_FOCUS_COUNT };

struct login_form {
    struct desk_canvas canvas;
    struct desk_rect panel, fields[2];
    struct desk_button button;
    /* Keep one extra byte of input so an overlong credential cannot match its prefix. */
    char name[LOCAL_AUTH_NAME_MAX + 2], password[LOCAL_AUTH_PASSWORD_MAX + 2];
    size_t name_length, password_length;
    enum login_focus focus;
    int x, y, buttons;
    unsigned failures;
    long retry_at;
    const char *status;
};

static void draw_field(struct login_form *form, unsigned index, const char *label, const char *value) {
    struct desk_rect field = form->fields[index];
    const struct desk_theme *theme = &desk_theme_quiet;
    desk_text(&form->canvas, &desk_font_16, field.x, field.y - 23, label, theme->text);
    desk_theme_field_draw(&form->canvas, field, theme, form->focus == index);
    if (desk_text_width(&desk_font_16, value) > field.w - 20) {
        while (*value && desk_text_width(&desk_font_16, value) > field.w - 20) value++;
    }
    desk_text(&form->canvas, &desk_font_16, field.x + 9, field.y + 8, value, theme->text);
}

static void draw_login(struct login_form *form) {
    struct desk_canvas *canvas = &form->canvas;
    struct desk_rect panel = form->panel;
    const struct desk_theme *theme = &desk_theme_quiet;
    struct desk_rect screen = {0, 0, canvas->width, canvas->height};
    desk_clip(canvas, screen);
    desk_theme_gradient(canvas, screen, 0x325478, 0x89a7be);
    desk_theme_panel(canvas, panel, theme, 0, 0);
    desk_text(canvas, &desk_font_20, panel.x + 24, panel.y + 21, "Sign in to SrvrOS", theme->text);
    char masked[sizeof(form->password)];
    memset(masked, '*', form->password_length);
    masked[form->password_length] = 0;
    draw_field(form, LOGIN_NAME, "Username", form->name);
    draw_field(form, LOGIN_PASSWORD, "Password", masked);
    desk_button_draw(canvas, &form->button, "Sign In", theme);
    if (form->status)
        desk_label_ellipsis(canvas, (struct desk_rect){panel.x + 24, panel.y + 257, panel.w - 48, 24},
                            &desk_font_16, form->status, theme->text);
    desk_fill(canvas, (struct desk_rect){form->x - 1, form->y - 5, 3, 11}, 0x18212d);
    desk_fill(canvas, (struct desk_rect){form->x - 5, form->y - 1, 11, 3}, 0x18212d);
    desk_fill(canvas, (struct desk_rect){form->x, form->y - 4, 1, 9}, 0xffffff);
    desk_fill(canvas, (struct desk_rect){form->x - 4, form->y, 9, 1}, 0xffffff);
}

static void set_focus(struct login_form *form, enum login_focus focus) {
    form->focus = focus;
    desk_button_event(&form->button, (struct desk_widget_event){
        .type = focus == LOGIN_SUBMIT ? DESK_WIDGET_FOCUS_IN : DESK_WIDGET_FOCUS_OUT
    });
}

static void clear_password(struct login_form *form) {
    local_auth_wipe(form->password, sizeof(form->password));
    form->password_length = 0;
}

static bool login_key(struct login_form *form, const struct srv_key_event *key) {
    if (key->flags & SRV_KEY_CANCEL) {
        clear_password(form);
        set_focus(form, LOGIN_PASSWORD);
        return false;
    }
    if (!(key->flags & SRV_KEY_DOWN_EVENT)) return false;
    if (key->usage == SRV_KEY_TAB) {
        unsigned step = key->modifiers & SRV_KEY_SHIFT ? LOGIN_FOCUS_COUNT - 1 : 1;
        set_focus(form, (form->focus + step) % LOGIN_FOCUS_COUNT);
    } else if (key->usage == SRV_KEY_ESCAPE) {
        clear_password(form);
        set_focus(form, LOGIN_NAME);
    } else if (key->usage == SRV_KEY_ENTER && !(key->flags & SRV_KEY_REPEAT)) {
        if (form->focus != LOGIN_NAME) return true;
        set_focus(form, LOGIN_PASSWORD);
    } else if (form->focus == LOGIN_SUBMIT) {
        return key->usage == SRV_KEY_SPACE && !(key->flags & SRV_KEY_REPEAT);
    } else {
        bool name = form->focus == LOGIN_NAME;
        char *value = name ? form->name : form->password;
        size_t *length = name ? &form->name_length : &form->password_length;
        size_t capacity = name ? sizeof(form->name) : sizeof(form->password);
        if (key->usage == SRV_KEY_BACKSPACE && *length) value[--*length] = 0;
        else if (!(key->modifiers & (SRV_KEY_CTRL | SRV_KEY_ALT | SRV_KEY_META)) &&
                 key->codepoint >= ' ' && key->codepoint <= '~' && *length + 1 < capacity)
            value[(*length)++] = (char)key->codepoint;
    }
    return false;
}

static bool login_mouse(struct login_form *form, const struct mouse_event *event) {
    form->x = (int)mouse_position_axis(form->x, event->dx, event->flags, form->canvas.width);
    form->y = (int)mouse_position_axis(form->y, event->dy, event->flags, form->canvas.height);
    bool canceled = event->flags & MOUSE_CANCEL;
    bool down = event->buttons & MOUSE_LEFT;
    bool pressed = down && !(form->buttons & MOUSE_LEFT);
    struct desk_widget_event pointer = {.type = canceled ? DESK_WIDGET_CANCEL : DESK_WIDGET_POINTER,
        .x = form->x, .y = form->y, .down = down, .pressed = pressed};
    form->buttons = canceled ? 0 : event->buttons;
    if (!canceled && pressed) {
        for (unsigned i = 0; i < 2; i++)
            if (desk_widget_contains(form->fields[i], form->x, form->y)) set_focus(form, i);
        if (desk_widget_contains(form->button.frame, form->x, form->y)) set_focus(form, LOGIN_SUBMIT);
    }
    return desk_button_event(&form->button, pointer) & DESK_WIDGET_ACTIVATED;
}

/* This runs in a fresh trusted process. Exit releases the display, input queue,
 * and any presentation buffers before the broker can start a desktop. */
bool local_desktop_prompt(const char *status, struct local_session_identity *identity) {
    struct gfx_info info = {0};
    if (gfx_info(&info) || info.width < 640 || info.height < 480 ||
        info.width > 3840 || info.height > 2160) return false;
    uint32_t *pixels = desk_pixels_alloc(info.width, info.height);
    struct login_form form = {.status = status, .x = info.width / 2, .y = info.height / 2};
    bool fenced = info.flags & GFX_FLAG_FENCED_PRESENT;
    if (!pixels || desk_canvas_init_scaled(&form.canvas, pixels, info.width, info.height, info.width, 1) ||
        gui_register_server() || gfx_console_mute(1) || gui_keyboard_mode(1) ||
        (fenced && gfx_present_begin())) return false;
    struct desk_rect panel = {(form.canvas.width - 400) / 2, (form.canvas.height - 296) / 2, 400, 296};
    form.panel = panel;
    form.fields[LOGIN_NAME] = (struct desk_rect){panel.x + 24, panel.y + 84, 352, 34};
    form.fields[LOGIN_PASSWORD] = (struct desk_rect){panel.x + 24, panel.y + 156, 352, 34};
    desk_button_configure(&form.button, (struct desk_rect){panel.x + 24, panel.y + 208, 128, 34}, 1);
    bool dirty = true, announced = false, authenticated = false;
    for (;;) {
        if (form.retry_at && srv_monotonic_us() >= form.retry_at) {
            form.retry_at = 0;
            desk_button_configure(&form.button, (struct desk_rect){panel.x + 24, panel.y + 208, 128, 34}, 1);
            dirty = true;
        }
        bool submit = false;
        struct srv_key_event key;
        for (unsigned n = 0; n < 16 && gui_keyboard_read(&key) > 0 && !submit; n++) {
            dirty = true;
            submit = login_key(&form, &key);
            if (submit) break;
        }
        struct mouse_event mouse;
        for (unsigned n = 0; !submit && n < 32 && mouse_scan(&mouse) > 0; n++) {
            dirty = true;
            submit = login_mouse(&form, &mouse);
        }
        if (submit) {
            if (!form.retry_at)
                authenticated = local_account_authenticate(form.name, form.password, form.password_length, identity);
            clear_password(&form);
            if (authenticated) break;
            if (!form.retry_at) {
                if (form.failures < 3) form.failures++;
                form.retry_at = srv_monotonic_us() + (1000000L << (form.failures - 1));
                form.status = "Sign-in failed.";
                desk_button_configure(&form.button, (struct desk_rect){panel.x + 24, panel.y + 208, 128, 34}, 0);
                desk_log("desktop-auth: rejected\n");
            }
            set_focus(&form, LOGIN_PASSWORD);
        }
        if (dirty) {
            draw_login(&form);
            if (blitrect(0, 0, info.width, info.height, pixels, info.width) ||
                (fenced && gfx_present())) break;
            dirty = false;
            if (!announced) {
                desk_log("desktop-auth: prompt\n");
                announced = true;
            }
        }
        if (gui_server_wait(form.retry_at ? 5 : 10) < 0) break;
    }
    clear_password(&form);
    return authenticated;
}
