#include <srvros/app_bundle.h>
#include <srvros/app_store.h>
#include <srvros/exec_limits.h>
#include <srvros/account_store_session.h>
#ifndef SRVAPP_HOST
#include <srvros/desktop.h>
#include <srvros/sys.h>
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

static void usage(FILE *stream) {
    fputs("Usage: srvapp inspect ID-or-PATH\n"
          "       srvapp install PATH\n"
          "       srvapp open ID-or-PATH\n"
          "       srvapp run ID-or-PATH [-- ARG ...]\n", stream);
}

static int open_on_desktop(const char *root) {
#ifndef SRVAPP_HOST
    size_t length=strlen(root)+1;
    for(size_t offset=0;offset<length;) {
        struct desk_packet p=desk_packet_new(DESK_LAUNCH);
        size_t n=length-offset;
        if(n>sizeof(p.text))n=sizeof(p.text);
        p.surface=DESK_LAUNCH_TERMINAL;p.serial=offset;p.height=n;p.width=offset+n==length;
        memcpy(p.text,root+offset,n);
        if(desk_send(0,&p)) {
            fputs("srvapp: could not send the desktop request\n",stderr);
            return 1;
        }
        offset+=n;
    }
    uint64_t start=srv_ticks();
    while(srv_ticks()-start<300) {
        struct desk_packet reply;
        uint64_t source;
        int received=desk_receive(&source,&reply);
        if(received<0)break;
        if(received==1 && reply.type==DESK_OPEN_REPLY && reply.surface==DESK_LAUNCH_TERMINAL) {
            if(reply.value==DESK_OPEN_OK)return 0;
            fputs("srvapp: desktop refused the bundle request\n",stderr);
            return 1;
        }
        srv_sleep_ticks(2);
    }
    fputs("srvapp: desktop did not acknowledge the request\n",stderr);
#else
    (void)root;
    fputs("srvapp: open requires a SrvrOS Desktop Terminal\n",stderr);
#endif
    return 1;
}

static enum srv_bundle_result load(const char *value, int by_path, const char *home,
                                   struct srv_bundle *bundle) {
    if (by_path) return srv_bundle_open(value, bundle);
    enum srv_bundle_result result = srv_bundle_find(value, bundle);
    if (result == SRV_BUNDLE_MISSING && home && strncmp(value, "srvros.", 7))
        result = srv_bundle_find_profile(home, value, bundle);
    return result;
}

int main(int argc, char **argv) {
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        usage(stdout);
        return 0;
    }
    int inspect = argc == 3 && !strcmp(argv[1], "inspect");
    int install = argc == 3 && !strcmp(argv[1], "install");
    int open = argc == 3 && !strcmp(argv[1], "open");
    int run = argc >= 3 && !strcmp(argv[1], "run") && (argc == 3 || !strcmp(argv[3], "--"));
    if (!inspect && !install && !open && !run) {
        usage(stderr);
        return 2;
    }
    struct srv_bundle bundle;
    struct srv_profile_session profile;
    const char *home = srv_profile_session_from_env(&profile) && srv_profile_has_store(&profile) ? profile.home : NULL;
    if (install && !home) {
        fputs("srvapp: install requires an active persistent profile\n", stderr);
        return 1;
    }
    int by_path = install || strchr(argv[2], '/') ||
        (srv_bundle_named(argv[2]) && !access(argv[2], F_OK));
    char *resolved = by_path ? realpath(argv[2], NULL) : NULL;
    enum srv_bundle_result result = SRV_BUNDLE_OK;
    if (by_path && !resolved) result = errno == ENOENT ? SRV_BUNDLE_MISSING : SRV_BUNDLE_IO;
    const char *selector = by_path ? resolved : argv[2];
    int lock = SRV_BUNDLE_NO_LOCK;
    if (result == SRV_BUNDLE_OK && (run || open)) {
        lock = srv_bundle_launch_lock(home, selector);
        if (lock == SRV_BUNDLE_LOCK_ERROR) result = SRV_BUNDLE_IO;
    }
    if (result == SRV_BUNDLE_OK) result = load(selector, by_path, home, &bundle);
    free(resolved);
    if (result != SRV_BUNDLE_OK) {
        fprintf(stderr, "srvapp: %s: %s\n", argv[2], srv_bundle_error(result));
        if ((run || open) && !by_path && result == SRV_BUNDLE_INVALID &&
            srv_package_recover_launch(home, argv[2], lock))
            fprintf(stderr, "srvapp: restored previous release of %s. Launch again to use it.\n", argv[2]);
        return 1;
    }
    if (install) {
        struct srv_bundle version;
        result = srv_bundle_find(bundle.id, &version);
        if (result != SRV_BUNDLE_MISSING || !strncmp(bundle.id, "srvros.", 7)) {
            fprintf(stderr, "srvapp: %s is reserved or is already provided by the system\n", bundle.id);
            return 1;
        }
        result = srv_bundle_install(home, &bundle, &version);
        if (result != SRV_BUNDLE_OK) {
            fprintf(stderr, "srvapp: install %s: %s\n", bundle.id, srv_bundle_error(result));
            return 1;
        }
        printf("Installed %s (%s) %s\n", version.name, version.id, version.version);
        return 0;
    }
    if (inspect) {
        printf("%s (%s) %s\n%s\n", bundle.name, bundle.id, bundle.version, bundle.executable);
        return 0;
    }
    if (open) {
        int rc = open_on_desktop(bundle.root);
        if (lock >= 0) close(lock);
        return rc;
    }
    char *args[SRV_EXEC_ARGS_MAX + 1] = {bundle.executable};
    if (argc > SRV_EXEC_ARGS_MAX + 3) {
        fputs("srvapp: too many arguments\n", stderr);
        return 2;
    }
    for (int i = 4; i < argc; i++) args[i - 3] = argv[i];
    if (setenv(SRV_BUNDLE_ROOT_ENV, bundle.root, 1)) {
        perror("srvapp: environment");
        return 1;
    }
    /* Direct exec remains the default. An opted-in upgrade needs a parent
     * to obtain the real signal, not a guessed shell exit code. */
    struct srv_package_watch watch;
    if (!by_path && lock >= 0 && srv_package_watch_start(home, bundle.root, &watch)) {
        pid_t child;
        int error = posix_spawn(&child, bundle.executable, NULL, NULL, args, environ);
        if (!error) {
            close(lock);
            int status;
            pid_t waited;
            do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
            if (waited != child) {
                perror("srvapp: wait");
                return 1;
            }
            if (srv_package_watch_finish(&watch, status))
                fprintf(stderr, "srvapp: restored previous release of %s after crash. Launch again to use it.\n", argv[2]);
            return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
        }
        errno = error;
    } else execv(bundle.executable, args);
    int rejected = errno == ENOEXEC;
    perror("srvapp: exec");
    if (rejected && !by_path && srv_package_recover_launch(home, argv[2], lock))
        fprintf(stderr, "srvapp: restored previous release of %s. Launch again to use it.\n", argv[2]);
    return 1;
}
