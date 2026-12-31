/* Executed as UID 1001 by the Node audit. */
#include <errno.h>
#include <srvros/sys.h>
#include <termios.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "job probe line %d: %s errno=%d\n", __LINE__, #expr, errno); return 1; } } while (0)

static int expect_output(int master, const char *marker) {
    char buffer[4096]={0};
    size_t n=0;
    uint64_t deadline=srv_monotonic_us()+10000000;
    while(n<sizeof(buffer)-1 && (uint64_t)srv_monotonic_us()<deadline) {
        long got=srv_read(master,buffer+n,sizeof(buffer)-1-n);
        if(got>0) {
            n+=got;
            if(strstr(buffer,marker)) { printf("%s",buffer);return 1; }
        } else if(got!=SRV_ERR_AGAIN && got!=SRV_ERR_INTR) break;
        srv_sleep_ticks(1);
    }
    printf("waiting for %s, received %s\n",marker,buffer);
    return 0;
}

static int terminal(void) {
    int tty[2];
    CHECK(!getuid() && !srv_pty_create(tty));
    CHECK(!srv_fcntl(tty[0],SRV_F_SETFL,SRV_FD_NONBLOCK));
    char *args[]={"/fat/bin/sh",NULL};
    char *env[]={"TERM=dumb","PATH=/fat/bin","PS1=ready> ","HISTFILE=/fat/history",NULL};
    struct srv_exec_request req={.path=args[0],.argv=args,.envp=env,.flags=SRV_EXEC_BACKGROUND,
        .stdin_fd=tty[1],.stdout_fd=tty[1],.stderr_fd=tty[1],.process_group=SRV_EXEC_GROUP_SELF,.foreground=1};
    long pid=srv_exec(&req);
    CHECK(pid>0 && !srv_close(tty[1]));
#define SEND(text) CHECK(srv_write(tty[0],text,sizeof(text)-1)==sizeof(text)-1)
    CHECK(expect_output(tty[0],"ready>"));
    SEND("job-probe ttyworker\n");
    CHECK(expect_output(tty[0],"worker foreground"));
    SEND("\032");
    CHECK(expect_output(tty[0],"[stopped]"));
    SEND("jobs -l\n");
    CHECK(expect_output(tty[0],"stopped group"));
    SEND("fg %1\n");
    CHECK(expect_output(tty[0],"[fg]"));
    srv_sleep_ticks(10);
    SEND("\003");
    CHECK(expect_output(tty[0],"status 130"));
    SEND("exit 0\n");
    int status;
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==0);
    CHECK(!srv_close(tty[0]));
    puts("\nAUDIT {\"ctrl_z\":true,\"foreground\":true,\"ctrl_c\":true}");
    return 0;
}

int main(int argc, char **argv) {
    if(argc==2 && !strcmp(argv[1],"terminal")) return terminal();
    if(argc==2 && !strcmp(argv[1],"ttyworker")) {
        CHECK(isatty(0) && tcgetpgrp(0)==getpid());
        puts("worker foreground");
        for(;;)usleep(20000);
    }
    CHECK(getuid()==1001 && getgid()==1001 && argc==2);
    if (!strcmp(argv[1],"session")) {
        pid_t sid=getsid(0),group=getpgrp();
        CHECK(sid>0 && group>0);
        printf("%d %d %d\n",(int)getpid(),(int)group,(int)sid);
        if (sid==getpid()) CHECK(setsid()==-1 && errno==EPERM);
        else CHECK(setsid()==getpid() && getsid(0)==getpid() && getpgrp()==getpid());
        return 0;
    }
    if (!strcmp(argv[1],"worker")) {
        usleep(300000);
        puts("worker resumed");
        return 17;
    }
    CHECK(!strcmp(argv[1],"stress"));
    int pipes[110][2];
    for (int round=0;round<3;round++) {
        for (int i=0;i<110;i++) {
            CHECK(!pipe(pipes[i]));
            CHECK(write(pipes[i][1],&i,sizeof(i))==sizeof(i));
        }
        CHECK(pipes[109][1]>200);
        for (int i=109;i>=0;i--) {
            int value=-1;
            CHECK(read(pipes[i][0],&value,sizeof(value))==sizeof(value) && value==i);
            CHECK(!close(pipes[i][1]) && !close(pipes[i][0]));
        }
    }
    char *args[]={argv[0],"worker",NULL};
    pid_t child;
    int status;
    posix_spawnattr_t attr;
    CHECK(!posix_spawnattr_init(&attr));
    CHECK(!posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETSID|POSIX_SPAWN_SETPGROUP));
    CHECK(posix_spawn(&child,argv[0],NULL,&attr,args,NULL)==EINVAL);
    CHECK(!posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP));
    CHECK(!posix_spawnattr_setpgroup(&attr,0));
    CHECK(!posix_spawn(&child,argv[0],NULL,&attr,args,NULL));
    posix_spawnattr_destroy(&attr);
    CHECK(getsid(child)==getsid(0));
    CHECK(!kill(-child,SIGSTOP));
    CHECK(waitpid(child,&status,WUNTRACED)==child && WIFSTOPPED(status) && WSTOPSIG(status)==SIGSTOP);
    usleep(500000);
    CHECK(!waitpid(child,&status,WNOHANG|WUNTRACED));
    CHECK(!kill(-child,SIGCONT));
    CHECK(waitpid(-child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==17);
    puts("pipe reuse, group stop, continue and wait passed");
    return 0;
}
