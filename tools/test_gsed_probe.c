/* Exercise a real write error using an inherited read-only descriptor. */
#include <srvros/sys.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
    char *argv[] = {"/fat/bin/gsed", "s/x/X/g", "/fat/gsed-test/small", NULL};
    char *envp[] = {"PATH=/fat/bin", "LC_ALL=C", NULL};
    int output = open("/fat/gsed-test/small", O_RDONLY);
    if (output < 0) return 1;
    struct srv_exec_request request = {
        .path = argv[0], .argv = argv, .envp = envp,
        .flags = SRV_EXEC_BACKGROUND, .stdin_fd = STDIN_FILENO,
        .stdout_fd = output, .stderr_fd = STDERR_FILENO,
        .process_group = UINT64_MAX,
    };
    long pid = srv_exec(&request);
    close(output);
    if (pid <= 0) return 1;
    uint64_t status = UINT64_MAX;
    for (int tick = 0; tick < 1500; ++tick) {
        long done = srv_wait(pid, &status, SRV_WAIT_NOHANG);
        if (done < 0) return 1;
        if (done == pid) {
            printf("gsed-probe: readonly stdout status=%llu\n",
                   (unsigned long long)status);
            return status != 4;
        }
        srv_sleep_ticks(1);
    }
    srv_kill_signal(pid, SRV_SIGNAL_KILL);
    srv_wait(pid, &status, 0);
    return 1;
}
