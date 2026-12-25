/* Silver owns input, decorations and surface lifetimes. The launched bundle
 * is the admitted client. Its Node child owns documents and language servers. */
#include <srvros/desk_app.h>
#include <srvros/gui.h>
#include <srvros/sys.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include "drawing.h"

static struct desk_app app;
static const struct desk_menu_item menu[] = {
    {0, DESK_MENU_HEADING, "File", ""},
    {22, 0, "Save", "Ctrl S"}, {26, 0, "Close Tab", "Ctrl W"}, {20, 0, "Quit Srvr Code", "Ctrl Q"},
    {0, DESK_MENU_HEADING, "Edit", ""},
    {29, 0, "Undo", "Ctrl Z"}, {28, 0, "Redo", "Ctrl Y"}, {9, 0, "Find", "Ctrl F"},
    {0, DESK_MENU_HEADING, "Project", ""},
    {58, 0, "Show Type", "Ctrl I"}, {59, 0, "Quick Fix", "F2"},
    {62, 0, "Toggle Vite", "F5"}, {63, 0, "Next Tab", "F6"}, {65, 0, "Next Problem", "F8"},
    {61, 0, "Terminal", "F4"}, {64, 0, "Run npm Script", "F7"},
    {19, 0, "Search Projects", "Ctrl P"},
    {0, DESK_MENU_HEADING, "Debug", ""},
    {14, 0, "Watch or Stop Node", "Ctrl K"},
    {10, 0, "Run or Stop Node", "Ctrl G"}, {7, 0, "Node Output", "Ctrl D"},
    {11, 0, "Attach Node", "Ctrl H"}, {15, 0, "Next Thread", "Ctrl L"},
    {18, 0, "Remote Sources", "Ctrl O"},
    {69, 0, "Browser or Detach", "F12"}, {16, 0, "Manage Breakpoints", "Ctrl M"},
    {23, 0, "Condition or Logpoint", "Ctrl T"}, {8, 0, "Evaluate or Watch", "Ctrl E"},
    {21, 0, "Pause or Continue", "Ctrl R"}, {13, 0, "Step Over", "Ctrl J"},
    {68, 0, "Step Into", "F11"}, {24, 0, "Step Out", "Ctrl U"}
};

static int dispatch(int fd, struct desk_packet *p) {
    struct srv_key_event k;
    char msg[100];
    int n;
    switch (p->type) {
    case DESK_CONFIGURE: {
        /* Node can still be loading its SDK image. Acknowledge initial
         * geometry immediately, before waiting on the first JS frame. */
        struct desk_canvas initial;
        if (!app.serial && desk_app_canvas(&app, &initial) == 1) {
            desk_fill(&initial, (struct desk_rect){0, 0, app.width, app.height}, 0x0e1625);
            desk_text(&initial, &desk_font_20, 28, 28, "Opening workspace...", 0x59e0c2);
            if (desk_app_present(&app) < 0) return -1;
        }
        n = snprintf(msg, sizeof(msg), "S %u %u\n", app.width, app.height);
        break;
    }
    case DESK_KEY:
        memcpy(&k, p->text, sizeof(k));
        if (!(k.flags & SRV_KEY_DOWN_EVENT) || k.usage >= 0xe0) return 0;
        n = snprintf(msg, sizeof(msg), "K %u %u %u\n", k.usage, k.codepoint, k.modifiers);
        break;
    case DESK_MENU_ACTION:
        n = snprintf(msg, sizeof(msg), "K %u 0 %u\n", p->value, p->value < 58);
        break;
    case DESK_POINTER:
        if (!(p->value & DESK_POINTER_PRESS) || !(p->value & DESK_POINTER_LEFT)) return 0;
        n = snprintf(msg, sizeof(msg), "M %d %d 1\n", p->x, p->y);
        break;
    case DESK_SCROLL:
        n = snprintf(msg, sizeof(msg), "W %d\n", p->y);
        break;
    case DESK_CLOSE_REQUEST:
        desk_app_cancel_close(&app);
        n = snprintf(msg, sizeof(msg), "K 20 0 1\n");
        break;
    default: return 0;
    }
    return write(fd, msg, n) == n ? 0 : -1;
}

static int run(int input, int output) {
    struct desk_canvas canvas;
    char line[4096], data[4096];
    size_t used = 0;
    int complete = 0;
    while (!app.closed) {
        for (unsigned count = 0; count < 32; count++) {
            struct desk_packet event;
            int r = desk_app_poll(&app, &event);
            if (r < 0) return 2;
            if (!r) break;
            if (r == 1 && dispatch(output, &event)) return 3;
        }
        desk_app_menu_tick(&app);
        if (app.closed) break;
        if (!app.width || app.pending) {
            srv_sleep_ticks(1);
            continue;
        }
        app.dirty = 1;
        int ready = desk_app_canvas(&app, &canvas);
        if (ready < 0) return 4;
        if (!ready) { srv_sleep_ticks(1); continue; }
        if (complete) {
            int r = desk_app_present(&app);
            if (r < 0) return 5;
            if (r) {
                if (write(output, "P\n", 2) != 2) return 6;
                complete = 0;
            }
            continue;
        }
        struct pollfd pipe = {.fd = input, .events = POLLIN};
        int result = poll(&pipe, 1, 16);
        if (result < 0) return 7;
        if (!result) continue;
        ssize_t n = read(input, data, sizeof(data));
        if (n <= 0) return 8;
        for (ssize_t i = 0; i < n; i++) {
            if (data[i] == '\n') {
                line[used] = 0;
                if (!strcmp(line, "Q")) return 0;
                if (!strcmp(line, "P")) complete = 1;
                else if (primitive(&canvas, line)) return 9;
                used = 0;
            } else {
                if (used == sizeof(line) - 1) return 10;
                line[used++] = data[i];
            }
        }
    }
    return 0;
}

int main(void) {
    int events[2], frames[2];
    if (srv_signal_config(SIGPIPE, SRV_SIGNAL_IGNORE) || srv_pipe(events) || srv_pipe(frames)) return 1;
    char *args[] = {"/fat/bin/node", "/vol/code/code.mjs", "--silver", "/vol", NULL};
    struct srv_exec_request req = {.path = args[0], .argv = args, .flags = SRV_EXEC_BACKGROUND,
        .stdin_fd = events[0], .stdout_fd = frames[1], .stderr_fd = -1};
    long child = srv_exec(&req);
    close(events[0]);
    close(frames[1]);
    if (child <= 0) return 1;
    if (desk_app_open(&app, "Srvr Code", 1180, 720)) return 1;
    desk_app_menus(&app, menu, sizeof(menu) / sizeof(menu[0]));
    int result = run(frames[0], events[1]);
    close(events[1]);
    close(frames[0]);
    desk_app_close(&app);
    uint64_t status = 0;
    if (srv_wait(child, &status, 0) != child || status || result) {
        printf("Code window failed %d child %llu\n", result, (unsigned long long)status);
        return 1;
    }
    puts("Code window closed");
    return 0;
}
