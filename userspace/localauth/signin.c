#include "accounts.h"
#include "console.h"
#include "crypto.h"
#include "desktop_login.h"
#include "../deskd/session_supervisor.h"

#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <srvros/desk_log.h>
#include <srvros/gfx.h>
#include <srvros/local_auth.h>
#include <srvros/process_credentials.h>
#include <srvros/sys.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define SESSION_PATH "/fat/bin/local-session"
#define DESKTOP_PATH "/fat/bin/deskd"
#define SESSION_RETIRE_US 10000000

enum session_result { SESSION_CLOSED, SESSION_UNAVAILABLE, SESSION_UNSAFE };

static bool trusted_directory(const char *path) {
    struct stat directory;
    return stat(path, &directory) == 0 && S_ISDIR(directory.st_mode) &&
        directory.st_uid == 0 && !(directory.st_mode & 0022);
}

static bool admissible_session(const struct local_session_identity *account, const char *path) {
    struct stat home, executable;
    return trusted_directory("/fat/home") && trusted_directory("/fat/bin") &&
        stat(account->home, &home) == 0 && S_ISDIR(home.st_mode) &&
        home.st_uid == account->uid && home.st_gid == account->gid &&
        (home.st_mode & 07777) == 0700 &&
        stat(path, &executable) == 0 && S_ISREG(executable.st_mode) &&
        executable.st_uid == 0 && executable.st_gid == 0 &&
        (executable.st_mode & 07777) == 0755;
}

static long launch_session(uint64_t scope, int slave, const struct local_session_identity *account) {
    char home[sizeof("HOME=") + LOCAL_AUTH_HOME_MAX];
    char uid[21], gid[21];
    if (snprintf(home, sizeof(home), "HOME=%s", account->home) >= (int)sizeof(home))
        return SRV_ERR_INVAL;
    snprintf(uid, sizeof(uid), "%" PRIu32, account->uid);
    snprintf(gid, sizeof(gid), "%" PRIu32, account->gid);
    char *argv[] = {SESSION_PATH, "--enter", uid, gid, NULL};
    char *envp[] = {home, NULL};
    struct srv_exec_request request = {
        .path = SESSION_PATH, .argv = argv, .envp = envp,
        .flags = SRV_EXEC_BACKGROUND | SRV_EXEC_SET_SIGNAL_DEFAULT,
        .stdin_fd = slave, .stdout_fd = slave, .stderr_fd = slave,
        .process_group = UINT64_MAX, .foreground = 1,
        .signal_default = UINT64_C(1) << SIGINT
    };
    struct srv_scope_exec scoped = {
        .version = SRV_SCOPE_VERSION, .size = sizeof(scoped), .request = &request
    };
    return srv_session_scope(SRV_SCOPE_EXEC, scope, &scoped);
}

static bool retire_session(uint64_t scope, long child, bool waited) {
    if (srv_session_scope(SRV_SCOPE_REVOKE, scope, NULL) != 0) return false;
    if (srv_session_scope(SRV_SCOPE_TERMINATE, scope, NULL) != 0) return false;
    long deadline = srv_monotonic_us() + SESSION_RETIRE_US;
    do {
        if (child > 0 && !waited) {
            uint64_t status;
            long result = srv_wait(child, &status, SRV_WAIT_NOHANG);
            if (result == child) waited = true;
            else if (result && result != SRV_ERR_INTR) return false;
        }
        for (unsigned i = 0; i < 16; i++) {
            long result = srv_session_scope(SRV_SCOPE_REAP_RETIRED, scope, NULL);
            if (result < 0) return false;
            if (!result) break;
        }
        struct srv_scope_status state = {
            .version = SRV_SCOPE_VERSION, .size = sizeof(state)
        };
        if (srv_session_scope(SRV_SCOPE_STATUS, scope, &state) != 0 || !state.revoked)
            return false;
        if (!state.members)
            return srv_session_scope(SRV_SCOPE_RELEASE, scope, NULL) == 0;
        srv_sleep_ticks(1);
    } while (srv_monotonic_us() < deadline);
    return false;
}

