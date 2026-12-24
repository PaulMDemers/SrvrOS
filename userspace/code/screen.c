/* Full-screen SrvrUI backend. The editor sends newline-delimited drawing
 * commands and waits for a frame acknowledgement before sending another. */
#include <srvros/desk_render.h>
#include <srvros/gfx.h>
#include <srvros/gui.h>
#include <srvros/mouse.h>
#include <srvros/mouse_position.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct desk_canvas canvas;
static uint32_t *previous;

static int present(void) {
    int width = canvas.width, height = canvas.height;
    size_t row = width * sizeof(uint32_t);
    for (int y = 0; y < height;) {
        int n = height - y > 16 ? 16 : height - y;
        uint32_t *pixels = canvas.pixels + y * width;
        uint32_t *old = previous + y * width;
        if (memcmp(old, pixels, n * row)) {
            if (blitrect(0, y, width, n, pixels, width)) return -1;
            memcpy(old, pixels, n * row);
        }
        y += n;
    }
    return 0;
}

static int draw(char *line) {
    char *p = line + 1;
    if (*line == 'P') {
        if (present()) return -1;
        puts("P");
        fflush(stdout);
        return 0;
    }
    if (*line != 'T' && *line != 'R') return -1;
    long fields[5];
    for (unsigned i = 0; i < (*line == 'T' ? 4u : 5u); ++i) {
        if (*p != ' ') return -1;
        char *end;
        fields[i] = strtol(++p, &end, 10);
        if (p == end || fields[i] < 0 || fields[i] > (i ? 16384 : 0xffffff)) return -1;
        p = end;
    }
    int x = fields[1], y = fields[2];
    if (*line == 'R') {
        desk_fill(&canvas, (struct desk_rect){x, y, fields[3], fields[4]}, fields[0]);
    } else if (*p == ' ') {
        const struct desk_font *font = fields[3] == 1 ? &desk_font_16 :
            fields[3] == 2 ? &desk_font_20 : &desk_font_mono_16;
        desk_text(&canvas, font, x, y, p + 1, fields[0]);
    } else return -1;
    return 0;
}

static int run(void) {
    char line[4096], data[4096];
    size_t used = 0;
    unsigned x = canvas.width / 2, y = canvas.height / 2, pressed = 0;
    printf("S %d %d\n", canvas.width, canvas.height);
    fflush(stdout);
    for (;;) {
        struct srv_key_event key;
        int result;
        while ((result = gui_keyboard_read(&key)) == 1) {
            if ((key.flags & SRV_KEY_DOWN_EVENT) && key.usage < 0xe0) {
                printf("K %u %u %u\n", key.usage, key.codepoint, key.modifiers);
                fflush(stdout);
            }
        }
        if (result < 0) return 2;
        struct mouse_event mouse;
        for (unsigned count = 0; count < 32 && mouse_scan(&mouse) > 0; ++count) {
            unsigned old_x = x, old_y = y;
            x = mouse_position_axis(x, mouse.dx, mouse.flags, canvas.width);
            y = mouse_position_axis(y, mouse.dy, mouse.flags, canvas.height);
            unsigned down = (mouse.flags & MOUSE_CANCEL) ? 0 : mouse.buttons & MOUSE_LEFT;
            if (x != old_x || y != old_y || (down && !pressed)) {
                printf("M %u %u %u\n", x, y, down && !pressed);
                fflush(stdout);
            }
            pressed = down;
        }
        struct pollfd input = {.fd = 0, .events = POLLIN};
        int ready = poll(&input, 1, 16);
        if (ready < 0) return 3;
        if (!ready) continue;
        ssize_t n = read(0, data, sizeof(data));
        if (!n) return used ? 4 : 0;
        if (n < 0) return 4;
        for (ssize_t i = 0; i < n; ++i) {
            if (data[i] == '\n') {
                line[used] = 0;
                if (!used || draw(line)) return 5;
                used = 0;
            } else {
                if (used == sizeof(line) - 1) return 6;
                line[used++] = data[i];
            }
        }
    }
}

int main(void) {
    struct gfx_info info = {0};
    if (gfx_info(&info) || info.width < 800 || info.height < 600 ||
        info.width > 4096 || info.height > 4096) return 7;
    size_t bytes = info.width * info.height * sizeof(uint32_t);
    uint32_t *pixels = calloc(1, bytes);
    previous = malloc(bytes);
    if (!pixels || !previous) return 8;
    memset(previous, 0xff, bytes);
    desk_canvas_init(&canvas, pixels, info.width, info.height, info.width);
    if (gui_register_server() || gui_keyboard_mode(1)) return 9;
    if (gfx_console_mute(1)) return 10;
    int result = run();
    gui_keyboard_mode(0);
    gfx_console_mute(0);
    return result;
}
