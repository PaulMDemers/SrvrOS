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
#include <sys/stat.h>
#include <unistd.h>

enum form_action { FORM_WAIT, FORM_SUBMIT, FORM_CANCEL };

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
    struct desk_rect panel, submit;
    struct auth_field fields[5];
    struct desk_button button;
    unsigned count, focus, secret_start;
    int x, y, buttons;
    unsigned failures;
    long retry_at;
    const char *status;
    bool enroll;
};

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

static void draw_form(struct auth_form *form) {
    struct desk_canvas *canvas = &form->canvas;
    struct desk_rect panel = form->panel;
    const struct desk_theme *theme = &desk_theme_quiet;
    struct desk_rect screen = {0, 0, canvas->width, canvas->height};
    desk_clip(canvas, screen);
    desk_theme_gradient(canvas, screen, 0x325478, 0x89a7be);
    desk_theme_panel(canvas, panel, theme, 0, 0);
    desk_text(canvas, &desk_font_20, panel.x + 24, panel.y + 20,
              form->enroll ? "Add a local account" : "Sign in to SrvrOS", theme->text);
    for (unsigned i = 0; i < form->count; i++) draw_field(form, i);
    desk_button_draw(canvas, &form->button, form->enroll ? "Add Account" : "Sign In", theme);
    if (form->status)
        desk_label_ellipsis(canvas, (struct desk_rect){panel.x + 24, panel.y + panel.h - 35, panel.w - 48, 24},
                            &desk_font_16, form->status, theme->text);
    desk_fill(canvas, (struct desk_rect){form->x - 1, form->y - 5, 3, 11}, 0x18212d);
    desk_fill(canvas, (struct desk_rect){form->x - 5, form->y - 1, 11, 3}, 0x18212d);
    desk_fill(canvas, (struct desk_rect){form->x, form->y - 4, 1, 9}, 0xffffff);
    desk_fill(canvas, (struct desk_rect){form->x - 4, form->y, 9, 1}, 0xffffff);
}

static void set_focus(struct auth_form *form, unsigned focus) {
    form->focus = focus;
    desk_button_event(&form->button, (struct desk_widget_event){
        .type = focus == form->count ? DESK_WIDGET_FOCUS_IN : DESK_WIDGET_FOCUS_OUT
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
        unsigned step = key->modifiers & SRV_KEY_SHIFT ? form->count : 1;
        set_focus(form, (form->focus + step) % (form->count + 1));
    } else if (key->usage == SRV_KEY_ESCAPE) {
        if (form->enroll) return FORM_CANCEL;
        clear_secrets(form);
        set_focus(form, 0);
    } else if (key->usage == SRV_KEY_ENTER && !(key->flags & SRV_KEY_REPEAT)) {
        if (form->focus + 1 >= form->count) return FORM_SUBMIT;
        set_focus(form, form->focus + 1);
    } else if (form->focus == form->count) {
        if (key->usage == SRV_KEY_SPACE && !(key->flags & SRV_KEY_REPEAT)) return FORM_SUBMIT;
    } else {
        struct auth_field *field = &form->fields[form->focus];
        if (key->usage == SRV_KEY_BACKSPACE && field->length) field->value[--field->length] = 0;
        else if (!(key->modifiers & (SRV_KEY_CTRL | SRV_KEY_ALT | SRV_KEY_META)) &&
                 key->codepoint >= ' ' && key->codepoint <= '~' && field->length <= field->limit)
            field->value[field->length++] = (char)key->codepoint;
    }
    return FORM_WAIT;
}

static bool form_mouse(struct auth_form *form, const struct mouse_event *event) {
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
    }
    return desk_button_event(&form->button, pointer) & DESK_WIDGET_ACTIVATED;
}

