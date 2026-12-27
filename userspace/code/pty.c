/* One helper per PTY. Keep the shell's controlling terminal and process
 * group separate from the editor and its language servers. */
#include <srvros/desk_terminal_view.h>
#include <srvros/sys.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>

static struct desk_terminal term;
static struct desk_term_line primary[576], alternate[DESK_TERM_ROWS];
static unsigned scroll;

/* Native little-endian words: columns, rows, cursor x/y, scroll offset,
 * followed by Unicode cells. Terminal bytes never enter the drawing protocol. */
/* On exit deliver the retained history once, so completed npm tasks can
 * still be reviewed without keeping the helper or PTY alive. */
static int snapshot(int archive) {
    static uint32_t frame[5 + 576 * DESK_TERM_COLUMNS];
    unsigned history = desk_terminal_history(&term);
    if (scroll > history) scroll = history;
    frame[0] = term.columns;
    frame[1] = archive ? history + term.rows : term.rows;
    frame[2] = term.x;
    frame[3] = archive ? UINT32_MAX : term.cursor_visible && !scroll ? term.y : term.rows;
    frame[4] = scroll;
    size_t count = 5;
    unsigned first = archive ? 0 : history - scroll;
    for (unsigned y = 0; y < frame[1]; y++) {
        const struct desk_term_line *line = desk_terminal_line(&term, first + y);
        for (unsigned x = 0; x < term.columns; x++) {
            uint32_t c = line->cells[x].codepoint;
            frame[count++] = c < 32 || c > 0x10ffff ? ' ' : c;
        }
    }
    for (size_t offset = 0; offset < count * 4;) {
        ssize_t n = write(1, (char *)frame + offset, count * 4 - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) {
            struct pollfd out = {.fd=1, .events=POLLOUT};
            if (poll(&out, 1, 5000) > 0 && (out.revents & POLLOUT)) continue;
        }
        if (n <= 0) return -1;
        offset += n;
    }
    return 0;
}

static int resize(int fd, unsigned cols, unsigned rows) {
    if (!cols || cols > DESK_TERM_COLUMNS || !rows || rows > DESK_TERM_ROWS) return -1;
    struct srv_winsize size = {.row=rows, .col=cols, .xpixel=cols*10, .ypixel=rows*22};
    if (desk_terminal_resize(&term, cols, rows)) return -1;
    return srv_ioctl(fd, SRV_TIOCSWINSZ, &size) < 0 ? -1 : 0;
}

static int pump(int master, long pid) {
    uint32_t input[3];
    size_t used = 0, queued = 0;
    char pending[4096], output[4096];
    uint64_t status = 0;
    int exited = 0;
    for (;;) {
        struct pollfd fds[] = {{.fd = 0, .events = POLLIN},
            {.fd = master, .events = POLLIN | (queued ? POLLOUT : 0)}};
        int ready = poll(fds, 2, exited ? 0 : 100);
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0) break;
        int dirty = 0;
        if (fds[0].revents && queued + 32 <= sizeof(pending)) {
            ssize_t n = read(0, (char *)input + used, sizeof(input) - used);
            if (n <= 0) break;
            used += n;
            if (used == sizeof(input)) {
                used = 0;
                if (input[0] == 0) {
                    if (resize(master, input[1], input[2])) break;
                } else if (input[0] == 1) {
                    if (input[1]) scroll += term.rows;
                    else scroll = scroll > term.rows ? scroll - term.rows : 0;
                } else {
                    struct srv_key_event key = {.usage=input[0], .codepoint=input[1],
                        .modifiers=input[2], .flags=SRV_KEY_DOWN_EVENT};
                    queued += desk_terminal_key(&term, &key, pending + queued, sizeof(pending) - queued);
                    scroll = 0;
                }
                dirty = 1;
            }
        }
        if (queued) {
            long n = srv_write(master, pending, queued);
            if (n > 0) {
                queued -= n;
                memmove(pending, pending + n, queued);
            } else if (n != SRV_ERR_AGAIN && n != SRV_ERR_INTR) queued = 0;
        }
        int drained = 0;
        for (int i = 0; i < 8; i++) {
            long n = srv_read(master, output, sizeof(output));
            if (n <= 0) { drained = 1; break; }
            desk_terminal_feed(&term, output, n);
            dirty = 1;
        }
        if (term.reply_size && queued + DESK_TERM_REPLY <= sizeof(pending))
            queued += desk_terminal_reply(&term, pending + queued, sizeof(pending) - queued);
        if (dirty && snapshot(0)) break;
        if (exited && drained) {
            if (snapshot(1)) return 125;
            return (int)status;
        }
        if (!exited) {
            long r = srv_wait(pid, &status, SRV_WAIT_NOHANG);
            if (r == pid) exited = 1;
            else if (r < 0 && r != SRV_ERR_INTR) break;
        }
    }
    /* Editor closed its input. Hanging up the master signals the foreground
     * process group, including a running foreground command. */
    close(master);
    if (!exited) {
        long r;
        do r = srv_wait(pid, &status, 0); while (r == SRV_ERR_INTR);
    }
    return 125;
}

int main(int argc, char **argv) {
    int pair[2];
    if ((argc != 3 && argc != 4) || srv_pty_create(pair) < 0 ||
        srv_fcntl(pair[0], SRV_F_SETFL, SRV_FD_NONBLOCK) < 0 ||
        desk_terminal_init(&term, primary, 576, alternate, 80, 8) ||
        resize(pair[0], atoi(argv[1]), atoi(argv[2]))) return 125;
    char *shell[] = {"/fat/bin/sh", NULL};
    char *script[] = {"/fat/bin/npm", "run", "--", argv[3], NULL};
    char **args = argc == 4 ? script : shell;
    struct srv_exec_request request = {.path=args[0], .argv=args, .envp=environ,
        .flags=SRV_EXEC_BACKGROUND, .stdin_fd=pair[1], .stdout_fd=pair[1], .stderr_fd=pair[1],
        .process_group=UINT64_MAX, .foreground=1};
    long pid = srv_exec(&request);
    close(pair[1]);
    if (pid <= 0) return 126;
    srv_signal_config(SIGPIPE, SRV_SIGNAL_IGNORE);
    return pump(pair[0], pid);
}