/* Physical console VMIN=0 makes this a nonblocking discard with no echo. */
static bool discard_console_input(void) {
    unsigned char byte;
    for (unsigned i = 0; i < 4096; i++) {
        long count = srv_read(STDIN_FILENO, &byte, 1);
        if (!count) return true;
        if (count != 1 && count != SRV_ERR_INTR) return false;
    }
    return false;
}

/* One bounded read each turn leaves time to check the leader and relay input. */
static long forward_output(int master) {
    char data[256];
    long count = srv_read(master, data, sizeof(data));
    if (count == SRV_ERR_AGAIN || count == SRV_ERR_INTR) return 0;
    if (count <= 0) return count;
    for (long done = 0; done < count;) {
        long sent = srv_write(STDOUT_FILENO, data + done, (size_t)(count - done));
        if (sent == SRV_ERR_INTR) continue;
        if (sent <= 0) return SRV_ERR_IO;
        done += sent;
    }
    return count;
}

static bool relay_session(int master, long child, uint64_t *status, bool *waited) {
    bool started = false, pending = false;
    unsigned char byte = 0;
    for (;;) {
        long exited = srv_wait(child, status, SRV_WAIT_NOHANG);
        if (exited == child) {
            *waited = true;
            return true;
        }
        if (exited && exited != SRV_ERR_INTR) return false;
        struct srv_pollfd fds[] = {
            {.fd = master, .events = SRV_POLLIN},
            {.fd = started && !pending ? STDIN_FILENO : -1, .events = SRV_POLLIN}
        };
        long ready = srv_poll(fds, 2, 25);
        if (ready == SRV_ERR_INTR) continue;
        if (ready < 0 || (fds[0].revents & (SRV_POLLERR | SRV_POLLNVAL))) return false;
        if (fds[0].revents & SRV_POLLIN) {
            long count = forward_output(master);
            if (count < 0) return false;
            /* The trusted entry code produces no output before dropping. */
            if (count) started = true;
        }
        if (fds[0].revents & SRV_POLLHUP) {
            srv_sleep_ticks(1);
            continue;
        }
        if (fds[1].revents & SRV_POLLIN) {
            long count = srv_read(STDIN_FILENO, &byte, 1);
            if (count < 0 && count != SRV_ERR_INTR) return false;
            pending = count == 1 && ((byte >= ' ' && byte <= '~') ||
                byte == '\n' || byte == '\r' || byte == 127 || byte == '\b' ||
                byte == 3 || byte == 4 || byte == 21);
            if (byte == '\b') byte = 127;
        }
        if (pending) {
            long count = srv_write(master, &byte, 1);
            if (count == 1) pending = false;
            else if (count != SRV_ERR_AGAIN && count != SRV_ERR_INTR && count != SRV_ERR_PERM)
                return false;
            /* A closing slave can refuse input before wait reports its exit. */
        }
    }
}