static void layout_form(struct auth_form *form) {
    bool enroll = form->enroll;
    int width = enroll ? 496 : 400, height = enroll ? 422 : 296;
    struct desk_rect panel = {(form->canvas.width - width) / 2, (form->canvas.height - height) / 2, width, height};
    form->panel = panel;
    form->count = enroll ? 5 : 2;
    form->secret_start = enroll ? 3 : 1;
    const char *const enrollment[] = {"Username", "User ID (UID)", "Group ID (GID)", "Password", "Confirm password"};
    for (unsigned i = 0; i < form->count; i++) {
        bool secret = i >= form->secret_start;
        form->fields[i] = (struct auth_field){
            .rect = {panel.x + 24, panel.y + (enroll ? 74 + 56 * (int)i : 84 + 72 * (int)i), width - 48, 32},
            .label = enroll ? enrollment[i] : enrollment[secret ? 3 : 0],
            .limit = secret ? LOCAL_AUTH_PASSWORD_MAX : i ? 10 : LOCAL_AUTH_NAME_MAX,
            .secret = secret
        };
    }
    form->submit = (struct desk_rect){panel.x + 24, panel.y + (enroll ? 349 : 208), 128, 34};
    desk_button_configure(&form->button, form->submit, 1);
}

static bool submit_enrollment(struct auth_form *form) {
    uint32_t uid, gid;
    const char *password = form->fields[3].value;
    if (local_account_parse_id(form->fields[1].value, &uid) ||
        local_account_parse_id(form->fields[2].value, &gid)) {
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

/* Process teardown releases display ownership and input after the form exits. */
static enum form_action run_form(struct auth_form *form, struct local_session_identity *identity) {
    struct gfx_info info = {0};
    if (gfx_info(&info) || info.width < 640 || info.height < 480 ||
        info.width > 3840 || info.height > 2160) return FORM_WAIT;
    uint32_t *pixels = desk_pixels_alloc(info.width, info.height);
    bool fenced = info.flags & GFX_FLAG_FENCED_PRESENT;
    if (!pixels || desk_canvas_init_scaled(&form->canvas, pixels, info.width, info.height, info.width, 1) ||
        gui_register_server() || gfx_console_mute(1) || gui_keyboard_mode(1) ||
        (fenced && gfx_present_begin())) return FORM_WAIT;
    form->x = info.width / 2;
    form->y = info.height / 2;
    layout_form(form);
    bool dirty = true, announced = false;
    enum form_action result = FORM_WAIT;
    for (;;) {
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
            if (form_mouse(form, &mouse)) action = FORM_SUBMIT;
        }
        if (action == FORM_CANCEL) {
            result = FORM_CANCEL;
            break;
        }
        if (action == FORM_SUBMIT && !form->retry_at) {
            const struct auth_field *password = &form->fields[form->secret_start];
            bool accepted = form->enroll ? submit_enrollment(form) :
                local_account_authenticate(form->fields[0].value, password->value, password->length, identity);
            clear_secrets(form);
            if (accepted) {
                result = FORM_SUBMIT;
                break;
            }
            if (!form->enroll) {
                if (form->failures < 3) form->failures++;
                form->retry_at = srv_monotonic_us() + (1000000L << (form->failures - 1));
                form->status = "Sign-in failed.";
                desk_button_configure(&form->button, form->submit, 0);
                set_focus(form, form->secret_start);
                desk_log("desktop-auth: rejected\n");
            }
        }
        if (dirty) {
            draw_form(form);
            if (blitrect(0, 0, info.width, info.height, pixels, info.width) ||
                (fenced && gfx_present())) break;
            dirty = false;
            if (!announced) {
                desk_log(form->enroll ? "desktop-enroll: prompt\n" : "desktop-auth: prompt\n");
                announced = true;
            }
        }
        if (gui_server_wait(form->retry_at ? 5 : 10) < 0) break;
    }
    clear_secrets(form);
    return result;
}

bool local_desktop_prompt(const char *status, struct local_session_identity *identity) {
    struct auth_form form = {.status = status};
    return run_form(&form, identity) == FORM_SUBMIT;
}

int local_desktop_enroll(void) {
    if (geteuid() != 0) return 1;
    struct auth_form form = {.enroll = true, .status = "Use a unique name, UID and GID. Esc returns to recovery."};
    enum form_action result = run_form(&form, NULL);
    if (result == FORM_SUBMIT) desk_log("desktop-enroll: account added\n");
    if (result == FORM_CANCEL) desk_log("desktop-enroll: canceled\n");
    return result == FORM_WAIT;
}
