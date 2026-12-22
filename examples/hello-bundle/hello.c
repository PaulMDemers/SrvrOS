#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <srvros/app_bundle.h>
#include <srvros/desk_app.h>

static struct desk_app app;

int main(int argc, char **argv) {
    char path[SRV_BUNDLE_PATH], greeting[96];
    if (!srv_bundle_resource_path(path, sizeof(path), "greeting.txt")) {
        fputs("Launch Hello with srvapp to locate its resources.\n", stderr);
        return 1;
    }
    FILE *file = fopen(path, "r");
    if (!file) {
        perror(path);
        return 1;
    }
    char *line = fgets(greeting, sizeof(greeting), file);
    if (fclose(file) || !line) {
        fputs("Cannot read the greeting.\n", stderr);
        return 1;
    }
    greeting[strcspn(greeting, "\r\n")] = 0;
    if (argc == 2 && !strcmp(argv[1], "--check")) {
        printf("Bundle resource: %s\n", greeting);
        return 0;
    }

    if (desk_app_open(&app, "Hello", 400, 180)) return 1;
    while (!app.closed && !app.failed) {
        struct desk_packet event;
        int received = desk_app_poll(&app, &event);
        if (received < 0 || (received == 1 && event.type == DESK_CLOSE_REQUEST)) break;
        struct desk_canvas canvas;
        if (desk_app_canvas(&app, &canvas) == 1) {
            desk_fill(&canvas, canvas.clip, 0x112844);
            desk_fill(&canvas, (struct desk_rect){24, 24, 42, 4}, 0x59dfbe);
            desk_text(&canvas, &desk_font_20, 24, 44, greeting, 0xffffff);
            desk_text(&canvas, &desk_font_16, 24, 82, "Built on SrvrOS with TinyCC", 0xa2cce6);
            if (desk_app_present(&app) < 0) break;
        }
        if (!received && desk_app_wait(&app, 10) < 0) usleep(10000);
    }
    desk_app_close(&app);
    return app.failed;
}