static enum session_result run_session(const struct local_session_identity *account) {
    if (!admissible_session(account, SESSION_PATH)) return SESSION_UNAVAILABLE;
    struct termios saved, terminal;
    if (tcgetattr(STDIN_FILENO, &saved) < 0) return SESSION_UNSAFE;
    int pty[2];
    if (srv_pty_create(pty) < 0) return SESSION_UNAVAILABLE;
    bool configured = srv_fcntl(pty[0], SRV_F_SETFL, SRV_FD_NONBLOCK) == 0 &&
        tcgetattr(pty[1], &terminal) == 0;
    if (configured) {
        /* The physical console already handles line-ending translation. */
        terminal.c_oflag &= ~OPOST;
        configured = tcsetattr(pty[1], TCSANOW, &terminal) == 0;
    }
    struct termios relay = saved;
    relay.c_lflag &= ~(ECHO | ICANON | ISIG);
    relay.c_cc[VMIN] = 0;
    bool console = configured && tcsetattr(STDIN_FILENO, TCSANOW, &relay) == 0;
    bool clean_input = console && discard_console_input();
    uint64_t scope = 0, status = 0;
    long child = -1;
    bool waited = false;
    bool created = clean_input && srv_session_scope(SRV_SCOPE_CREATE, 0, &scope) == 0;
    if (created) child = launch_session(scope, pty[1], account);
    bool closed_slave = srv_close(pty[1]) == 0;
    bool relayed = child > 0 && closed_slave && relay_session(pty[0], child, &status, &waited);
    bool retired = !created || retire_session(scope, child, waited);
    if (relayed && retired) {
        /* The retired scope cannot refill the PTY while the tail is drained. */
        long count;
        do {
            count = forward_output(pty[0]);
        } while (count > 0);
        relayed = count == 0;
    }
    bool closed_master = srv_close(pty[0]) == 0;
    bool drained = console && discard_console_input();
    bool restored = tcsetattr(STDIN_FILENO, TCSANOW, &saved) == 0;
    if (!retired || !closed_slave || !closed_master || !restored ||
        (configured && (!clean_input || !drained))) return SESSION_UNSAFE;
    if (!relayed || status == 126 || status == 127) return SESSION_UNAVAILABLE;
    if (status == 128 + SIGINT) puts("Session interrupted.");
    else if (status) puts("Session crashed.");
    puts("Session closed.");
    return SESSION_CLOSED;
}

/* Bound guessing on the shared console, including unknown account names. */
static bool delay_failure(unsigned failures) {
    struct timespec delay = {.tv_sec = (time_t)(1u << (failures - 1))};
    while (nanosleep(&delay, &delay) < 0) {
        if (errno != EINTR) return false;
    }
    return true;
}

static bool transfer_identity(int fd, struct local_session_identity *identity, bool send) {
    char *bytes = (char *)identity;
    for (size_t offset = 0; offset < sizeof(*identity);) {
        size_t remaining = sizeof(*identity) - offset;
        long count = send ? srv_write(fd, bytes + offset, remaining)
                          : srv_read(fd, bytes + offset, remaining);
        if (count == SRV_ERR_INTR) continue;
        if (count <= 0 || (size_t)count > remaining) return false;
        offset += (size_t)count;
    }
    return true;
}

static bool wait_for_child(long child, uint64_t *status) {
    long waited;
    do {
        waited = srv_wait(child, status, 0);
    } while (waited == SRV_ERR_INTR);
    return waited == child;
}

static enum local_desktop_prompt_result prompt_account(const char *message,const char *locked_name,bool can_return,
    struct local_session_identity *identity) {
    int channel[2];
    if(srv_pipe(channel))return LOCAL_PROMPT_FAILED;
    pid_t child = fork();
    if (!child) {
        srv_close(channel[0]);
        enum local_desktop_prompt_result result=local_desktop_prompt(message,locked_name,can_return,identity);
        if(result==LOCAL_PROMPT_AUTHENTICATED && !transfer_identity(channel[1],identity,true))result=LOCAL_PROMPT_FAILED;
        local_auth_wipe(identity, sizeof(*identity));
        srv_close(channel[1]);
        _exit(result);
    }
    bool closed_write = srv_close(channel[1]) == 0;
    bool received = child > 0 && closed_write && transfer_identity(channel[0], identity, false);
    bool closed_read = srv_close(channel[0]) == 0;
    uint64_t status = 1;
    bool waited = child > 0 && wait_for_child(child, &status);
    if(!closed_read || !closed_write || !waited || gfx_console_muted()!=0)return LOCAL_PROMPT_FAILED;
    if(status==LOCAL_PROMPT_AUTHENTICATED && received)return LOCAL_PROMPT_AUTHENTICATED;
    if(can_return && status==LOCAL_PROMPT_RETURN && !received)return LOCAL_PROMPT_RETURN;
    if(locked_name && status==LOCAL_PROMPT_SWITCH && !received)return LOCAL_PROMPT_SWITCH;
    return LOCAL_PROMPT_FAILED;
}

/* Users publish explicitly by copying into their own directory and granting
 * read access to the copy. The shared parent stays under system ownership. */
static void provision_public_folder(const struct local_session_identity *account) {
    const char *base="/fat/shared";
    char folder[128];
    mode_t old=umask(0);
    if((!mkdir(base,0755) || errno==EEXIST) && trusted_directory(base)) {
        snprintf(folder,sizeof(folder),"%s/%s",base,account->home+sizeof(SRV_LOCAL_ACCOUNT_HOME_PREFIX)-1);
        if(mkdir(folder,0755)==0 && chown(folder,account->uid,account->gid)<0)(void)rmdir(folder);
    }
    umask(old);
}

static long launch_desktop(uint64_t scope, struct local_session_identity *account) {
    provision_public_folder(account);
    char uid[21], gid[21];
    snprintf(uid, sizeof(uid), "%" PRIu32, account->uid);
    snprintf(gid, sizeof(gid), "%" PRIu32, account->gid);
    char *argv[] = {DESKTOP_PATH, DESKTOP_SESSION_CHILD_ARG, "--apps-trace", "--local-account",
                    uid, gid, account->home, NULL};
    char *envp[] = {NULL};
    struct srv_exec_request request = {
        .path = DESKTOP_PATH, .argv = argv, .envp = envp, .flags = SRV_EXEC_BACKGROUND,
        .stdin_fd = STDIN_FILENO, .stdout_fd = STDOUT_FILENO, .stderr_fd = STDERR_FILENO
    };
    struct srv_scope_exec scoped = {
        .version = SRV_SCOPE_VERSION, .size = sizeof(scoped), .request = &request
    };
    return srv_session_scope(SRV_SCOPE_EXEC_DISPLAY, scope, &scoped);
}

static bool manage_desktop_users(const char *password_owner) {
    pid_t child=fork();
    if(!child)_exit(password_owner?local_desktop_change_password(password_owner):local_desktop_manage_users());
    uint64_t status=1;
    return child>0 && wait_for_child(child,&status) && status==0 && gfx_console_muted()==0;
}

struct signed_desktop {
    uint64_t scope;
    long child;
    struct local_session_identity account;
};

static bool close_desktop(struct signed_desktop *desktop,bool waited,uint64_t status) {
    if(!retire_session(desktop->scope,desktop->child,waited))return false;
    desk_log("desktop-auth: released scope=%llu status=%llu\n",
        (unsigned long long)desktop->scope,(unsigned long long)status);
    local_auth_wipe(desktop,sizeof(*desktop));
    return true;
}

static bool poll_desktop(struct signed_desktop *desktop,uint64_t *status,bool *ended) {
    *ended=false;
    long waited=srv_wait(desktop->child,status,SRV_WAIT_NOHANG);
    if(!waited || waited==SRV_ERR_INTR)return true;
    if(waited!=desktop->child)return false;
    *ended=true;
    return close_desktop(desktop,true,*status);
}

static bool reap_parked_desktops(struct signed_desktop *desktops,int foreground) {
    for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)if((int)i!=foreground && desktops[i].scope) {
        uint64_t status;bool ended;
        if(!poll_desktop(&desktops[i],&status,&ended))return false;
    }
    return true;
}

static bool close_disabled_desktops(struct signed_desktop *desktops) {
    struct local_account_summary accounts[LOCAL_AUTH_ACCOUNT_LIMIT];
    int count=local_account_list(accounts,LOCAL_AUTH_ACCOUNT_LIMIT);
    if(count<0)return false;
    for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)if(desktops[i].scope) {
        const struct local_session_identity *account=&desktops[i].account;
        bool enabled=false;
        for(int n=0;n<count;n++)if(accounts[n].uid==account->uid && accounts[n].gid==account->gid) {
            enabled=accounts[n].enabled;break;
        }
        if(!enabled && !close_desktop(&desktops[i],false,1))return false;
    }
    return true;
}

static bool same_desktop_account(const struct local_session_identity *old,const struct local_session_identity *account) {
    return old->uid==account->uid && old->gid==account->gid && !strcmp(old->home,account->home);
}

static bool resume_desktop(const struct signed_desktop *desktop) {
    if(srv_session_scope(SRV_SCOPE_DESKTOP_RESUME,desktop->scope,NULL))return false;
    desk_log("desktop-auth: resumed scope=%llu pid=%ld\n",(unsigned long long)desktop->scope,desktop->child);
    return true;
}

static int desktop_signin(void) {
    struct signed_desktop desktops[SRV_SCOPE_DESKTOP_LIMIT]={0};
    int foreground=-1,locked=-1,previous=-1;
    char open_sessions[128];
    const char *message = NULL;
    for (;;) {
        if(!reap_parked_desktops(desktops,foreground))return 1;
        if(foreground>=0) {
            struct signed_desktop *desktop=&desktops[foreground];
            uint64_t status;bool ended;
            if(!poll_desktop(desktop,&status,&ended))return 1;
            if(!ended) {
                long parked=srv_session_scope(SRV_SCOPE_DESKTOP_PARKED,desktop->scope,NULL);
                if(parked<0)return 1;
                if(!parked) {srv_sleep_ticks(10);continue;}
                if(gfx_console_muted()!=0)return 1;
                desk_log("desktop-auth: parked scope=%llu pid=%ld\n",(unsigned long long)desktop->scope,desktop->child);
                previous=foreground;
                locked=parked==SRV_DESKTOP_PARK_SWITCH?-1:foreground;
                if(parked==SRV_DESKTOP_PARK_MANAGE || parked==SRV_DESKTOP_PARK_PASSWORD) {
                    const char *owner=desktop->account.home+sizeof(SRV_LOCAL_ACCOUNT_HOME_PREFIX)-1;
                    if(!manage_desktop_users(parked==SRV_DESKTOP_PARK_PASSWORD?owner:NULL) ||
                       !close_disabled_desktops(desktops))return 1;
                }
                foreground=-1;message="Sign in to switch or return.";
                if(locked>=0)message=NULL;
                continue;
            }
            if(gfx_console_muted()!=0)return 1;
            foreground=-1;message=status==DESKTOP_SESSION_CONSOLE?NULL:"Desktop session unavailable.";
            if(status==DESKTOP_SESSION_SHUTDOWN || status==DESKTOP_SESSION_RESTART) {
                bool open=false;
                for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)open|=desktops[i].scope!=0;
                if(!open)return status==DESKTOP_SESSION_RESTART?SRV_LOCAL_AUTH_RESTART:SRV_LOCAL_AUTH_SHUTDOWN;
                message="Sign out the other user before shutting down.";

            }
        }

        if(locked>=0 && !desktops[locked].scope)locked=-1;
        const char *locked_name=locked<0?NULL:desktops[locked].account.home+sizeof(SRV_LOCAL_ACCOUNT_HOME_PREFIX)-1;
        struct local_session_identity account={0};
        bool can_return=locked<0 && previous>=0 && desktops[previous].scope;
        if(can_return && (!message || !strcmp(message,"Sign in to switch or return."))) {
            const char *names[SRV_SCOPE_DESKTOP_LIMIT];unsigned count=0;
            for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++)if(desktops[i].scope)
                names[count++]=desktops[i].account.home+sizeof(SRV_LOCAL_ACCOUNT_HOME_PREFIX)-1;
            snprintf(open_sessions,sizeof(open_sessions),"Open: %s%s%s. Esc to return.",names[0],
                count>1?", ":"",count>1?names[1]:"");
            message=open_sessions;
        }
        enum local_desktop_prompt_result result=prompt_account(message,locked_name,can_return,&account);
        if(result==LOCAL_PROMPT_RETURN) {locked=previous;message=NULL;continue;}
        if(result==LOCAL_PROMPT_FAILED || !reap_parked_desktops(desktops,-1))return 1;
        if(result==LOCAL_PROMPT_SWITCH) {
            locked=-1;message="Sign in to switch or return.";continue;
        }
        if(locked>=0) {
            struct signed_desktop *desktop=&desktops[locked];
            message="Locked desktop unavailable.";
            if(desktop->scope && same_desktop_account(&desktop->account,&account) &&
                admissible_session(&account,DESKTOP_PATH) && resume_desktop(desktop)) {
                foreground=locked;locked=-1;message=NULL;
            }
            local_auth_wipe(&account,sizeof(account));
            continue;
        }
        message="Desktop session unavailable.";
        if(!admissible_session(&account,DESKTOP_PATH))continue;
        int free_slot=-1;
        for(unsigned i=0;i<SRV_SCOPE_DESKTOP_LIMIT;i++) {
            struct signed_desktop *desktop=&desktops[i];
            if(desktop->scope && desktop->account.uid==account.uid) {
                if(!same_desktop_account(&desktop->account,&account)) {
                    if(!close_desktop(desktop,false,1))return 1;
                } else {
                    if(resume_desktop(desktop))foreground=(int)i;
                    else message="Could not resume that desktop. Sign in again.";
                    free_slot=-1;
                    break;
                }
            }
            if(!desktop->scope && free_slot<0)free_slot=(int)i;
            if(i+1==SRV_SCOPE_DESKTOP_LIMIT && free_slot<0)message="Two desktops are open. Sign out one user first.";
        }
        if(foreground<0 && free_slot>=0) {
            struct signed_desktop *desktop=&desktops[free_slot];
            if(srv_session_scope(SRV_SCOPE_CREATE_DESKTOP,0,&desktop->scope))return 1;
            desktop->child=launch_desktop(desktop->scope,&account);
            if(desktop->child<=0) {
                if(!close_desktop(desktop,false,1))return 1;
            } else {
                desktop->account=account;foreground=free_slot;
                desk_log("desktop-auth: started scope=%llu pid=%ld\n",(unsigned long long)desktop->scope,desktop->child);
            }
        }
        local_auth_wipe(&account,sizeof(account));
    }
}

int main(int argc, char **argv) {
    if (geteuid() != 0 || local_account_validate_store() < 0 || local_account_start_attempts()<0) return 1;
    /* Physical Ctrl-C can arrive while the console is cooked between prompts
     * or during retry delay. The private session restores default handling. */
    if (signal(SIGINT, SIG_IGN) == SIG_ERR) return 1;
    if (argc == 2 && !strcmp(argv[1], "--desktop")) return desktop_signin();
    if (argc != 1) return 1;
    unsigned failures = 0;
    for (;;) {
        char name[LOCAL_AUTH_NAME_MAX + 1] = {0};
        char password[LOCAL_AUTH_PASSWORD_MAX + 1] = {0};
        struct local_session_identity account;
        int named = local_auth_read_name("Login: ", name, sizeof(name));
        int entered = local_auth_read_secret("Password: ", password, sizeof(password));
        bool authenticated = local_account_authenticate(named == 0 ? name : NULL,
                                                        entered == 0 ? password : NULL,
                                                        strlen(password), &account);
        local_auth_wipe(password, sizeof(password));
        if (authenticated) {
            failures = 0;
            enum session_result result = run_session(&account);
            if (result == SESSION_UNAVAILABLE) puts("Session unavailable.");
            if (result == SESSION_UNSAFE) {
                local_auth_wipe(&account, sizeof(account));
                puts("Console could not be reset. Reboot to sign in.");
                fflush(stdout);
                return 1;
            }
        } else {
            if (failures < 3) failures++;
            if (!delay_failure(failures)) return 1;
            puts("Sign-in failed.");
        }
        local_auth_wipe(&account, sizeof(account));
    }
}
